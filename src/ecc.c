/* ecc.c - the memory errors counted by the kernel since boot. */
#if defined(__FreeBSD__) && (defined(__amd64__) || defined(__i386__))
#define HAVE_MCA
#include <sys/types.h>
#include <sys/sysctl.h>
#include <stdint.h>
#include <x86/mca.h>
#endif

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ecc.h"

/* IA32_MCi_STATUS and IA32_MCG_CAP, from Intel's manual, volume 3. */
#define STATUS_UC		(1ULL << 61)	/* uncorrected */
#define STATUS_COUNT(s)		((s) >> 38 & 0x7fff)
#define CAP_COUNT		(1ULL << 10)	/* STATUS_COUNT is valid */

/* Add a machine check record, if it is from the memory controller. */
static void
add_mca(struct ecc *e, uint64_t status, uint64_t cap)
{
	unsigned code = status & 0xef80;	/* bit 12 is a filter flag */
	int64_t n = cap & CAP_COUNT ? (int64_t)STATUS_COUNT(status) : 1;

	if (code != 0x0080 && code != 0x0280)
		return;		/* a cache, a bus, a TLB... */
	if (status & STATUS_UC)
		e->uncorrected++;
	else
		e->corrected += n > 0 ? n : 1;
}

/* The counters of /sys under root: mc0, mc1... */
static void
read_edac(struct ecc *e, const char *root)
{
	static const char *const files[] = { "ce_count", "ue_count" };
	char path[512];
	int64_t v;
	FILE *f;
	int i, k;

	for (i = 0; i < 64; i++)	/* numbers may have gaps */
		for (k = 0; k < 2; k++) {
			snprintf(path, sizeof(path), "%s/sys/devices/system/"
			    "edac/mc/mc%d/%s", root, i, files[k]);
			if ((f = fopen(path, "r")) == NULL)
				continue;
			if (fscanf(f, "%" SCNd64, &v) == 1) {
				e->known = 1;
				*(k == 0 ? &e->corrected : &e->uncorrected) += v;
			}
			fclose(f);
		}
}

/* Tests: machine check records as text, "status cap" in hexadecimal. */
static void
read_mca_file(struct ecc *e, const char *root)
{
	char path[512];
	uint64_t status, cap;
	FILE *f;

	snprintf(path, sizeof(path), "%s/mca-records", root);
	if ((f = fopen(path, "r")) == NULL)
		return;
	e->known = 1;
	while (fscanf(f, "%" SCNx64 " %" SCNx64, &status, &cap) == 2)
		add_mca(e, status, cap);
	fclose(f);
}

#ifdef HAVE_MCA

/* The kernel walks its list for each record: read only the newest ones. */
#define MAX_RECORDS	1000

static void
read_mca(struct ecc *e)
{
	struct mca_record r;
	int mib[CTL_MAXNAME], enabled = 0, count = 0, i;
	size_t len = sizeof(enabled), miblen = CTL_MAXNAME - 1;

	if (sysctlbyname("hw.mca.enabled", &enabled, &len, NULL, 0) == -1 ||
	    !enabled)
		return;
	len = sizeof(count);
	if (sysctlbyname("hw.mca.count", &count, &len, NULL, 0) == -1 ||
	    sysctlnametomib("hw.mca.records", mib, &miblen) == -1)
		return;
	e->known = 1;
	for (i = count > MAX_RECORDS ? count - MAX_RECORDS : 0; i < count;
	    i++) {
		mib[miblen] = i;
		len = sizeof(r);
		if (sysctl(mib, (unsigned)miblen + 1, &r, &len, NULL, 0) == 0 &&
		    len == sizeof(r))
			add_mca(e, r.mr_status, r.mr_mcg_cap);
	}
}

#endif

void
ecc_read(struct ecc *e)
{
	const char *root = getenv("NASCHECK_ROOT");

	memset(e, 0, sizeof(*e));
	if (root != NULL) {		/* tests: both, on any system */
		read_edac(e, root);
		read_mca_file(e, root);
		return;
	}
#ifdef HAVE_MCA
	read_mca(e);
#else
	read_edac(e, "");
#endif
}
