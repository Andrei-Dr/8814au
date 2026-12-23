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
file=rtw_bcn_confirm.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:24 prints
# "FAIL <file>:<line>: <check>")
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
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

# the unchanged scratch copy must pass, or every mutant would look killed
rm -rf "$tmp" && mkdir "$tmp" && cp "$inc/$file" "$tmp"/ || exit 2
if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 ||
	! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "a first sight acts at once" \
	's/\t\t\tp->due_ms = due;\n\t\t\treturn 0;/\t\t\tp->due_ms = due;\n\t\t\tp->active = 0;\n\t\t\treturn ch;/'
mutant "a beacon without the element does not cancel" \
	's/\tif \(ev == RTW_CSA_EV_NO_ELEM\) \{\n\t\tp->active = 0;\n\t\tp->quiet = 0;\n\t\treturn 0;\n\t\}/\tif (ev == RTW_CSA_EV_NO_ELEM)\n\t\treturn 0;/'
mutant "an element naming channel 0 is a target" \
	's/\tif \(ev == RTW_CSA_EV_ELEM && !ch\)\n\t\tev = RTW_CSA_EV_NO_ELEM;\n//'
mutant "another target goes on with the first one's time" \
	's/if \(!p->active \|\| p->ch != ch\) \{/if (!p->active) {/'
mutant "another target keeps the first one's channel" \
	's/if \(!p->active \|\| p->ch != ch\) \{/if (!p->active) { p->ch = p->ch;/; s/\t\t\tp->ch = ch;\n//'
mutant "no floor: the second frame acts at once" \
	's/\tif \(elapsed < rtw_csa_floor_ms\(bi_tu\)\)\n\t\treturn 0;\n//'
mutant "the floor is half an interval" \
	's/\tif \(elapsed < rtw_csa_floor_ms\(bi_tu\)\)\n/\tif (elapsed < bi_ms \/ 2)\n/'
mutant "the floor is one millisecond short" \
	's/\tif \(elapsed < rtw_csa_floor_ms\(bi_tu\)\)\n/\tif (elapsed + 1 < rtw_csa_floor_ms(bi_tu))\n/'
mutant "the floor is checked against the announced time instead" \
	's/\tif \(elapsed < rtw_csa_floor_ms\(bi_tu\)\)\n/\tif (elapsed < p->due_ms)\n/'
mutant "the announced time is ignored: every pending switch acts after the floor" \
	's/\tif \(left > bi_ms \+ RTW_CSA_CLOCK_STEP_MS\)\n\t\treturn 0;\n//'
mutant "it waits for the announced time itself" \
	's/\tif \(left > bi_ms \+ RTW_CSA_CLOCK_STEP_MS\)\n/\tif (left > 0)\n/'
mutant "it acts one millisecond late" \
	's/\tif \(left > bi_ms \+ RTW_CSA_CLOCK_STEP_MS\)\n/\tif (left >= bi_ms + RTW_CSA_CLOCK_STEP_MS)\n/'
mutant "a later announcement delays the switch" \
	's/if \(elapsed < p->due_ms && due < p->due_ms - elapsed\)/if (elapsed < p->due_ms)/'
mutant "a repeated element never moves the time" \
	's/\t\tif \(elapsed < p->due_ms && due < p->due_ms - elapsed\)\n\t\t\tp->due_ms = elapsed \+ due;\n//'
mutant "the repeated time is taken from first sight, not from now" \
	's/p->due_ms = elapsed \+ due;/p->due_ms = due;/'
mutant "an acted switch stays pending and acts again" \
	's/\tact = p->ch;\n\tp->active = 0;/\tact = p->ch;/'
mutant "no interval on the link means no floor" \
	's/return bi_tu \? bi_tu : RTW_CSA_DFT_BI_TU;/return bi_tu;/'
mutant "the time is counted in TU as milliseconds" \
	's/return tu \* 128 \/ 125;/return tu;/'
mutant "the count is read as one less" \
	's/\(u32\)count \* rtw_csa_bi_tu\(bi_tu\)/(u32)(count ? count - 1 : 0) * rtw_csa_bi_tu(bi_tu)/'
mutant "times compared absolutely, not as differences (wrap)" \
	's/\telapsed = now_ms - p->first_ms;\n\tif \(elapsed < rtw_csa_floor_ms\(bi_tu\)\)/\telapsed = now_ms > p->first_ms ? now_ms - p->first_ms : 0;\n\tif (elapsed < rtw_csa_floor_ms(bi_tu))/'
mutant "the watchdog acts on nothing pending" \
	's/\tif \(!p->active\)\n\t\treturn 0;\n\n\telapsed/\telapsed/'

mutant "mode 1 holds nothing" \
	's/ && mode == 1 && plan_has\)/ \&\& mode == 2 \&\& plan_has)/'
mutant "a target the plan lacks is held" \
	's/ && mode == 1 && plan_has\)/ \&\& mode == 1)/'
mutant "mode 0 holds too" \
	's/ && mode == 1 && plan_has\)/ \&\& plan_has)/'
mutant "a cancel keeps the hold" \
	's/\t\} else if \(held && held != want\) \{\n\t\top\.release = held;\n\t\theld = 0;\n/\t} else if (0) {\n/'
mutant "the switch lets the hold go instead of taking it along" \
	's/\tif \(op\.act && held == op\.act\) \{/\tif (0) {/'
mutant "another target keeps the first one's silence" \
	's/(\t\t\tp->ch = ch;\n)\t\t\tp->quiet = 0;\n/$1/'
mutant "a reset returns no hold" \
	's/\tu8 held = p->held;\n\n\tp->active = 0;/\tu8 held = 0;\n\n\tp->active = 0;/'
mutant "a reset keeps the hold" \
	's/\tp->quiet = 0;\n\tp->held = 0;\n\treturn held;/\tp->quiet = 0;\n\treturn held;/'
mutant "a hold that could not be taken is let go as ours later" \
	's/\tif \(p->held == ch\)\n\t\tp->held = 0;/\tif (0)\n\t\tp->held = 0;/'
mutant "a failure for another channel drops this switch's hold" \
	's/\tif \(p->held == ch\)\n/\tif (1)\n/'

mutant "a beacon on the link's setting does not cancel a moved secondary" \
	's/\tif \(!changed\) \{\n\t\tp->active = 0;\n/\tif (!changed) {\n/'
mutant "a moved secondary ends the link at its second beacon however close" \
	's/\tif \(now_ms - p->first_ms < rtw_csa_floor_ms\(bi_tu\)\)\n/\tif (0)\n/'
mutant "a moved secondary waits more than one full interval" \
	's/\tif \(now_ms - p->first_ms < rtw_csa_floor_ms\(bi_tu\)\)\n/\tif (now_ms - p->first_ms <= rtw_csa_floor_ms(bi_tu))\n/'
mutant "every beacon of a moved secondary starts the interval over" \
	's/\tif \(!p->active\) \{\n\t\tp->active = 1;\n\t\tp->first_ms = now_ms;\n\t\treturn 0;\n\t\}\n/\tif (!p->active || 1) {\n\t\tp->active = 1;\n\t\tp->first_ms = now_ms;\n\t\treturn 0;\n\t}\n/'
mutant "the end of the link leaves the run pending" \
	's/(rtw_csa_floor_ms\(bi_tu\)\)\n\t\treturn 0;\n)\tp->active = 0;\n\treturn 1;\n/$1\treturn 1;\n/'
mutant "a moved secondary counts by the default interval, not the link's" \
	's/\tif \(now_ms - p->first_ms < rtw_csa_floor_ms\(bi_tu\)\)\n/\tif (now_ms - p->first_ms < rtw_csa_floor_ms(RTW_CSA_DFT_BI_TU))\n/'

mutant "the floor rounds the interval down" \
	's/\(rtw_csa_bi_tu\(bi_tu\) \* 128 \+ 124\) \/ 125 \+ RTW_CSA_CLOCK_STEP_MS;/rtw_csa_bi_tu(bi_tu) * 128 \/ 125 + RTW_CSA_CLOCK_STEP_MS;/'
mutant "the floor leaves out the clock step" \
	's/ \/ 125 \+ RTW_CSA_CLOCK_STEP_MS;/ \/ 125;/'
mutant "the time left loses its clock step: an honest count-1 beacon a step early falls to the watchdog" \
	's/\tif \(left > bi_ms \+ RTW_CSA_CLOCK_STEP_MS\)\n/\tif (left > bi_ms)\n/'

rm -rf "$tmp"
mv_summary
