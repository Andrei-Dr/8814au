#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break a bound, the ring check, the wrap or
# the repeat loop one way at a time in a scratch copy, rebuild, and require
# the build's source checks or the test run to fail. A mutant that survives
# means that property is not tested; a pattern that no longer matches the
# source is an error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
phydm=${PHYDM:-../../hal/phydm}
topmk=${TOPMK:-../../Makefile}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:148
# ("main.c:<line>: <cond>: "); main.c:125 (HUNG, its own alarm naming the
# case)
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^main\.c:[0-9]+: |^HUNG: case '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" PHYDM=. TOPMK=Makefile.top WARN=-w la_bound_test \
		>"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/la_bound_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir "$tmp" && \
	cp Makefile main.c la_shim.h "$tmp"/ && \
	cp "$phydm"/phydm_adc_sampling.c "$phydm"/phydm_adc_sampling.h \
		"$phydm"/phydm_la_bound.h "$phydm"/phydm_pre_define.h \
		"$phydm"/phydm_types.h "$phydm"/phydm_regtable.h "$phydm"/phydm.h \
		"$phydm"/phydm_features_ce.h "$tmp"/ && \
	cp "$topmk" "$tmp"/Makefile.top || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	orig=$phydm/$file
	[ "$file" = Makefile.top ] && orig=$topmk
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	run
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

T=phydm_la_bound.h
mutant "the bound lets one sample past the cap" $T \
	's/return want < cap \? want : cap;/return want <= cap ? want : cap + 1;/'
mutant "the bound forgets the buffer length" $T \
	's/u32 cap = buf_length >> 3;/u32 cap = ~0u;/'
mutant "the bound does not cap to what the ring holds" $T \
	's/\tif \(smp_number_max < cap\)\n\t\tcap = smp_number_max;\n//'
mutant "the ring includes end_pos" $T \
	's/byte_addr >= start_pos && byte_addr < end_pos/byte_addr >= start_pos \&\& byte_addr <= end_pos/'
mutant "the ring excludes start_pos" $T \
	's/byte_addr >= start_pos/byte_addr > start_pos/'
mutant "the ring wrap keeps an address equal to end_pos" $T \
	's/if \(byte_addr < end_pos\)/if (byte_addr <= end_pos)/'
mutant "the repeat count takes a floor, not a cap" $T \
	's/return la_count > PHYDM_LA_COUNT_MAX \? PHYDM_LA_COUNT_MAX : la_count;/return la_count < PHYDM_LA_COUNT_MAX ? PHYDM_LA_COUNT_MAX : la_count;/'
mutant "the repeat cap is one above the maximum" $T \
	's/\? PHYDM_LA_COUNT_MAX : la_count;/? PHYDM_LA_COUNT_MAX + 1 : la_count;/'

C=phydm_adc_sampling.c
mutant "the capture calls itself back for the next one" $C \
	's/\t\tsmp->la_count--;\n\t\tpr_debug\("LA Dump more ---------->\\n\\n\\n"\);/\t\tsmp->la_count--;\n\t\tpr_debug("LA Dump more ---------->\\n\\n\\n");\n\t\tphydm_la_set(dm);/; s/\t\tfor \(i = 0; i < repeats; i\+\+\) \{\n\t\t\tphydm_la_adc_smp_start\(dm\);\n\t\t\tsmp->adc_smp_state = ADCSMP_STATE_SET;\n\t\t\}\n\t\t\/\* the last run sees no repeat left, and ends the dump \*\/\n\t\tsmp->la_count = 0;\n\t\tphydm_la_adc_smp_start\(dm\);/\t\tphydm_la_adc_smp_start(dm);/'
mutant "the last run is not marked as the last" $C \
	's/\t\tsmp->la_count = 0;\n\t\tphydm_la_adc_smp_start\(dm\);/\t\tphydm_la_adc_smp_start(dm);/'

rm -rf "$tmp"
mv_summary
