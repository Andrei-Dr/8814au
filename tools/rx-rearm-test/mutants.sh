#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the gain rule or the module's retune
# order one way at a time in a scratch copy, rebuild, and require the build's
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
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line: the test's (main.c:42 prints
# "FAIL <function>:<line>: <what>") or one of the build's source rules on
# the files the mutants change (Makefile:58, :65, :69, :80, :86, :93, :109
# and :111; :93 names the init's first channel set when it is not the call on
# rtw_channel); the build's other messages (shim.h against the headers,
# hal_intf.c, the cut-outs not found once, extract.h's and the init's, :95)
# are not kills; a sanitizer's report in the test's run (the test is built
# with -fsanitize, Makefile:21) is taken by the helper from run.log alone
MV_FAIL='^FAIL [^ :]+:[0-9]+: |^rtl8814a_phycfg\.c: PHY_SwitchWirelessBand8814A\(\) no longer |^rtw_mlme_ext\.c: (init_hw_mlme_ext\(\) no longer |the MLME.s first channel )|^rtl8814a_hal_init\.c: the channel handler |^the chip.s channel code reads a center channel |^usb_halinit\.c: the first channel set of the init is not |^phydm_dig\.c: (phydm_dig\(\) must refresh |the gain control.s record has a writer )'
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" INC=. HAL=. CORE=. WARN=-w rx_rearm_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/rx_rearm_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/rtl8814a/usb" "$tmp/phydm" && cp Makefile main.c shim.h "$inc"/rtw_rx_rearm.h \
		"$inc"/Hal8814PhyReg.h "$inc"/rtl8814a_spec.h "$inc"/rtw_rf.h \
		"$core"/rtw_mlme_ext.c "$hal"/hal_intf.c "$tmp"/ &&
		cp "$hal"/rtl8814a/rtl8814a_phycfg.c "$hal"/rtl8814a/rtl8814a_hal_init.c "$tmp"/rtl8814a/ &&
		cp "$hal"/rtl8814a/usb/usb_halinit.c "$tmp"/rtl8814a/usb/ &&
		cp "$hal"/phydm/phydm_dig.c "$tmp"/phydm/ || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	orig=$inc/$file
	case $file in rtl8814a/* | phydm/*) orig=$hal/$file ;; rtw_mlme_ext.c) orig=$core/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	run
	mv_judge "$name" "$?" "$tmp/build.log" --run "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

T=rtw_rx_rearm.h
mutant "the gain written is the one the register holds" $T \
	's/return igi >= RTW_RX_REARM_IGI_STEP \? igi - RTW_RX_REARM_IGI_STEP : igi \+ RTW_RX_REARM_IGI_STEP;/return igi;/'
mutant "a gain below the step wraps under zero" $T \
	's/return igi >= RTW_RX_REARM_IGI_STEP \? igi - RTW_RX_REARM_IGI_STEP : igi \+ RTW_RX_REARM_IGI_STEP;/return igi - RTW_RX_REARM_IGI_STEP;/'
mutant "the step is not the gain control's" $T \
	's/RTW_RX_REARM_IGI_STEP\t2/RTW_RX_REARM_IGI_STEP\t1/'

P=rtl8814a/rtl8814a_phycfg.c
# measured: 28 of 30 arrivals deaf
mutant "RF 0x18 written twice on a band change" $P \
	's/\t\tif \(!rf_first\)\n\t\t\tphy_rf_set_channel_8814a/\t\tphy_rf_set_channel_8814a/'
# measured: the order of the vendor, one arrival of five deaf
mutant "the RF band written after the baseband changed band" $P \
	's/phy_bb_band_8814a\(pAdapter\) != phy_ch_band_8814a\(channelToSW\)\n/0\n/'
mutant "the RF written first inside a band too" $P \
	's/phy_bb_band_8814a\(pAdapter\) != phy_ch_band_8814a\(channelToSW\)\n/1\n/'
mutant "RF 0x18 not written at all on a band change" $P \
	's/\tif \(rf_first\)\n\t\tphy_rf_set_channel_8814a\(pAdapter, channelToSW\);\n//'
# RegFWOffload is set nowhere: this branch never runs, the mutant only shows the test would see it change
mutant "the unused firmware-switch branch changed: the driver writes the RF there" $P \
	's/\n\t\t\t\t\t   && pHalData->RegFWOffload != 2;/;/'
mutant "a pseudo RF is written" $P \
	's/\n\t\t\t\t\t   && pHalData->rf_chip != RF_PSEUDO_11N//'
mutant "the band taken from the channel wrongly" $P \
	's/return channel > 14 \? BAND_ON_5G : BAND_ON_2_4G;/return channel > 13 ? BAND_ON_5G : BAND_ON_2_4G;/'
mutant "the baseband's band read inverted" $P \
	's/& BIT7\) \? BAND_ON_5G : BAND_ON_2_4G;/& BIT7) ? BAND_ON_2_4G : BAND_ON_5G;/'
# measured: 30 of 80 band changes deaf without it, 12 and 19 of 40 with the RF first
mutant "no re-arm at the end of a retune" $P \
	's/\n\t\/\* last: nothing after this retunes the RF or calibrates through it \*\/\n\tphy_rx_rearm_8814a\(Adapter\);//'
mutant "the re-arm before the transmit power and the IQK" $P \
	's/(\n\tif \(Adapter->registrypriv\.mp_mode == 0\) \{\n\t\todm_clear_txpowertracking_state)/\n\tphy_rx_rearm_8814a(Adapter);$1/; s/\n\t\/\* last: nothing after this retunes the RF or calibrates through it \*\/\n\tphy_rx_rearm_8814a\(Adapter\);//'
mutant "the re-arm skips path A" $P \
	's/\t\trA_IGI_Jaguar, rB_IGI_Jaguar, rC_IGI_Jaguar2, rD_IGI_Jaguar2\n/\t\trB_IGI_Jaguar, rC_IGI_Jaguar2, rD_IGI_Jaguar2\n/'
mutant "the re-arm skips path B" $P \
	's/\t\trA_IGI_Jaguar, rB_IGI_Jaguar, rC_IGI_Jaguar2, rD_IGI_Jaguar2\n/\t\trA_IGI_Jaguar, rC_IGI_Jaguar2, rD_IGI_Jaguar2\n/'
mutant "the re-arm on paths A and B only" $P \
	's/\t\trA_IGI_Jaguar, rB_IGI_Jaguar, rC_IGI_Jaguar2, rD_IGI_Jaguar2\n/\t\trA_IGI_Jaguar, rB_IGI_Jaguar\n/'
mutant "the old gain not written back" $P \
	's/\t\tphy_set_bb_reg\(Adapter, igi_reg\[i\], RTW_RX_REARM_IGI_MASK, igi\);\n//'
mutant "the re-arm writes the gain it read" $P \
	's/RTW_RX_REARM_IGI_MASK, rtw_rx_rearm_igi\(igi\)\);/RTW_RX_REARM_IGI_MASK, igi);/'
mutant "the re-arm writes the whole register" $P \
	's/igi = phy_query_bb_reg\(Adapter, igi_reg\[i\], RTW_RX_REARM_IGI_MASK\);/igi = phy_query_bb_reg(Adapter, igi_reg[i], bMaskDWord);/'
# every measured switch set the bandwidth (its own RF 0x18 write) after the baseband had changed band
mutant "the bandwidth set before the channel" $P \
	's/(\tif \(pHalData->bSwChnl\) \{\n\t\tphy_SwChnl8814A\(Adapter\);\n\t\tpHalData->bSwChnl = FALSE;\n\t\}\n)\n(\tif \(pHalData->bSetChnlBW\) \{\n\t\tphy_SetBwMode8814A\(Adapter\);\n\t\tpHalData->bSetChnlBW = FALSE;\n\t\}\n)/$2\n$1/'
mutant "a request for another channel no longer sets the bandwidth" $P \
	's/\t\tpHalData->CurrentCenterFrequencyIndex1 = ChannelNum;\n\t\}\n\n\n\tif \(pHalData->bSetChnlBW\) \{/\t\tpHalData->CurrentCenterFrequencyIndex1 = ChannelNum;\n\t\tpHalData->bSetChnlBW = _FALSE;\n\t}\n\n\n\tif (pHalData->bSetChnlBW) {/'
# the gain control writes in the middle of a re-arm: the registers must end with its value
mutant "the re-arm without the lock of the gain registers" $P \
	's/\trtw_hal_igi_lock\(Adapter\);\n//; s/\trtw_hal_igi_unlock\(Adapter\);\n//'
mutant "the lock released before the old gain is written back" $P \
	's/(\t\tphy_set_bb_reg\(Adapter, igi_reg\[i\], RTW_RX_REARM_IGI_MASK, igi\);\n)\t\}\n\trtw_hal_igi_unlock\(Adapter\);\n/\t\trtw_hal_igi_unlock(Adapter);\n$1\t}\n/'
mutant "the lock taken after the gain is read" $P \
	's/\trtw_hal_igi_lock\(Adapter\);\n(\tfor \(i = 0; i < ARRAY_SIZE\(igi_reg\); i\+\+\) \{\n\t\tigi = phy_query_bb_reg\(Adapter, igi_reg\[i\], RTW_RX_REARM_IGI_MASK\);\n)/$1\t\tif (!i)\n\t\t\trtw_hal_igi_lock(Adapter);\n/'

# the chip's init: no band change of its own
U=rtl8814a/usb/usb_halinit.c
mutant "the init switches the baseband to the band of the first channel, and the RF follows it (the vendor's init)" $U \
	's/\tPHY_SwitchWirelessBand8814A\(Adapter, BAND_ON_2_4G\);\n\n(\trtw_hal_set_chnl_bw\(Adapter, Adapter->registrypriv\.channel,)/\tif (Adapter->registrypriv.channel <= 14)\n\t\tPHY_SwitchWirelessBand8814A(Adapter, BAND_ON_2_4G);\n\telse\n\t\tPHY_SwitchWirelessBand8814A(Adapter, BAND_ON_5G);\n\n$1/'
mutant "the init brings the baseband up on 5 GHz" $U \
	's/\tPHY_SwitchWirelessBand8814A\(Adapter, BAND_ON_2_4G\);\n\n(\trtw_hal_set_chnl_bw\(Adapter, Adapter->registrypriv\.channel,)/\tPHY_SwitchWirelessBand8814A(Adapter, BAND_ON_5G);\n\n$1/'
mutant "the init leaves the baseband on the band its register happens to hold" $U \
	's/\tPHY_SwitchWirelessBand8814A\(Adapter, BAND_ON_2_4G\);\n\n(\trtw_hal_set_chnl_bw\(Adapter, Adapter->registrypriv\.channel,)/$1/'
mutant "the init sets a fixed first channel, not rtw_channel" $U \
	's/(\trtw_hal_set_chnl_bw\(Adapter, )Adapter->registrypriv\.channel,/$1 1,/'
mutant "the channel handler of the chip is another function than the one under test" rtl8814a/rtl8814a_hal_init.c \
	's/pHalFunc->set_chnl_bw_handler = &PHY_SetSwChnlBWMode8814;/pHalFunc->set_chnl_bw_handler = \&PHY_SetSwChnlBWMode8814_other;/'

# the band the driver names after init_hw_mlme_ext() and after a change inside a band (test_band_after_init)
mutant "the band left unnamed when the baseband does not move" $P \
	's/\telse\n\t\t\/\*\n\t\t \* The baseband is on the channel.*?\t\tGET_HAL_DATA\(pAdapter\)->current_band_type = \(BAND_TYPE\)BandToSW;\n//s'
mutant "the module's band switch no longer names the band (shim.h does)" $P \
	's/\tpHalData->current_band_type = \(BAND_TYPE\)Band;\n//'
mutant "the band named only on the way to 5 GHz" $P \
	's/\telse\n(\t\t\/\*\n\t\t \* The baseband is on the channel)/\telse if (BandToSW == BAND_ON_5G)\n$1/'
M=rtw_mlme_ext.c
mutant "init_hw_mlme_ext() names no band again (the test would start from another state)" $M \
	's/(\tpHalData->current_channel_bw = CHANNEL_WIDTH_MAX;\n)/$1\tpHalData->current_band_type = BAND_MAX;\n/'
mutant "the MLME's first channel is not rtw_channel (the test would set another channel)" $M \
	's/\tpmlmeext->cur_channel = padapter->registrypriv\.channel;/\tpmlmeext->cur_channel = 1;/'

D=phydm/phydm_dig.c
mutant "the gain control writes its registers without the lock" $D \
	's/\t#if \(DM_ODM_SUPPORT_TYPE == ODM_CE\)\n\trtw_hal_igi_lock\(dm->adapter\);\n\t#endif\n//; s/\t#if \(DM_ODM_SUPPORT_TYPE == ODM_CE\)\n\trtw_hal_igi_unlock\(dm->adapter\);\n\t#endif\n//'
mutant "the gain control's record written after the lock is released" $D \
	's/(\tdig_t->cur_ig_value = igi;\n)\n(\t#if \(DM_ODM_SUPPORT_TYPE == ODM_CE\)\n\trtw_hal_igi_unlock\(dm->adapter\);\n\t#endif\n)/$2\n$1/'
mutant "the gain control takes the lock after its registers are written" $D \
	's/(\t#if \(DM_ODM_SUPPORT_TYPE == ODM_CE\)\n\trtw_hal_igi_lock\(dm->adapter\);\n\t#endif\n)(.*?\t\tphydm_write_dig_reg_c50\(dm, igi\);\n)/$2$1/s'
# while the gain control stands still it copies the register into its record on every tick: a text rule (Makefile)
mutant "the record refreshed from the register without the lock" $D \
	's/\t\t#if \(DM_ODM_SUPPORT_TYPE == ODM_CE\)\n\t\trtw_hal_igi_lock\(dm->adapter\);\n\t\t#endif\n//; s/\t\t#if \(DM_ODM_SUPPORT_TYPE == ODM_CE\)\n\t\trtw_hal_igi_unlock\(dm->adapter\);\n\t\t#endif\n//'
mutant "the lock released before the register is copied into the record" $D \
	's/(\t\tdig_t->cur_ig_value = phydm_get_igi\(dm, BB_PATH_A\);\n)(\t\t#if \(DM_ODM_SUPPORT_TYPE == ODM_CE\)\n\t\trtw_hal_igi_unlock\(dm->adapter\);\n\t\t#endif\n)/$2$1/'
mutant "the lock taken after the register is copied into the record" $D \
	's/(\t\t#if \(DM_ODM_SUPPORT_TYPE == ODM_CE\)\n\t\trtw_hal_igi_lock\(dm->adapter\);\n\t\t#endif\n)(\t\tdig_t->cur_ig_value = phydm_get_igi\(dm, BB_PATH_A\);\n)/$2$1/'
mutant "a writer of the record that the test does not know" $D \
	's/(\tif \(phydm_dig_abort\(dm\)\) \{\n)/\tdig_t->cur_ig_value = igi;\n$1/'

rm -rf "$tmp"
mv_summary
