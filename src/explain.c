/* explain.c - what each problem means and what to do about it. */

#include <stdio.h>
#include <string.h>

#include "explain.h"

#define SMARTCTL	{ "smartctl", "-a", "DISK" }
#define ZPOOL_STATUS	{ "zpool", "status", "-v", "POOL" }
#define ZFS_SPACE	{ "zfs", "list", "-r", "-o", "space", "POOL" }

/*
 * One entry for each code; those for some objects only come before the
 * general one. The dialog must fit in 24 rows of 80 columns: at most 9
 * rows of 68 between the two texts.
 */
static const struct explanation table[] = {
	{ F_SMART_READ, NULL, 0,
	    "The disk did not give its health data. It may be failing or badly "
	    "connected, or be behind a USB adapter or a controller that does "
	    "not pass the request on.",
	    "1. Look at the reason in the output of the command below.\n"
	    "2. If the disk worked before, check its cables and power.\n"
	    "3. If it never did, its adapter probably does not support it.",
	    SMARTCTL },
	{ F_SMART_STATUS, NULL, 0,
	    "The disk itself says that it is failing. It may stop working at "
	    "any moment, even if everything still seems fine.",
	    "1. Make sure that the backups are recent, now.\n"
	    "2. Replace the disk as soon as you can.",
	    SMARTCTL },
	{ F_ATTR_FAILING, NULL, 0,
	    "One of the values the disk keeps about itself is past the limit "
	    "set by its maker: the disk is worn out or failing.",
	    "1. Make sure that the backups are recent, now.\n"
	    "2. Plan to replace the disk, soon if the problem is critical.",
	    SMARTCTL },
	{ F_ATTR_LIMIT, "Realloc", 0,
	    "The disk found bad sectors and uses spare ones in their place. "
	    "The number never goes down. A few that do not grow can be "
	    "harmless for years; growth means that the disk is failing.",
	    "1. Make sure that the backups are recent.\n"
	    "2. Watch the number: nascheck warns when it grows.\n"
	    "3. If it grows, replace the disk.\n"
	    "4. If it does not, raise the limit in nascheck.conf (ata_attr).",
	    SMARTCTL },
	{ F_ATTR_LIMIT, "Pending", 1,
	    "The disk could not read some sectors, and waits for them to be "
	    "written again to repair or replace them. A few that do not grow "
	    "may be harmless; growth means that the disk is failing.",
	    "1. Make sure that the backups are recent.\n"
	    "2. Scrub the pool: with redundancy, it writes again the data it "
	    "cannot read. Sectors in empty space stay as they are.\n"
	    "3. If the number stays or grows, replace the disk.",
	    SMARTCTL },
	{ F_ATTR_LIMIT, "Offline_Uncorrect", 1,
	    "While testing itself the disk found sectors that it could not "
	    "read. On some disks the number never goes down. If it grows, the "
	    "disk is failing.",
	    "1. Make sure that the backups are recent.\n"
	    "2. Scrub the pool: with redundancy, it writes again the data it "
	    "cannot read.\n"
	    "3. If the number grows, replace the disk.",
	    SMARTCTL },
	{ F_ATTR_LIMIT, "Uncorrect", 1,
	    "The disk had to answer that it could not read some data. The "
	    "number never goes down, so it may be about the past; if it grows, "
	    "the disk is failing.",
	    "1. Make sure that the backups are recent.\n"
	    "2. Scrub the pool: with redundancy, it repairs the data.\n"
	    "3. If the number grows, replace the disk.",
	    SMARTCTL },
	{ F_ATTR_LIMIT, NULL, 0,
	    "One of the counters the disk keeps about itself reached the limit "
	    "set in nascheck.conf (ata_attr). What it counts depends on its "
	    "name and on the maker of the disk.",
	    "1. Look up the name of the counter for this model of disk.\n"
	    "2. Watch whether it grows: a number that stays the same is "
	    "usually about the past.\n"
	    "3. If it means nothing on this disk, change the limit.",
	    SMARTCTL },
	{ F_NVME_WARNING, "temperature", 0,
	    "The drive says that it is, or was just now, outside the "
	    "temperatures it is made for. It slows down to protect itself, and "
	    "heat shortens its life.",
	    "1. Check the airflow around it, and that its heatsink is in "
	    "place.\n"
	    "2. Look at the temperature graph on page 1.",
	    SMARTCTL },
	{ F_NVME_WARNING, NULL, 0,
	    "The drive itself reports a serious fault: its spare memory is "
	    "running out, it is no longer reliable, or it has stopped "
	    "accepting data.",
	    "1. Make sure that the backups are recent, now.\n"
	    "2. Replace the drive as soon as you can.",
	    SMARTCTL },
	{ F_NVME_WEAR, NULL, 0,
	    "Flash memory wears out as it is written. This is how much of the "
	    "life promised by the maker is used. At 100% the drive does not "
	    "stop, but it is past what it was made for.",
	    "1. Plan to replace the drive; there is usually no hurry.\n"
	    "2. If it wears quickly, find out what writes so much: logs, "
	    "databases, virtual machines, swap.",
	    SMARTCTL },
	{ F_NVME_MEDIA, NULL, 1,
	    "The drive could not read some of its data back correctly. The "
	    "number never goes down, so it may be about the past; if it grows, "
	    "the drive is failing.",
	    "1. Make sure that the backups are recent.\n"
	    "2. Scrub the pool: with redundancy, it repairs the data.\n"
	    "3. If the number grows, replace the drive.",
	    SMARTCTL },
	{ F_TEMP, NULL, 0,
	    "The disk is hotter than the limit. Heat shortens its life, and a "
	    "solid state drive slows down.",
	    "1. Check that the fans turn, and clean the dust.\n"
	    "2. Leave some space between the disks, and cool the room.\n"
	    "3. Look at the graph on page 1: a peak during a scrub matters "
	    "less than a disk that is always hot.",
	    SMARTCTL },
	{ F_SELFTEST_FAILED, NULL, 1,
	    "The disk tested itself and found a fault, usually sectors that it "
	    "cannot read. It may work for a while, but do not trust it.",
	    "1. Make sure that the backups are recent, now.\n"
	    "2. Scrub the pool: with redundancy, it repairs the data.\n"
	    "3. Replace the disk. If you want to be sure first, test it again: "
	    "smartctl -t long, then the disk.",
	    SMARTCTL },
	{ F_SELFTEST_OLD, NULL, 0,
	    "Disks can test themselves, and find bad sectors before you need "
	    "what is in them. This one has not done it for a long time, or "
	    "never.",
	    "1. Start a test: smartctl -t long, then the disk. It takes hours, "
	    "and the disk stays usable.\n"
	    "2. Have smartd, which comes with smartctl, start one every month.",
	    SMARTCTL },
	{ F_DATA_OLD, NULL, 0,
	    "The last report of this disk is old, so what nascheck says about "
	    "it may no longer be true. The disk may be asleep, gone or not "
	    "answering, or the daemon may not be running.",
	    "1. Check that the disk is still there and connected.\n"
	    "2. Check that the daemon runs, and its messages in syslog.\n"
	    "3. Press r on page 1 to have the disks read again.",
	    SMARTCTL },
	{ F_ATTR_GROWS, NULL, 0,
	    "This counter of bad or unreadable sectors should never grow, and "
	    "it did in the last days. This is the best sign there is of a disk "
	    "that is about to fail.",
	    "1. Make sure that the backups are recent, now.\n"
	    "2. Get a new disk ready.\n"
	    "3. If the number grows again, replace the disk.",
	    SMARTCTL },
	{ F_NVME_MEDIA_GROWS, NULL, 0,
	    "In the last days the drive again could not read some of its data "
	    "back correctly: it is probably failing.",
	    "1. Make sure that the backups are recent, now.\n"
	    "2. Get a new drive ready.\n"
	    "3. If the number grows again, replace the drive.",
	    SMARTCTL },
	{ F_CRC_GROWS, NULL, 0,
	    "Data was damaged on its way between the disk and the computer, "
	    "and sent again. The disk is fine: the fault is in the cable, a "
	    "connector or the backplane.",
	    "1. Switch off, and plug the cable in again at both ends.\n"
	    "2. If the number still grows, change the cable, or use another "
	    "slot.\n"
	    "3. The number never goes down: what matters is that it stops.",
	    SMARTCTL },
	{ F_WEAR_SOON, NULL, 0,
	    "Flash memory wears out as it is written. At the pace of the last "
	    "month, this drive will reach the end of the life promised by its "
	    "maker within a year.",
	    "1. Plan to replace the drive.\n"
	    "2. Find out what writes so much: logs, databases, virtual "
	    "machines, swap.",
	    SMARTCTL },
	{ F_SCRUB_ERRORS, NULL, 1,
	    "The last scrub, which reads all the data of the pool to check it, "
	    "found errors that it could not repair.",
	    "1. See below whether files are damaged, and which disk has "
	    "errors.\n"
	    "2. Restore the damaged files from a backup, or delete them.\n"
	    "3. Repair what caused it (disk, cable, memory), then scrub "
	    "again.",
	    ZPOOL_STATUS },
	{ F_SCRUB_OLD, NULL, 1,
	    "A scrub reads all the data of the pool and repairs what is "
	    "damaged, where there is redundancy. Without one, damage stays "
	    "hidden until a disk fails, when it is too late to repair it.",
	    "1. Scrub the pool: it stays usable, but slower.\n"
	    "2. Have the system do it every month: page 1 shows when the next "
	    "one is due.",
	    ZPOOL_STATUS },
	{ F_POOL_STATE, NULL, 0,
	    "The pool is not whole. DEGRADED: it works, but with less "
	    "protection, and another failure may lose data. FAULTED, UNAVAIL "
	    "or SUSPENDED: its data cannot be used now.",
	    "1. Make sure that the backups are recent, if it still works.\n"
	    "2. Find below the disk that is missing or failed.\n"
	    "3. Check its cables and power; if it is broken, replace it.",
	    ZPOOL_STATUS },
	{ F_VDEV_STATE, NULL, 0,
	    "A part of the pool does not work. REMOVED or UNAVAIL: the disk is "
	    "not seen. FAULTED: too many errors. OFFLINE: someone switched it "
	    "off. INUSE: a spare took the place of a failed disk.",
	    "1. If the disk is not seen, check its cables and power.\n"
	    "2. If it is OFFLINE and healthy: zpool online, the pool, the "
	    "disk.\n"
	    "3. If it is broken, put in a new one: zpool replace.",
	    ZPOOL_STATUS },
	{ F_VDEV_ERRORS, NULL, 1,
	    "Read and write errors: the disk did not do what it was asked. "
	    "Checksum errors: it gave back wrong data. ZFS repaired it, if the "
	    "pool has redundancy.",
	    "1. Look at the disk on page 1, and check its cable.\n"
	    "2. Scrub the pool, to check and repair all its data.\n"
	    "3. Then reset the counters: zpool clear, and the pool.\n"
	    "4. If errors come back, replace the disk.",
	    ZPOOL_STATUS },
	{ F_DATA_ERRORS, NULL, 1,
	    "Some data is damaged and ZFS has no good copy to repair it from. "
	    "The command below lists the files; the others are fine.",
	    "1. Restore those files from a backup, or delete them. A damaged "
	    "file can also be in a snapshot.\n"
	    "2. Find the cause: a disk, a cable, or the memory.\n"
	    "3. Scrub the pool: the list is cleared after one scrub, or two.",
	    ZPOOL_STATUS },
	{ F_POOL_USED, NULL, 0,
	    "The pool is filling up. ZFS needs free space to work well: a pool "
	    "that is almost full gets slow, and a full one stops accepting "
	    "data.",
	    "1. See below which datasets are the largest. USEDSNAP is what "
	    "their snapshots hold: deleting files does not free it.\n"
	    "2. Delete what you do not need, old snapshots too (page 1).\n"
	    "3. Or add space: larger disks, or more of them.",
	    ZFS_SPACE },
	{ F_POOL_FULL_SOON, NULL, 0,
	    "At the pace of the last weeks the pool will be full within three "
	    "months. A pool that is almost full gets slow, and a full one "
	    "stops accepting data.",
	    "1. See below which datasets are the largest. USEDSNAP is what "
	    "their snapshots hold: deleting files does not free it.\n"
	    "2. If the growth is not a one-off, delete something or plan for "
	    "more space.",
	    ZFS_SPACE },
	{ F_SNAP_COUNT, NULL, 0,
	    "This dataset has a lot of snapshots. They do no harm to the data, "
	    "but they slow down listing and deleting them, and keep space "
	    "busy. Often a program takes them and nobody deletes them.",
	    "1. Find out what takes them, and set how many it keeps.\n"
	    "2. Delete the old ones that you do not need (page 1, Enter on the "
	    "pool).",
	    { "zfs", "list", "-d", "1", "-t", "snapshot", "OBJECT" } },
	{ F_SNAP_SPACE, NULL, 0,
	    "The pool is filling up, and a good part of its space is held by "
	    "snapshots: they keep files that were deleted or changed since.",
	    "1. See below which datasets hold the most, under USEDSNAP.\n"
	    "2. Delete the old snapshots that you do not need (page 1, Enter "
	    "on the pool). The space comes back only when no snapshot holds "
	    "it any more.",
	    ZFS_SPACE },
	{ F_ECC_CORRECTED, NULL, 0,
	    "The memory gave back wrong bits, and ECC corrected them: nothing "
	    "was damaged. One in months can be chance; many, or more every "
	    "day, mean a module that is failing.",
	    "1. Watch the number. It restarts from 0 with the machine.\n"
	    "2. If it grows, switch off and seat the modules again, then "
	    "change the faulty one. MCA or EDAC lines in the messages may "
	    "tell which it is.",
	    { "dmesg" } },
	{ F_ECC_UNCORRECTED, NULL, 0,
	    "The memory gave back wrong data that ECC could not correct. What "
	    "was being used may be damaged, files being written included.",
	    "1. Make sure that the backups are good, and keep the old ones.\n"
	    "2. Test the memory (memtest86+) and change the faulty module. "
	    "MCA or EDAC lines in the messages may tell which it is.\n"
	    "3. Then scrub the pools, to check their data.",
	    { "dmesg" } },
};

const struct explanation *
explain(enum finding_code code, const char *object)
{
	size_t i;

	for (i = 0; i < sizeof(table) / sizeof(table[0]); i++)
		if (table[i].code == code && (table[i].object == NULL ||
		    strstr(object, table[i].object) != NULL))
			return &table[i];
	return NULL;
}

void
explain_command(const struct explanation *e, const char *name,
    const char *object, char path[64], const char *argv[EXPLAIN_ARGS])
{
	const char *word;
	int i;

	snprintf(path, 64, "/dev/%s", name);
	for (i = 0; i < EXPLAIN_ARGS; i++) {
		word = e->command[i];
		if (word != NULL && strcmp(word, "DISK") == 0)
			word = path;
		else if (word != NULL && strcmp(word, "POOL") == 0)
			word = name;
		else if (word != NULL && strcmp(word, "OBJECT") == 0)
			word = object;
		argv[i] = word;
	}
}
