#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the rule that holds a 2.4 GHz VHT rate
# to HT's limit one way at a time in a scratch copy, rebuild, and require the
# test to fail. A mutant that survives means that property is not tested; a
# pattern that no longer matches the source is an error too, so this list
# cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole of
# hal_com_phycfg.c.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
hal=${HAL:-../../hal}
core=${CORE:-../../core}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:35 prints
# "FAIL <file>:<line>: <what>"); the build's messages in the same log
# (consts.h, shim.h, fn.awk, tables.h) are not kills
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" INC=. HAL=. CORE=. STA=rtw_sta_info.h TBL=halhwimg8814a_rf.c WARN=-w check >"$tmp/run.log" 2>&1
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp Makefile main.c shim.h fn.awk "$inc"/rtw_rf.h "$inc"/hal_data.h \
		"$inc"/hal_com_phycfg.h "$inc"/hal_pg.h "$inc"/drv_types.h "$inc"/cmn_info/rtw_sta_info.h \
		"$hal"/hal_com_phycfg.c "$hal"/hal_com.c "$hal"/phydm/halrf/rtl8814a/halhwimg8814a_rf.c \
		"$core"/rtw_rf.c "$tmp"/ || exit 2
}

P=hal_com_phycfg.c
mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/$P"
	if cmp -s "$hal/$P" "$tmp/$P"; then
		mv_abort "$name" "STALE: the pattern does not match $P"
		return
	fi
	# one "make check" builds and runs: a compile error has no failure line
	run
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/run.log)"
	exit 2
fi

mutant "the 2.4 GHz VHT slots are left as the tables leave them" \
	's/\tphy_txpwr_lmt_2g_vht_from_ht\(adapter\);\n\tphy_txpwr_lmt_cck_ofdm_mt_chk/\tphy_txpwr_lmt_cck_ofdm_mt_chk/'
mutant "a VHT row of its own is kept above HT" \
	's/if \(vht != hal_spec->txgi_max && vht != ww_lmt_val && vht <= ht\)/if (vht != hal_spec->txgi_max)/'
mutant "a VHT row that follows WW is kept beside an HT value" \
	's/if \(vht != hal_spec->txgi_max && vht != ww_lmt_val && vht <= ht\)/if (vht != hal_spec->txgi_max && vht <= ht)/'
mutant "only 20 MHz is filled" \
	's/(for \(bw = 0; bw < )MAX_2_4G_BANDWIDTH_NUM(; \+\+bw\) \{\n\t\t\tfor \(channel = 0; channel < CENTER_CH_2G_NUM; \+\+channel\) \{\n\t\t\t\tfor \(ntx_idx = RF_1TX; ntx_idx < MAX_TX_COUNT; ntx_idx\+\+\) \{\n\t\t\t\t\tht = )/${1}1$2/'
mutant "the last channel is not filled" \
	's/(for \(channel = 0; channel < )CENTER_CH_2G_NUM(; \+\+channel\) \{\n\t\t\t\tfor \(ntx_idx = RF_1TX; ntx_idx < MAX_TX_COUNT; ntx_idx\+\+\) \{\n\t\t\t\t\tht = )/${1}CENTER_CH_2G_NUM - 1$2/'
mutant "one stream is not filled" \
	's/(for \(ntx_idx = )RF_1TX(; ntx_idx < MAX_TX_COUNT; ntx_idx\+\+\) \{\n\t\t\t\t\tht = )/${1}RF_2TX$2/'
mutant "40 MHz VHT takes the 20 MHz HT limit" \
	's/ht = ent->lmt_2g\[bw\]\[TXPWR_LMT_RS_HT\]/ht = ent->lmt_2g[0][TXPWR_LMT_RS_HT]/'
mutant "the fill is left out of builds with 5 GHz" \
	's/\tphy_txpwr_lmt_2g_vht_from_ht\(adapter\);\n/#ifndef CONFIG_IEEE80211_BAND_5GHZ\n\tphy_txpwr_lmt_2g_vht_from_ht(adapter);\n#endif\n/'

rm -rf "$tmp"
mv_summary
