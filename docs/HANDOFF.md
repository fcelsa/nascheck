# Handoff, 2026-12-26

Where the work stands. Rules and commands are in [CLAUDE.md](../CLAUDE.md).
Update this file when it no longer tells the truth, or delete it.

## State

- 1.2.0 was released on 2026-12-26 (1.1.0 on 2026-12-24, 1.0.0 on
  2026-11-08), with static binaries for FreeBSD amd64 and Linux x86_64
  and aarch64. No issues, no known bugs in the program.
- It has all of [DESIGN-1.2.md](DESIGN-1.2.md): notifications, commands,
  scrubs, snapshots, explanations. The code was read again against it
  after the release.
- Four pages: Disks, System, Packages, Health.
- `docs/nascheck.gif` shows 1.2.0 on a made-up NAS: the masked fixtures,
  pools renamed, an invented history, a stand-in for sudo.
- On main since then: the tests keep out of syslog, a test for a
  notification program that never ends, newer GitHub actions. Nothing that
  needs a 1.2.1 by itself.

## Left of 1.2

- The fixtures are those of 2026-11-08, before the pools were rebuilt. A
  new capture (`scripts/capture-fixtures.sh`, as root on the NAS) has the
  snapshots, and masks the serials in GPT labels and devids. Git's history
  still holds the old labels.
- `download-artifact@v7` in `release.yml` runs only when a tag is pushed:
  look at it at the next release.
- Not tried on a real machine: snapshots from the interface on the NAS (on
  a real pool in the CI only), and scrubs and snapshots on Linux with
  OpenZFS, where only the stand-ins ran.

## Next, when the owner says so

1.3: a page for the Samba shares, and the snapshot policy of a dataset
(`nascheck:snapshots`). 1.4: updates from the Packages page,
vulnerabilities, a guide to replacing a disk. Then:

1. ECC on real errors: the NAS (Xeon X3470) has none, so on FreeBSD only
   the decoding is tested, with records written by hand. AMD's codes are
   not recognized on FreeBSD.
2. To make it known, proposed and not started: an AUR package, a FreeBSD
   port (`sysutils/nascheck`), posts for Reddit and Hacker News.

Ideas left aside: kernel I/O errors traced to their disk, power-on hours
when a disk was first seen, NVMe vdevs on FreeBSD (`nda`) mapped to their
controller, vulnerable packages through `pkg audit`.

## The NAS on 2026-12-26

- 1.2.0 is installed, its daemon runs, notifications arrive through
  Pushover. `check`: 12 disks, 4 pools (forge, vault, wdpu6, zroot), no
  problem.
- CRC errors, not growing: ada5 14, ada2 850.
- The boot disk (zroot) is single, and gets about 1.5 GB of writes a day:
  each small write costs ZFS some 700 KB. Most come from tailscaled,
  dhclient and syslogd, at most 0.4 GB from nascheck. Harmless.
- Its running system was copied to another pool. The way back was tried in
  virtual machines only; the USB stick for it is still to be made.
