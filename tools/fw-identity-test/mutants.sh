#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header, rebuild, and require the test run to fail. A mutant
# that survives means that rule is not tested; a pattern that no longer
# matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_fw_identity.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:22 prints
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
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
}

mutant "a firmware that does not run is shown" \
	's/\tif \(ready\)\n/\tif (1)\n/'
mutant "a running firmware is not shown" \
	's/\tif \(ready\)\n/\tif (0)\n/'
mutant "the sub-version comes first" \
	's/"%u\.%u", ver, sub\)/"%u.%u", sub, ver)/'
mutant "the sub-version is left out" \
	's/"%u\.%u", ver, sub\)/"%u", ver)/'
mutant "an empty answer keeps the text written before" \
	's/\tbuf\[0\] = .\\0.;\n//'
mutant "a field of no size is written" \
	's/\tif \(!len\)\n\t\treturn;\n//'
mutant "the field's size is ignored" \
	's/snprintf\(buf, len,/snprintf(buf, 32,/'

rm -rf "$tmp"
mv_summary
