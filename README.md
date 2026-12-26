# nascheck

Disk, ZFS and system health of a FreeBSD or Linux NAS at a glance, in the
terminal.

![nascheck: a failing disk, a scrub, snapshots, packages, a problem explained](docs/nascheck.gif)

## Why

nascheck is a weekend project. I wanted a fast terminal tool, with hardly
any dependencies and no web server, database server or container to run,
that tells me at a glance whether my NAS is healthy: the SMART data of every
disk, the state of the ZFS pools, the temperatures. I did not want to
install something like [Scrutiny](https://github.com/AnalogJ/scrutiny) for
that. Along the way it grew a little: a page about the machine, one to look
up the installed packages in a moment, and a Health page that also reads
the history.

On its first day it found problems I did not know I had: a disk whose
self-test fails, CRC errors that point to a cable rather than to a disk,
and a pool whose snapshots had stopped months ago.

The code was written by Claude (Anthropic's Claude Opus 5.5, at high
effort, then 5.6), directed by me and tried on a real NAS: FreeBSD 15.1,
12 disks, four ZFS pools. A test suite runs it on FreeBSD and on seven
Linux distributions.

## What it does

It reads the SMART data of SATA (HDD and SSD) and NVMe disks through
`smartctl`, and the state of ZFS pools through `zpool`. A daemon collects
them, with temperatures, into a local database; a terminal interface,
`status` and `check` report on it without root. It can notify you when
something changes, explains what each problem means, and runs scrubs and
snapshots for you: the command is always shown, and asks first.

## Requirements

- FreeBSD 14 or later, or Linux
- smartmontools 7.0 or later (JSON output)
- SQLite 3.24 or later
- ncurses with wide characters (in the FreeBSD base system)
- for ZFS: OpenZFS 2.3 or later (`zpool status -j`), as in FreeBSD 15
- a C11 compiler and `make` (BSD make or GNU make)

```sh
pkg install smartmontools sqlite3                         # FreeBSD
apt install smartmontools libsqlite3-dev libncurses-dev   # Debian, Ubuntu
```

## Binaries

Each [release](https://github.com/fcelsa/nascheck/releases) has static
binaries, with their checksums in `SHA256SUMS`; the machine needs only
smartmontools (and ZFS for pools):

| Archive | System |
| --- | --- |
| `nascheck-VERSION-freebsd-amd64.tar.gz` | FreeBSD 15, amd64 |
| `nascheck-VERSION-linux-x86_64.tar.gz` | Linux x86_64, any distribution |
| `nascheck-VERSION-linux-aarch64.tar.gz` | Linux arm64 (Raspberry Pi 4 and 5, ...) |

```sh
sha256sum -c --ignore-missing SHA256SUMS
tar -xzf nascheck-1.2.0-linux-x86_64.tar.gz
cd nascheck-1.2.0-linux-x86_64
sudo install -m 0755 nascheck /usr/local/sbin/
sudo install -m 0644 nascheck.conf.sample /usr/local/etc/
# Linux, systemd:
sudo install -m 0644 nascheck.service /etc/systemd/system/
sudo systemctl enable --now nascheck
# FreeBSD:
sudo install -m 0555 nascheck.rc /usr/local/etc/rc.d/nascheck
sudo sysrc nascheck_enable=YES && sudo service nascheck start
```

## Build

```sh
make
make test        # runs against recorded smartctl output, no disks needed
make install     # program, sample configuration, rc.d script or
                 # systemd unit; PREFIX, SYSCONFDIR, DESTDIR honored
```

`make sanitize` rebuilds with AddressSanitizer and UBSan and runs the tests.

## Upgrading

Install the new version over the old one, from the sources or from an
archive, and restart the daemon:

```sh
make install
service nascheck restart        # Linux: systemctl daemon-reload
                                #        systemctl restart nascheck
```

`nascheck.conf` and the history are kept. New keywords have defaults: see
`nascheck.conf.sample`, which is replaced, for what a version adds.

## The interface

`nascheck` without a command opens a terminal interface in the style of
btop. It reads the daemon's database as a normal user, so it needs no
root; 120x40 is the reference size, 80x24 the minimum. Without the daemon
it reads the disks itself, which only root can do (`sudo nascheck`); a
normal user is told so, and `check` answers UNKNOWN. To record a demo,
`NASCHECK_DEMO=1 nascheck` shows `admin@nas`, an address of the
documentation range and `disk1`, `disk2`... in place of the user, host,
local address and vdev labels (which may hold serial numbers).

- **Disks** (page 1): disks and pools on the left; on the right the
  details of the selection (findings, SMART attributes and how they
  changed over the last 30 days; for a pool its usable and raw size, what
  its layout survives, the vdev tree with the `/dev` node and health of
  each disk, and its datasets with the number of snapshots and the age of
  the newest; the last scrub, or the one running with the time left, and
  when the next is due); below, a graph of the temperature of the
  selected disk, or of the space used by the selected pool.
- **System** (page 2): the machine at a glance, in the style of fastfetch:
  network address, terminal, OS, hardware, memory and its ECC errors,
  swap, disks and pools with bars of the space used, then the temperature
  sensors (hwmon or thermal zones on Linux, coretemp/amdtemp and ACPI
  zones on FreeBSD), one row per chip, colored by the chip's own limits;
  uptime. It is read when the page is first shown and on `r`.
- **Packages** (page 3): the packages installed, from the managers in the
  table below, with a search that is always active: every word typed must
  match the name or the description; the best matches come first (exact name, prefix,
  name, description, then letters in order: `zfst` finds `zfs-stats`) and
  the matching text is highlighted. Each package is marked as installed
  by hand (●), as a dependency (○) or part of the base system (◆), with
  its repository and how many packages need it; below, the enabled
  repositories and how the base system is updated. F5 sorts by name,
  size or install date.
- **Health** (page 4): every problem of the disks, pools and memory in one
  list, the worst first, then the notes: what changed over the last week,
  CRC errors that point to a cable, SSD wear and pool growth projected,
  the snapshots of each pool. Enter on a problem says what it means and
  what to do, in plain words. See the rules below.

| Key | Action |
| --- | --- |
| `F1`-`F4`, `Alt`+`1`-`4`, Tab, Shift-Tab | page |
| arrows, `j` `k`, `g` `G` | select |
| PgUp, PgDn | scroll the details (page 1) or the list (page 3) |
| `t`, `T` | graph period: 1h, 24h, 7d, 30d (page 1) |
| `s`, `p`, `x` | start or resume, pause, stop a scrub (page 1, on a pool) |
| Enter | open a pool: its datasets, then their snapshots; Esc goes back (page 1); explain a problem (page 4) |
| `n`, `d`, `h`, `f`, `b` | new snapshot; destroy, hold or release, files changed since, how to roll back (in the snapshots) |
| `r` | page 1: ask the daemon to read disks and pools now; page 2: read the system and sensors again |
| `F5` | sort by name, size or date (page 3) |
| Esc, ^U | clear the search (page 3) |
| `q`, `F10` | quit (`q` not on page 3) |

On the Packages page every letter, capitals and `r` and `q` included, goes
to the search field. `Alt`+digit is the Esc key followed by the digit, as
most terminals send it.

| Source | By hand / dependency | Base system | Repositories | Install date |
| --- | --- | --- | --- | --- |
| pkg (FreeBSD) | `%a` | `FreeBSD-*` packages (pkgbase), else freebsd-update | `pkg -vv`, and each package's | yes |
| dpkg (Debian, Ubuntu, Proxmox) | apt `extended_states` | priority required, important or essential | `sources.list`, `.list`, `.sources` | dpkg's file lists |
| pacman (Arch, CachyOS, Manjaro) | `%REASON%` | `base` and what it depends on | `pacman.conf` | yes |
| apk (Alpine) | `/etc/apk/world` | `alpine-base` and what it depends on | `/etc/apk/repositories` | — |
| rpm + dnf (Fedora, RHEL, Rocky, Alma) | dnf's reason | installed by group (the installer) | `dnf repolist`, and each package's | yes |
| rpm + zypper (openSUSE) | `AutoInstalled` | — | `zypp/repos.d` | yes |
| flatpak | applications / runtimes | — | each package's remote | deployment date |
| snap | applications / bases | snapd, core, kernel, gadget | each package's channel | snap file date |

The first package manager found is read, then flatpak and snap. Other
installers (pip, npm, Homebrew, Nix, AppImage, `make install`) keep no
common record and are not listed.

### Commands

Nothing runs behind your back. A key that changes something, such as `s`
for a scrub, opens a window that says what will happen and shows the exact
command; `c` copies it, Enter runs it, Esc forgets it:

```
┌─ Start a scrub ──────────────────────────────────────────────────────┐
│                                                                      │
│ Reads all the data of tank and repairs what is damaged, where there  │
│ is redundancy. The pool stays usable, but slower. The last one took  │
│ 27 min. It can be paused or stopped at any time.                     │
│                                                                      │
│   $ sudo zpool scrub tank                                            │
│                                                                      │
│ Enter run    c copy    Esc cancel                                    │
└──────────────────────────────────────────────────────────────────────┘
```

The command runs in the terminal, where you see its output and `sudo` can
ask for your password, with your own rights: never through the daemon. It
is recorded in syslog. `sudo`, `doas` or `su` is used, the first installed
or the one named by `privilege` in `nascheck.conf`; `actions off` only
shows the commands.

### Explanations

On the Health page choose a problem and press Enter:

```
┌─ tank: WARNING ──────────────────────────────────────────────────────┐
│                                                                      │
│ gpt/disk1: 0 read, 0 write, 3 checksum errors                        │
│                                                                      │
│ What it means                                                        │
│ Read and write errors: the disk did not do what it was asked.        │
│ Checksum errors: it gave back wrong data. ZFS repaired it, if the    │
│ pool has redundancy.                                                 │
│                                                                      │
│ What to do                                                           │
│ 1. Look at the disk on page 1, and check its cable.                  │
│ 2. Scrub the pool, to check and repair all its data.                 │
│ 3. Then reset the counters: zpool clear, and the pool.               │
│ 4. If errors come back, replace the disk.                            │
│                                                                      │
│ Look closer                                                          │
│                                                                      │
│   $ sudo zpool status -v tank | less                                 │
│                                                                      │
│ Enter run    1 scrub the pool    c copy    Esc close                 │
└──────────────────────────────────────────────────────────────────────┘
```

The command to look closer only reads. `1`, when a scrub helps, opens the
dialog that starts one, which asks again.

### Snapshots

Enter on a pool lists its datasets, Enter on a dataset its snapshots, with
their age, what holds them and FREES, the space that destroying that one
alone gives back: what several share is only in the total, at the top. For
the selected one there is the directory to copy a lost file from, which
any user who could read the file can do.

- `n` takes a snapshot: choose its name, and with Tab whether to include
  the datasets inside.
- `d` destroys one. It first shows what `zfs destroy -nv` answers, a
  simulation, then asks for the name of the snapshot. One at a time: never
  with `-r`, `-R` or `-f`. A snapshot that is held, or that a clone such
  as a FreeBSD boot environment depends on, is refused, with the reason.
- `h` holds a snapshot, so that nothing can destroy it, or releases it.
- `f` lists the files changed since, in `$PAGER` or `less`.
- `b` explains `zfs rollback` and shows the command, but does not run it:
  it destroys everything newer.

### The next scrub

The date of the next scrub comes from `periodic.conf` on FreeBSD, and on
Linux from the cron job of Debian, Ubuntu and Proxmox or the
`zfs-scrub-weekly@` and `zfs-scrub-monthly@` timers of OpenZFS. Other
ways, such as root's crontab, are not seen.

Graphs use Braille characters in a UTF-8 terminal and plain characters
elsewhere (the FreeBSD console without X); 256 colors when the terminal
has them, 8 otherwise. Idle, the interface wakes once a second for the
clock and every 5 seconds looks for new data from the daemon.

Pages are modules (`src/page_*.c`): a new one is a file with its draw and
key functions, listed in `src/tui.c`.

## The daemon

Only the daemon runs as root. It reads every disk once a day, samples the
temperatures every 5 minutes, and keeps both in a SQLite database. Then
`status` and `check` read the database as a normal user.

```sh
# FreeBSD
sysrc nascheck_enable=YES
service nascheck start

# Linux with systemd
systemctl enable --now nascheck
```

To let users read the data, choose a group in `nascheck.conf` (`group
operator`, say) and restart the daemon: the database and the socket become
readable by that group. Changed rules are applied with
`service nascheck reload` (SIGHUP). Messages go to syslog.

Disks in standby are not woken up: the daemon tries again every hour, and
wakes a disk only when its report is older than a week (`wake_after`).

## Notifications

The daemon can tell you when something changes: it judges its data as
`check` does, at least every 5 minutes, and runs a program of yours with
the message. Three samples are installed in `/usr/local/share/nascheck`
(and are in the release archives): `notify-pushover`, `notify-ntfy` and
`notify-mail`. Copy one, follow the comments at its top, and name it in
`nascheck.conf`:

```sh
notify_command   /usr/local/etc/nascheck-notify
```

Then `service nascheck reload` (`systemctl reload nascheck`), and
`nascheck notify` sends a test.

- A message leaves when a problem appears, when a warning becomes
  critical, and when a problem has been over for 30 minutes, so that a
  temperature swinging around its limit is told once. What changes
  together is in one message; a restart repeats nothing.
- A problem that stays critical is told again every 7 days
  (`notify_repeat`).
- The program runs as `nobody` (`notify_user`), not as root, and only if
  nobody but root can write it or its directory. It gets the message on
  its standard input, and `NASCHECK_SUBJECT`, `NASCHECK_LEVEL` (`OK`,
  `WARNING`, `CRITICAL`) and `NASCHECK_HOST` in the environment.
- The message ends with the commands to look closer at what it tells.
- If it fails or takes more than a minute, syslog says why and the daemon
  tries again, after 5 minutes and then up to an hour.

A machine that is off, or a daemon that is not running, sends nothing.
To know that too, run `nascheck check` from another machine, over ssh: it
also fails when the daemon's data is old.

## ZFS

`status` shows the pools as `zpool status` does, with the physical disk
under each vdev and that disk's health:

```console
POOL / VDEV                    STATE     READ WRITE CKSUM DISK   HEALTH NOTES
openasrz                       ONLINE                            WARN   3.0T, 34% used, resilver 2026-10-25
  raidz2-0                     ONLINE       0     0     0
    gpt/zfs-90eae6ca820c426b   ONLINE       0     0     0 ada5   WARN
    gpt/zfs-5f966b29ab9b3ddc   ONLINE       0     0     0 ada2   WARN
```

On FreeBSD the disk comes from the GEOM tree (`kern.geom.conftxt`), so
labels (`gpt/`, `gptid/`, `diskid/`) and partitions resolve to their disk;
on Linux from the device path (`/dev/disk/by-id/...-part1` -> `sdb`).
NVMe vdevs on FreeBSD (`nda`) are not mapped to their controller yet.

The daemon reads the pools at every temperature sample: `zpool status`
asks the kernel, not the disks, so a vdev that drops out is reported
within minutes.

## Usage

`status` and `check` read the daemon's database when it exists. Without
it, or with `-l`, they read the disks directly, which requires root
(`su`, or `sudo`/`doas` if installed).

```console
# nascheck status
DEVICE   HEALTH TYPE MODEL                    SERIAL                 SIZE  TEMP   HOURS SMART     TEST NOTES
ada0     WARN   HDD  TOSHIBA DT01ACA050       MASKED                 500G   32C   66998 PASSED  51956h realloc 0, pending 0, uncorr 0
ada1     WARN   HDD  TOSHIBA DT01ACA050       MASKED                 500G   30C   66980 PASSED  51835h realloc 0, pending 0, uncorr 0
ada2     WARN   HDD  WDC WD5000AADS-00S9B0    MASKED                 500G   29C   61431 PASSED  15088h realloc 0, pending 28, uncorr 10
...
# nascheck check
WARNING: 12 disks, 0 critical, 12 warning
ada0     WARNING  last self-test 51956 h ago (limit 720)
ada1     WARNING  last self-test 51835 h ago (limit 720)
ada2     WARNING  Current_Pending_Sector 28 (limit 1)
ada2     WARNING  Offline_Uncorrectable 10 (limit 1)
ada2     WARNING  last self-test 15088 h ago (limit 720)
...
```

| Command | Description |
| --- | --- |
| `nascheck scan` | list the devices reported by `smartctl --scan` |
| `nascheck status [device ...]` | table of all disks, or of the given ones |
| `nascheck check [device ...]` | summary line, then one line per problem |
| `nascheck` | the terminal interface |
| `nascheck daemon` | collect in the foreground (rc.d and systemd run it) |
| `nascheck refresh` | ask the daemon to read all disks now |
| `nascheck notify` | send a test notification |

`TEST` is the number of power-on hours since the last SMART self-test.
Disks in standby are not woken up (`smartctl -n standby`). Devices that are
neither ATA nor NVMe, such as USB sticks, are left out of the scan.

Options go before the command: `-c file` reads another configuration,
`-l` reads the disks instead of the database, `-q` makes `check` print the
summary line only.

### Exit codes of `check`

Compatible with Nagios, Icinga and Zabbix plugins, and handy in cron:

| Code | Meaning |
| --- | --- |
| 0 | all disks OK |
| 1 | at least one warning |
| 2 | at least one critical problem |
| 3 | unknown: smartctl missing, bad configuration, unreadable disk or pool, daemon not updating the database |

### Rules

| Disks | Problem | Level |
| --- | --- | --- |
| all | SMART overall health test failed | critical |
| all | last self-test failed | critical |
| all | temperature at or above the limits | warning, critical |
| all | no self-test, or the last one older than `selftest_max_age` | warning |
| all | report in the database older than `smart_interval` + `wake_after` | warning |
| ATA | attribute failing now, by the disk's own threshold | critical if pre-failure, else warning |
| ATA | raw value of attributes 5, 187, 197, 198 above zero | warning |
| NVMe | critical warning bit set | critical |
| NVMe | wear (`percentage_used`) at 80% / 100% | warning, critical |
| NVMe | media errors above zero | warning |
| memory | errors that ECC could not correct, since boot | critical |
| memory | errors corrected by ECC since boot, `ecc_corrected` (1) or more | warning |
| ZFS | pool not ONLINE, a vdev not ONLINE (spares: not AVAIL) | critical |
| ZFS | permanent errors in files | critical |
| ZFS | read, write or checksum errors on a vdev | warning |
| ZFS | allocated space at 80% / 90% | warning, critical |
| ZFS | no completed scrub, or the last one older than 35 days | warning |
| ZFS | pool at 75% (`snapshot_space`) and snapshots holding a fifth of the used space or more | warning |
| ZFS | 500 snapshots or more in a dataset (`snapshot_count`) | warning |

Memory errors are the kernel's own counters, which start again at boot:
EDAC on Linux (its driver for the memory controller must be loaded), the
machine check records on FreeBSD, for Intel processors. AMD's codes are
not recognized there. "None reported" on the System page does not prove
that the memory has ECC, or that it is on. `dmidecode -t 16 -t 17`, as
root, gives a hint: with ECC the total width is 72 bits and the data width
64. Some firmware fills in that table wrongly: look up the part number of
the modules too, and the ECC setting of the BIOS.

With the daemon's history, the trends:

| Disks and pools | Problem | Level |
| --- | --- | --- |
| ATA | attributes 5, 187, 188, 197, 198 grew over the last week | warning |
| ATA | CRC errors (199) grew over the last week: the cable or backplane, not the disk | warning |
| NVMe | media errors grew over the last week | warning |
| SSD, NVMe | 100% wear within a year at the pace of the last month | warning |
| ZFS | pool full within 90 days at the pace of the last month | warning |

The rest is a note on the Health page: past CRC errors, wear and data
written a day, how fast a pool grows, how many datasets have snapshots,
the space they hold, the oldest and the newest. Old or missing snapshots
are never a problem for nascheck: not every dataset needs them. SATA SSDs
have no standard wear attribute: it is found by name
(`Wear_Leveling_Count`, `SSD_Life_Left`, `Media_Wearout_Indicator`,
`Percent_Lifetime_Remain`, ...), since the same id means different things
to different makers.

Thresholds live in `/usr/local/etc/nascheck.conf`; see
[nascheck.conf.sample](nascheck.conf.sample), installed next to it, for
the keywords and the defaults used when the file does not exist.

## Roadmap

1. Disk discovery, `smartctl` JSON parsing, status table — **done**
2. Health rules from a config file, `nascheck check` with exit codes — **done**
3. Daemon: daily SMART report, temperature samples, SQLite, rc.d — **done**
4. ZFS pools: state, errors, scrub, vdev to disk mapping — **done**
5. ncurses interface with pages: disks and pools, system, packages — **done**
6. Temperature graphs, sensors, the Health page with trends — **done**
7. Static binaries for FreeBSD and Linux, released by GitHub Actions — **done**
8. ECC memory errors: EDAC on Linux, machine checks on FreeBSD — **done**
9. Version 1.2 ([design](docs/DESIGN-1.2.md)): notifications,
   commands, scrubs, snapshots, explanations of the problems — **done**

Releasing: set `VERSION` in the Makefile, add its section to
[CHANGELOG.md](CHANGELOG.md), commit, then push a tag `vVERSION`; the
`release` workflow builds the binaries on FreeBSD and Alpine Linux, tests
them and publishes them. Run by hand, it only builds them.

## Tests

`tests/fake-smartctl`, `fake-zpool`, `fake-zfs` and `fake-sysctl` replay
the reports in `tests/fixtures`, so the whole program runs without disks or
pools. Packages are read from a fake root (`NASCHECK_ROOT`, one per system
in `tests/roots`: database files, and stand-in commands in `bin/`). The
interface is tested with `NASCHECK_TUI_SNAPSHOT=keys`: it takes the keys,
prints one screen as text and exits. To record reports from a real machine
(serial numbers are masked):

```sh
sh scripts/capture-fixtures.sh   # as root
```

## License

MIT, see [LICENSE](LICENSE). Vendored libraries are listed in
[vendor/README.md](vendor/README.md).
