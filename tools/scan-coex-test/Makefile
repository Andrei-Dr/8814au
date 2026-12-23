# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a scan counts for a station's own 20/40 BSS
# coexistence report: collect_bss_info(), cut whole out of
# ../../core/rtw_mlme_ext.c, with the helpers it calls cut out of their own
# files (rtw_get_ie() of ../../core/rtw_ieee80211.c, the capability and
# beacon interval getters of ../../core/rtw_mlme.c, rtw_validate_value() and
# its rate table of ../../core/rtw_wlan_util.c), the interface states and
# check_fwstate() of ../../include/rtw_mlme.h, and the frame, element and BSS
# definitions of ../../include/wifi.h, ieee80211.h and wlan_bssdef.h. The
# test hands the function whole beacons on an interface in each role and
# checks the two counts and the BSS it fills in. CONFIG_P2P,
# CONFIG_RTW_80211K and CONFIG_ANTENNA_DIVERSITY are left out: their parts
# of the function read no beacon field the counts depend on. The place in the
# driver is also held by tools/source-rules-test/scan-intolerant.rules and
# ap-noht.rules.
#
#   make check          the cases, with ASan and UBSan
#   make mutants        break the counts' role test in a scratch copy of the
#                       driver's file in turn; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
HOST ?= ../rx-parser-test

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
# the kernel builds with -Wno-pointer-sign; the function hands rtw_get_ie() a
# sint length and its locals for the left-out options stay unused
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) -Wno-pointer-sign \
	-Wno-unused-variable -Wno-unused-but-set-variable $(SAN) -iquote $(INC) -iquote $(HOST)
OUT := scan_coex_test
TYPES := $(dir $(OUT))scan_types.h
FNS := $(dir $(OUT))scan_fns.h

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

# the definitions, each from its first line to its closing brace in column 0
$(TYPES): $(INC)/wifi.h $(INC)/ieee80211.h $(INC)/hal_com.h $(INC)/wlan_bssdef.h $(INC)/rtw_mlme.h
	grep -E '^#define[[:space:]]+(_(BEACON|PROBERSP|PROBEREQ)_IE_OFFSET_|_FIXED_IE_LENGTH_|_(SSID|SUPPORTEDRATES|EXT_SUPPORTEDRATES|DSSET|HT_CAPABILITY|HT_ADD_INFO)_IE_|cap_(ESS|IBSS)|get_frame_sub_type|get_addr2_ptr|GetAddr3Ptr)[[:space:](]' $(INC)/wifi.h > $@
	awk '/^enum WIFI_FRAME_(TYPE|SUBTYPE) \{/ || /^struct HT_(caps|info)_element \{/ { p = 1 } p { print } p && /^\}/ { p = 0 }' $(INC)/wifi.h >> $@
	awk '/^struct rtw_ieee80211_hdr_3addr \{/ { p = 1 } p { print } p && /^\}/ { exit }' $(INC)/ieee80211.h >> $@
	grep -E '^#define[[:space:]]+(WLAN_EID_MESH_(ID|CONFIG)|IEEE80211_(CCK|OFDM)_RATE_[0-9]+MB)[[:space:]]' $(INC)/ieee80211.h >> $@
	grep -E '^#define[[:space:]]+DESC_RATE11M[[:space:]]' $(INC)/hal_com.h >> $@
	awk '{ print } /^#define BSS_EX_TLV_IES_LEN\(/ { exit }' $(INC)/wlan_bssdef.h >> $@
	echo '#endif' >> $@
	grep -E '^#define (WIFI_[A-Z_]+_STATE)[[:space:]]' $(INC)/rtw_mlme.h >> $@
	grep -E '^#define (CHK_MLME_STATE|MLME_IS_(STA|AP|ADHOC|ADHOC_MASTER|MESH))\(' $(INC)/rtw_mlme.h >> $@
	@for s in 'enum WIFI_FRAME_SUBTYPE' 'struct HT_caps_element' 'struct rtw_ieee80211_hdr_3addr' 'typedef struct _WLAN_BSSID_EX' 'define MLME_IS_AP(' 'define DESC_RATE11M'; do \
		grep -qF "$$s" $@ || { echo "$@: $$s not found"; rm -f $@; exit 1; }; done

# the functions, each from its first line to the first closing brace in column 0
$(FNS): $(INC)/rtw_mlme.h $(CORE)/rtw_ieee80211.c $(CORE)/rtw_mlme.c $(CORE)/rtw_wlan_util.c $(CORE)/rtw_mlme_ext.c
	@n=$$(grep -c '^u8 collect_bss_info(' $(CORE)/rtw_mlme_ext.c); \
	 [ "$$n" = 1 ] || { echo "rtw_mlme_ext.c: collect_bss_info() found $$n times, not once"; exit 1; }
	awk '/^__inline static sint check_fwstate\(/ { p = 1 } p { print } p && /^}/ { exit }' $(INC)/rtw_mlme.h > $@
	awk '/^u8 \*rtw_get_ie\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_ieee80211.c >> $@
	awk '/^u8 \*rtw_get_capability_from_ie\(/ || /^u16 rtw_get_capability\(/ || /^u8 \*rtw_get_beacon_interval_from_ie\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme.c >> $@
	awk '/^u8 support_rate_ranges\[\]/ || /^inline bool match_ranges\(/ || /^bool rtw_validate_value\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_wlan_util.c >> $@
	awk '/^u8 collect_bss_info\(/ { p = 1 } p { print } p && /^}/ { exit }' $(CORE)/rtw_mlme_ext.c >> $@
	@for s in 'check_fwstate(' 'rtw_get_ie(' 'rtw_get_capability_from_ie(' 'rtw_get_capability(' 'rtw_get_beacon_interval_from_ie(' 'support_rate_ranges[]' 'match_ranges(' 'rtw_validate_value(' 'collect_bss_info('; do \
		[ "$$(grep -cF "$$s" $@)" -ge 1 ] || { echo "$@: $$s not found"; rm -f $@; exit 1; }; done

$(OUT): main.c $(INC)/rtw_rx_ie.h $(HOST)/rxparse_host.h $(TYPES) $(FNS)
	$(CC) $(CFLAGS) -DSCAN_TYPES='"$(TYPES)"' -DSCAN_FNS='"$(FNS)"' -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) scan_types.h scan_fns.h *.dSYM mutant.*
