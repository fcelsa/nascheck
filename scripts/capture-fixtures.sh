#!/bin/sh
# Save the raw output of smartctl and zpool from this machine, to be used
# as test fixtures. Serial numbers and WWNs are masked, also where a GPT
# label or a ZFS devid holds the serial of a disk.
# Run it as root.
# usage: sh scripts/capture-fixtures.sh [outdir]

out=${1:-fixtures-$(hostname -s)}
mkdir -p "$out" || exit 1

mask() {
	sed -e 's/\("serial_number": "\)[^"]*"/\1MASKED"/' \
	    -e 's/\("id": \)[0-9]\{10,\}/\10/'
}

uname -a >"$out/uname.txt"
smartctl --version >"$out/smartctl-version.txt"
smartctl --scan -j >"$out/scan.json"
for dev in $(smartctl --scan | awk '{ print $1 }'); do
	smartctl -a -j -n standby "$dev" | mask >"$out/$(basename "$dev").json"
done

if command -v zpool >/dev/null 2>&1; then
	zpool version >"$out/zpool-version.txt"
	zpool status -j -p >"$out/zpool-status.json"
	zpool status -j --json-int -p >"$out/zpool-status-int.json"
	zpool status -P -p >"$out/zpool-status.txt"
	zpool list -H -p >"$out/zpool-list.txt"
	zfs list -H -p -o name,used,avail,refer,mountpoint \
	    -t filesystem,volume >"$out/zfs-list.txt"
	zfs list -H -p -o name,usedbysnapshots \
	    -t filesystem,volume >"$out/zfs-snapspace.txt"
	# Snapshots with their age in seconds, as tests/fake-zfs replays them.
	now=$(date +%s)
	zfs list -H -p -o name,creation -t snapshot |
	    awk -F '\t' -v now="$now" '{ print $1 "\t" now - $2 }' \
	    >"$out/zfs-snapshots.txt"
fi
# Installed packages: name, version, size, install time, comment.
if command -v pkg >/dev/null 2>&1; then
	pkg query '%n\t%v\t%sb\t%t\t%a\t%#r\t%R\t%o\t%c' >"$out/pkg-query.txt"
	pkg -vv >"$out/pkg-vv.txt"
fi
if [ "$(uname -s)" = FreeBSD ]; then
	sysctl -n kern.geom.conftxt >"$out/geom-conftxt.txt"
	glabel status >"$out/glabel.txt"
	gpart show -p >"$out/gpart.txt"
fi
# The serials elsewhere, each with a stand-in of the same length, so that
# the columns stay aligned. No -n standby: a sleeping disk must be masked
# too, and its identity is read without spinning it up.
for dev in $(smartctl --scan | awk '{ print $1 }'); do
	smartctl -i -j "$dev" |
	    sed -n 's/.*"serial_number": "\([^"]*\)".*/\1/p'
done | awk 'length($1) >= 6 {
	n = sprintf("%0*d", length($1), NR)
	gsub(/[][\\.*^$|]/, "\\\\&", $1)
	print "s|" $1 "|" n "|g"
}' >"$out/serials.sed"
for f in "$out"/*.txt "$out"/*.json; do
	sed -f "$out/serials.sed" "$f" >"$out/masked" && cat "$out/masked" >"$f"
done
rm -f "$out/serials.sed" "$out/masked"
echo "saved in $out"
