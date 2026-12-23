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
cd "$here" || exit 2
# a kill counts only with the test's failure line ("main.c:<line>: <check>"),
# on an exit of 1 with the test's count line ("usb_probe_test: N checks, M
# failures"); any other end is ABORTED
MV_FAIL='^main\.c:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

# the unchanged header must pass, or every mutant would look killed
if ! make -s -C "$here" INC="$here/../../include" OUT="$tmp/t" "$tmp/t" > "$tmp/build.log" 2>&1 ||
	! "$tmp/t" > "$tmp/run.log" 2>&1; then
	echo "the unchanged header fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi
rm -f "$tmp/t"

mutant() {
	name=$1 subst=$2
	case "$name" in *"$only"*) ;; *) return ;; esac
	perl -0pe "$subst" "$hdr" > "$tmp/rtw_usb_ep_layout.h" || exit 2
	if cmp -s "$hdr" "$tmp/rtw_usb_ep_layout.h"; then
		mv_abort "$name" "STALE: the pattern does not match rtw_usb_ep_layout.h"; return
	fi
	if ! make -s -C "$here" INC="$tmp" OUT="$tmp/t" "$tmp/t" > "$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"; return
	fi
	"$tmp/t" > "$tmp/run.log" 2>&1
	rc=$?
	if [ "$rc" = 0 ] || { [ "$rc" = 1 ] &&
	     grep -qE '^usb_probe_test: [0-9]+ checks, [1-9][0-9]* failures$' "$tmp/run.log"; }; then
		mv_judge "$name" "$rc" "$tmp/run.log"
	else
		mv_abort "$name" "exit $rc without the test's count line" "$tmp/run.log"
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

mv_summary
