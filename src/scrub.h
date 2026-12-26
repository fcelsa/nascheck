/* scrub.h - the scans of a pool: progress, schedule and commands. */
#ifndef NASCHECK_SCRUB_H
#define NASCHECK_SCRUB_H

#include <time.h>

#include "zfs.h"

/* Running or paused; a paused scrub is still "SCANNING" for ZFS. */
int	scan_active(const struct scan *s);
int	scan_is(const struct scan *s, const char *func);  /* SCRUB, RESILVER */

/* Percent done, 0..100. */
int	scan_percent(const struct scan *s);

/* Seconds left at the pace of this pass, as zpool counts; -1 if unknown. */
int64_t	scan_left(const struct scan *s, time_t now);

/* "27 min", "3 h 12 min", "2 d 5 h". */
const char *fmt_duration(int64_t seconds, char *buf, size_t size);

/*
 * When the pool is scrubbed next and by whom, from the settings of periodic(8),
 * Debian's cron job and OpenZFS's systemd timers.
 */
void	scrub_schedule(const struct pool *p, time_t now, char *buf,
	    size_t size);

struct tui;

/* s, p, x: ask to start or resume, pause, stop. Returns 1 if handled. */
int	scrub_key(struct tui *t, const struct pool *p, int ch);

/* The keys that make sense now, for the page. */
const char *scrub_keys(const struct scan *s);

#endif
