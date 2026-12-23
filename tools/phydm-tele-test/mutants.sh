#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the tick's copy, the section, the
# reader, the place they are called from or the table that shows the record,
# one way at a time in a scratch copy, rebuild, and require the Makefile's
# source checks or the test run to fail. A mutant that survives means that
# property is not tested; a pattern that no longer matches the source is an
# error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
hal=${HAL:-../../hal}
core=${CORE:-../../core}
osdir=${OSDEP:-../../os_dep}
phydm=${PHYDM:-../../hal/phydm}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:84;
# Makefile:53-107 build-time source checks ("tele_extract: ...", in build.log)
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: |^tele_extract: '
. ../lib/mutant-verdict.sh
mv_init

# a hang is a kill too: a broken section can leave a reader spinning
run_one() {
	if command -v timeout >/dev/null 2>&1; then
		timeout 60 "$@" >"$tmp/run.log" 2>&1
	else
		"$@" >"$tmp/run.log" 2>&1
	fi
}

run() {
	make -s -C "$tmp" INC=. HAL=. CORE=. OSDEP=os_dep PHYDM=. WARN=-w phydm_tele_test >"$tmp/build.log" 2>&1 &&
		run_one "$tmp/phydm_tele_test"
}

fresh() {
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp Makefile main.c tele_shim.h "$inc"/rtw_phydm_tele.h "$inc"/rtw_ethtool_stats.h \
		"$inc"/rtw_mlme.h "$hal"/hal_dm.c "$hal"/hal_intf.c "$core"/rtw_mlme.c "$core"/rtw_sreset.c \
		"$phydm"/phydm.h "$phydm"/phydm_dig.h "$phydm"/phydm_dig.c "$phydm"/phydm_ccx.h \
		"$phydm"/phydm_cfotracking.h "$phydm"/phydm_pre_define.h "$tmp"/ &&
	cp -r linux "$tmp"/ &&
	mkdir -p "$tmp/os_dep/linux" && cp "$osdir"/linux/os_intfs.c "$tmp/os_dep/linux/" || exit 2
}

# where the pristine file lives, so a pattern that matches nothing is STALE, not killed
orig_of() {
	case $1 in
	rtw_phydm_tele.h|rtw_ethtool_stats.h|rtw_mlme.h) echo "$inc/$1" ;;
	phydm_*.h|phydm.h) echo "$phydm/$1" ;;
	rtw_mlme.c|rtw_sreset.c) echo "$core/$1" ;;
	*) echo "$hal/$1" ;;
	esac
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$(orig_of "$file")" "$tmp/$file"; then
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

H=hal_dm.c
mutant "the tick does not fill the record" $H \
	's/\n\trtw_phydm_tele_fill\(&pHalData->phydm_tele, &pHalData->odmpriv\);\n//'
mutant "the record is filled before the phydm tick, from last tick's state" $H \
	's/\n\t\/\* the tick is over[^\n]*\n\trtw_phydm_tele_fill\(&pHalData->phydm_tele, &pHalData->odmpriv\);\n//; s/(\trtw_phydm_hold_sync\(adapter\);)/$1\n\trtw_phydm_tele_fill(\&pHalData->phydm_tele, \&pHalData->odmpriv);/'
mutant "phydm is re-initialized without freshing the record" $H \
	's/\n\trtw_phydm_tele_reset\(&hal_data->phydm_tele\);\n//'
mutant "the record is not set up at allocation" hal_intf.c \
	's/\trtw_phydm_tele_setup\(&GET_HAL_DATA\(padapter\)->phydm_tele\);\n//'
mutant "fill takes the VHT count for the HT one" $H \
	's/\tt->crc_ok_ht = f->cnt_ht_crc32_ok;/\tt->crc_ok_ht = f->cnt_vht_crc32_ok;/'
mutant "fill skips the energy-detect flag" $H \
	's/\tt->edcca = f->edcca_flag;\n//'
mutant "the energy-detect flag is copied outside the fresh-counts block, though its read runs only inside the gated function" $H \
	's/\t\tt->edcca = f->edcca_flag;\n\t}/\t}\n\tt->edcca = f->edcca_flag;/'
mutant "fill skips the NHM gain in force" $H \
	's/\tt->nhm_igi = ccx->nhm_igi;\n//'
mutant "fill skips the NHM report stamp" $H \
	's/\tt->nhm_stamp = ccx->nhm_rpt_stamp;\n//'
mutant "fill skips the CLM report stamp" $H \
	's/\tt->clm_stamp = ccx->clm_rpt_stamp;\n//'
mutant "the ticks are not counted" $H \
	's/\tt->tick = t->tick \+ 1;[^\n]*\n//'
mutant "the fill runs even when phydm skipped the tick" $H \
	's/\tif \(phydm->disable_phydm_watchdog[^\n]*\n\t\treturn;[^\n]*\n//'
mutant "the fill republishes the FA counts a disabled FA_CNT left where they were" $H \
	's/fa_fresh = \(phydm->support_ability & ODM_BB_FA_CNT\) \? 1 : 0;/fa_fresh = 1;/'
mutant "the fill refreshes the counts the ability mask froze" $H \
	's/\tif \(fa_fresh\) \{/\tif (1) {/'
mutant "the fill never says the counts are fresh" $H \
	's/\tt->fa_fresh = fa_fresh;/\tt->fa_fresh = 0;/'
mutant "the re-init claims fresh counts after zeroing them" $H \
	's/\tt->fa_fresh = 0;\n//'
mutant "the fill publishes a scalar outside the section" $H \
	's/\twrite_seqlock\(&t->seq\);\n\tt->tick_ns/\tt->fa_cck = f->cnt_cck_fail;\n\twrite_seqlock(&t->seq);\n\tt->tick_ns/; s/\n\t\tt->fa_cck = f->cnt_cck_fail;//'
mutant "the fill takes the CFO without its sign" $H \
	's/\tt->cfo_khz = cfo->CFO_ave_pre;/\tt->cfo_khz = cfo->CFO_ave_pre < 0 ? -cfo->CFO_ave_pre : cfo->CFO_ave_pre;/'
mutant "the fill stamps a hand-written period" $H \
	's/\tt->period_ms = RTW_DYNAMIC_CHECK_MS;/\tt->period_ms = 1000;/'
mutant "the reader keeps a record taken across two fills" $H \
	's/\} while \(read_seqretry\(&t->seq, seq\)\);/} while (0);/'
mutant "init starts the tick over" $H \
	's/\tt->inits = t->inits \+ 1;/\tt->tick = 0;\n\tt->tick_ns = 0;\n\tt->inits = t->inits + 1;/'

M=rtw_mlme.c
mutant "the timer rearms with a hand-written number" $M \
	's/(dynamic_chk_timer, )RTW_DYNAMIC_CHECK_MS\)/${1}2000)/'

T=rtw_ethtool_stats.h
mutant "a row of the record reads another field" $T \
	's/RTW_STAT\(fa_cck, gauge, device, events, air, tele\.fa_cck\)/RTW_STAT(fa_cck, gauge, device, events, air, tele.fa_ofdm)/'
mutant "a row of the record calls a gauge a counter" $T \
	's/RTW_STAT\(phydm_tick_ns, gauge, device, ns, host, tele\.tick_ns\)/RTW_STAT(phydm_tick_ns, counter, device, ns, host, tele.tick_ns)/'
mutant "a row of the record puts the histogram under policy" $T \
	's/RTW_STAT\(nhm_bin_03, gauge, device, index, air, tele\.nhm_bin\[3\]\)/RTW_STAT(nhm_bin_03, gauge, device, index, policy, tele.nhm_bin[3])/'
mutant "a row of the record reads a field of its own name twice" $T \
	's/RTW_STAT\(nhm_th_05, threshold, device, index, policy, tele\.nhm_th\[5\]\)/RTW_STAT(nhm_th_05, threshold, device, index, policy, tele.nhm_th[6])/'
mutant "a row of the record loses the CFO's signedness" $T \
	's/RTW_STAT_SIGNED\(cfo_khz/RTW_STAT(cfo_khz/'
mutant "a row of the record calls the CFO hertz" $T \
	's/RTW_STAT_SIGNED\(cfo_khz, gauge, device, khz, air, tele\.cfo_khz\)/RTW_STAT_SIGNED(cfo_khz, gauge, device, hz, air, tele.cfo_khz)/'

rm -rf "$tmp"
mv_summary
