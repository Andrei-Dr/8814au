# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a received (re)association request may do to the
# entry of its station in an AP's table: the module's own OnAssocReq(), the
# element parsers it calls (rtw_ap_parse_sta_*(), rtw_parse_sta_vendor_ie_8812(),
# process_assoc_req_p2p_ie()), the AID assignment, the scratch entry the
# request is parsed into and its commit (rtw_ap_assoc_req_sta_*()), and the
# element and attribute getters under them, cut out of the source whole and
# run against frames, with the rest of the driver as recorders (shim.h).
#
# Two things are held:
#   - a request that is refused, at any of its exits, leaves the entry of its
#     station byte for byte as it found it, and is answered as it always was;
#   - a request that is accepted leaves the entry exactly as the driver left
#     it before the request was parsed into a scratch entry: the lines of
#     golden.h were printed from the handler as it was.
#
#   make check          the cases; ASan and UBSan
#   make mutants        break the handler and the commit one way at a time in a
#                       scratch copy of the source; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

# -fno-sanitize=alignment: the driver reads the 16-bit fields of an element in
# place, wherever the element lies in its frame
SAN := -fsanitize=address,undefined -fno-sanitize=alignment -fno-sanitize-recover=all
# -Wno-sign-compare, -Wno-unused-*: the driver code extract.h cuts out compares
# a uint length with int offsets and keeps variables of configurations this
# build does not set, as the kernel build allows
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-but-set-variable -Wno-unused-variable -Wno-unused-function -Wno-sign-compare
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC) -iquote $(INC)/../tools/rx-parser-test
OUT := assoc_req_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h golden.h types.h extract.h members.h $(INC)/rtw_rx_ie.h
	$(CC) $(CFLAGS) -o $@ main.c

# The macros the cut functions use, cut out of the driver's headers by name
# (the first definition found, with its continuation lines), and the
# structures of the elements a request carries.
MACROS := WLAN_STA_SHORT_PREAMBLE WLAN_STA_WME WLAN_STA_MFP WLAN_STA_HT WLAN_STA_WPS WLAN_STA_MAYBE_WPS \
	WLAN_STA_VHT WLAN_STA_NONERP WLAN_CAPABILITY_SHORT_PREAMBLE WLAN_AUTH_OPEN WLAN_AUTH_SAE \
	WPA_CIPHER_NONE WPA_CIPHER_WEP40 WPA_CIPHER_WEP104 WPA_CIPHER_TKIP WPA_CIPHER_CCMP \
	WLAN_AKM_TYPE_8021X WLAN_AKM_TYPE_PSK WLAN_AKM_TYPE_FT_8021X WLAN_AKM_TYPE_FT_PSK \
	WLAN_AKM_TYPE_8021X_SHA256 WLAN_AKM_TYPE_PSK_SHA256 WLAN_AKM_TYPE_TDLS WLAN_AKM_TYPE_SAE \
	WLAN_AKM_TYPE_FT_OVER_SAE WLAN_AKM_TYPE_8021X_SUITE_B WLAN_AKM_TYPE_8021X_SUITE_B_192 \
	WLAN_AKM_TYPE_FILS_SHA256 WLAN_AKM_TYPE_FILS_SHA384 WLAN_AKM_TYPE_FT_FILS_SHA256 WLAN_AKM_TYPE_FT_FILS_SHA384 \
	WPA_SELECTOR_LEN RSN_SELECTOR_LEN MFP_NO MFP_INVALID MFP_OPTIONAL MFP_REQUIRED GET_RSN_CAP_MFP_OPTION \
	BIT_LEN_MASK_16 LE_P2BYTE_TO_HOST_2BYTE LE_BITS_TO_2BYTE \
	WLAN_STATUS_AP_UNABLE_TO_HANDLE_NEW_STA WLAN_STATUS_ROBUST_MGMT_FRAME_POLICY_VIOLATION WLAN_STATUS_INVALID_IE \
	WLAN_STATUS_GROUP_CIPHER_NOT_VALID WLAN_STATUS_PAIRWISE_CIPHER_NOT_VALID WLAN_STATUS_INVALID_PMKID \
	WLAN_EID_SSID WLAN_EID_SUPP_RATES WLAN_EID_FH_PARAMS WLAN_EID_DS_PARAMS WLAN_EID_CF_PARAMS WLAN_EID_TIM \
	WLAN_EID_IBSS_PARAMS WLAN_EID_CHALLENGE WLAN_EID_ERP_INFO WLAN_EID_EXT_SUPP_RATES WLAN_EID_RSN \
	WLAN_EID_PWR_CAPABILITY WLAN_EID_SUPPORTED_CHANNELS WLAN_EID_MOBILITY_DOMAIN WLAN_EID_FAST_BSS_TRANSITION \
	WLAN_EID_TIMEOUT_INTERVAL WLAN_EID_HT_CAP WLAN_EID_HT_OPERATION WLAN_EID_VHT_CAPABILITY WLAN_EID_VHT_OPERATION \
	WLAN_EID_VHT_OP_MODE_NOTIFY WLAN_EID_VENDOR_SPECIFIC WLAN_EID_GENERIC \
	OUI_MICROSOFT WME_OUI_TYPE WME_OUI_SUBTYPE_INFORMATION_ELEMENT WME_OUI_SUBTYPE_PARAMETER_ELEMENT \
	WME_OUI_SUBTYPE_TSPEC_ELEMENT OUI_BROADCOM VENDOR_HT_CAPAB_OUI_TYPE \
	IEEE80211_3ADDR_LEN IEEE80211_BASIC_RATE_MASK IEEE80211_CCK_RATE_1MB IEEE80211_CCK_RATE_2MB \
	IEEE80211_CCK_RATE_5MB IEEE80211_CCK_RATE_11MB IEEE80211_OFDM_RATE_6MB IEEE80211_OFDM_RATE_9MB \
	IEEE80211_OFDM_RATE_12MB IEEE80211_OFDM_RATE_18MB IEEE80211_OFDM_RATE_24MB IEEE80211_OFDM_RATE_36MB \
	IEEE80211_OFDM_RATE_48MB IEEE80211_OFDM_RATE_54MB \
	RTW_IE_DST_SIZE rtw_get_ie_ex rtw_get_wps_attr_content rtw_get_p2p_ie rtw_get_p2p_attr_content \
	get_frame_sub_type get_addr2_ptr _ASOCREQ_IE_OFFSET_ _REASOCREQ_IE_OFFSET_ WLAN_HDR_A3_LEN \
	_SUPPORTEDRATES_IE_ _EXT_SUPPORTEDRATES_IE_ _WPA_IE_ID_ _WPA2_IE_ID_ \
	WPS_ATTR_SELECTED_REGISTRAR WPS_ATTR_DEVICE_NAME P2P_ATTR_CAPABILITY P2P_ATTR_DEVICE_INFO \
	P2P_STATUS_SUCCESS P2P_STATUS_FAIL_INVALID_PARAM P2P_STATUS_FAIL_REQUEST_UNABLE \
	HT_CAP_IE_LEN HT_OP_IE_LEN VHT_CAP_IE_LEN VHT_OP_IE_LEN \
	CHECK_BIT RTW_GET_BE16 RTW_GET_LE16 RTW_GET_BE24 rtw_ap_stopping MAX_IE_SZ _EID_RRM_EN_CAP_IE_
MACRO_HDRS := $(addprefix $(INC)/,basic_types.h ieee80211.h wifi.h rtw_ht.h rtw_vht.h osdep_service.h rtw_security.h wlan_bssdef.h)
STRUCTS := rtw_ieee80211_ht_cap ht_priv vht_priv rtw_ieee802_11_elems rsne_info support_rate_handler
STRUCT_HDRS := $(addprefix $(INC)/,wifi.h rtw_ht.h rtw_vht.h ieee80211.h rtw_mlme_ext.h)

types.h: $(MACRO_HDRS) $(STRUCT_HDRS)
	LC_ALL=C awk -v names="$(MACROS)" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) want[a[i]] = 1 } \
	     c { print; c = /\\$$/; next } \
	     /^[ \t]*#[ \t]*define[ \t]/ { s = $$0; sub(/^[ \t]*#[ \t]*define[ \t]+/, "", s); sub(/[ \t(].*/, "", s); \
	                                  if ((s in want) && !(s in got)) { if ($$0 ~ /\/\*/ && $$0 !~ /\*\//) sub(/[ \t]*\/\*.*/, ""); \
	                                                                     print; got[s] = 1; c = /\\$$/ } } \
	     END { for (k in want) if (!(k in got)) { print "types.h: macro " k " not found" > "/dev/stderr"; bad = 1 } \
	           exit bad }' $(MACRO_HDRS) > $@ || { rm -f $@; exit 1; }
	LC_ALL=C awk -v names="$(STRUCTS)" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) want[a[i]] = 1 } \
	     !p && /^struct [a-z0-9_]+ \{/ && ($$2 in want) && !($$2 in got) { p = 1; got[$$2] = 1 } \
	     p { print } p && /^\}/ { p = 0; print "" } \
	     END { for (k in want) if (!(k in got)) { print "types.h: struct " k " not found" > "/dev/stderr"; bad = 1 } \
	           exit bad }' $(STRUCT_HDRS) >> $@ || { rm -f $@; exit 1; }

# The module's functions, cut out whole. The values and sizes shim.h repeats
# are checked against the driver's headers first.
IE_FNS := rtw_get_ie rtw_get_ie_ex_n rtw_vendor_ie_attrs rtw_get_vendor_ie rtw_get_attr_of_run rtw_get_vendor_attr \
	rtw_get_wps_attr_n rtw_get_wps_attr_content_n rtw_get_p2p_ie_n rtw_get_p2p_attr_n rtw_get_p2p_attr_content_n \
	rtw_get_wpa_cipher_suite rtw_get_wpa2_cipher_suite rtw_get_akm_suite_bitmap rtw_parse_wpa_ie rtw_rsne_info_parse \
	rtw_parse_wpa2_ie rtw_ieee802_11_parse_vendor_specific rtw_ieee802_11_parse_elems
AP_FNS := rtw_ap_parse_sta_capability rtw_ap_parse_sta_supported_rates rtw_ap_parse_sta_security_ie \
	rtw_ap_parse_sta_wmm_ie rtw_ap_parse_sta_ht_ie rtw_ap_parse_sta_vht_ie
# the scratch entry and its commit: cut when the source has them (a handler that calls them does not link without)
AP_OPT := rtw_ap_assoc_req_sta_copy rtw_ap_assoc_req_sta_load rtw_ap_assoc_req_sta_commit \
	rtw_ap_assoc_req_sta_alloc rtw_ap_assoc_req_sta_free
UTIL_FNS := UpdateBrateTblForSoftAP rtw_ies_get_supported_rate rtw_parse_sta_vendor_ie_8812
CUT = LC_ALL=C awk -v names="$(1)" -v opt="$(2)" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) want[a[i]] = 1; \
	                                              n = split(opt, a, " "); for (i = 1; i <= n; i++) may[a[i]] = 1 } \
	     !p && /^[a-zA-Z]/ && /\(/ && !/;[ \t]*$$/ { s = $$0; sub(/\(.*/, "", s); m = split(s, w, /[ *\t]+/); \
	                                     if ((w[m] in want) || (w[m] in may)) { p = 1; got[w[m]]++ } } \
	     p { print } p && /^}/ { p = 0; print "" } \
	     END { for (k in want) if (got[k] != 1) { print "extract.h: " k " not found once" > "/dev/stderr"; bad = 1 } \
	           for (k in may) if (got[k] > 1) { print "extract.h: " k " found more than once" > "/dev/stderr"; bad = 1 } \
	           exit bad }'

extract.h: $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_ap.c $(CORE)/rtw_wlan_util.c $(CORE)/rtw_p2p.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_ieee80211.c $(INC)/sta_info.h $(INC)/wifi.h shim.h
	@for c in 'wifi.h:_STATS_SUCCESSFUL_[[:space:]]+= 0,' 'wifi.h:_STATS_FAILURE_[[:space:]]+= 1,' 'wifi.h:_STATS_CAP_FAIL_[[:space:]]+= 10,' \
		'wifi.h:_STATS_UNABLE_HANDLE_STA_[[:space:]]+= 17,' 'wifi.h:_STATS_REFUSED_TEMPORARILY_ = 30,' 'wifi.h:_RSON_CLS2_[[:space:]]+= 6,' \
		'wifi.h:WIFI_MGT_TYPE  =[[:space:]]+\(0\),' 'wifi.h:WIFI_ASSOCREQ[[:space:]]+= \(0 \| WIFI_MGT_TYPE\),' \
		'wifi.h:WIFI_ASSOCRSP[[:space:]]+= \(BIT\(4\) \| WIFI_MGT_TYPE\),' 'wifi.h:WIFI_REASSOCREQ[[:space:]]+= \(BIT\(5\) \| WIFI_MGT_TYPE\),' \
		'wifi.h:WIFI_REASSOCRSP[[:space:]]+= \(BIT\(5\) \| BIT\(4\) \| WIFI_MGT_TYPE\),' 'wifi.h:^	P2P_ROLE_GO = 3$$' \
		'rtw_mlme_ext.h:^	RT_HT_CAP_USE_JAGUAR_BCUT = 0x02,$$' 'rtw_mlme_ext.h:^	RT_HT_CAP_USE_JAGUAR_CCUT = 0x04,$$' \
		'rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_AUTH_NULL[[:space:]]+0x00000100$$' 'rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_AUTH_SUCCESS[[:space:]]+0x00000400$$' \
		'rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_ASSOC_SUCCESS[[:space:]]+0x00004000$$' 'rtw_mlme_ext.h:#define _HW_STATE_AP_[[:space:]]+0x03$$' \
		'rtw_mlme.h:#define WIFI_ASOC_STATE[[:space:]]+0x00000001' 'osdep_service.h:#define _FAIL[[:space:]]+0$$' 'osdep_service.h:#define _SUCCESS[[:space:]]+1$$' \
		'sta_info.h:^	u8	bssrateset\[16\];$$' 'sta_info.h:^	u32	bssratelen;$$' 'sta_info.h:^	u8 wpa_ie\[32\];$$' 'sta_info.h:^	int flags;$$' \
		'sta_info.h:^	u16 capability;$$' 'sta_info.h:^	uint qos_option;$$' 'sta_info.h:^	u8 dev_addr\[ETH_ALEN\];$$' 'sta_info.h:^	u16 config_methods;$$' \
		'sta_info.h:^	u8 primary_dev_type\[8\];$$' 'sta_info.h:^	u8 secdev_types_list\[32\];/' 'sta_info.h:^	u16 dev_name_len;$$' 'sta_info.h:^	u8 dev_name\[32\];$$' \
		'sta_info.h:^	u32 akm_suite_type;$$' 'sta_info.h:^	bool vendor_8812;$$' 'sta_info.h:^	unsigned int authalg;$$' \
		'cmn_info/rtw_sta_info.h:^	u16	aid;' 'cmn_info/rtw_sta_info.h:^	u8	mac_addr\[6\];'; do \
		f=$${c%%:*}; p=$${c#*:}; LC_ALL=C grep -Eq "$$p" $(INC)/$$f || { echo "shim.h: '$$p' not in $$f"; exit 1; }; done
	LC_ALL=C awk '/^static const u8 rtw_(wps|p2p)_oui\[4\]/ { print; n++ } \
	     /^u8 (RTW_WPA_OUI_TYPE|WPA_CIPHER_SUITE_[A-Z0-9]+|RSN_CIPHER_SUITE_[A-Z0-9_]+|WLAN_AKM_[A-Z0-9_]+)\[\] = \{.*\};/ { print; n++ } \
	     END { exit n < 4 }' $(CORE)/rtw_ieee80211.c > $@ || { rm -f $@; exit 1; }
	$(call CUT,$(IE_FNS),) $(CORE)/rtw_ieee80211.c >> $@ || { rm -f $@; exit 1; }
	$(call CUT,$(UTIL_FNS),) $(CORE)/rtw_wlan_util.c >> $@ || { rm -f $@; exit 1; }
	$(call CUT,$(AP_FNS),$(AP_OPT)) $(CORE)/rtw_ap.c >> $@ || { rm -f $@; exit 1; }
	$(call CUT,process_assoc_req_p2p_ie,) $(CORE)/rtw_p2p.c >> $@ || { rm -f $@; exit 1; }
	$(call CUT,rtw_aid_alloc,) $(CORE)/rtw_sta_mgt.c >> $@ || { rm -f $@; exit 1; }
	$(call CUT,OnAssocReq,) $(CORE)/rtw_mlme_ext.c >> $@ || { rm -f $@; exit 1; }

# The members of a station's entry that the parsers of a request touch
# (through their station argument, and through the scratch entry in the
# handler), and the members the entry takes from the scratch entry or the
# scratch entry is given: main.c holds the first list against the second.
PARSERS := $(AP_FNS) rtw_parse_sta_vendor_ie_8812 process_assoc_req_p2p_ie

members.h: extract.h
	LC_ALL=C awk -v names="$(PARSERS)" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) parser[a[i]] = 1 } \
	     function take(set, var,    s, m, w) { s = $$0; gsub(/\/\*([^*]|\*+[^*\/])*\*+\//, "", s); \
	             while (match(s, var "->[a-z_0-9]+(\\.[a-z_0-9]+)?")) { \
	                     m = substr(s, RSTART + length(var) + 2, RLENGTH - length(var) - 2); s = substr(s, RSTART + RLENGTH); \
	                     split(m, w, "."); if (w[1] != "htpriv" && w[1] != "cmn") m = w[1]; \
	                     if (set == "p") parsed[m] = 1; else taken[m] = 1 } } \
	     /^[a-zA-Z]/ && /\(/ && !/;[ \t]*$$/ { s = $$0; sub(/\(.*/, "", s); k = split(s, w, /[ *\t]+/); fn = w[k] } \
	     fn in parser { take("p", "sta"); take("p", "psta") } \
	     fn == "OnAssocReq" { take("p", "req") } \
	     fn == "rtw_ap_assoc_req_sta_copy" { take("t", "dst") } \
	     fn == "rtw_ap_assoc_req_sta_alloc" || fn == "rtw_ap_assoc_req_sta_load" { take("t", "req") } \
	     END { printf "static const char *const parsed_members[] = {"; for (m in parsed) printf " \"%s\",", m; print " };"; \
	           printf "static const char *const taken_members[] = {"; for (m in taken) printf " \"%s\",", m; print " NULL };" }' \
	     extract.h > $@ || { rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) types.h extract.h members.h *.dSYM mutant.*
