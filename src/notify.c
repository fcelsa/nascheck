/* notify.c - tell the owner, through a program of theirs, what changed. */

/* initgroups() is not in POSIX: ask for the system's own interfaces. */
#undef _XOPEN_SOURCE
#define _DEFAULT_SOURCE

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>

#include "daemon.h"
#include "data.h"
#include "explain.h"
#include "notify.h"
#include "trend.h"

#define SETTLE		(30 * 60)	/* a problem gone this long is over */
#define RUN_LIMIT	60		/* seconds the program may take */
#define STOP_LIMIT	5		/* the same, when the daemon stops */
#define RETRY_MIN	(5 * 60)	/* pauses after a failure */
#define RETRY_MAX	(60 * 60)
#define MAX_LINES	20		/* of a message */
#define MAX_MESSAGE	4096		/* always fits in an empty pipe */

/* What the message being delivered says of a problem. */
enum news { NO_NEWS, IS_NEW, IS_STILL, IS_OVER };

struct entry {
	struct problem	p;
	uint8_t		seen;		/* found in this cycle */
	uint8_t		present;	/* its disk or pool is there */
	enum news	news;		/* in the message under way */
	int		news_level;
};

/* What was told, as in the database, and the program under way. */
static struct {
	struct entry	*v;
	size_t		 n;
	int		 loaded;
	struct buf	 b;
	pid_t		 pid;		/* 0: none runs */
	int		 out;		/* what it prints */
	time_t		 deadline;
	time_t		 at;		/* time of the message */
	time_t		 next_try;	/* after a failure */
	time_t		 pause;
} nt;

static struct entry *
add_entry(const struct problem *p)
{
	void *v;

	if ((v = realloc(nt.v, (nt.n + 1) * sizeof(*nt.v))) == NULL)
		return NULL;
	nt.v = v;
	memset(&nt.v[nt.n], 0, sizeof(*nt.v));
	nt.v[nt.n].p = *p;
	return &nt.v[nt.n++];
}

static int
load_entry(void *arg, const struct problem *p)
{
	(void)arg;
	return add_entry(p) != NULL ? 0 : -1;
}

static void
store(struct db *db, const struct entry *e)
{
	if (db_store_problem(db, &e->p) == -1)
		syslog(LOG_ERR, "database: %s", db_error(db));
}

static void
drop(struct db *db, size_t i)
{
	if (db_delete_problem(db, &nt.v[i].p) == -1)
		syslog(LOG_ERR, "database: %s", db_error(db));
	nt.v[i] = nt.v[--nt.n];
}

/* Match the findings of a disk, a pool or the memory with the entries. */
static void
look(struct db *db, const char *subject, const char *name,
    const struct health *h, time_t now)
{
	const struct finding *f;
	struct problem p;
	struct entry *e;
	size_t i;
	uint8_t k;

	for (i = 0; i < nt.n; i++)
		if (strcmp(nt.v[i].p.subject, subject) == 0)
			nt.v[i].present = 1;
	for (k = 0; k < h->n; k++) {
		f = &h->f[k];
		for (e = NULL, i = 0; i < nt.n && e == NULL; i++)
			if (nt.v[i].p.code == (int)f->code &&
			    strcmp(nt.v[i].p.subject, subject) == 0 &&
			    strcmp(nt.v[i].p.object, f->object) == 0)
				e = &nt.v[i];
		if (e == NULL) {
			memset(&p, 0, sizeof(p));
			snprintf(p.subject, sizeof(p.subject), "%s", subject);
			snprintf(p.object, sizeof(p.object), "%s", f->object);
			p.code = (int)f->code;
			p.since = now;
			if ((e = add_entry(&p)) == NULL)
				return;
			e->present = 1;
		} else if (e->seen && e->p.level >= (int)f->level) {
			continue;	/* the same twice: keep the worst */
		}
		e->seen = 1;
		snprintf(e->p.name, sizeof(e->p.name), "%s", name);
		snprintf(e->p.text, sizeof(e->p.text), "%s", f->text);
		if (e->p.level != (int)f->level) {
			e->p.level = (int)f->level;
			store(db, e);
		}
	}
}

/*
 * What is new about each problem. A level below the one told counts only
 * after SETTLE, so that a value swinging around its limit is told once.
 */
static size_t
find_news(const struct config *c, struct db *db, time_t now)
{
	struct entry *e;
	size_t i, n = 0;
	int level;

	for (i = 0; i < nt.n; i++) {
		e = &nt.v[i];
		e->news = NO_NEWS;
		level = e->seen ? e->p.level : LEVEL_OK;
		e->news_level = level;
		if (level < e->p.sent || !e->seen) {
			if (e->p.below == 0) {
				e->p.below = now;
				store(db, e);
			} else if (now - e->p.below < SETTLE) {
				;
			} else if (e->seen) {
				e->p.sent = level;
				e->p.below = 0;
				store(db, e);
			} else if (e->p.sent == LEVEL_OK ||
			    e->p.code == F_ECC_CORRECTED ||
			    e->p.code == F_ECC_UNCORRECTED) {
				/* Never told; or a count that a reboot reset. */
				drop(db, i--);
			} else {
				e->news = IS_OVER;
			}
		} else {
			if (e->p.below != 0) {
				e->p.below = 0;
				store(db, e);
			}
			if (level > e->p.sent)
				e->news = IS_NEW;
			else if (level == LEVEL_CRIT &&
			    c->notify_repeat != LIMIT_OFF &&
			    now - e->p.told >= c->notify_repeat)
				e->news = IS_STILL;
		}
	}
	for (i = 0; i < nt.n; i++)
		n += nt.v[i].news != NO_NEWS;
	return n;
}

/* The machine's name, without its domain. */
static void
host_name(char *buf, size_t size)
{
	if (gethostname(buf, size) == -1)
		snprintf(buf, size, "nas");
	buf[size - 1] = '\0';
	buf[strcspn(buf, ".")] = '\0';
}

/* Add the command to look closer at a problem, once, a line each. */
static void
add_command(const struct problem *p, char *cmds, size_t size)
{
	const struct explanation *e = explain((enum finding_code)p->code,
	    p->object);
	const char *argv[EXPLAIN_ARGS];
	char path[64], line[256] = " ";
	size_t i, n = 1, used = strlen(cmds);

	if (e == NULL)
		return;
	explain_command(e, p->name, p->object, path, argv);
	for (i = 0; argv[i] != NULL && n < sizeof(line); i++)
		n += (size_t)snprintf(line + n, sizeof(line) - n, " %s",
		    argv[i]);
	if (n + 1 >= sizeof(line) || used + n + 1 >= size)
		return;
	memcpy(line + n, "\n", 2);
	if (strstr(cmds, line) == NULL)
		memcpy(cmds + used, line, n + 2);
}

/*
 * A line for each problem with news, the worst first, and the subject: the
 * problem itself when it is alone; then the commands to look closer.
 * Returns the worst level.
 */
static int
compose(size_t n, char *subject, size_t ssize, char *msg, size_t msize)
{
	const struct entry *e;
	const char *word = "", *only = "";
	char host[64], text[160] = "", cmds[640] = "";
	size_t i, len = 0;
	int level, worst = LEVEL_OK, lines = 0;

	msg[0] = '\0';
	for (level = LEVEL_CRIT; level >= LEVEL_OK; level--)
		for (i = 0; i < nt.n; i++) {
			e = &nt.v[i];
			if (e->news == NO_NEWS || e->news_level != level)
				continue;
			if (level > worst)
				worst = level;
			if (lines++ >= MAX_LINES)
				continue;
			word = e->news != IS_OVER ?
			    level_name((enum level)level) :
			    e->present ? "RESOLVED" : "GONE";
			if (e->news == IS_STILL)
				snprintf(text, sizeof(text), "%s, for %lld days",
				    e->p.text, (long long)(nt.at - e->p.since) /
				    86400);
			else
				snprintf(text, sizeof(text), "%s", e->p.text);
			only = e->p.name;
			len += (size_t)snprintf(msg + len, msize - len,
			    "%-9s %-8s %s\n", word, only, text);
			if (e->news != IS_OVER)
				add_command(&e->p, cmds, sizeof(cmds));
		}
	if (lines > MAX_LINES)
		len += (size_t)snprintf(msg + len, msize - len,
		    "... and %d more\n", lines - MAX_LINES);
	if (cmds[0] != '\0')
		snprintf(msg + len, msize - len, "\nTo look closer, as root:"
		    "\n%s", cmds);
	host_name(host, sizeof(host));
	if (n == 1)
		snprintf(subject, ssize, "%s: %s: %s: %s", host, word, only,
		    text);
	else
		snprintf(subject, ssize, "%s: %s: %zu changes", host,
		    worst == LEVEL_OK ? "RESOLVED" :
		    level_name((enum level)worst), n);
	return worst;
}

/*
 * The program runs with the daemon's trust: nobody but root (or whoever
 * runs the daemon) may be able to change or replace it. Fills path with
 * its real path; NULL, or what is wrong.
 */
static const char *
not_trusted(const char *command, char path[PATH_MAX])
{
	char dir[PATH_MAX];
	struct stat st;
	int i;

	if (realpath(command, path) == NULL)
		return strerror(errno);
	memcpy(dir, path, PATH_MAX);
	for (i = 0; i < 2; i++) {
		if (stat(dir, &st) == -1)
			return strerror(errno);
		if (i == 0 && !S_ISREG(st.st_mode))
			return "not a file";
		if ((st.st_uid != 0 && st.st_uid != geteuid()) ||
		    (st.st_mode & (S_IWGRP | S_IWOTH)) != 0)
			return i == 0 ? "others can write it: not run" :
			    "others can write its directory: not run";
		dir[strrchr(dir, '/') == dir ? 1 : strrchr(dir, '/') - dir] =
		    '\0';
	}
	return NULL;
}

/* In the child: become the user and the program. */
static void
become(const char *path, const struct passwd *pw, int in, int out,
    char *const envp[])
{
	char *argv[] = { (char *)(uintptr_t)path, NULL };

	setpgid(0, 0);			/* killed with its children */
	signal(SIGPIPE, SIG_DFL);	/* the daemon ignores it */
	if (dup2(in, 0) == -1 || dup2(out, 1) == -1 || dup2(out, 2) == -1 ||
	    chdir("/") == -1)
		_exit(126);
	if (pw != NULL && (setgid(pw->pw_gid) == -1 ||
	    initgroups(pw->pw_name, pw->pw_gid) == -1 ||
	    setuid(pw->pw_uid) == -1))
		_exit(126);
	execve(path, argv, envp);
	dprintf(2, "%s: %s\n", path, strerror(errno));
	_exit(127);
}

/* Start the program. Returns 0, or -1 with the reason in err. */
static int
start(const struct config *c, int level, const char *subject,
    const char *msg, char *err, size_t size)
{
	char path[PATH_MAX], host[64], elevel[40], ehost[96], esubject[320];
	char *envp[] = { "PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:"
	    "/usr/bin:/sbin:/bin", "HOME=/", elevel, ehost, esubject, NULL };
	struct passwd *pw = NULL;
	const char *why;
	int in[2], out[2];

	if ((why = not_trusted(c->notify_command, path)) != NULL) {
		snprintf(err, size, "%s: %s", c->notify_command, why);
		return -1;
	}
	if (geteuid() == 0 && (pw = getpwnam(c->notify_user)) == NULL) {
		snprintf(err, size, "user %s not found", c->notify_user);
		return -1;
	}
	host_name(host, sizeof(host));
	snprintf(elevel, sizeof(elevel), "NASCHECK_LEVEL=%s",
	    level_name((enum level)level));
	snprintf(ehost, sizeof(ehost), "NASCHECK_HOST=%s", host);
	snprintf(esubject, sizeof(esubject), "NASCHECK_SUBJECT=%s", subject);
	if (pipe(in) == -1)
		goto fail;
	if (pipe(out) == -1) {
		close(in[0]);
		close(in[1]);
		goto fail;
	}
	fcntl(in[1], F_SETFD, FD_CLOEXEC);
	fcntl(out[0], F_SETFD, FD_CLOEXEC);
	fcntl(out[0], F_SETFL, O_NONBLOCK);
	/* The message fits in the pipe: this does not block. */
	if (write(in[1], msg, strlen(msg)) == -1 || (nt.pid = fork()) == -1) {
		nt.pid = 0;
		close(in[0]);
		close(in[1]);
		close(out[0]);
		close(out[1]);
		goto fail;
	}
	if (nt.pid == 0) {
		close(in[1]);
		become(path, pw, in[0], out[1], envp);
	}
	close(in[0]);
	close(in[1]);
	close(out[1]);
	nt.out = out[0];
	nt.deadline = mono() + RUN_LIMIT;
	return 0;
fail:
	snprintf(err, size, "%s", strerror(errno));
	return -1;
}

/*
 * How the program ended: 1 it still runs, 0 well, -1 badly, with the
 * reason and the first line it printed in err.
 */
static int
ended(char *err, size_t size)
{
	char line[160];
	ssize_t n;
	pid_t pid;
	int status, late = mono() >= nt.deadline;
	size_t i;

	if (late)
		kill(-nt.pid, SIGKILL);
	while ((pid = waitpid(nt.pid, &status, late ? 0 : WNOHANG)) == -1 &&
	    errno == EINTR)
		;
	if (pid == 0)
		return 1;
	nt.pid = 0;
	n = read(nt.out, line, sizeof(line) - 1);
	close(nt.out);
	line[n > 0 ? n : 0] = '\0';
	line[strcspn(line, "\r\n")] = '\0';
	for (i = 0; line[i] != '\0'; i++)
		if ((unsigned char)line[i] < ' ' || line[i] == 127)
			line[i] = '?';
	if (pid != -1 && !late && WIFEXITED(status) &&
	    WEXITSTATUS(status) == 0)
		return 0;
	if (late)
		snprintf(err, size, "killed after its time limit");
	else if (pid != -1 && WIFEXITED(status))
		snprintf(err, size, "exit %d%s%s", WEXITSTATUS(status),
		    line[0] != '\0' ? ": " : "", line);
	else
		snprintf(err, size, "killed by a signal");
	return -1;
}

static void
failed(const char *why)
{
	nt.pause = nt.pause == 0 ? RETRY_MIN : nt.pause * 2;
	if (nt.pause > RETRY_MAX)
		nt.pause = RETRY_MAX;
	nt.next_try = mono() + nt.pause;
	syslog(LOG_ERR, "notification not sent, next try in %lld min: %s",
	    (long long)nt.pause / 60, why);
}

void
notify_poll(struct db *db)
{
	struct entry *e;
	char err[256];
	size_t i, n = 0;
	int rc;

	if (nt.pid == 0 || (rc = ended(err, sizeof(err))) == 1)
		return;
	if (rc == -1) {
		failed(err);
		return;
	}
	/* Delivered: now it is told. */
	nt.pause = nt.next_try = 0;
	for (i = 0; i < nt.n; i++) {
		e = &nt.v[i];
		if (e->news == NO_NEWS)
			continue;
		n++;
		if (e->news == IS_OVER) {
			drop(db, i--);
			continue;
		}
		e->news = NO_NEWS;
		e->p.sent = e->news_level;
		e->p.told = nt.at;
		store(db, e);
	}
	syslog(LOG_NOTICE, "notification sent: %zu change%s", n,
	    n == 1 ? "" : "s");
}

time_t
notify_deadline(void)
{
	return nt.pid != 0 ? nt.deadline : 0;
}

/* The state told, from the database, once. */
static int
load(struct db *db)
{
	if (nt.loaded)
		return 0;
	if (db_each_problem(db, load_entry, NULL) == -1) {
		syslog(LOG_ERR, "database: %s", db_error(db));
		nt.n = 0;
		return -1;
	}
	nt.loaded = 1;
	return 0;
}

void
notify_cycle(const struct config *c, struct db *db)
{
	char subject[256], msg[MAX_MESSAGE], err[PATH_MAX + 64];
	const struct disk *d;
	struct set set;
	time_t now = report_time();
	size_t i, n;
	int level;

	if (c->notify_command[0] == '\0' || nt.pid != 0 || load(db) == -1)
		return;
	/* Data that cannot be read must not look like problems solved. */
	if (get_set(c, &nt.b, NULL, 0, 0, &set) != 0 || set.partial ||
	    evaluate(c, &set, now) != 0) {
		set_free(&set);
		return;
	}
	for (i = 0; i < nt.n; i++)
		nt.v[i].seen = nt.v[i].present = 0;
	for (i = 0; i < set.n; i++) {
		d = &set.disks[i];
		/* By serial: names move when a disk is replaced. */
		look(db, d->serial[0] != '\0' ? d->serial : d->path,
		    short_name(d), &set.dh[i], now);
	}
	for (i = 0; i < set.zfs.n; i++)
		look(db, set.zfs.pools[i].name, set.zfs.pools[i].name,
		    &set.ph[i], now);
	look(db, "memory", "memory", &set.mh, now);
	set_free(&set);

	n = find_news(c, db, now);
	if (n == 0 || mono() < nt.next_try)
		return;
	nt.at = now;
	level = compose(n, subject, sizeof(subject), msg, sizeof(msg));
	if (start(c, level, subject, msg, err, sizeof(err)) == -1)
		failed(err);
}

static void
pause_a_bit(void)
{
	const struct timespec tick = { 0, 50 * 1000 * 1000 };

	nanosleep(&tick, NULL);
}

/* Wait for the program, at most until its deadline. */
static int
wait_end(char *err, size_t size)
{
	int rc;

	while ((rc = ended(err, size)) == 1)
		pause_a_bit();
	return rc;
}

int
notify_test(const struct config *c, struct db *db, char *err, size_t size)
{
	char host[64], subject[128];

	if (c->notify_command[0] == '\0') {
		snprintf(err, size, "no notify_command in the configuration");
		return -1;
	}
	while (nt.pid != 0) {		/* a real message goes first */
		notify_poll(db);
		pause_a_bit();
	}
	host_name(host, sizeof(host));
	snprintf(subject, sizeof(subject), "%s: OK: test", host);
	if (start(c, LEVEL_OK, subject, "A test message from nascheck: "
	    "notifications work.\n", err, size) == -1)
		return -1;
	if (wait_end(err, size) == -1)
		return -1;
	nt.pause = nt.next_try = 0;	/* it works: no need to wait */
	return 0;
}

void
notify_fini(struct db *db)
{
	if (nt.pid != 0 && nt.deadline > mono() + STOP_LIMIT)
		nt.deadline = mono() + STOP_LIMIT;
	while (nt.pid != 0) {
		notify_poll(db);
		pause_a_bit();
	}
	free(nt.v);
	buf_free(&nt.b);
	memset(&nt, 0, sizeof(nt));
	trend_free();
}
