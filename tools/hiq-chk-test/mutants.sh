#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the policy one way at a time in
# a scratch copy of the header, rebuild, and require the test run to fail. A
# mutant that survives means that part of the policy is not tested; a pattern that no
# longer matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_hiq_chk.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:37 prints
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

mutant "the next look is queued with no wait" \
	's/#define RTW_HIQ_CHK_WAIT_US\t5000/#define RTW_HIQ_CHK_WAIT_US\t0/'
mutant "the wait is longer than a tenth of a beacon interval" \
	's/#define RTW_HIQ_CHK_WAIT_US\t5000/#define RTW_HIQ_CHK_WAIT_US\t20000/'
mutant "every start is a chain of its own" \
	's/\treturn ATOMIC_INC_UNLESS\(pending, 1\);/\treturn true;/'
mutant "two chains may run at once" \
	's/ATOMIC_INC_UNLESS\(pending, 1\)/ATOMIC_INC_UNLESS(pending, 2)/'
mutant "a chain that ended keeps its claim" \
	's/\tATOMIC_SET\(pending, 0\);/\t(void)pending;/'
mutant "a chain that ended leaves a claim that no start can take" \
	's/\tATOMIC_SET\(pending, 0\);/\tATOMIC_SET(pending, 1);/'

rm -rf "$tmp"
mv_summary
