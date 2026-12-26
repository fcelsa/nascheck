/* health.h - judge a disk against the configured rules. */
#ifndef NASCHECK_HEALTH_H
#define NASCHECK_HEALTH_H

#include <time.h>

#include "config.h"
#include "ecc.h"
#include "smart.h"
#include "zfs.h"

/* Ordered by severity; the values are also the check exit codes. */
enum level {
	LEVEL_OK,
	LEVEL_WARN,
	LEVEL_CRIT
};

/*
 * What a finding is about, whatever its numbers. Stored in the database:
 * add at the end, never reorder.
 */
enum finding_code {
	F_SMART_READ = 1,	/* no SMART data */
	F_SMART_STATUS,		/* the disk's own verdict */
	F_ATTR_FAILING,		/* object: the attribute */
	F_ATTR_LIMIT,		/* object: the attribute */
	F_NVME_WARNING,		/* object: which one */
	F_NVME_WEAR,
	F_NVME_MEDIA,
	F_TEMP,
	F_SELFTEST_FAILED,
	F_SELFTEST_OLD,		/* or none */
	F_DATA_OLD,
	F_ATTR_GROWS,		/* object: the attribute */
	F_NVME_MEDIA_GROWS,
	F_CRC_GROWS,
	F_WEAR_SOON,
	F_SCRUB_ERRORS,
	F_SCRUB_OLD,		/* or none */
	F_POOL_STATE,
	F_VDEV_STATE,		/* object: the vdev */
	F_VDEV_ERRORS,		/* object: the vdev */
	F_DATA_ERRORS,
	F_POOL_USED,
	F_POOL_FULL_SOON,
	F_SNAP_COUNT,		/* object: the dataset */
	F_SNAP_SPACE,
	F_ECC_CORRECTED,
	F_ECC_UNCORRECTED
};

#define HEALTH_MAX_FINDINGS	16

struct finding {
	enum finding_code code;
	char		object[64];	/* "" when the code says it all */
	char		text[88];
	enum level	level;
};

struct health {
	struct finding	f[HEALTH_MAX_FINDINGS];
	uint8_t		n;	/* findings kept, the extra ones are dropped */
	enum level	level;	/* worst level, extra findings included */
};

/* Evaluate d. A disk in standby has no new data and is OK. */
void		health_eval(const struct config *c, const struct disk *d,
		    struct health *h);

/* Evaluate a ZFS pool at time now (for the scrub age). */
void		health_pool(const struct config *c, const struct pool *p,
		    time_t now, struct health *h);

/* Evaluate the memory errors. */
void		health_memory(const struct config *c, const struct ecc *e,
		    struct health *h);

/* Temperature limits for this kind of disk, "auto" resolved. */
struct limit	health_temp_limit(const struct config *c, const struct disk *d);

/* Level of v against lim. */
enum level	limit_level(int64_t v, const struct limit *lim);

/* Add a finding with a printf-style text. */
void		health_add(struct health *h, enum level l, enum finding_code code,
		    const char *object, const char *fmt, ...);

/* Power-on hours since the last self-test; the test and the power-on
 * hours must be known. */
int64_t		health_selftest_age(const struct disk *d);

/* "OK", "WARNING", "CRITICAL". */
const char	*level_name(enum level l);

#endif
