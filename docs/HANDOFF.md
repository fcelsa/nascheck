# Handoff, 2026-12-26

The work so far was done in a Claude chat session; it goes on in Claude
Code. Rules and commands are in [CLAUDE.md](../CLAUDE.md). Update this
file when it no longer tells the truth, or delete it.

## State

- 1.2.0 was released on 2026-12-26 (1.1.0 on 2026-12-24, 1.0.0 on
  2026-11-08), with static binaries for FreeBSD amd64 and Linux x86_64
  and aarch64. No issues, no known bugs.
- It has all of [DESIGN-1.2.md](DESIGN-1.2.md): notifications, commands,
  scrubs, snapshots, explanations.
- Four pages: Disks, System, Packages, Health.

## Next

Left for later by the design: 1.3, a page for the Samba shares and the
snapshot policy of a dataset (`nascheck:snapshots`); 1.4, updates from the
Packages page, vulnerabilities, a guide to replacing a disk. Then:

1. ECC on real errors: the NAS (Xeon X3470) has none, so on FreeBSD only
   the decoding is tested, with records written by hand. AMD's codes are
   not recognized on FreeBSD.
2. To make it known, proposed and not started: an AUR package, a FreeBSD
   port (`sysutils/nascheck`), posts for Reddit and Hacker News.
   `docs/social-preview.png` is to be uploaded by hand in the repository
   settings, if not done yet.

Ideas left aside: kernel I/O errors traced to their disk, power-on hours
when a disk was first seen, NVMe vdevs on FreeBSD (`nda`) mapped to their
controller, vulnerable packages through `pkg audit`.

## Seen on the NAS on 2026-12-24

The pools were rebuilt in November (forge, vault, wdpu6, zroot) and the
bad disks replaced; the names adaN changed.

- No problem. (1.0.0 warned about old snapshots; that rule is gone.)
- CRC errors, not growing: ada5 14, ada2 850.

The fixtures are still those of November 8. A new capture has the
snapshots, and masks the serials in GPT labels and devids. Git's history
still holds the old labels.
