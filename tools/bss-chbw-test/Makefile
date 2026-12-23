# SPDX-License-Identifier: GPL-2.0
#
# The channel, width and secondary-channel side of a BSS come from its
# beacon's elements: rtw_ies_get_chbw() (core/rtw_ieee80211.c) reads them for
# the join, for the beacon checks of the BSS joined, and for an AP's own
# beacon; rtw_check_for_vht20() (core/rtw_vht.c) drops an AP beacon's 80 MHz
# when its HT part is 20 MHz. A width over 20 MHz with no side has no center
# channel: the tune warns and is given a center of 0 (core/rtw_rf.c).
#
#   make check          every combination of the DS element, the HT
#                       capability width bit, the HT operation element
#                       (absent, short, its primary channel, width bit and
#                       four side values) and the VHT operation width, for
#                       each ht/vht request: 40 MHz only with a side, 80 MHz
#                       only on top of such a 40, every other answer the same
#                       as the function had before (base_chbw.c); the AP's
#                       beacon rewrite still drops 80 MHz over an HT 20 MHz;
#                       under ASan and UBSan
#   make mutants        break the functions one way at a time in a scratch
#                       copy; every such build must fail the tests
#
# The functions are cut out of their source files whole, not copied.
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
HOST ?= ../rx-parser-test

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC) -iquote $(HOST) -iquote .
OUT := bss_chbw_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

# the kernel builds without -Wsign-compare (ie_len is an int, the element
# getter's length a sint)
$(OUT): main.c base_chbw.c chbw_host.h chbw_cut.h $(INC)/rtw_rx_ie.h $(HOST)/rxparse_host.h
	$(CC) $(CFLAGS) -Wno-sign-compare -o $@ main.c

# The macros that read the fields, the values they are compared with, and the
# four functions, cut out of their files. Each name must be found once.
MACROS := BIT_LEN_MASK_8 BIT_OFFSET_LEN_MASK_8 LE_P1BYTE_TO_HOST_1BYTE WriteLE1Byte \
	LE_BITS_TO_1BYTE LE_BITS_CLEARED_TO_1BYTE SET_BITS_TO_LE_1BYTE \
	GET_HT_CAP_ELE_CHL_WIDTH GET_HT_OP_ELE_PRI_CHL GET_HT_OP_ELE_2ND_CHL_OFFSET \
	GET_HT_OP_ELE_STA_CHL_WIDTH SET_VHT_OPERATION_ELE_CHL_WIDTH \
	SET_VHT_OPERATION_ELE_CHL_CENTER_FREQ1 SET_VHT_OPERATION_ELE_CHL_CENTER_FREQ2 \
	GET_VHT_OPERATION_ELE_CHL_WIDTH HAL_PRIME_CHNL_OFFSET_DONT_CARE \
	HAL_PRIME_CHNL_OFFSET_LOWER HAL_PRIME_CHNL_OFFSET_UPPER _DSSET_IE_
MACRO_HDRS := $(INC)/basic_types.h $(INC)/rtw_ht.h $(INC)/rtw_vht.h $(INC)/rtw_rf.h $(INC)/wifi.h

chbw_cut.h: $(MACRO_HDRS) $(INC)/ieee80211.h $(INC)/cmn_info/rtw_sta_info.h $(CORE)/rtw_ieee80211.c $(CORE)/rtw_vht.c
	@rm -f $@
	@for m in $(MACROS); do \
		awk -v m="$$m" '$$1 == "#define" && ($$2 == m || index($$2, m "(") == 1) { p = 1; n++ } \
			p { print } p && !/\\$$/ { p = 0 } END { exit n != 1 }' $(MACRO_HDRS) >> $@ || \
			{ echo "chbw_cut.h: #define $$m not found once in $(MACRO_HDRS)"; rm -f $@; exit 1; }; \
	done
	@awk '/^enum channel_width \{/ { p = 1 } p { print } p && /^\};/ { exit }' $(INC)/cmn_info/rtw_sta_info.h >> $@
	@awk '/^enum secondary_ch_offset \{/ { p = 1 } p { print } p && /^\};/ { exit }' $(INC)/ieee80211.h >> $@
	@printf 'enum {\n' >> $@
	@grep -E '^[[:space:]]+(EID_HTCapability|EID_HTInfo|EID_VHTOperation)[[:space:]]*=[[:space:]]*[0-9]+,' $(INC)/wifi.h >> $@
	@printf '};\n' >> $@
	@awk '/^u8 \*rtw_get_ie\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_ieee80211.c >> $@
	@awk '/^void rtw_ies_get_chbw\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_ieee80211.c >> $@
	@awk '/^void rtw_bss_get_chbw\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_ieee80211.c >> $@
	@awk '/^void rtw_check_for_vht20\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_vht.c >> $@
	@n=$$(grep -c -E '^enum (channel_width|secondary_ch_offset) \{|EID_(HTCapability|HTInfo|VHTOperation)[[:space:]]*=|^u8 \*rtw_get_ie\(|^void rtw_(ies_get_chbw|bss_get_chbw|check_for_vht20)\(' $@); \
		[ "$$n" = 9 ] || { echo "chbw_cut.h: $$n of the 2 enums, 3 element ids and 4 functions found"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) chbw_cut.h *.dSYM mutant.*
