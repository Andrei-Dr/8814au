#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Cut what the test compiles out of the driver's own source: the width enum,
# the operating mode field getters and the bit macros under them, the 5 GHz
# width setting of the registry, and rtw_vht_nss_to_mcsmap(),
# rtw_vht_mcs_map_to_bitmap() and rtw_process_vht_op_mode_notify(). Each
# piece must be found once; anything missing is an error, not a smaller test.
#
#   extract.sh INC CORE > vht_extract.h
set -u
INC=$1 CORE=$2
export LC_ALL=C
fail=0

# a block from the line that starts with $1 to the first line that is $2
block() {
	B="$1" E="$2" awk 'index($0, ENVIRON["B"]) == 1 { p = 1 } p { print } p && $0 == ENVIRON["E"] { exit }' "$3"
}
# a #define, its continuation lines too
define() {
	N="$1" awk '$1 == "#define" && index($2, ENVIRON["N"] "(") == 1 { p = 1 } p { print; if ($0 !~ /\\$/) exit }' "$2"
}
# a function: from its first line (not a prototype) to the closing brace
func() {
	F="$1" awk 'index($0, ENVIRON["F"]) == 1 && !/;$/ { p = 1 } p { print } p && /^}/ { exit }' "$2"
}
piece() {
	out=$("$@")
	if [ -z "$out" ]; then
		echo "extract.sh: not found: $2" >&2
		fail=1
	fi
	printf '%s\n' "$out"
}

piece block 'enum channel_width {' '};' "$INC/cmn_info/rtw_sta_info.h"
piece define BIT_LEN_MASK_8 "$INC/basic_types.h"
piece define LE_P1BYTE_TO_HOST_1BYTE "$INC/basic_types.h"
piece define LE_BITS_TO_1BYTE "$INC/basic_types.h"
piece define GET_VHT_OPERATING_MODE_FIELD_CHNL_WIDTH "$INC/rtw_vht.h"
piece define GET_VHT_OPERATING_MODE_FIELD_RX_NSS "$INC/rtw_vht.h"
piece define BW_MODE_5G "$INC/drv_types.h"
# the first one is the build with HT, the one the driver ships
piece define REGSTY_BW_5G "$INC/drv_types.h"
piece define REGSTY_IS_BW_5G_SUPPORT "$INC/drv_types.h"
piece define rtw_min "$INC/osdep_service.h"
piece func 'void rtw_vht_nss_to_mcsmap(' "$CORE/rtw_vht.c"
piece func "$(printf 'u64\trtw_vht_mcs_map_to_bitmap(')" "$CORE/rtw_vht.c"
piece func 'void rtw_process_vht_op_mode_notify(' "$CORE/rtw_vht.c"
# the highest-rate field of the capability element, with the rates it reads
piece block 'enum MGN_RATE {' '};' "$INC/ieee80211.h"
piece block 'const u16 VHT_MCS_DATA_RATE[3][2][30] = {' '};' "$CORE/rtw_vht.c"
piece func "$(printf 'u8\trtw_get_vht_highest_rate(')" "$CORE/rtw_vht.c"
piece func "$(printf 'u16\trtw_vht_mcs_to_data_rate(')" "$CORE/rtw_vht.c"
piece func 'static u16 rtw_vht_cap_highest_rate(' "$CORE/rtw_vht.c"
exit $fail
