#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break a writer or a reader of the HAL's
# record of the band one way at a time in a scratch copy, rebuild, and require
# the build's source checks or the test run to fail. A mutant that survives
# means that property is not tested; a pattern that no longer matches the
# source is an error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
hal=${HAL:-../../hal}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line: the test's (main.c:44 prints
# "FAIL <case>: ..."), one of the extract's checks of the power tracking
# (Makefile:72 and :74), or a sanitizer report, which names the
# fault (the test is built with -fsanitize, Makefile:29 and :31), or the line
# of the writer rule of "make check" (Makefile:44-49), which the scratch copy
# runs: it keeps the tree's layout (include, core, hal, os_dep) for that rule.
# The shape spells the words of the Makefile's lines: reword one there, and
# reword it here, or the mutants it stops come out ABORTED
MV_FAIL='^FAIL |^halrf_powertracking_ce\.c: the (power tracking no longer takes|flag that keeps the base index has a writer)|^the HAL.s record of the band has a writer other than the band switch: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
# "make check" on the scratch copy: the build's source checks, the test, and
# the writer rule over every source file the copy holds
run() {
	make -s -C "$tmp" INC=include CORE=core HAL=hal OSDEP=os_dep WARN=-w check >"$tmp/run.log" 2>&1
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/include" "$tmp/core" "$tmp/os_dep" "$tmp/hal/rtl8814a/usb" "$tmp/hal/phydm/halrf" &&
		cp Makefile main.c shim.h "$tmp"/ &&
		cp "$inc"/rtl8814a_spec.h "$inc"/Hal8812PhyReg.h "$tmp"/include/ &&
		cp "$core"/rtw_mlme_ext.c "$tmp"/core/ &&
		cp "$hal"/hal_com_phycfg.c "$tmp"/hal/ &&
		cp "$hal"/phydm/halrf/halrf_powertracking_ce.c "$tmp"/hal/phydm/halrf/ &&
		cp "$hal"/rtl8814a/rtl8814a_phycfg.c "$tmp"/hal/rtl8814a/ &&
		cp "$hal"/rtl8814a/usb/usb_halinit.c "$tmp"/hal/rtl8814a/usb/ || exit 2
}

# where a mutant's file sits in the scratch copy
scratch_of() {
	case $1 in
	rtw_mlme_ext.c) echo "core/$1" ;;
	halrf_powertracking_ce.c) echo "hal/phydm/halrf/$1" ;;
	*) echo "hal/$1" ;;
	esac
}

orig_of() {
	case $1 in
	rtw_mlme_ext.c) echo "$core/$1" ;;
	halrf_powertracking_ce.c) echo "$hal/phydm/halrf/$1" ;;
	*) echo "$hal/$1" ;;
	esac
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/$(scratch_of "$file")"
	if cmp -s "$(orig_of "$file")" "$tmp/$(scratch_of "$file")"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	run
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/run.log)"
	exit 2
fi

M=rtw_mlme_ext.c
P=rtl8814a/rtl8814a_phycfg.c
C=hal_com_phycfg.c
T=halrf_powertracking_ce.c

mutant "the MLME's init sets the record to no band (the vendor's)" $M \
	's/(\tpHalData->current_channel_bw = CHANNEL_WIDTH_MAX;\n)/$1\tpHalData->current_band_type = BAND_MAX;\n/'
mutant "the MLME's init sets the record to 2.4 GHz" $M \
	's/(\tpHalData->current_channel_bw = CHANNEL_WIDTH_MAX;\n)/$1\tpHalData->current_band_type = BAND_ON_2_4G;\n/'
mutant "the band switch does not keep the record" $P \
	's/\tpHalData->current_band_type = \(BAND_TYPE\)Band;\n//'
mutant "the swing's base moves at every band switch, changed or not" $P \
	's/\tif \(Band != PreviousBand\) \{\n\t\tBBDiffBetweenBand =/\tif (1) {\n\t\tBBDiffBetweenBand =/'
mutant "the swing's base moves the wrong way" $P \
	's/BBDiffBetweenBand = \(Band == BAND_ON_2_4G\) \? BBDiffBetweenBand : \(-1 \* BBDiffBetweenBand\);/BBDiffBetweenBand = (Band == BAND_ON_5G) ? BBDiffBetweenBand : (-1 * BBDiffBetweenBand);/'
mutant "no CCK TX power on 2.4 GHz from the power level" $C \
	's/\t\tif \(bIsIn24G\)\n\t\t\tphy_set_tx_power_index_by_rate_section\(Adapter, path, channel, CCK\);\n//'
mutant "the power level takes 5 GHz for 2.4 GHz" $C \
	's/BOOLEAN bIsIn24G = \(pHalData->current_band_type == BAND_ON_2_4G\);/BOOLEAN bIsIn24G = (pHalData->current_band_type == BAND_ON_5G);/'
mutant "the power tracking re-reads its base index at every init (the model is checked)" $T \
	's/\t\tcali_info->default_bb_swing_index_flag = true;\n//'

rm -rf "$tmp"
mv_summary
