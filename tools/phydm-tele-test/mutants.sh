#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the tick's copy, the reader, the place
# they are called from or the table that shows the record, one way at a time
# in a scratch copy, rebuild, and require the Makefile's source checks or the
# test run to fail. A mutant that survives means that property is not tested;
# a pattern that no longer matches the source is an error too, so this list
# cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
hal=${HAL:-../../hal}
phydm=${PHYDM:-../../hal/phydm}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
fail=0 total=0

run() {
	make -s -C "$tmp" INC=. HAL=. PHYDM=. WARN=-w phydm_tele_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/phydm_tele_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp Makefile main.c tele_shim.h "$inc"/rtw_phydm_tele.h "$inc"/rtw_ethtool_stats.h \
		"$hal"/hal_dm.c "$phydm"/phydm_dig.h "$phydm"/phydm_ccx.h \
		"$phydm"/phydm_cfotracking.h "$phydm"/phydm_pre_define.h "$tmp"/ &&
		cp -r linux "$tmp"/ || exit 2
}

# where the pristine file lives, so a pattern that matches nothing is STALE, not killed
orig_of() {
	case $1 in
	rtw_phydm_tele.h|rtw_ethtool_stats.h) echo "$inc/$1" ;;
	phydm_*.h) echo "$phydm/$1" ;;
	*) echo "$hal/$1" ;;
	esac
}

mutant() {
	name=$1 file=$2 subst=$3
	total=$((total + 1))
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$(orig_of "$file")" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if run; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

H=hal_dm.c
mutant "the tick does not fill the record" $H \
	's/\n\trtw_phydm_tele_fill\(&pHalData->phydm_tele, &pHalData->odmpriv\);\n//'
mutant "the record is filled before the phydm tick, from last tick's state" $H \
	's/\n\t\/\* the tick is over[^\n]*\n\trtw_phydm_tele_fill\(&pHalData->phydm_tele, &pHalData->odmpriv\);\n//; s/(\trtw_phydm_hold_sync\(adapter\);)/$1\n\trtw_phydm_tele_fill(\&pHalData->phydm_tele, \&pHalData->odmpriv);/'
mutant "fill takes the VHT count for the HT one" $H \
	's/atomic64_set\(&t->crc_ok_ht, f->cnt_ht_crc32_ok\);/atomic64_set(\&t->crc_ok_ht, f->cnt_vht_crc32_ok);/'
mutant "fill skips the energy-detect flag" $H \
	's/\tatomic64_set\(&t->edcca, f->edcca_flag\);\n//'
mutant "fill skips the NHM gain in force" $H \
	's/\tt->nhm_igi = ccx->nhm_igi;\n//'
mutant "fill skips the NHM report stamp" $H \
	's/\tt->nhm_stamp = ccx->nhm_rpt_stamp;\n//'
mutant "fill skips the CLM report stamp" $H \
	's/\tt->clm_stamp = ccx->clm_rpt_stamp;\n//'
mutant "the ticks are not counted" $H \
	's/\tatomic64_inc\(&t->tick\);\n//'
mutant "the reader keeps a set taken across two fills" $H \
	's/\} while \(read_seqcount_retry\(&t->env_seq, seq\)\);/} while (0);/'
mutant "init leaves the last record's histogram" $H \
	's/\tmemset\(t->nhm_bin, 0, sizeof\(t->nhm_bin\)\);\n//'
mutant "the reader shows a CFO unsigned" $H \
	's/out->cfo\[i\] = \(s32\)\(s64\)atomic64_read\(&t->cfo\[i\]\);/out->cfo[i] = (s32)(u32)atomic64_read(\&t->cfo[i]);\n\t\tout->cfo[i] = out->cfo[i] < 0 ? 0 : out->cfo[i];/'

T=rtw_ethtool_stats.h
mutant "a row of the record reads another field" $T \
	's/RTW_STAT\(fa_cck, gauge, device, events, air, tele\.fa_cck\)/RTW_STAT(fa_cck, gauge, device, events, air, tele.fa_ofdm)/'
mutant "a row of the record calls a gauge a counter" $T \
	's/RTW_STAT\(phydm_tick_ms, gauge, device, index, host, tele\.tick_ms\)/RTW_STAT(phydm_tick_ms, counter, device, index, host, tele.tick_ms)/'
mutant "a row of the record puts the histogram under policy" $T \
	's/RTW_STAT\(nhm_bin_03, gauge, device, index, air, tele\.nhm_bin\[3\]\)/RTW_STAT(nhm_bin_03, gauge, device, index, policy, tele.nhm_bin[3])/'
mutant "a row of the record reads a field of its own name twice" $T \
	's/RTW_STAT\(nhm_th_05, threshold, device, index, policy, tele\.nhm_th\[5\]\)/RTW_STAT(nhm_th_05, threshold, device, index, policy, tele.nhm_th[6])/'

rm -rf "$tmp"
echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
