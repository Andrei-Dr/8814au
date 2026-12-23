# SPDX-License-Identifier: GPL-2.0
#
# User-space test of how the 8814A is retuned: the RF before the baseband
# when the band changes, and the receiver re-arm that ends every retune. It
# compiles the header the module itself is built from (../../include), not a
# copy, and the functions of the module that hold the order, cut out of
# hal/rtl8814a/rtl8814a_phycfg.c whole, with the lines of the chip's init
# that bring the baseband up and set the first channel
# (hal/rtl8814a/usb/usb_halinit.c).
#
#   make check          every band change and move inside a band, the special
#                       cases, the gain rule over its field, under ASan and UBSan
#   make mutants        break the header and the module's functions one way at
#                       a time in a scratch copy; every one must fail
#
CC ?= cc
INC ?= ../../include
HAL ?= ../../hal
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := rx_rearm_test
SRC := $(HAL)/rtl8814a/rtl8814a_phycfg.c
DIG := $(HAL)/phydm/phydm_dig.c
INIT := $(HAL)/rtl8814a/usb/usb_halinit.c
OPS := $(HAL)/rtl8814a/rtl8814a_hal_init.c
MLME := $(CORE)/rtw_mlme_ext.c

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h extract.h $(INC)/rtw_rx_rearm.h
	$(CC) $(CFLAGS) -o $@ main.c

# The module's functions, cut out whole, in the order of the source file. The
# three in the vendor's style have their return type on the line above the
# name, so it is written here. The registers of shim.h are checked against
# the headers that define them.
extract.h: $(SRC) $(DIG) $(INIT) $(OPS) $(MLME) shim.h $(INC)/Hal8814PhyReg.h $(INC)/rtl8814a_spec.h $(INC)/rtw_rf.h
	@for c in 'rA_IGI_Jaguar[[:space:]]+0xc50' 'rB_IGI_Jaguar[[:space:]]+0xe50' 'rC_IGI_Jaguar2[[:space:]]+0x1850' \
		'rD_IGI_Jaguar2[[:space:]]+0x1A50' 'RF_CHNLBW_Jaguar[[:space:]]+0x18'; do \
		grep -Eq "^#define[[:space:]]+$$c([[:space:]]|$$)" $(INC)/Hal8814PhyReg.h || \
			{ echo "shim.h: $$c differs from Hal8814PhyReg.h"; exit 1; }; done
	@grep -Eq '^#define[[:space:]]+REG_CCK_CHECK_8814A[[:space:]]+0x0454([[:space:]]|$$)' $(INC)/rtl8814a_spec.h || \
		{ echo "shim.h: REG_CCK_CHECK_8814A differs from rtl8814a_spec.h"; exit 1; }
	@for c in 'BAND_ON_2_4G = 0,' 'BAND_ON_5G = 1,' 'BAND_ON_BOTH = 2,' 'BAND_MAX = 3,'; do \
		grep -Eq "^[[:space:]]+$$c$$" $(INC)/rtw_rf.h || { echo "shim.h: $$c differs from rtw_rf.h"; exit 1; }; done
	@# The band the driver names: the module's band switch names the band it moves the baseband to (the shim does
	@# the same). After the chip's init, init_hw_mlme_ext() forgets the channel and the width, keeps the band
	@# and then sets the MLME's channel, which init_mlme_ext_priv_value() took from rtw_channel: the start
	@# test_band_after_init() models, in that order.
	@awk '/^PHY_SwitchWirelessBand8814A\($$/ { p = 1 } p && /^\tpHalData->current_band_type = \(BAND_TYPE\)Band;$$/ { n++ } \
	     p && /^}/ { exit } END { exit n != 1 }' $(SRC) || \
		{ echo "rtl8814a_phycfg.c: PHY_SwitchWirelessBand8814A() no longer names the band as shim.h does"; exit 1; }
	@awk '/^int init_hw_mlme_ext\(/ { p = 1 } \
	     p && s == 0 && /^\tpHalData->current_channel = 0;$$/ { s = 1 } \
	     p && s == 1 && /^\tpHalData->current_channel_bw = CHANNEL_WIDTH_MAX;$$/ { s = 2 } \
	     p && /current_band_type/ { b = 1 } \
	     p && s == 2 && /^\tset_channel_bwmode\(padapter, pmlmeext->cur_channel, / { s = 3 } \
	     p && /^}/ { exit } END { exit s != 3 || b }' $(MLME) || \
		{ echo "rtw_mlme_ext.c: init_hw_mlme_ext() no longer forgets the channel and the width, keeps the band and sets the MLME's channel, in that order: the start of test_band_after_init()"; exit 1; }
	@awk '/^static void init_mlme_ext_priv_value\(/ { p = 1 } \
	     p && /^\tpmlmeext->cur_channel = padapter->registrypriv\.channel;$$/ { n++ } \
	     p && /^}/ { exit } END { exit n != 1 }' $(MLME) || \
		{ echo "rtw_mlme_ext.c: the MLME's first channel is no longer rtw_channel: the channel test_band_after_init() sets"; exit 1; }
	awk '/^static u8 phy_bb_band_8814a\(/ || /^static u8 phy_ch_band_8814a\(/ || \
	     /^static void phy_rf_set_channel_8814a\(/ || /^static void phy_rx_rearm_8814a\(/ { p = 1 } \
	     /^phy_SwBand8814A\($$/ { print "static BOOLEAN"; p = 1 } \
	     /^phy_SwChnl8814A\($$/ || /^phy_SwChnlAndSetBwMode8814A\($$/ || \
	     /^PHY_HandleSwChnlAndSetBW8814A\($$/ || /^PHY_SetSwChnlBWMode8814\($$/ { print "static void"; p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(SRC) > $@
	awk '/^void phydm_write_dig_reg\(/ { print "static"; p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(DIG) >> $@
	@# The chip's init: its lines from the baseband's configuration to the first channel set, as a function.
	@# rtw_hal_set_chnl_bw() there is the HAL's entry; its handler must be the function this test compiles.
	@grep -Eq '^[[:space:]]*pHalFunc->set_chnl_bw_handler = &PHY_SetSwChnlBWMode8814;$$' $(OPS) || \
		{ echo "rtl8814a_hal_init.c: the channel handler of the 8814A is not PHY_SetSwChnlBWMode8814()"; rm -f $@; exit 1; }
	@# The wrapper adds nothing the shim leaves out: it hands its five arguments to the handler as they are, and the
	@# chip's channel code reads none of the center channels the wrapper stores (cch_20, cch_40, cch_80).
	@grep -Eq '^[[:space:]]+padapter->hal_func\.set_chnl_bw_handler\(padapter, channel, Bandwidth, Offset40, Offset80\);$$' $(HAL)/hal_intf.c || \
		{ echo "hal_intf.c: rtw_hal_set_chnl_bw() no longer hands its arguments to the handler as they are: the shim of this test is not the HAL's entry"; rm -f $@; exit 1; }
	@if grep -Eq 'cch_(20|40|80)' $(SRC) $(OPS); then \
		echo "the chip's channel code reads a center channel rtw_hal_set_chnl_bw() stores, which the shim of this test does not set"; rm -f $@; exit 1; fi
	@awk 'BEGIN { print "static void init_band_and_channel(PADAPTER Adapter)"; print "{" } \
	     /^\tPHY_ConfigBB_8814A\(Adapter\);$$/ { p = 1; a++; next } \
	     p && /^\tHAL_INIT_PROFILE_TAG\(HAL_INIT_STAGES_TURN_ON_BLOCK\);$$/ { p = 0; b++ } \
	     p { print; if (/rtw_hal_set_chnl_bw\(Adapter, Adapter->registrypriv\.channel,$$/) c++ } \
	     END { print "}"; print ""; \
	           if (a == 1 && b == 1 && c != 1) \
	               print "usb_halinit.c: the first channel set of the init is not rtw_hal_set_chnl_bw() on rtw_channel (registrypriv.channel), once: " c + 0 > "/dev/stderr"; \
	           exit !(a == 1 && b == 1 && c == 1) }' $(INIT) >> $@ || \
		{ echo "usb_halinit.c: the lines of the init between the baseband's configuration and the first channel set were not found once"; rm -f $@; exit 1; }
	@# The gain control's record of the initial gain has five writers in phydm_dig.c. phydm_write_dig_reg() is
	@# compiled into the test. phydm_dig() refreshes the record from the register on every tick while the gain
	@# control stands still (no support, paused, a scan): a rule on the text, here. The other three need no lock:
	@# odm_write_dig() moves the record twice ahead of the register write that follows in the same call, under
	@# the lock, and phydm_dig_init() runs in the thread that brings the chip up, before any other.
	@awk '/^void phydm_dig\(/ { p = 1 } \
	     p && /^\tif \(phydm_dig_abort\(dm\)\) \{$$/ { a = NR } \
	     a && !l && /^\t\trtw_hal_igi_lock\(dm->adapter\);$$/ { l = NR } \
	     a && !r && /^\t\tdig_t->cur_ig_value = phydm_get_igi\(dm, BB_PATH_A\);$$/ { r = NR } \
	     a && !u && /^\t\trtw_hal_igi_unlock\(dm->adapter\);$$/ { u = NR } \
	     a && !t && /^\t\treturn;$$/ { t = NR } \
	     p && /^}/ { exit } \
	     END { exit !(a && l > a && r > l && u > r && t > u && t <= a + 9) }' $(DIG) || \
		{ echo "phydm_dig.c: phydm_dig() must refresh the gain control's record under rtw_hal_igi_lock() while it stands still"; rm -f $@; exit 1; }
	@[ "$$(grep -Ec 'dig_t->cur_ig_value[[:space:]]*=[^=]' $(DIG))" = 5 ] || \
		{ echo "phydm_dig.c: the gain control's record has a writer this test does not know (5 known)"; rm -f $@; exit 1; }
	@for f in 'static u8 phy_bb_band_8814a' 'static u8 phy_ch_band_8814a' 'static void phy_rf_set_channel_8814a' \
		'static void phy_rx_rearm_8814a' 'phy_SwBand8814A\($$' 'phy_SwChnl8814A\($$' 'phy_SwChnlAndSetBwMode8814A\($$' \
		'PHY_HandleSwChnlAndSetBW8814A\($$' 'PHY_SetSwChnlBWMode8814\($$' 'void phydm_write_dig_reg\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract.h: '$$f' not found once in $(SRC) and $(DIG)"; rm -f $@; exit 1; }; done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h *.dSYM mutant.*
