#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break include/rtw_scan_dwell.h one way at a
# time in a scratch copy, rebuild, and require the run to fail. A mutant that
# survives means that property is not tested; a pattern that no longer
# matches the header is an error too, so this list cannot silently rot.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c's CHECK prints
# "main.c:<line>: <condition>"), or a sanitizer report
MV_FAIL='^main\.c:[0-9]+: |^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 file=$2 subst=$3
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp/$file" || exit 2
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
	mv_judge "$name" "$?" --run "$tmp/run.log"
}

D=rtw_scan_dwell.h
mutant "TUs taken as ms" $D \
	's/\(\(u32\)tu \* 1024 \+ 999\) \/ 1000/(u32)tu/'
mutant "rounded down: a channel left before the time asked" $D \
	's/ \+ 999\) \/ 1000/) \/ 1000/'
mutant "rounded to the nearest ms" $D \
	's/ \+ 999\) \/ 1000/ + 500) \/ 1000/'
mutant "a dwell past the u16 clamped instead of refused" $D \
	's/\tif \(v > RTW_SCAN_DWELL_MS_MAX\)\n\t\treturn -1;\n/\tif (v > RTW_SCAN_DWELL_MS_MAX)\n\t\tv = RTW_SCAN_DWELL_MS_MAX;\n/'
mutant "a dwell past the u16 wraps" $D \
	's/\tif \(v > RTW_SCAN_DWELL_MS_MAX\)\n\t\treturn -1;\n//'
mutant "the longest dwell the u16 holds refused" $D \
	's/v > RTW_SCAN_DWELL_MS_MAX/v >= RTW_SCAN_DWELL_MS_MAX/'
mutant "the bound one too high" $D \
	's/#define RTW_SCAN_DWELL_MS_MAX 0xffff/#define RTW_SCAN_DWELL_MS_MAX 0x10000/'
mutant "a refusal writes the output" $D \
	's/\tu32 v = \(\(u32\)tu \* 1024 \+ 999\) \/ 1000;\n/\tu32 v = ((u32)tu * 1024 + 999) \/ 1000;\n\n\t*ms = 0;\n/'
mutant "a refusal reported as success" $D \
	's/\t\treturn -1;/\t\treturn 0;/'
mutant "a request that named a dwell and got no survey reported complete" $D \
	's/return \(refused \|\| dwell_ms\) \? 1 : 0;/return refused ? 1 : 0;/'
mutant "a refused request that named no dwell reported complete" $D \
	's/return \(refused \|\| dwell_ms\) \? 1 : 0;/return dwell_ms ? 1 : 0;/'
mutant "every request without a survey reported aborted" $D \
	's/return \(refused \|\| dwell_ms\) \? 1 : 0;/return 1;/'
mutant "the baseline pass halves a dwell the request named" $D \
	's/return dwell_ms \? scan_ms : scan_ms \/ 2;/return scan_ms \/ 2;/'
mutant "the baseline pass no longer halves the survey's own time" $D \
	's/return dwell_ms \? scan_ms : scan_ms \/ 2;/return scan_ms;/'
mutant "the baseline pass halves only a named dwell" $D \
	's/return dwell_ms \? scan_ms : scan_ms \/ 2;/return dwell_ms ? scan_ms \/ 2 : scan_ms;/'

mv_summary
