/* zfs.h - ZFS pools through `zpool status -j`, and their physical disks. */
#ifndef NASCHECK_ZFS_H
#define NASCHECK_ZFS_H

#include <stddef.h>
#include <stdint.h>

#include "run.h"

#define ZFS_NAME	64
#define ZFS_FULL_NAME	256	/* of a dataset, and of a snapshot */

/* Where a vdev sits in the pool layout. */
enum vdev_section {
	SECTION_DATA,		/* data vdevs, including special and dedup */
	SECTION_LOGS,
	SECTION_CACHE,
	SECTION_SPARES
};

struct vdev {
	char			name[ZFS_NAME];	/* gpt/LABEL, mirror-0, ada9 */
	char			type[12];	/* disk, file, mirror, raidz */
	char			state[12];	/* ONLINE, DEGRADED, OFFLINE */
	char			path[128];	/* leaves: the device ZFS opens */
	char			dev[32];	/* the node behind path, or "" */
	char			disk[32];	/* physical disk node or "" */
	uint16_t		children;	/* direct children */
	int64_t			read_errors;
	int64_t			write_errors;
	int64_t			checksum_errors;
	uint8_t			depth;		/* 0 for top-level vdevs */
	enum vdev_section	section;
};

/* The last scan of a pool: ZFS keeps only one, scrub or resilver. */
struct scan {
	char		 func[12];	/* SCRUB, RESILVER, "" if none */
	char		 state[12];	/* SCANNING, FINISHED, CANCELED */
	int64_t		 start, end;	/* unix time, 0 if unknown */
	int64_t		 errors;
	int64_t		 total;		/* bytes to read */
	int64_t		 issued;	/* bytes read */
	/* A pass begins with the scan, or with an import or reboot since. */
	int64_t		 pass_start;
	int64_t		 pass_issued;
	int64_t		 paused_at;	/* unix time, 0 if it is not paused */
	int64_t		 pause_spent;	/* seconds, in this pass */
};

struct pool {
	char		 name[ZFS_NAME];
	char		 state[12];
	int64_t		 data_errors;	/* permanent errors in files */
	int64_t		 alloc;		/* bytes, raw: parity included */
	int64_t		 size;		/* raw; alloc / size = used ratio */
	int64_t		 usable;	/* size without parity */
	struct scan	 scan;
	struct vdev	*vdevs;		/* depth-first, as zpool prints them */
	size_t		 nvdev;
};

struct zfs {
	struct pool	*pools;
	size_t		 n;
};

/*
 * Run `zpool status -j --json-int -p` and parse it; the JSON text stays
 * in b. A system without ZFS, or without pools, gives zero pools.
 * Returns 0, or -1 with errno set (EPROTO: zpool too old for -j).
 */
int	zfs_read(struct buf *b, struct zfs *z);

/*
 * Read again how the scans of the pools in z are going, and nothing else.
 * Any user can; a failure leaves z as it is.
 */
void	zfs_update_scans(struct buf *b, struct zfs *z);

/* Parse a stored `zpool status -j` report. Returns 0 or -1 (EPROTO). */
int	zfs_parse(const char *json, size_t len, struct zfs *z);

/*
 * Fill vdev.dev and vdev.disk for each leaf: the device node behind its
 * path (a partition, say) and the physical disk holding it.
 */
void	zfs_map_disks(struct buf *b, struct zfs *z);

struct dataset {
	const char	*name;		/* tank/home */
	const char	*mountpoint;	/* "-" for volumes, "none", "legacy" */
	int64_t		 used;		/* bytes, with children */
	int64_t		 avail;
	int64_t		 refer;		/* bytes of this dataset alone */
	int		 mounted;	/* mountpoint is really its own */
};

/*
 * Filesystems and volumes of a pool from `zfs list`, in tree order. The
 * strings point into b, valid until b is reused. Returns the count, or
 * -1 with errno set; *out is malloc'ed (free it).
 */
int	zfs_datasets(struct buf *b, const char *pool, struct dataset **out);

/* The snapshots of a dataset. */
struct snapshots {
	const char	*dataset;	/* tank/home */
	int64_t		 oldest;	/* creation times */
	int64_t		 newest;
	int64_t		 held;		/* bytes that deleting them all frees */
	int		 count;
};

/*
 * The datasets that have snapshots, from `zfs list -t snapshot`, split in
 * place in b. Returns the count with a malloc'ed array in *out, or -1.
 */
int	zfs_snapshots(struct buf *b, struct snapshots **out);

struct snapshot {
	const char	*name;		/* what follows "@" */
	const char	*clones;	/* datasets made from it, or "" */
	int64_t		 created;
	int64_t		 used;		/* bytes that destroying it frees */
	int		 holds;
};

/*
 * The snapshots of one dataset, the oldest first. The strings point into
 * b. Returns the count with a malloc'ed array in *out, or -1.
 */
int	zfs_dataset_snapshots(struct buf *b, const char *dataset,
	    struct snapshot **out);

/* The first tag that holds a snapshot. Returns 0 or -1. */
int	zfs_hold_tag(struct buf *b, const char *snapshot, char *tag,
	    size_t size);

/*
 * What destroying a snapshot would do, in ZFS's words, left in b; nothing
 * is destroyed. Returns 0, or -1 if ZFS would refuse.
 */
int	zfs_destroy_try(struct buf *b, const char *snapshot);

/*
 * What a top-level vdev means for redundancy, in one line; ntop is the
 * number of top-level data vdevs of its pool.
 */
void	zfs_layout_note(const struct vdev *v, size_t ntop, char *buf,
	    size_t size);

void	zfs_free(struct zfs *z);

#endif
