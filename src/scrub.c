/* scrub.c - the scans of a pool: progress, schedule and commands. */

#include <sys/stat.h>

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scrub.h"
#include "tui.h"

int
scan_active(const struct scan *s)
{
	return strcmp(s->state, "SCANNING") == 0;
}

int
scan_is(const struct scan *s, const char *func)
{
	return strcmp(s->func, func) == 0;
}

int
scan_percent(const struct scan *s)
{
	if (s->total <= 0 || s->issued <= 0)
		return 0;
	return s->issued >= s->total ? 100 :
	    (int)((double)s->issued * 100 / (double)s->total);
}

int64_t
scan_left(const struct scan *s, time_t now)
{
	int64_t elapsed = (int64_t)now - s->pass_start - s->pause_spent;

	if (s->paused_at != 0 || elapsed <= 0 || s->pass_issued <= 0 ||
	    s->total < s->issued)
		return -1;
	return (int64_t)((double)(s->total - s->issued) * (double)elapsed /
	    (double)s->pass_issued);
}

const char *
fmt_duration(int64_t s, char *buf, size_t size)
{
	long long m = (long long)s / 60;

	if (m < 1)
		snprintf(buf, size, "less than a minute");
	else if (m < 60)
		snprintf(buf, size, "%lld min", m);
	else if (m < 2 * 24 * 60)
		snprintf(buf, size, "%lld h %lld min", m / 60, m % 60);
	else
		snprintf(buf, size, "%lld d %lld h", m / 1440, m % 1440 / 60);
	return buf;
}

/* ---- schedule ---------------------------------------------------------- */

/* A file of the system; NASCHECK_ROOT stands for / in the tests. */
static FILE *
open_file(const char *path)
{
	const char *root = getenv("NASCHECK_ROOT");
	char full[PATH_MAX];

	snprintf(full, sizeof(full), "%s%s", root != NULL ? root : "", path);
	return fopen(full, "r");
}

/* periodic.conf is shell; plain NAME="value" lines are all we follow. */
static void
read_periodic(const char *path, const char *own, char *enable, char *pools,
    int *days, int *own_days)
{
	char line[512], *val, *end;
	FILE *f;

	if ((f = open_file(path)) == NULL)
		return;
	while (fgets(line, sizeof(line), f) != NULL) {
		if (line[0] == '#' || (val = strchr(line, '=')) == NULL)
			continue;
		*val++ = '\0';
		if (*val == '"' || *val == '\'') {
			end = strchr(val + 1, *val);
			val++;
			if (end != NULL)
				*end = '\0';
		} else {
			val[strcspn(val, " \t\r\n#;")] = '\0';
		}
		if (strcmp(line, "daily_scrub_zfs_enable") == 0)
			*enable = (char)tolower((unsigned char)*val);
		else if (strcmp(line, "daily_scrub_zfs_pools") == 0)
			snprintf(pools, 256, "%s", val);
		else if (strcmp(line, "daily_scrub_zfs_default_threshold") == 0)
			*days = atoi(val);
		else if (strcmp(line, own) == 0)
			*own_days = atoi(val);
	}
	fclose(f);
}

/* Is the word in a list separated by spaces? */
static int
has_word(const char *list, const char *word)
{
	size_t len = strlen(word), n;

	for (; *list != '\0'; list += n) {
		list += strspn(list, " \t");
		n = strcspn(list, " \t");
		if (n == len && strncmp(list, word, n) == 0)
			return 1;
	}
	return 0;
}

/* The day of t, at the hour given, some days later; DST does not matter. */
static time_t
at_day(time_t t, int days, int hour, int min)
{
	struct tm tm;

	localtime_r(&t, &tm);
	tm.tm_mday += days;
	tm.tm_hour = hour;
	tm.tm_min = min;
	tm.tm_sec = 0;
	tm.tm_isdst = -1;
	return mktime(&tm);
}

static const char *
fmt_day(time_t t, char buf[16])
{
	struct tm tm;

	localtime_r(&t, &tm);
	strftime(buf, 16, "%Y-%m-%d", &tm);
	return buf;
}

/* FreeBSD: every night at 3:01, a scrub if the last began N days ago. */
static int
periodic_schedule(const struct pool *p, time_t now, char *buf, size_t size)
{
	static const char *const files[] = { "/etc/defaults/periodic.conf",
	    "/etc/periodic.conf", "/etc/periodic.conf.local" };
	char own[128], pools[256] = "", enable = 'n', day[16], *c;
	int days = 35, own_days = 0;
	time_t due, next;
	size_t i;

	snprintf(own, sizeof(own), "daily_scrub_zfs_%s_threshold", p->name);
	for (c = own; *c != '\0'; c++)
		if (*c == '.' || *c == ':' || *c == '-')
			*c = '_';	/* as 800.scrub-zfs does */
	for (i = 0; i < sizeof(files) / sizeof(files[0]); i++)
		read_periodic(files[i], own, &enable, pools, &days, &own_days);
	if (enable != 'y' || (pools[0] != '\0' && !has_word(pools, p->name)))
		return 0;
	if (own_days > 0)
		days = own_days;
	if (!scan_is(&p->scan, "SCRUB") || p->scan.start == 0) {
		snprintf(buf, size, "every %d days, periodic(8)", days);
		return 1;
	}
	due = (time_t)p->scan.start + (time_t)days * 86400;
	if (due < now)
		due = now;
	if ((next = at_day(due, 0, 3, 1)) < due)
		next = at_day(due, 1, 3, 1);
	snprintf(buf, size, "about %s, periodic(8) every %d days",
	    fmt_day(next, day), days);
	return 1;
}

/* Debian, Ubuntu, Proxmox: a cron job on the second Sunday. */
static int
cron_schedule(time_t now, char *buf, size_t size)
{
	char line[512], day[16];
	const char *s;
	struct tm tm;
	time_t t;
	FILE *f;
	int found = 0, sunday = 0, i;

	if ((f = open_file("/etc/cron.d/zfsutils-linux")) == NULL)
		return 0;
	while (fgets(line, sizeof(line), f) != NULL) {
		s = line + strspn(line, " \t");
		if (*s == '#' || strstr(s, "zfs-linux/scrub") == NULL)
			continue;
		found = 1;
		sunday = strncmp(s, "24 0 8-14 * * ", 14) == 0;
	}
	fclose(f);
	if (!found)
		return 0;
	if (!sunday) {		/* changed by hand */
		snprintf(buf, size, "set in /etc/cron.d/zfsutils-linux");
		return 1;
	}
	for (i = 0; i < 40; i++) {
		t = at_day(now, i, 0, 24);
		localtime_r(&t, &tm);
		if (t >= now && tm.tm_wday == 0 && tm.tm_mday >= 8 &&
		    tm.tm_mday <= 14)
			break;
	}
	snprintf(buf, size, "%s, cron, second Sunday of the month",
	    fmt_day(t, day));
	return 1;
}

/* OpenZFS's timers, enabled by a link: weekly on Monday, monthly on the 1st. */
static int
timer_schedule(const struct pool *p, time_t now, char *buf, size_t size)
{
	const char *root = getenv("NASCHECK_ROOT");
	char path[PATH_MAX], day[16];
	struct stat st;
	struct tm tm;
	time_t t;
	int weekly, i;

	for (weekly = 1; weekly >= 0; weekly--) {
		snprintf(path, sizeof(path), "%s/etc/systemd/system/"
		    "timers.target.wants/zfs-scrub-%s@%s.timer",
		    root != NULL ? root : "", weekly ? "weekly" : "monthly",
		    p->name);
		if (lstat(path, &st) == -1)
			continue;
		for (i = 1; i < 32; i++) {
			t = at_day(now, i, 0, 0);
			localtime_r(&t, &tm);
			if (weekly ? tm.tm_wday == 1 : tm.tm_mday == 1)
				break;
		}
		snprintf(buf, size, "%s, systemd timer, %s", fmt_day(t, day),
		    weekly ? "weekly" : "monthly");
		return 1;
	}
	return 0;
}

void
scrub_schedule(const struct pool *p, time_t now, char *buf, size_t size)
{
	if (!periodic_schedule(p, now, buf, size) &&
	    !timer_schedule(p, now, buf, size) &&
	    !cron_schedule(now, buf, size))
		snprintf(buf, size, "no schedule found");
}

/* ---- commands ---------------------------------------------------------- */

const char *
scrub_keys(const struct scan *s)
{
	if (!scan_active(s))
		return "s start";
	if (!scan_is(s, "SCRUB"))
		return "";
	return s->paused_at != 0 ? "s resume  x stop" : "p pause  x stop";
}

int
scrub_key(struct tui *t, const struct pool *p, int ch)
{
	/* This very form: FreeBSD's periodic(8) looks for it in the history
	 * of the pool to tell when the last scrub began. */
	const char *argv[] = { "zpool", "scrub", p->name, NULL, NULL };
	const struct scan *s = &p->scan;
	int running = scan_active(s);
	char what[400], took[32], last[80] = "";

	if (ch != 's' && ch != 'p' && ch != 'x')
		return 0;
	if (running && !scan_is(s, "SCRUB")) {
		snprintf(t->msg, sizeof(t->msg), "not during a resilver");
		return 1;
	}
	if (ch == 's' && !running) {
		if (scan_is(s, "SCRUB") && strcmp(s->state, "FINISHED") == 0 &&
		    s->end > s->start)
			snprintf(last, sizeof(last), " The last one took %s.",
			    fmt_duration(s->end - s->start, took,
			    sizeof(took)));
		snprintf(what, sizeof(what), "Reads all the data of %s and "
		    "repairs what is damaged, where there is redundancy. The "
		    "pool stays usable, but slower.%s It can be paused or "
		    "stopped at any time.", p->name, last);
		action_open(t, "Start a scrub", what, argv);
	} else if (ch == 's' && s->paused_at != 0) {
		snprintf(what, sizeof(what), "The scrub of %s goes on from "
		    "where it was paused, at %d%%.", p->name, scan_percent(s));
		action_open(t, "Resume the scrub", what, argv);
	} else if (running && (ch == 'x' || (ch == 'p' && s->paused_at == 0))) {
		argv[2] = ch == 'p' ? "-p" : "-s";
		argv[3] = p->name;
		if (ch == 'p')
			snprintf(what, sizeof(what), "The scrub of %s keeps "
			    "its place, at %d%%, and stays paused, after a "
			    "reboot too, until it is resumed.", p->name,
			    scan_percent(s));
		else
			snprintf(what, sizeof(what), "The scrub of %s ends "
			    "at %d%%. What it repaired stays repaired, but "
			    "the next one starts from the beginning. ZFS "
			    "forgets when the last complete scrub was: "
			    "nascheck will warn until one completes.",
			    p->name, scan_percent(s));
		action_open(t, ch == 'p' ? "Pause the scrub" :
		    "Stop the scrub", what, argv);
	}
	return 1;
}
