# Changelog

## Unreleased

- `make test` no longer writes made-up problems in the system's log.

## 1.2.0 — 2026-12-26

- Notifications: the daemon runs a program of yours (`notify_command`)
  when a problem appears, becomes critical or is over, and once a week
  while it stays critical. Samples for Pushover, ntfy and mail;
  `nascheck notify` sends a test.
- Scrubs: a pool shows the last one, or the progress and the time left of
  the one running, and when the next is due. `s`, `p` and `x` start or
  resume, pause and stop it: the command is shown, and runs in the
  terminal through sudo, doas or su only after Enter. `actions off` only
  shows commands, `privilege` chooses how to become root.
- Snapshots: Enter on a pool opens its datasets, then the snapshots of
  each, with the directory to copy a lost file from. Take, destroy (after
  a simulation, typing the name), hold and release them, list the files
  changed since.
- Explanations: on the Health page the arrows select a problem, and Enter
  says what it means, what to do, and the command to look closer. The
  notifications end with these commands too.

## 1.1.0 — 2026-12-24

- ECC memory errors since boot, from EDAC on Linux and the machine check
  records on FreeBSD (Intel): a row on the System page, a problem on the
  Health page and in `check`, the limit `ecc_corrected`.
- Old snapshots no longer raise a warning: not every dataset needs them.
  What does is the space they hold when the pool is filling up
  (`snapshot_space`, 75%), and 500 of them in a dataset
  (`snapshot_count`).
  The datasets of a pool show how many snapshots each has and how old the
  newest is. `snapshot_max_age` is accepted in the configuration and
  ignored.
- The version is shown at the top left of the interface, when it fits.
- SSDs that count GiB under the name `Total_LBAs_Written` (SPCC): the data
  written a day was shown as a few hundred bytes.
- `NASCHECK_DEMO=1` hides user, host, address and vdev labels, to record
  the interface.

## 1.0.0 — 2026-11-08

The first release.

- Disks: SATA (HDD, SSD) and NVMe through `smartctl` JSON, judged against
  rules from `/usr/local/etc/nascheck.conf`: SMART status, self-tests,
  temperatures, reallocated, pending and uncorrectable sectors, NVMe wear,
  spare and media errors.
- ZFS: pool and vdev state, errors, scrub age, usable and raw size, what
  each layout survives, the `/dev` node behind each vdev, datasets.
- Trends from the daemon's history: counters that grew over a week, CRC
  errors that point to a cable or backplane, SSD and NVMe wear and pool
  growth projected, datasets whose snapshots stopped.
- `nascheck status` and `nascheck check` (Nagios-style exit codes) for
  scripts and monitoring.
- A daemon (rc.d on FreeBSD, systemd on Linux) that reads every disk once
  a day without waking sleeping ones and samples temperatures every five
  minutes into SQLite, readable by a group of normal users.
- A terminal interface in four pages: Disks (details, attribute changes,
  temperature and space graphs), System (fastfetch style, with the
  temperature sensors), Packages (pkg, dpkg, pacman, apk, rpm with dnf or
  zypper, flatpak and snap, with a live ranked search) and Health (every
  problem and note, the worst first).
- FreeBSD 15 with OpenZFS 2.3 or later; Linux: Debian, Ubuntu, Proxmox,
  Arch and its derivatives, Alpine, Fedora, RHEL and its rebuilds,
  openSUSE.
- Binaries: static, for FreeBSD amd64 and Linux x86_64 and aarch64.
