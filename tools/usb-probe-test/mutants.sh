#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Each entry breaks one line of a copy of include/rtw_usb_ep_layout.h; the
# test built against that copy must fail. A kill counts only when the test
# exits 1, names a failed check (a "main.c:<line>:" line, printed beside the
# entry's name) and prints its count line; any other end (no build, a crash,
# a sanitizer report) is ABORTED, with the log printed, and fails the run. An
# entry whose pattern no longer matches the header is STALE, and fails the run
# as a survivor does.
#
# MUTANT_ONLY=<text>: run only the entries whose name holds it.
here=$(cd "$(dirname "$0")" && pwd)
hdr=$here/../../include/rtw_usb_ep_layout.h
tmp=$(mktemp -d "${TMPDIR:-/tmp}/usb-probe-mut.XXXXXX") || exit 2
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
only=${MUTANT_ONLY:-}
fail=0 total=0 killed=0 aborted=0

mutant() {
	name=$1 subst=$2
	case "$name" in *"$only"*) ;; *) return ;; esac
	total=$((total + 1))
	perl -0pe "$subst" "$hdr" > "$tmp/rtw_usb_ep_layout.h" || exit 2
	if cmp -s "$hdr" "$tmp/rtw_usb_ep_layout.h"; then
		echo "STALE: $name"; fail=$((fail + 1)); return
	fi
	if ! make -s -C "$here" INC="$tmp" OUT="$tmp/t" "$tmp/t" > "$tmp/build.log" 2>&1; then
		echo "ABORTED: $name: no build"; sed 's/^/  | /' "$tmp/build.log"
		aborted=$((aborted + 1)); fail=$((fail + 1)); return
	fi
	"$tmp/t" > "$tmp/run.log" 2>&1
	rc=$?
	line=$(grep -m 1 -E '^main\.c:[0-9]+: ' "$tmp/run.log")
	if [ "$rc" = 0 ]; then
		echo "SURVIVED: $name"; fail=$((fail + 1))
	elif [ "$rc" = 1 ] && [ -n "$line" ] &&
	     grep -qE '^usb_probe_test: [0-9]+ checks, [1-9][0-9]* failures$' "$tmp/run.log"; then
		echo "killed: $name: $line"; killed=$((killed + 1))
	else
		echo "ABORTED: $name: exit $rc"; sed 's/^/  | /' "$tmp/run.log"
		aborted=$((aborted + 1)); fail=$((fail + 1))
	fi
	rm -f "$tmp/t"
}

mutant "device with no bulk-in driven" \
	's/\tif \(!bulk_in\)\n/\tif (!bulk_in && num_out < 0)\n/'
mutant "device with no bulk-out driven" \
	's/num_out < 1 \|\| //'
mutant "more bulk-outs than their room driven" \
	's/num_out > max_out\)/num_out > max_out + 1)/'
mutant "one bulk-out beside two in-endpoints driven" \
	's/num_in == 1;/num_in >= 0;/'
mutant "one bulk-out beside one in-endpoint refused" \
	's/num_in == 1;/num_in == 2;/'
mutant "a single bulk-out refused" \
	's/num_out < 1 \|\|/num_out < 2 ||/'
mutant "room for bulk-outs taken one short" \
	's/num_out > max_out/num_out >= max_out/'
mutant "two or three bulk-outs beside two in-endpoints refused" \
	's/return num_out != 1 \|\|/return num_out == 4 ||/'

echo "usb-probe-test mutants: $killed of $total killed, with a FAIL line $killed, ABORTED $aborted"
[ "$fail" = 0 ]
