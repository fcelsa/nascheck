#!/bin/sh
# Run nascheck against the fixtures and compare with the expected output.
# usage: tests/run.sh path/to/nascheck

# Paths are relative to the top directory, as they appear in messages.
prog=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
dir=$(cd "$(dirname "$0")" && pwd)
cd "$dir/.." || exit 1
# Fakes for smartctl, zpool, zfs and sysctl replay the fixtures; packages
# come from a fake root (roots/*: files, and commands in bin/); dates are
# printed in UTC.
NASCHECK_SMARTCTL=$dir/fake-smartctl
NASCHECK_ZPOOL=$dir/fake-zpool
NASCHECK_ZFS=$dir/fake-zfs
NASCHECK_SYSCTL=$dir/fake-sysctl
NASCHECK_ROOT=$dir/roots/freebsd
TZ=UTC
export NASCHECK_SMARTCTL NASCHECK_ZPOOL NASCHECK_ZFS NASCHECK_SYSCTL \
    NASCHECK_ROOT TZ
fail=0

# check NAME ARGS...: run nascheck ARGS and diff with expected/NAME.
# tests/conf/base.conf keeps the built-in rules and points to a database
# that does not exist, so an installed nascheck cannot change the results.
check() {
	name=$1
	shift
	"$prog" "$@" >"$dir/$name.out" 2>&1
	echo "exit $?" >>"$dir/$name.out"
	if diff -u "$dir/expected/$name" "$dir/$name.out"; then
		echo "ok   $name"
	else
		echo "FAIL $name"
		fail=1
	fi
}

check scan scan
check status -c tests/conf/base.conf status
check status-named -c tests/conf/base.conf status /dev/ada0 /dev/ada3 /dev/da0 \
    /dev/missing
check check -c tests/conf/base.conf check
check check-snapshots -c tests/conf/snapshots.conf check
check check-quiet -q -c tests/conf/base.conf check
check check-critical -c tests/conf/base.conf check /dev/ada4 /dev/nvme1 /dev/ada3 \
    /dev/ada2
check config-bad -c tests/conf/bad.conf check
check config-missing -c tests/conf/missing.conf status
check usage frobnicate
# A normal user cannot open the disks: the reason, and UNKNOWN.
if [ "$(id -u)" -ne 0 ]; then
	NASCHECK_SMARTCTL=$dir/fake-smartctl-user check check-user \
	    -c tests/conf/base.conf check /dev/sda /dev/nvme0
	NASCHECK_SMARTCTL=$dir/fake-smartctl
fi

# The daemon, with its database and socket in a temporary directory.
tmp=$(mktemp -d)
printf 'database %s/db/nascheck.db\nsocket %s/nascheck.sock\n' \
    "$tmp" "$tmp" >"$tmp/conf"
"$prog" -c "$tmp/conf" daemon 2>/dev/null &
pid=$!
i=0
while [ ! -S "$tmp/nascheck.sock" ] && [ "$i" -lt 50 ]; do
	sleep 0.1
	i=$((i + 1))
done
check daemon-refresh -c "$tmp/conf" refresh
check daemon-status -c "$tmp/conf" status
check daemon-check -c "$tmp/conf" check
check daemon-live -l -c "$tmp/conf" check
# A past for the database: trends, warnings and notes.
if python3 -c 'import sqlite3' 2>/dev/null; then
	python3 "$dir/history.py" "$tmp/db/nascheck.db"
	check history-check -c "$tmp/conf" check
	NASCHECK_TUI_SNAPSHOT=@4 TERM=xterm-256color LC_ALL=C.UTF-8 \
	    LINES=40 COLUMNS=120 check history-health -c "$tmp/conf"
	python3 "$dir/history.py" "$tmp/db/nascheck.db" gib
	NASCHECK_TUI_SNAPSHOT=@4 TERM=xterm-256color LC_ALL=C.UTF-8 \
	    LINES=40 COLUMNS=120 check history-gib -c "$tmp/conf"
else
	echo "skip history: no python3 with sqlite3"
fi
kill "$pid"
wait "$pid"
if [ -e "$tmp/nascheck.sock" ]; then
	echo "FAIL daemon-stop: socket left behind"
	fail=1
else
	echo "ok   daemon-stop"
fi
rm -rf "$tmp"

# Notifications: a daemon started at different times, with problems that
# come and go; the program writes down what it gets.
tmp=$(mktemp -d)
cat >"$tmp/program" <<EOF
#!/bin/sh
[ ! -e "$tmp/slow" ] || sleep 60
[ ! -e "$tmp/broken" ] || { echo "no network"; exit 3; }
{ echo "\$NASCHECK_LEVEL|\${NASCHECK_SUBJECT#*: }"; cat; } >>"$tmp/told"
EOF
chmod 755 "$tmp/program"
printf 'database %s/db/nascheck.db\nsocket %s/nascheck.sock\n' \
    "$tmp" "$tmp" >"$tmp/conf"
# Not nobody, who cannot enter $tmp when root runs the tests; and no limit
# on the scrubs, whose age depends on today.
printf 'notify_command %s/program\nnotify_user %s\nscrub_max_age -\n' \
    "$tmp" "$(id -un)" >>"$tmp/conf"
mkdir "$tmp/good"
cp "$dir"/fixtures/*.* "$tmp/good"
cp "$dir/fixtures/zpool-status-online-int.json" \
    "$tmp/good/zpool-status-int.json"
now=$(date +%s)
# at SECONDS FIXTURES TITLE [COMMAND]: one life of the daemon.
at() {
	echo "== $3"
	: >"$tmp/told"
	NASCHECK_NOW=$((now + $1)) NASCHECK_FIXTURES=$2 \
	    "$prog" -c "$tmp/conf" daemon 2>/dev/null &
	pid=$!
	i=0
	while [ ! -S "$tmp/nascheck.sock" ] && [ "$i" -lt 50 ]; do
		sleep 0.1
		i=$((i + 1))
	done
	"$prog" -c "$tmp/conf" "${4:-refresh}" 2>&1 | sed "s|$tmp|TMP|"
	kill "$pid"
	wait "$pid"
	cat "$tmp/told"
}
{
	bad=$dir/fixtures good=$tmp/good week=$((7 * 86400))
	at 0 "$bad" "the first time: everything in one message"
	at 600 "$bad" "nothing new after a restart"
	at 1200 "$good" "solved, but it may come back"
	at 1500 "$bad" "it came back: the same problem"
	at 2000 "$good" "solved again"
	at 4000 "$good" "solved for more than 30 minutes"
	touch "$tmp/broken"
	at 4600 "$bad" "back, and the program fails"
	rm "$tmp/broken"
	touch "$tmp/slow"
	at 4900 "$bad" "it never ends: killed when the daemon stops"
	rm "$tmp/slow"
	at 5200 "$bad" "tried again"
	at $((5200 + week)) "$bad" "a week later: critical ones only"
	at $((5800 + week)) "$bad" "a test" notify
	touch "$tmp/broken"
	at $((5900 + week)) "$bad" "a test that fails" notify
	chmod 777 "$tmp/program"
	at $((6000 + week)) "$bad" "a program that others can write" notify
} >"$dir/notify.out" 2>&1
if diff -u "$dir/expected/notify" "$dir/notify.out"; then
	echo "ok   notify"
else
	echo "FAIL notify"
	fail=1
fi
rm -rf "$tmp"

# The terminal interface: one screen printed as text after some keys
# (NASCHECK_TUI_SNAPSHOT), reading the disks directly (-l).
TERM=xterm-256color
LC_ALL=C.UTF-8
LINES=24
COLUMNS=80
NASCHECK_TUI_SNAPSHOT=jjjj
NASCHECK_NOW=1794182400	# 2026-11-09
export TERM LC_ALL LINES COLUMNS NASCHECK_TUI_SNAPSHOT NASCHECK_NOW
check tui-small -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=jjjj@n@n LINES=50 COLUMNS=120 \
    check tui-snapshots -l -c tests/conf/base.conf
LC_ALL=C check tui-ascii -l -c tests/conf/base.conf
# like NAME PATTERN [CONF]: the screen matches the pattern (it depends on the
# host, so only a part of it is checked).
like() {
	if "$prog" -l -c "${3:-tests/conf/base.conf}" | grep -q "$2"; then
		echo "ok   $1"
	else
		echo "FAIL $1"
		fail=1
	fi
}
# Alt+2 opens the system page, a digit alone does not.
NASCHECK_TUI_SNAPSHOT=@a2
like tui-system 'Uptime .* minute'
NASCHECK_TUI_SNAPSHOT=2
like tui-digit 'Devices'
LINES=40
COLUMNS=120
# Sensors, from /sys on Linux: one row per chip, the rest summed up.
if [ "$(uname -s)" = Linux ]; then
	NASCHECK_ROOT=$dir/roots/debian NASCHECK_TUI_SNAPSHOT=@2
	like tui-sensors 'coretemp   Package id 0 58.C  Core 0 46.C.*+8, up to 91.C'
	NASCHECK_ROOT=$dir/roots/freebsd
fi
# Memory errors: the EDAC counters of two controllers, then FreeBSD's
# machine check records, where only the memory controller's count.
for root in edac mca; do
	NASCHECK_ROOT=$dir/roots/$root
	check "ecc-$root" -l -c tests/conf/base.conf check
	NASCHECK_TUI_SNAPSHOT=@2
	like "tui-ecc-$root" "ECC errors   $(cat "$NASCHECK_ROOT/shown")"
done
NASCHECK_TUI_SNAPSHOT=@4
check tui-ecc-health -l -c tests/conf/base.conf
NASCHECK_ROOT=$dir/roots/freebsd
# Packages from pkg: base system, by hand, dependencies; the S orders.
NASCHECK_TUI_SNAPSHOT='@3@d@d'
check tui-packages -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT='@3@5'
check tui-packages-size -l -c tests/conf/base.conf
# Capitals and r go to the search, F5 sorts.
NASCHECK_TUI_SNAPSHOT='@3Zf@5@5@d'
check tui-packages-date -l -c tests/conf/base.conf

# The other package managers, newest first. Dates come from files here:
# set them, git does not keep them.
r=$dir/roots
touch -t 202606041200 "$r"/debian/var/lib/dpkg/info/*.list \
    "$r"/debian/var/lib/snapd/snaps/core22_2133.snap
touch -t 202610251200 "$r"/debian/var/lib/dpkg/info/smartmontools:amd64.list \
    "$r"/debian/var/lib/dpkg/info/zfsutils-linux:amd64.list
touch -t 202611011200 "$r"/debian/var/lib/snapd/snaps/firefox_7177.snap
NASCHECK_TUI_SNAPSHOT='@3@5@5'
for distro in debian arch alpine fedora opensuse; do
	NASCHECK_ROOT=$r/$distro
	check "tui-packages-$distro" -l -c tests/conf/base.conf
done
NASCHECK_ROOT=$r/freebsd

# The first reports recorded on a real FreeBSD 15.1 NAS (12 SATA disks,
# ZFS): self-tests long ago or never, pools never scrubbed, a resilver.
NASCHECK_FIXTURES=$dir/fixtures/openas-first
export NASCHECK_FIXTURES
unset NASCHECK_NOW
check openas-first-status -c tests/conf/base.conf status
check openas-first-check -c tests/conf/base.conf check

# The same NAS 17 hours later: fresh self-tests and scrubs, one failed
# self-test (ada2), its packages. Its scrubs are fresh on the day after
# the capture (2026-11-09 UTC) only, so the reports are judged then.
NASCHECK_FIXTURES=$dir/fixtures/openas
NASCHECK_NOW=1794182400
export NASCHECK_NOW
check openas-status -c tests/conf/base.conf status
check openas-check -c tests/conf/base.conf check
check openas-custom -c tests/conf/custom.conf check
NASCHECK_TUI_SNAPSHOT=jj
check openas-tui-disk -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=Gkkt
check openas-tui-pool -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=G@n@n
check openas-tui-datasets -l -c tests/conf/base.conf
# Who scrubs the last pool: periodic(8), cron on Debian, a systemd timer.
NASCHECK_TUI_SNAPSHOT=G
for distro in freebsd:periodic debian:cron arch:timer alpine:none; do
	NASCHECK_ROOT=$dir/roots/${distro%:*}
	like "schedule-${distro%:*}" "next      $(case $distro in
	    freebsd*) echo 'about 2026-11-22, periodic(8) every 14 days' ;;
	    debian*) echo '2026-12-13, cron, second Sunday of the month' ;;
	    arch*) echo '2026-12-01, systemd timer, monthly' ;;
	    *) echo 'no schedule found' ;;
	esac)"
done
NASCHECK_ROOT=$dir/roots/freebsd
# Commands: a stand-in for sudo tells what it was asked to run. The last
# pool of the first fixtures has a scrub running for an hour.
NASCHECK_PRIVILEGE=tests/fake-sudo
export NASCHECK_PRIVILEGE
NASCHECK_TUI_SNAPSHOT=Gs@r
check action-start -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=Gs
check action-off -l -c tests/conf/actions-off.conf
NASCHECK_TUI_SNAPSHOT=Gs@r
like action-off-enter 'c copy    Esc close' tests/conf/actions-off.conf
NASCHECK_PRIVILEGE=su NASCHECK_TUI_SNAPSHOT=Gs
like action-su "su - root -c 'zpool scrub zroot'"
NASCHECK_PRIVILEGE=tests/fake-sudo NASCHECK_NOW=1794093600
NASCHECK_FIXTURES=$dir/fixtures NASCHECK_TUI_SNAPSHOT=Gx
check action-stop -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=Gp@r
check action-pause -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=Gp@e
LINES=24 COLUMNS=80 check action-cancel -l -c tests/conf/base.conf

# Datasets and snapshots: Enter opens the pool, then tank/home, whose
# snapshots are daily-1, daily-2 (held) and hourly-9 (cloned).
NASCHECK_TUI_SNAPSHOT=Gk@r@d
check snap-datasets -l -c tests/conf/base.conf
PAGER=cat
export PAGER
home=Gk@r@d@r
NASCHECK_TUI_SNAPSHOT=${home}gddaily-1
check snap-destroy -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=${home}gddaily-1@r
like snap-destroy-run '^asked to run: .zfs. .destroy. .tank/home@daily-1.$'
NASCHECK_TUI_SNAPSHOT=${home}gddaily-@r
like snap-destroy-wrong 'type the name first'
NASCHECK_TUI_SNAPSHOT=${home}d
like snap-destroy-cloned 'It cannot be destroyed'
NASCHECK_TUI_SNAPSHOT=${home}@ud
like snap-destroy-held 'A hold, "backup", protects this'
NASCHECK_TUI_SNAPSHOT=${home}gh@r
like snap-hold '^asked to run: .zfs. .hold. .nascheck. .tank/home@daily-1.$'
NASCHECK_TUI_SNAPSHOT=${home}@uh@r
like snap-release '^asked to run: .zfs. .release. .backup. .tank/home@daily-2.$'
NASCHECK_TUI_SNAPSHOT=${home}gf@r
like snap-diff '^asked to run: .zfs. .diff. .tank/home@daily-1.$'
NASCHECK_TUI_SNAPSHOT=${home}gb@r
check snap-rollback -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=$(printf 'Gk@r@rn\025a b/c@t')
check snap-new -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT="$NASCHECK_TUI_SNAPSHOT@r"
like snap-new-run '^asked to run: .zfs. .snapshot. .-r. .tank@abc.$'

# Explanations: every code has one, and every command to look closer.
for code in $(sed -n '/^enum finding_code/,/^}/s/^	\(F_[A-Z_]*\).*/\1/p' \
    src/health.h); do
	grep -q "^	{ $code, NULL," src/explain.c || {
		echo "FAIL explain: no text for $code"
		fail=1
	}
done
NASCHECK_TUI_SNAPSHOT=@4@d@d@d@r
LINES=24 COLUMNS=80 check explain -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=@4@d@d@d@d@d@r
check explain-pool -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=@4@d@d@d@d@d@r1
like explain-scrub ' zpool scrub tank '
# smartctl exits with 64 when the disk has logged errors: not a failure.
NASCHECK_TUI_SNAPSHOT=@4@d@d@d@r@r
like explain-run '^asked to run: .smartctl. .-a. ./dev/ada0.$'
like explain-exit '^The command ended with exit 64.$'
NASCHECK_TUI_SNAPSHOT=@4G@r
like explain-note 'a note, not a problem'
unset NASCHECK_PRIVILEGE PAGER
NASCHECK_FIXTURES=$dir/fixtures/openas NASCHECK_NOW=1794182400

# A demo hides the host, its address and the vdev labels.
NASCHECK_DEMO=1 NASCHECK_TUI_SNAPSHOT=Gkk
export NASCHECK_DEMO
check openas-tui-demo -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT=@2
like tui-demo-system 'admin@nas'
like tui-demo-ip 'Local IP     192.0.2.10'
unset NASCHECK_DEMO
NASCHECK_TUI_SNAPSHOT='@3pyth@d@d'
check openas-tui-packages -l -c tests/conf/base.conf
NASCHECK_TUI_SNAPSHOT='@3qzzx'
check openas-tui-nomatch -l -c tests/conf/base.conf
unset NASCHECK_TUI_SNAPSHOT
# The sample configuration must match the built-in defaults.
cp "$dir/expected/openas-check" "$dir/expected/openas-sample"
check openas-sample -l -c nascheck.conf.sample check
rm -f "$dir/expected/openas-sample"

[ "$fail" -eq 0 ] && rm -f "$dir"/*.out
exit "$fail"
