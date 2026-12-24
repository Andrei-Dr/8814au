#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the class table one way at a time in
# a scratch copy of the header, rebuild, and require the test run to fail. A
# mutant that survives means that entry is not tested; a pattern that no
# longer matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_usb_tx_status.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:21 prints
# "FAIL main.c:<line>: <check>"), or a sanitizer report, which names the fault
# (the test is built with -fsanitize, Makefile:16 and :18)
MV_FAIL='^FAIL main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
}

mutant "a status the table does not name stops the adapter again" \
	's/\tdefault:\n\t\treturn RTW_USB_TX_TRANSIENT;/\tdefault:\n\t\treturn RTW_USB_TX_GONE;/'
mutant "-EPROTO stops the adapter" \
	's/\tcase -ENODEV:\n/\tcase -EPROTO:\n\tcase -ENODEV:\n/'
mutant "a disconnected device stays" \
	's/\tcase -ENODEV:\n//'
mutant "a host controller that shuts down stays" \
	's/\tcase -ESHUTDOWN:\n\t\treturn RTW_USB_TX_GONE;/\t\treturn RTW_USB_TX_GONE;/'
mutant "a halted endpoint is a failed transfer" \
	's/\tcase -EPIPE:\n\t\treturn RTW_USB_TX_STALL;\n//'
mutant "the driver's own unlink is a failed transfer" \
	's/\tcase -ENOENT:\n//'
mutant "a reset unlink is a failed transfer" \
	's/\tcase -ECONNRESET:\n//'
mutant "a transfer sent is a failed one" \
	's/\tcase 0:\n\t\treturn RTW_USB_TX_OK;\n//'

rm -rf "$tmp"
mv_summary
