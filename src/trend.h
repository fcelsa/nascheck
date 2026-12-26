/* trend.h - what the history and the snapshots tell, beyond the limits. */
#ifndef NASCHECK_TREND_H
#define NASCHECK_TREND_H

#include <time.h>

#include "config.h"
#include "data.h"

/*
 * Look at the history in the database, when there is one, and at the ZFS
 * snapshots: counters that grew in a week, CRC errors (the cable, not the
 * disk), SSD wear and pool growth projected, the age of the snapshots.
 * Problems become findings of the disk or pool, the rest notes of the set. Returns 0 or -1 (out of memory).
 */
int	trends(const struct config *c, struct set *set, time_t now);

/* The snapshots of a dataset, as last read by trends(); NULL if none. */
const struct snapshots *trend_snapshots(const char *dataset);

/* "30 min", "5 h", "44 d". */
const char *fmt_age(int64_t seconds, char *buf, size_t size);

/* The snapshot list is kept a few minutes: read it again next time. */
void	trend_forget(void);

/* Keep it this long: the daemon must not disturb sleeping disks. */
void	trend_keep_snapshots(time_t seconds);

/* Free what trends() keeps between calls. */
void	trend_free(void);

#endif
