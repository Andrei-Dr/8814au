#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one rule at a time out of a scratch
# copy of the header, and require "make check" on that copy to fail. A mutant
# that survives means the rule is not held by anything; a pattern that no
# longer matches the header is an error too.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
drv=${DRV:-../..}
H=rtw_bss_heard.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:19 prints
# "main.c:<line>: <check>"), or a sanitizer report, which names the fault (the
# test is built with -fsanitize, Makefile:15 and :17)
MV_FAIL='^main\.c:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/include" || exit 2
	cp Makefile main.c "$tmp/t/" || exit 2
	cp "$drv/include/$H" "$tmp/include/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC=../include check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 subst=$2
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/include/$H"
	if cmp -s "$drv/include/$H" "$tmp/include/$H"; then
		mv_abort "$name" "STALE: the pattern does not match $H"
		return
	fi
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

mutant "age: the BSS the adapter is part of keeps its entry's age" \
	's/if \(ours \|\| passed_ms < 0\)/if ((void)ours, passed_ms < 0)/'
mutant "age: a clock that went backwards is a huge age" \
	's/if \(ours \|\| passed_ms < 0\)/if (ours)/'
mutant "age: every entry is heard now" \
	's/return \(unsigned int\)passed_ms;/return 0;/'
mutant "heard: the age is taken as microseconds" \
	's/\(unsigned long long\)age_ms \* 1000;/(unsigned long long)age_ms;/'
mutant "heard: the age is multiplied in 32 bits" \
	's/\(unsigned long long\)age_ms \* 1000;/age_ms * 1000u;/'
mutant "heard: an age behind the boot wraps" \
	's/return now_us > age_us \? now_us - age_us : 0;/return now_us - age_us;/'
mutant "heard: an age as long as the uptime is not the boot" \
	's/return now_us > age_us \? now_us - age_us : 0;/return now_us > age_us ? now_us - age_us : now_us;/'
mutant "heard: the time is the clock now" \
	's/return now_us > age_us \? now_us - age_us : 0;/return (void)age_us, now_us;/'
mutant "heard: the age is added" \
	's/now_us - age_us : 0;/now_us + age_us : 0;/'
mutant "since: an entry heard before the last report is reported again" \
	's/return \(long\)\(heard - mark\) >= 0;/return (void)heard, (void)mark, 1;/'
mutant "since: nothing is reported when no report was made yet" \
	's/\tif \(!have_mark\)\n\t\treturn 1;\n/\t(void)have_mark;\n/'
mutant "since: an entry heard at the tick of the last report is lost" \
	's/return \(long\)\(heard - mark\) >= 0;/return (long)(heard - mark) > 0;/'
mutant "since: the times are compared without the wrap" \
	's/return \(long\)\(heard - mark\) >= 0;/return heard >= mark;/'
mutant "since: only entries from before the last report are reported" \
	's/return \(long\)\(heard - mark\) >= 0;/return (long)(heard - mark) < 0;/'
mutant "ns: microseconds handed on as they are" \
	's/return heard_us \* 1000;/return heard_us;/'
mutant "ns: milliseconds taken for microseconds" \
	's/return heard_us \* 1000;/return heard_us * 1000000;/'
mutant "ns: the product is cut to 32 bits" \
	's/return heard_us \* 1000;/return (unsigned int)(heard_us * 1000);/'

rm -rf "$tmp"
mv_summary
