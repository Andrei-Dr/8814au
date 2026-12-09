# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the TX power index of a channel the chip's tables have
# no row for: channel 0, which the chip is on between its init and its first
# channel (init_hw_mlme_ext() forgets the channel), or a channel outside the
# tables. It compiles phy_GetChnlIndex() and phy_get_pg_txpwr_idx(), cut out
# of hal/hal_com_phycfg.c whole, and HAL_IsLegalChannel() of hal/hal_com.c,
# with the rate enum, the channel tables and their sizes taken from the
# module's own headers and source, under ASan and UBSan (array bounds): no
# index past a row, and a channel without a row gets no power.
#
# The source checks hold the writers of the indexes to the same rule:
# rtw_hal_set_tx_power_level() writes nothing for channel 0, and
# init_hw_mlme_ext() forgets the channel, the width and the band in one step
# under setch_mutex, so that a writer that holds it sees the three of one
# state.
#
#   make check          the test and the source checks
#   make mutants        break the module's functions one way at a time in a
#                       scratch copy; every one must fail
#
CC ?= cc
INC ?= ../../include
HAL ?= ../../hal
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN)
OUT := txpwr_ch_test
PHY := $(HAL)/hal_com_phycfg.c
COM := $(HAL)/hal_com.c
INTF := $(HAL)/hal_intf.c
RF := $(CORE)/rtw_rf.c
MLME := $(CORE)/rtw_mlme_ext.c
STA := $(INC)/cmn_info/rtw_sta_info.h

.PHONY: check srccheck mutants clean

check: $(OUT) srccheck
	./$(OUT)

$(OUT): main.c shim.h consts.h extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# The constants of the module: the rate enum and the CCK test, the sizes of
# the channel tables, the TX-count enum, the width and path enums.
consts.h: $(INC)/ieee80211.h $(INC)/rtw_rf.h $(INC)/hal_com_phycfg.h $(STA)
	@{ awk '/^enum MGN_RATE \{$$/ { p = 1 } p { print } p && /^\};$$/ { exit }' $(INC)/ieee80211.h; \
	   grep -E '^#define IS_CCK_RATE\(_rate\)' $(INC)/ieee80211.h; \
	   grep -E '^#define[[:space:]]+CENTER_CH_(2G|5G_20M|5G_40M|5G_80M|5G_ALL)_NUM[[:space:]]' $(INC)/rtw_rf.h; \
	   awk '/^typedef enum _RF_TX_NUM \{$$/ { p = 1 } p { print } p && /^\} RF_TX_NUM;$$/ { exit }' $(INC)/hal_com_phycfg.h; \
	   awk '/^enum channel_width \{$$/ || /^enum rf_path \{$$/ { p = 1 } p { print } p && /^\};$$/ { p = 0 }' $(STA); \
	} >$@.tmp
	@for w in 'enum MGN_RATE' IS_CCK_RATE CENTER_CH_2G_NUM CENTER_CH_5G_ALL_NUM CENTER_CH_5G_80M_NUM RF_4TX CHANNEL_WIDTH_80 RF_PATH_D; do \
		grep -q "$$w" $@.tmp || { echo "consts.h: $$w not found in the module's headers"; rm -f $@.tmp; exit 1; }; done
	@mv $@.tmp $@

# The module's tables and functions, cut out whole; the HAL data fields the
# shim declares are checked against hal_data.h.
extract.h: $(PHY) $(COM) $(RF) shim.h $(INC)/hal_data.h
	@for f in 'u8	Index24G_CCK_Base\[MAX_RF_PATH\]\[CENTER_CH_2G_NUM\];' 'u8	Index24G_BW40_Base\[MAX_RF_PATH\]\[CENTER_CH_2G_NUM\];' \
		's8	CCK_24G_Diff\[MAX_RF_PATH\]\[MAX_TX_COUNT\];' 's8	OFDM_24G_Diff\[MAX_RF_PATH\]\[MAX_TX_COUNT\];' \
		's8	BW20_24G_Diff\[MAX_RF_PATH\]\[MAX_TX_COUNT\];' 's8	BW40_24G_Diff\[MAX_RF_PATH\]\[MAX_TX_COUNT\];' \
		'u8	Index5G_BW40_Base\[MAX_RF_PATH\]\[CENTER_CH_5G_ALL_NUM\];' 'u8	Index5G_BW80_Base\[MAX_RF_PATH\]\[CENTER_CH_5G_80M_NUM\];' \
		's8	OFDM_5G_Diff\[MAX_RF_PATH\]\[MAX_TX_COUNT\];' 's8	BW20_5G_Diff\[MAX_RF_PATH\]\[MAX_TX_COUNT\];' \
		's8	BW40_5G_Diff\[MAX_RF_PATH\]\[MAX_TX_COUNT\];' 's8	BW80_5G_Diff\[MAX_RF_PATH\]\[MAX_TX_COUNT\];'; do \
		grep -q "^	$$f$$" $(INC)/hal_data.h || { echo "shim.h: a field differs from hal_data.h: $$f"; exit 1; }; \
		grep -q "^	$$f$$" shim.h || { echo "shim.h: a field of hal_data.h is missing: $$f"; exit 1; }; done
	@{ awk '/^u8 center_ch_5g_all\[CENTER_CH_5G_ALL_NUM\] = \{$$/ || /^u8 center_ch_5g_80m\[CENTER_CH_5G_80M_NUM\] = \{$$/ { p = 1 } \
		p { print } p && /^\};$$/ { p = 0 }' $(RF); \
	   awk '/^HAL_IsLegalChannel\($$/ { print prev; p = 1 } p { print } p && /^}/ { exit } { prev = $$0 }' $(COM); \
	   awk '/^phy_GetChnlIndex\($$/ { print prev; p = 1 } p { print } p && /^}/ { exit } { prev = $$0 }' $(PHY); \
	   awk '/^u8 phy_get_pg_txpwr_idx\($$/ { p = 1 } p { print } p && /^}/ { exit }' $(PHY); \
	} >$@.tmp
	@for w in 'center_ch_5g_all\[' 'center_ch_5g_80m\[' '^HAL_IsLegalChannel\(' '^phy_GetChnlIndex\(' '^u8 phy_get_pg_txpwr_idx\('; do \
		grep -Eq "$$w" $@.tmp || { echo "extract.h: $$w not found in the module's source"; rm -f $@.tmp; exit 1; }; done
	@mv $@.tmp $@

# The writers of the indexes: nothing for channel 0, and the channel
# forgotten in one step under the lock every writer holds.
srccheck:
	@awk '/^void rtw_hal_set_tx_power_level\(_adapter \*adapter, u8 channel\)$$/ { p = 1; next } \
	     p && !s && /^\tif \(channel == 0\)$$/ { s = NR } \
	     p && s && NR == s + 1 && /^\t\treturn;$$/ { r = NR } \
	     p && /adapter->hal_func\.set_tx_power_level_handler\(adapter, channel\);/ { h = NR } \
	     p && /^}/ { exit } END { exit !(s && r && h > r) }' $(INTF) || \
		{ echo "hal_intf.c: rtw_hal_set_tx_power_level() must return before it writes anything for channel 0 (the chip has no channel yet)"; exit 1; }
	@awk '/^int init_hw_mlme_ext\(/ { p = 1 } \
	     p && /^\t_enter_critical_mutex_lock\(&adapter_to_dvobj\(padapter\)->setch_mutex, NULL\);$$/ { l = NR; nl++ } \
	     p && /^\tpHalData->current_channel = 0;$$/ { c = NR } \
	     p && /^\tpHalData->current_channel_bw = CHANNEL_WIDTH_MAX;$$/ { w = NR } \
	     p && /^\tpHalData->current_band_type = (BAND_MAX|BAND_ON_2_4G);$$/ { b = NR } \
	     p && /^\t_exit_critical_mutex\(&adapter_to_dvobj\(padapter\)->setch_mutex, NULL\);$$/ { u = NR; nu++ } \
	     p && /^\tset_channel_bwmode\(padapter, / { s = NR } \
	     p && /^}/ { exit } END { exit !(nl == 1 && nu == 1 && l && c > l && w > c && b > w && u > b && s > u) }' $(MLME) || \
		{ echo "rtw_mlme_ext.c: init_hw_mlme_ext() must forget the channel, the width and the band under setch_mutex, in one step, before its first channel set"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) consts.h extract.h *.tmp *.dSYM mutant.tmp
