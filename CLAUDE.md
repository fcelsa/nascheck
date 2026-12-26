# nascheck: notes for Claude Code

Terminal monitor for the health of a FreeBSD or Linux NAS: SMART, ZFS,
temperatures, packages. C11, ncurses, SQLite, MIT. Users read README.md;
this file is for whoever changes the code. Where the work stands:
docs/HANDOFF.md.

## Working with the owner

- Talk to him in Italian. Code, comments, interface, documentation and
  commit messages are in English.
- Code: simple, essential, well commented, no redundancy; mind memory and
  CPU. When a choice is his to make, ask.
- Ask before pushing a tag: it publishes a release.
- The repository is public. No addresses, serial numbers, keys or
  passwords in it.

## Where to work

Edit and test in a clone on Linux (WSL2 on the owner's Windows PC). A
clone on Windows itself fails: some fixtures have ":" in their name.

    sudo apt install build-essential clang bmake gawk python3 git gh \
        libsqlite3-dev libncurses-dev openssh-client

`openas` is the real NAS (FreeBSD 15.1, 12 SATA disks, 4 ZFS pools), over
`ssh openas`. It holds real data: read freely, change nothing outside
`~/nascheck-work`, and never run zpool, zfs, gpart or smartctl commands
that change something (`replace`, `destroy`, `scrub`, `-t`, `-s`).

Test uncommitted work there, with nothing but tar on both sides:

    git ls-files -co --exclude-standard -z | tar --null -T - -cf - |
        ssh openas 'rm -rf nascheck-work && mkdir nascheck-work &&
            tar -xf - -C nascheck-work && cd nascheck-work && make test'

What needs root there (`make install`, `service nascheck restart`,
`scripts/capture-fixtures.sh`, `nascheck -l`) is the owner's to run: give
him the command. The installed daemon's database is readable without
root, so `nascheck check` and the snapshots below work over ssh.

## Every change

1. `make test`
2. `make sanitize`; `make clean && bmake test`;
   `make clean && make CC=clang CFLAGS="-O2 -Werror"`, the same with gcc.
   Run `make clean` whenever compiler or flags change.
3. A test that fails leaves `tests/NAME.out`. Read the diff; copy it over
   `tests/expected/NAME` only if every changed line is intended.
4. Update README.md, and CHANGELOG.md for what users notice.
5. Commit, push to main, look at the CI: Ubuntu (gcc, clang), a FreeBSD
   15.1 VM that installs and starts the service, and Arch, Alpine, Fedora,
   Rocky 9, Debian and openSUSE containers. openSUSE sometimes fails on
   mirrors that answer 404: run that job again.

## Tests

`tests/run.sh` compares output with `tests/expected/`. Hooks, all
environment variables:

| Variable | Effect |
| --- | --- |
| `NASCHECK_SMARTCTL`, `_ZPOOL`, `_ZFS`, `_SYSCTL` | stand-in commands; with the first the daemon logs nothing |
| `NASCHECK_FIXTURES` | directory the stand-ins replay |
| `NASCHECK_ROOT` | fake `/`: package databases, sensors, EDAC, `mca-records`, `bin/` |
| `NASCHECK_NOW` | time (epoch) at which reports are judged |
| `NASCHECK_TUI_SNAPSHOT` | keys to press; prints the last screen, exits |
| `NASCHECK_PRIVILEGE` | stands for sudo; without it a snapshot runs no command |
| `NASCHECK_DEMO` | hides user, host, address, vdev labels |

Snapshot keys are literal characters, and `@1`..`@9` F1..F9, `@a1`..`@a9`
Alt+digit, `@t` Tab, `@d` `@u` down and up, `@n` `@p` page down and up,
`@b` backspace, `@e` Esc, `@r` Enter. Set TERM, LC_ALL, LINES and COLUMNS too:

    TERM=xterm-256color LC_ALL=C.UTF-8 LINES=40 COLUMNS=120 \
        NASCHECK_TUI_SNAPSHOT=@4 nascheck

- `fixtures/openas` is the reference capture of the NAS,
  `fixtures/openas-first` an earlier one kept for its old self-tests and
  resilver. A new capture replaces the first, and `NASCHECK_NOW` in
  run.sh moves with it.
- `history.py` gives the test database a past, for the trends.
- Snapshots do not read the keyboard: try key handling in a real terminal.

## The code

| File | Role |
| --- | --- |
| `main.c` | command line, `status`, `check` |
| `daemon.c` | the daemon: one poll() loop, socket, syslog |
| `data.c`, `db.c` | the set of disks and pools, live or from SQLite |
| `smart.c`, `zfs.c`, `json.c`, `run.c` | running and parsing the tools |
| `notify.c` | what was told, and the program that tells it |
| `health.c`, `trend.c` | rules on the present; rules on the history |
| `explain.c` | what each finding means, what to do, the command to look closer |
| `tui.c`, `page_*.c` | the interface; one module per page |
| `action.c` | commands that change something: dialog, run, record |
| `scrub.c` | progress, schedule and commands of the scrubs |
| `snapview.c` | datasets and snapshots, inside page 1 |
| `sysinfo.c`, `sensors.c`, `pkgs.c` | machine, temperatures, packages |
| `ecc.c` | memory errors: EDAC, FreeBSD machine checks |

Decisions to keep:

- Only the daemon runs as root. Commands are run without a shell.
- The daemon never changes the system: its socket is open to a group.
  What does goes through `action_open()`: shown, confirmed, run as the
  user through sudo, doas or su.
- Sleeping disks are not woken (`-n standby`); smartctl then exits with
  bit 1 set, which is not an error.
- Pool sizes are usable space (`def_space`), not raw with parity.
- ATA self-test hours are 16 bits: ages are computed modulo 65536.
- SATA SSD wear attributes are found by name: ids differ among makers.
- Finding codes (`health.h`) are stored in the database: only add at the
  end, with a text in `explain.c` that fits a dialog of 24x80.
- `zfs destroy` is built in one place, `destroy_command()`: one snapshot,
  its name typed, never `-r`, `-R`, `-f`. `zfs rollback` is only shown.
- Memory errors are counted since boot and read where they are shown,
  not stored by the daemon.
- No SQLite newer than 3.34 (RHEL 9): no RETURNING.
- curses through `wcurses.h`; beware of its macros (`refresh`, `vline`).
- The Makefile must work with BSD make and GNU make.
- `check` exits 0, 1, 2, 3 like a Nagios plugin; scripts depend on it.

## Release

Set `VERSION` in the Makefile, add the section `## X.Y.Z — date` to
CHANGELOG.md, commit, push, wait for the CI, then with the owner's consent
push the tag `vX.Y.Z`. `release.yml` builds and tests the static binaries
(Alpine for Linux, FreeBSD 15.1) and publishes them; started by hand it
only builds.
