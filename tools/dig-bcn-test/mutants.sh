#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the threshold, the rule that uses it or
# the hand-over between them one way at a time in a scratch copy, rebuild, and
# require the build's source checks or the test run to fail. A mutant that
# survives means that property is not tested; a pattern that no longer matches
# the source is an error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
hal=${HAL:-../../hal}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line: the test's (main.c:28 prints
# "main.c:<line>: <check>: "), the extract's check of the watchdog's order
# (Makefile:46, in build.log), or a sanitizer report, which names the fault
# (the test is built with -fsanitize, Makefile:19 and :21)
MV_FAIL='^main\.c:[0-9]+: |^dig_extract\.h: rtw_phydm_watchdog\(\) does not set the beacon loss count'
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" INC=. HAL=. PHYDM=. WARN=-w dig_bcn_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/dig_bcn_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir "$tmp" && cp Makefile main.c dig_shim.h "$inc"/rtw_dig_bcn.h "$hal"/phydm/phydm_dig.c \
		"$hal"/phydm/phydm_dig.h "$hal"/hal_dm.c "$tmp"/ || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	orig=$hal/$file
	case $file in rtw_dig_bcn.h) orig=$inc/$file ;; phydm_dig.*) orig=$hal/phydm/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	run
	mv_judge "$name" "$?" "$tmp/build.log" "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

T=rtw_dig_bcn.h
mutant "count rounded down" $T \
	's/th = \(num \+ den - 1\) \/ den;/th = num \/ den;/'
mutant "rule kept on with fewer than two beacons due" $T \
	's/\tif \(\(u32\)bcn_interval \* RTW_DIG_WD_TU_DEN \* 2 > RTW_DIG_WD_TU_NUM\)\n\t\treturn 0;\n//'
mutant "negative share not off" $T \
	's/if \(pct <= 0\)/if (pct == 0)/'
mutant "share above 100 not clamped" $T \
	's/\tif \(pct > 100\)\n\t\tpct = 100;\n//'
mutant "count not clamped to the 8-bit counter" $T \
	's/return th > 255 \? 255 : \(u8\)th;/return (u8)th;/'
mutant "unknown interval turns the rule off" $T \
	's/\tif \(!bcn_interval\)\n\t\treturn RTW_DIG_BCN_LOSS_TH;\n/\tif (!bcn_interval)\n\t\treturn 0;\n/'

D=phydm_dig.c
mutant "DIG back to the fixed count of 5" $D \
	's/num_qry_beacon_pkt < dig_t->bcn_loss_th &&/num_qry_beacon_pkt < 5 \&\&/'
mutant "DIG: a period with exactly the count is a loss" $D \
	's/num_qry_beacon_pkt < dig_t->bcn_loss_th &&/num_qry_beacon_pkt <= dig_t->bcn_loss_th \&\&/'
mutant "DIG: firings not counted" $D \
	's/\t\t\tdig_t->bcn_loss_cnt\+\+;\n//'
mutant "DIG: the count from the driver not stored" $D \
	's/\tdm->dm_dig_table\.bcn_loss_th = th;\n//'
mutant "DIG: rule ignores the false alarms" $D \
	's/dig_t->bcn_loss_th &&\n\t\t    fa_cnt < DM_DIG_FA_TH1 && dm->bsta_state/dig_t->bcn_loss_th \&\&\n\t\t    dm->bsta_state/'

H=hal_dm.c
mutant "watchdog does not hand the count to DIG" $H \
	's/\n\trtw_phydm_dig_bcn_loss_update\(adapter\);\n//'
mutant "watchdog hands the count over after DIG ran" $H \
	's/\n(\trtw_phydm_dig_bcn_loss_update\(adapter\);\n)(\n\trtw_phydm_hold_sync\(adapter\);\n\n\tif \(in_lps\)\n(?:.*\n){3})/\n$2$1/'
mutant "interval taken from an interface that is not linked" $H \
	's/if \(iface && is_client_associated_to_ap\(iface\) == _TRUE\)/if (iface)/'
mutant "module parameter not read" $H \
	's/rtw_dig_bcn_loss_th\(bcn_interval, rtw_dig_bcn_loss_pct\)/rtw_dig_bcn_loss_th(bcn_interval, RTW_DIG_BCN_LOSS_PCT)/'
mutant "interval not used" $H \
	's/rtw_dig_bcn_loss_th\(bcn_interval, rtw_dig_bcn_loss_pct\)/rtw_dig_bcn_loss_th(0, rtw_dig_bcn_loss_pct)/'

rm -rf "$tmp"
mv_summary
