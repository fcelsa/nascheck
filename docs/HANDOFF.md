# Handoff, 2026-12-24

The work so far was done in a Claude chat session; it goes on in Claude
Code. Rules and commands are in [CLAUDE.md](../CLAUDE.md). Update this
file when it no longer tells the truth, or delete it.

## State

- 1.0.0 was released on 2026-11-08, with static binaries for FreeBSD amd64
  and Linux x86_64 and aarch64. No issues, no known bugs.
- On main after the tag, not released: `NASCHECK_DEMO`, the README's
  introduction and animation, `NASCHECK_NOW` for the tests. CHANGELOG.md
  has no section for them yet.
- Four pages: Disks, System, Packages, Health.

## Next

1. ECC memory errors, the one feature agreed for the next version: EDAC on
   Linux (`/sys/devices/system/edac/mc/mc*/ce_count`, `ue_count`), MCA on
   FreeBSD (harder). A line on the System page, a finding on Health and
   in `check`.
2. To make it known, proposed and not started: an AUR package, a FreeBSD
   port (`sysutils/nascheck`), posts for Reddit and Hacker News.
   `docs/social-preview.png` is to be uploaded by hand in the repository
   settings, if not done yet.

Ideas left aside: kernel I/O errors traced to their disk, power-on hours
when a disk was first seen, NVMe vdevs on FreeBSD (`nda`) mapped to their
controller, vulnerable packages through `pkg audit`.

## Seen on the NAS on 2026-11-08

Check whether they still hold:

- ada2: last self-test failed, 28 pending sectors; to be replaced
  (raidz2 pool, no data lost).
- ada5: 14 CRC errors, a cable or bay.
- ada7: 93 reallocated sectors, to be watched.
- openasrz: newest snapshot 190 days old; wdpu6: never scrubbed.

No capture has the snapshots of the NAS yet: the script records them, the
next capture will. The history of the daemon is now weeks long, so the
trends (SSD wear, pool growth) can be judged on real data for the first
time.
