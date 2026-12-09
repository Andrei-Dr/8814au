# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the HAL's record of the band (current_band_type) across
# the chip's init, the MLME's init that follows it and a later init of the
# same adapter (a resume, an IPS leave). It compiles the functions of the
# module that write and read the record, cut out of its sources whole, not
# copies: the MLME's init (core/rtw_mlme_ext.c), the band switch and the
# transmit swing it sets (hal/rtl8814a/rtl8814a_phycfg.c), the TX power level
# of a path (hal/hal_com_phycfg.c), and the lines of the chip's init that
# bring the baseband up and set the first channel
# (hal/rtl8814a/usb/usb_halinit.c).
#
#   make check          on 2.4 GHz and 5 GHz first channels, with every
#                       relation of the two bands' swing values: after each
#                       init the record is the band the chip is on, the base
#                       index of the TX power tracking is the one a fresh
#                       load takes for that band, and a channel change on
#                       2.4 GHz writes the CCK TX power; under ASan and UBSan
#   make mutants        break the record's writers and readers one way at a
#                       time in a scratch copy; every one must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
HAL ?= ../../hal
OSDEP ?= ../../os_dep
PTCE ?= $(HAL)/phydm/halrf/halrf_powertracking_ce.c

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := band_record_test
MLME := $(CORE)/rtw_mlme_ext.c
PHY := $(HAL)/rtl8814a/rtl8814a_phycfg.c
COM := $(HAL)/hal_com_phycfg.c
INIT := $(HAL)/rtl8814a/usb/usb_halinit.c

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)
	@# Every writer of the record in the module: the band switch, once, and the band check of a channel set
	@# when the baseband does not move (phy_SwBand8814A()), once, both in rtl8814a_phycfg.c (hal_mcc.c is CONFIG_MCC_MODE, not
	@# built for the 8814A). A record of "no band" is wrong for each of its readers.
	@w=$$(grep -rlE 'current_band_type[[:space:]]*=[^=]' $(CORE) $(HAL) $(OSDEP) | grep -v '/hal_mcc\.c$$' | tr '\n' ' '); \
	 [ "$$w" = "$(PHY) " ] && [ "$$(grep -cE 'current_band_type[[:space:]]*=[^=]' $(PHY))" = 2 ] && \
	 awk '/^[A-Za-z].*\($$/ || /^[A-Za-z].*\([^;]*$$/ { fn = $$0 } /current_band_type[[:space:]]*=[^=]/ { if (fn ~ /^PHY_SwitchWirelessBand8814A\(/) a++; else if (fn ~ /phy_SwBand8814A\(/) b++; else x++ } \
	     END { exit !(a == 1 && b == 1 && !x) }' $(PHY) || \
		{ echo "the HAL's record of the band has a writer other than the band switch: $$w"; exit 1; }

$(OUT): main.c shim.h extract.h
	$(CC) $(CFLAGS) -o $@ main.c

extract.h: $(MLME) $(PHY) $(COM) $(INIT) $(PTCE) shim.h $(INC)/rtl8814a_spec.h $(INC)/Hal8812PhyReg.h
	@grep -Eq '^#define[[:space:]]+REG_CCK_CHECK_8814A[[:space:]]+0x0454([[:space:]]|$$)' $(INC)/rtl8814a_spec.h && \
	 grep -Eq '^#define[[:space:]]+REG_SYS_CFG3_8814A[[:space:]]+0x1000([[:space:]]|$$)' $(INC)/rtl8814a_spec.h && \
	 grep -Eq '^#define[[:space:]]+rA_TxScale_Jaguar[[:space:]]+0xc1c([[:space:]]|$$)' $(INC)/Hal8812PhyReg.h || \
		{ echo "shim.h: a register differs from the module's headers"; exit 1; }
	@# The model of the power tracking's init in main.c: the base index is taken from the swing
	@# register of path A (0xc1c[31:21], what the band switch writes) once, and kept by every later init.
	@# (get_swing_index() reads 0xc1c when RTL8812A_SUPPORT is 0, as for this module.)
	@awk '/^u8 get_swing_index\(/ { g = 1 } \
	     g && /^\t\tbb_swing = odm_get_bb_reg\(dm, R_0xc1c, 0xFFE00000\);$$/ { r++ } \
	     g && /^}/ { g = 0 } \
	     /^void odm_txpowertracking_thermal_meter_init\(/ { p = 1 } \
	     p && /^\tu8 swing_idx = get_swing_index\(dm\);$$/ { i++ } \
	     p && /^\tif \(!cali_info->default_bb_swing_index_flag\) \{$$/ { f++ } \
	     p && /^\t\t\t\tcali_info->default_ofdm_index = swing_idx;$$/ { s++ } \
	     p && /^\t\tcali_info->default_bb_swing_index_flag = true;$$/ { t++ } \
	     p && /^}/ { exit } \
	     END { exit !(r == 1 && i == 1 && f == 1 && s == 2 && t == 1) }' $(PTCE) || \
		{ echo "halrf_powertracking_ce.c: the power tracking no longer takes its base index once from 0xc1c as main.c models it"; exit 1; }
	@[ "$$(grep -c 'default_bb_swing_index_flag = ' $(PTCE))" = 1 ] || \
		{ echo "halrf_powertracking_ce.c: the flag that keeps the base index has a writer main.c does not model"; exit 1; }
	awk '/^int init_hw_mlme_ext\(_adapter \*padapter\)$$/ { print "static"; p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(MLME) > $@
	awk '/^static u8 phy_bb_band_8814a\(/ || /^static u8 phy_ch_band_8814a\(/ { p = 1 } \
	     /^phy_SwBand8814A\($$/ { print "static BOOLEAN"; p = 1 } \
	     /^phy_SetBBSwingByBand_8814A\($$/ { print "static void"; p = 1 } \
	     /^PHY_SwitchWirelessBand8814A\($$/ { print "static s32"; p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(PHY) >> $@
	awk '/^phy_set_tx_power_index_by_rate_section\($$/ || /^phy_set_tx_power_level_by_path\($$/ { print "static void"; p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(COM) >> $@
	@# The chip's init: its lines from the baseband's configuration to the first channel set, as a function.
	@awk 'BEGIN { print "static void init_band_and_channel(PADAPTER Adapter)"; print "{" } \
	     /^\tPHY_ConfigBB_8814A\(Adapter\);$$/ { p = 1; a++; next } \
	     p && /^\tHAL_INIT_PROFILE_TAG\(HAL_INIT_STAGES_TURN_ON_BLOCK\);$$/ { p = 0; b++ } \
	     p { print } \
	     END { print "}"; print ""; exit !(a == 1 && b == 1) }' $(INIT) >> $@ || \
		{ echo "usb_halinit.c: the lines of the init between the baseband's configuration and the first channel set were not found once"; rm -f $@; exit 1; }
	@for f in 'int init_hw_mlme_ext\(' 'static u8 phy_bb_band_8814a\(' 'static u8 phy_ch_band_8814a\(' 'phy_SwBand8814A\($$' \
		'phy_SetBBSwingByBand_8814A\($$' 'PHY_SwitchWirelessBand8814A\($$' 'phy_set_tx_power_index_by_rate_section\($$' \
		'phy_set_tx_power_level_by_path\($$' 'static void init_band_and_channel\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract.h: '$$f' not found once in the sources"; rm -f $@; exit 1; }; done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h *.dSYM mutant.tmp
