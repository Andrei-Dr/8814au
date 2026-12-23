#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the module's channel rows or the
# writers' rule one way at a time in a scratch copy, rebuild, and require the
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
# a kill counts only with a failure line of "make check":
#  - the test's (main.c:33 prints "FAIL <file>:<line>: <what>");
#  - a source rule on a file the mutants change (Makefile:88 prints
#    "hal_intf.c: rtw_hal_set_tx_power_level() must ...", Makefile:97
#    "rtw_mlme_ext.c: init_hw_mlme_ext() must ..."); consts.h, shim.h and
#    extract.h not found are not kills;
#  - a sanitizer report: the test is built with -fsanitize (Makefile:27), and
#    the mutants that give a channel outside the tables a row take away the
#    range check in front of a table index
MV_FAIL='^FAIL [^ :]+:[0-9]+: |^hal_intf\.c: rtw_hal_set_tx_power_level\(\) must |^rtw_mlme_ext\.c: init_hw_mlme_ext\(\) must |^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

# the scratch directory holds the test and the sources it reads, so nothing
# built from a mutant is left where the real test would pick it up
run() {
	make -s -C "$tmp" INC=. HAL=. CORE=. STA=rtw_sta_info.h WARN=-w check >"$tmp/run.log" 2>&1
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp Makefile main.c shim.h "$inc"/ieee80211.h "$inc"/rtw_rf.h \
		"$inc"/hal_com_phycfg.h "$inc"/cmn_info/rtw_sta_info.h "$inc"/hal_data.h \
		"$hal"/hal_com_phycfg.c "$hal"/hal_com.c "$hal"/hal_intf.c \
		"$core"/rtw_rf.c "$core"/rtw_mlme_ext.c "$tmp"/ || exit 2
}

mutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	case $file in hal_*.c) orig=$hal/$file ;; *) orig=$core/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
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

P=hal_com_phycfg.c
mutant "channel 0 has a row (the one of channel 255)" $P \
	's/\tif \(Channel >= 1 && Channel <= CENTER_CH_2G_NUM\) \{/\tif (Channel <= CENTER_CH_2G_NUM) {/'
mutant "a 2.4 GHz channel reads the row after its own" $P \
	's/\t\t\*ChannelIdx = Channel - 1;\n\t\treturn _TRUE;/\t\t*ChannelIdx = Channel;\n\t\treturn _TRUE;/'
mutant "a number outside the tables has a row" $P \
	's/(\t\t\treturn _TRUE;\n\t\t\}\n\t\}\n\n)\treturn _FALSE;/$1\treturn _TRUE;/'
mutant "a channel without a row is asked only whether it is legal (the vendor's check)" $P \
	's/\tif \(phy_GetChnlIndex\(Channel, &chnlIdx, bIn24G\) == _FALSE\n\t    \|\| HAL_IsLegalChannel/\tphy_GetChnlIndex(Channel, &chnlIdx, bIn24G);\n\tif (HAL_IsLegalChannel/'
mutant "a channel without a row reads the first row" $P \
	's/(\t\tRTW_INFO\("Illegal channel!!\\n"\);\n)\t\tgoto exit;/$1\t\tchnlIdx = 0;/'
mutant "a 5 GHz channel is named a 2.4 GHz one" $P \
	's/\t\*bIn24G = Channel <= 14;/\t*bIn24G = _TRUE;/'

I=hal_intf.c
mutant "the indexes of channel 0 are written" $I \
	's/\tif \(channel == 0\)\n\t\treturn;\n\n//'

M=rtw_mlme_ext.c
mutant "the chip's channel is forgotten without the channel lock" $M \
	's/\t_enter_critical_mutex_lock\(&adapter_to_dvobj\(padapter\)->setch_mutex, NULL\);\n(\tpHalData->current_channel = 0;\n)/$1/'
mutant "the lock is let go before the width is forgotten" $M \
	's/(\tpHalData->current_channel_bw = CHANNEL_WIDTH_MAX;\n)(\t_exit_critical_mutex\(&adapter_to_dvobj\(padapter\)->setch_mutex, NULL\);\n)/$2$1/'
mutant "the band is forgotten at the init" $M \
	's/(\tpHalData->current_channel_bw = CHANNEL_WIDTH_MAX;\n)/$1\tpHalData->current_band_type = BAND_MAX;\n/'

rm -rf "$tmp"
mv_summary
