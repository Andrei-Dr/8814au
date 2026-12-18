# SPDX-License-Identifier: GPL-2.0
#
# Host test of the TX power limits the 8814A's tables give, as the module
# loads them (phy_set_tx_power_limit() and rtw_txpwr_lmt_add() for each row,
# then phy_txpwr_lmt_post_hdl()) and looks them up
# (phy_get_txpwr_lmt_abs()), cut out of the module's source into extract.h,
# with every table of hal/phydm/halrf/rtl8814a/halhwimg8814a_rf.c in
# tables.h. Built under ASan and UBSan (array bounds).
#
#   make check     build and run the test
#   make mutants   break the rules one at a time and require the test to fail
CC ?= cc
INC ?= ../../include
HAL ?= ../../hal
CORE ?= ../../core
TBL ?= $(HAL)/phydm/halrf/rtl8814a/halhwimg8814a_rf.c
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-sign-compare -Wno-unused-parameter -Wno-unused-variable -Wno-pointer-sign
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN)
OUT := txpwr_lmt_test

PHY := $(HAL)/hal_com_phycfg.c
COM := $(HAL)/hal_com.c
RF := $(CORE)/rtw_rf.c
STA := $(INC)/cmn_info/rtw_sta_info.h

PHY_FNS := phy_GetChannelIndexOfTxPowerLimit phy_txpwr_ww_lmt_value phy_get_txpwr_lmt_abs \
	phy_txpwr_lmt_cck_ofdm_mt_chk phy_txpwr_lmt_cross_ref_ht_vht phy_txpwr_lmt_2g_vht_from_ht \
	phy_txpwr_lmt_post_hdl GetS1ByteIntegerFromStringInDecimal phy_set_tx_power_limit
COM_FNS := eqNByte GetU1ByteIntegerFromStringInDecimal
RF_FNS := rtw_txpwr_lmt_add_with_nlen rtw_txpwr_lmt_add _rtw_txpwr_lmt_get_by_name

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h consts.h extract.h tables.h
	$(CC) $(CFLAGS) -o $@ main.c

consts.h: $(INC)/rtw_rf.h $(INC)/hal_data.h $(INC)/hal_com_phycfg.h $(INC)/hal_pg.h $(INC)/drv_types.h $(STA) $(RF)
	@{ grep -E '^#define[[:space:]]+CENTER_CH_(2G|5G_20M|5G_40M|5G_80M|5G_ALL)_NUM[[:space:]]' $(INC)/rtw_rf.h; \
	   grep -E '^#define[[:space:]]+MAX_TX_COUNT[[:space:]]' $(INC)/hal_pg.h; \
	   grep -E '^#define[[:space:]]+MAX_(2_4G|5G)_BANDWIDTH_NUM[[:space:]]' $(INC)/hal_data.h; \
	   grep -E '^#define[[:space:]]+TXPWR_LMT_RS_' $(INC)/hal_data.h; \
	   awk '/^typedef enum _BAND_TYPE \{$$/ || /^typedef enum _REGULATION_TXPWR_LMT \{$$/ { p = 1 } p { print } p && /^\}/ { p = 0 }' $(INC)/rtw_rf.h; \
	   awk '/^typedef enum _RF_TX_NUM \{$$/ { p = 1 } p { print } p && /^\} RF_TX_NUM;$$/ { exit }' $(INC)/hal_com_phycfg.h; \
	   awk '/^enum channel_width \{$$/ { p = 1 } p { print } p && /^\};$$/ { exit }' $(STA); \
	   awk '/^struct txpwr_lmt_ent \{$$/ { p = 1 } p { print } p && /^\};$$/ { exit }' $(INC)/hal_data.h; \
	   awk '/^u8 center_ch_5g_all\[CENTER_CH_5G_ALL_NUM\] = \{$$/ { p = 1 } p { print } p && /^\};$$/ { exit }' $(RF); \
	} >$@.tmp
	@for w in CENTER_CH_2G_NUM CENTER_CH_5G_ALL_NUM 'define[[:space:]]+MAX_TX_COUNT[[:space:]]+4' MAX_2_4G_BANDWIDTH_NUM \
		TXPWR_LMT_RS_VHT TXPWR_LMT_RS_NUM_2G BAND_ON_5G TXPWR_LMT_WW RF_4TX CHANNEL_WIDTH_80 \
		'struct txpwr_lmt_ent \{' 'center_ch_5g_all\['; do \
		grep -Eq "$$w" $@.tmp || { echo "consts.h: $$w not found in the module's source"; rm -f $@.tmp; exit 1; }; done
	@for d in 'TXPWR_LMT_REF_VHT_FROM_HT[[:space:]]+BIT0' 'TXPWR_LMT_REF_HT_FROM_VHT[[:space:]]+BIT1' \
		'TXPWR_LMT_HAS_CCK_1T[[:space:]]+BIT0' 'TXPWR_LMT_HAS_OFDM_1T[[:space:]]+BIT4'; do \
		grep -Eq "^#define[[:space:]]+$$d$$" $(INC)/drv_types.h || { echo "shim.h: drv_types.h no longer has $$d"; rm -f $@.tmp; exit 1; }; done
	@mv $@.tmp $@

extract.h: $(PHY) $(COM) $(RF) fn.awk
	@{ awk -v names="$(COM_FNS)" -f fn.awk $(COM) && \
	   awk -v names="$(RF_FNS)" -f fn.awk $(RF) && \
	   awk -v names="$(PHY_FNS)" -f fn.awk $(PHY); } >$@.tmp || { rm -f $@.tmp; exit 1; }
	@mv $@.tmp $@

# every limit table of the 8814A, and a list of them
tables.h: $(TBL)
	@{ awk '/^const char \*array_mp_8814a_txpwr_lmt[a-z0-9_]*\[\] = \{$$/ { p = 1 } p { print } p && /^\};$$/ { p = 0 }' $(TBL); \
	   echo 'static const struct { const char *name; const char *const *rows; unsigned int n; } test_tables[] = {'; \
	   awk '/^const char \*array_mp_8814a_txpwr_lmt[a-z0-9_]*\[\] = \{$$/ { n = $$0; sub(/^const char \*/, "", n); sub(/\[\].*/, "", n); \
		printf "\t{ \"%s\", %s, sizeof(%s) / sizeof(%s[0]) },\n", n, n, n, n }' $(TBL); \
	   echo '};'; \
	} >$@.tmp
	@n=$$(grep -c '^	{ "array_mp_8814a_txpwr_lmt' $@.tmp); [ "$$n" -ge 13 ] || \
		{ echo "tables.h: $$n limit tables of the 8814A found, 13 expected"; rm -f $@.tmp; exit 1; }
	@mv $@.tmp $@

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) consts.h extract.h tables.h *.tmp *.dSYM mutant.*
