/* ecc.h - the memory errors counted by the kernel since boot. */
#ifndef NASCHECK_ECC_H
#define NASCHECK_ECC_H

#include <stdint.h>

/*
 * No errors does not mean that the memory has ECC, or that the firmware
 * lets the kernel see its errors: only that none was reported.
 */
struct ecc {
	int	known;		/* the kernel reports memory errors */
	int64_t	corrected;
	int64_t	uncorrected;
};

/*
 * Linux: the EDAC counters of every memory controller. FreeBSD on x86:
 * the machine check records of the memory controller (Intel's codes).
 * Neither needs root.
 */
void	ecc_read(struct ecc *e);

#endif
