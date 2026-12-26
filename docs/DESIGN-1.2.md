# Design of 1.2: notifications and visible actions

Approved on 2026-12-26 and released as 1.2.0 on the same day. It stays as
the reason behind the choices; README.md says how things work. nascheck 1.1
says that something is wrong to whoever opens it. 1.2 tells the owner by
itself, and helps to act: it explains, shows the command and, once
confirmed, runs it in the open.

In 1.2: notifications, the action mechanism, scrubs, snapshots, an
explanation of every problem. Later: Samba shares, the snapshot policy of
a dataset (`nascheck:snapshots`), updates, replacing a disk.

## Principles

1. No black box: every command that changes something is shown in full
   before it runs, and its output is the command's own.
2. The daemon never acts. Its socket is open to a group: if it ran
   commands, that group would be root. Actions run from the interface, as
   the user, through `sudo`, `doas` or `su`.
3. Nothing changes without a confirmation; destroying needs more than one
   key.
4. nascheck stays a monitor: `actions off` leaves only the commands shown.

## 1. Notifications

### What the daemon judges

Today it logs the disks and pools with the rules on the present only
(`health_eval`, `health_pool`). Trends, memory errors, snapshots and old
data are judged by the readers. It must see what `check` sees, so after
each cycle (5 minutes) it calls the same `evaluate()` on its own database.
Measured on a NAS with 12 disks: 0.06 s, 11 MB for a whole `check`. The
daemon lists the snapshots once a day only: more often could keep disks
from sleeping.

### Findings get a code

A finding is a text, and its numbers change: "temperature 46C" and
"temperature 47C" are one problem. Each finding gains a code and an
object:

    health_add(h, LEVEL_WARN, F_SCRUB_OLD, "", "last scrub on %s ...", ...)

- code: `F_TEMP`, `F_ATTR`, `F_POOL_USED`, `F_VDEV_STATE`...
- object: the attribute, vdev or dataset; empty when there is only one.

A problem is then (subject, code, object). The subject of a disk is its
serial: names such as ada2 move when a disk is replaced. The same codes
index the explanations of section 5.

### When a message leaves

| Event | Message |
| --- | --- |
| a new problem | yes |
| a warning becomes critical | yes |
| a critical becomes a warning | no |
| a problem gone for 30 minutes | yes, "resolved"; "gone" if its disk or pool is |
| a problem back within 30 minutes | no: the same one |
| a critical still there after 7 days (`notify_repeat`) | yes, again every 7 days |
| the daemon starts with known problems | no |
| the first start ever, with problems | one message with them all |

All the changes of a cycle make one message. The 30 minutes keep a
temperature that swings around its limit from sending a message each time.
A counter that keeps growing is a new problem by itself, through the
weekly trends.

The state is a new table, so a restart does not repeat messages:

    CREATE TABLE IF NOT EXISTS problem (
        subject TEXT, code INTEGER, object TEXT,
        name TEXT, text TEXT, level INTEGER,
        sent INTEGER,           -- level last delivered, 0 if none
        since INTEGER,          -- first seen
        below INTEGER,          -- under that level since, 0 if it is not
        told INTEGER,           -- last message
        PRIMARY KEY (subject, code, object)) WITHOUT ROWID;

Nothing else changes in the schema: its version stays 2, and 1.1 can still
open the database.

### How it leaves

    # nascheck.conf
    notify_command   /usr/local/etc/nascheck-notify
    notify_user      nobody
    notify_repeat    7d      # critical problems only; "-": never

One program, no protocols inside nascheck: mail, ntfy, Telegram or
anything else is a few lines of shell. It gets the message on stdin and
the summary in the environment:

| Variable | Example |
| --- | --- |
| `NASCHECK_LEVEL` | `OK`, `WARNING`, `CRITICAL`: the worst in the message |
| `NASCHECK_HOST` | `nas` |
| `NASCHECK_SUBJECT` | `nas: CRITICAL: ada2: last self-test failed` |

    CRITICAL  ada2     last self-test failed (Short offline)
    WARNING   tank     used 81% (limit 80)
    RESOLVED  ada5     temperature 47C (limit 45)

Samples, installed in `share/nascheck`: Pushover (a critical problem
passes the quiet hours of the phone), mail and ntfy. The last two:

    #!/bin/sh
    # Mail
    exec mail -s "$NASCHECK_SUBJECT" you@example.org

    #!/bin/sh
    # ntfy, https://ntfy.sh or your own server
    exec curl -fsS -H "Title: $NASCHECK_SUBJECT" --data-binary @- \
        https://ntfy.example.org/nas

Rules:

- Run without a shell, as `notify_user`, not as root. A script holding a
  token can be `root:nobody`, mode 0750.
- Refused, with a line in syslog, if someone other than root can write it.
- The daemon does not wait: its loop goes on, and a program still running
  after 60 seconds is killed.
- If it fails, `sent` is not updated: tried again after 5 minutes, then
  after longer pauses, up to one hour. A NAS that is offline tells
  later. Each failure goes to syslog.
- `nascheck notify` asks the daemon for a test message, through the socket
  as `refresh` does: a fixed text, so the group can send nothing else.

What it cannot tell: that the machine, or the daemon itself, is dead. The
README will say so, and how to watch from outside with `nascheck check`
over ssh.

## 2. Actions

An action is a description, not code scattered in the pages:

    struct action {
        const char *title;      /* "Destroy a snapshot" */
        const char *what;       /* what happens, in plain words */
        char       *argv[12];
        char       *dry[12];    /* a simulation, or empty */
        const char *typed;      /* what must be typed, or NULL */
    };

One module, `action.c`, shows, runs and records them all. The dialog:

    ┌─ Start a scrub ─────────────────────────────────────────────────────┐
    │ Reads every block of tank and repairs what is damaged from the      │
    │ redundancy. The pool stays usable, but slower. The last one took    │
    │ 27 minutes. It can be paused or stopped at any time.                │
    │                                                                     │
    │   $ sudo zpool scrub tank                                           │
    │                                                                     │
    │ Enter run    c copy    Esc cancel                                   │
    └─────────────────────────────────────────────────────────────────────┘

On Enter the interface leaves the screen and the command runs in the
terminal, where `sudo` can ask for the password:

    $ sudo zpool scrub tank
    Password:

    Done (exit 0). Press Enter to go back to nascheck.

- Privileges: none added when nascheck runs as root; otherwise the first
  found of `sudo`, `doas`, `su`. `privilege` in the configuration forces
  one. nascheck never sees the password.
- No shell: an argument vector, as everywhere. The exception is `su`,
  which hands a string to root's shell: every argument is single-quoted,
  and one containing a single quote is refused.
- Names come from `zfs list`, never from what is typed, except the name of
  a new snapshot: only `A-Z a-z 0-9 _ . : -`.
- Ctrl-C stops the command, not nascheck.
- Record: syslog, `action by USER: COMMAND: exit N`. ZFS keeps its own in
  `zpool history`.
- `c` copies through the terminal (OSC 52), over ssh too. Where that is not
  supported, the command is on the screen to be selected.
- After an action nascheck asks the daemon to read the pools only (a new
  request, `pools`): a `refresh` would read every disk.

    # nascheck.conf
    actions      on      # off: commands are shown, never run
    privilege    auto    # sudo, doas, su

With `actions off`, or in a demo, the dialog has no "Enter run".

## 3. Scrubs

On page 1, with a pool selected:

    SCRUB
    last       2026-12-21, no errors, took 27 min
    next       about 2027-01-25, periodic(8) every 35 days
    s start

While one runs:

    SCRUB
    ■■■■■■■■■■■■■■■■■■■■■···········  64%   684G of 1.1T   about 9 min left
    p pause   x stop

| Key | Command | Note |
| --- | --- | --- |
| `s` | `zpool scrub POOL` | also resumes a paused one |
| `p` | `zpool scrub -p POOL` | |
| `x` | `zpool scrub -s POOL` | the next one starts from the beginning |

- None is offered during a resilver: ZFS would refuse.
- A user can read `zpool status`: while a scan runs and the pool is
  selected, the page reads it every 5 seconds instead of waiting for the
  daemon. Time left comes from the bytes issued since `pass_start`, pauses
  excluded, as zpool computes it.
- Schedule, only read: `daily_scrub_zfs_*` in periodic.conf on FreeBSD; on
  Linux `/etc/cron.d/zfsutils-linux` (Debian, Ubuntu, Proxmox) and the
  enabled `zfs-scrub-*@POOL.timer` units. Otherwise "none found", which is
  a statement, not a warning.

## 4. Snapshots

Enter on a pool opens its datasets, Enter on a dataset its snapshots; Esc
goes back. The graph below stays.

    ┌─ tank › tank/documents ──────────────────────────── 3 snapshots, 6.2G ┐
    │ NAME                  CREATED            AGE     FREES   NOTES        │
    │▶ before-cleanup       2026-11-14 09:51   42 d     5.9G                │
    │  2026-12-01-0300      2026-12-01 03:00   25 d      12M   held         │
    │  2026-12-24-0300      2026-12-24 03:00    2 d     310K                │
    │                                                                       │
    │ To take back a file, copy it from:                                    │
    │ /tank/documents/.zfs/snapshot/before-cleanup/                         │
    └───────────────────────────────────────────────────────────────────────┘
     n new  d destroy  h hold  f compare with now  Esc back

FREES is what destroying that one alone gives back; what several share
appears in the total only. The line on taking back a file is there because
it is what snapshots are for, and few users know it.

| Key | Command |
| --- | --- |
| `n` | `zfs snapshot DATASET@NAME`; the name proposed is the date and time |
| `d` | `zfs destroy DATASET@NAME`, after `zfs destroy -nv` |
| `h` | `zfs hold nascheck DATASET@NAME`, or `zfs release` |
| `f` | `zfs diff DATASET@NAME`, through the pager |

`n` can take the children too (`-r`): creating is harmless. Destroying is
one at a time:

    ┌─ Destroy a snapshot ────────────────────────────────────────────────┐
    │ The files as they were on 2026-11-14 can no longer be taken back.   │
    │ The files of today are not touched. This cannot be undone.          │
    │                                                                     │
    │   $ zfs destroy -nv tank/documents@before-cleanup                   │
    │   would destroy tank/documents@before-cleanup                       │
    │   would reclaim 5.9G                                                │
    │                                                                     │
    │   $ sudo zfs destroy tank/documents@before-cleanup                  │
    │                                                                     │
    │ Type before-cleanup to confirm: _                                   │
    │ Enter run    F2 copy    Esc cancel                                  │
    └─────────────────────────────────────────────────────────────────────┘

Never `-r`, `-R` or `-f`: argv for `zfs destroy` is built in one function
that takes a full snapshot name and refuses one without `@`, which would
be a dataset. Refused with a reason, no command offered:

- a snapshot with clones: "zroot/ROOT/... depends on it: a boot
  environment, managed with bectl(8)";
- a held one: "held by TAG: release it first".

`zfs rollback` is explained, with its command shown and never run: it
destroys everything newer. An old or missing snapshot is still not a
problem; the policy of a dataset comes with 1.3.

## 5. Explanations

On the Health page the arrows select a problem and Enter explains it:

    ┌─ ada2: Current_Pending_Sector 28 (limit 1) ─────────────────────────┐
    │ What it means                                                       │
    │ 28 sectors could not be read. The disk will replace them when they  │
    │ are written again. A few that do not grow may be harmless; growth   │
    │ means the disk is failing.                                          │
    │                                                                     │
    │ What to do                                                          │
    │ 1. Check that the pool is healthy and the backups are recent.       │
    │ 2. Scrub the pool: it rewrites what cannot be read.                 │
    │ 3. If the number does not go back to 0, or grows, replace the disk. │
    │                                                                     │
    │ Look closer                                                         │
    │   $ sudo smartctl -a /dev/ada2                                      │
    │ 1 scrub the pool    c copy    Esc back                              │
    └─────────────────────────────────────────────────────────────────────┘

One text for each code, in one table (`explain.c`), in words that suit
someone who is not a specialist. A test fails when a code has none. The
command to look closer is then added to the notifications.

## 6. Tests

- `NASCHECK_NOW` moves the clock: a problem that appears, gets worse,
  swings and is resolved, against the messages written by a stand-in
  `notify_command`; then a failing one, a slow one, a restart, one
  writable by others.
- `NASCHECK_PRIVILEGE`, a stand-in for sudo that writes down its
  arguments: the exact argv of every action is compared.
- Snapshots of each dialog. In a snapshot or a demo nothing is ever run.
- Keys, Ctrl-C and leaving and returning to the screen are tried in tmux.
- Real `zfs` and `zpool` commands: a pool on a file, in the FreeBSD VM of
  the CI. Never on a real NAS.

## 7. Order of work

Each step is a commit on main that passes everything, usable by itself:

1. Codes for the findings: nothing visible changes.
2. Notifications.
3. The action mechanism, with scrubs, the simplest and least dangerous.
4. Datasets and snapshots.
5. Explanations.
6. README, CHANGELOG, sample configuration and scripts, then 1.2.0.

A configuration of 1.1 loads unchanged. Without `notify_command` nothing is
sent.
