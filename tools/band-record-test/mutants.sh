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
fail=0 total=0

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" INC=. CORE=. HAL=. PTCE=halrf_powertracking_ce.c WARN=-w band_record_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/band_record_test" "$tmp/run.log" 2>/dev/null &&
		! grep -qE 'current_band_type[[:space:]]*=[^=]' "$tmp/rtw_mlme_ext.c"	# the writer rule of "make check"
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/rtl8814a/usb" && cp Makefile main.c shim.h "$inc"/rtl8814a_spec.h \
		"$inc"/Hal8812PhyReg.h "$core"/rtw_mlme_ext.c "$hal"/hal_com_phycfg.c \
		"$hal"/phydm/halrf/halrf_powertracking_ce.c "$tmp"/ &&
		cp "$hal"/rtl8814a/rtl8814a_phycfg.c "$tmp"/rtl8814a/ &&
		cp "$hal"/rtl8814a/usb/usb_halinit.c "$tmp"/rtl8814a/usb/ || exit 2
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
echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
