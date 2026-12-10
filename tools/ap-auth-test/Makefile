# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a received Authentication frame may do to an AP's
# station table, and of whom an SA Query request is answered: the module's
# own OnAuth(), OnAction_sa_query(), OnAssocReq(), the expiry of the
# authentication list, the hold of an SAE frame (rtw_sae_preprocess()) and
# the station table functions they call (allocation, lookup, free), cut out
# of the source whole and run against frames, with the rest of the driver
# as recorders (shim.h).
#
#   make check          the frames of each case through OnAuth(); ASan and UBSan
#   make mutants        remove each rule from a scratch copy of the source in
#                       turn; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
# -Wno-sign-compare: the driver code extract.h cuts out compares a uint length with int offsets, as the kernel build
# (no -Wsign-compare) allows; gcc warns on it, clang does not
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-but-set-variable -Wno-unused-variable -Wno-sign-compare
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC) -iquote $(INC)/../tools/rx-parser-test
OUT := ap_auth_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h extract.h $(INC)/rtw_pmf.h $(INC)/rtw_rx_ie.h $(INC)/rtw_sta_session.h
	$(CC) $(CFLAGS) -o $@ main.c

# The constants of shim.h, as the driver's headers have them; then the
# module's functions, cut out whole.
extract.h: $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_ap.c shim.h
	@for c in 'include/wifi.h:_STATS_NO_SUPP_ALG_[[:space:]]+= 13,' 'include/wifi.h:_STATS_OUT_OF_AUTH_SEQ_[[:space:]]+= 14,' \
		'include/wifi.h:_STATS_CHALLENGE_FAIL_[[:space:]]+= 15,' 'include/wifi.h:_STATS_UNABLE_HANDLE_STA_[[:space:]]+= 17,' \
		'include/wifi.h:#define WLAN_HDR_A3_LEN[[:space:]]+24$$' 'include/ieee80211.h:#define WLAN_STA_MFP BIT\(10\)$$' \
		'include/ieee80211.h:#define WLAN_AUTH_SAE 3$$' 'include/rtw_security.h:#define _WEP40_[[:space:]]+0x1$$' \
		'include/rtw_security.h:#define _WEP104_[[:space:]]+0x5$$' 'include/rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_AUTH_NULL[[:space:]]+0x00000100$$' \
		'include/rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_AUTH_STATE[[:space:]]+0x00000200$$' \
		'include/rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_AUTH_SUCCESS[[:space:]]+0x00000400$$' \
		'include/rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_ASSOC_STATE[[:space:]]+0x00002000$$' \
		'include/rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_ASSOC_SUCCESS[[:space:]]+0x00004000$$' \
		'include/rtw_mlme_ext.h:#define _HW_STATE_AP_[[:space:]]+0x03$$' 'include/rtw_mlme.h:#define WIFI_ASOC_STATE[[:space:]]+0x00000001' \
		'include/rtw_mlme.h:^	dot11AuthAlgrthm_8021X,$$' 'include/rtw_security.h:#define IEEE80211W_RIGHT_KEY	0x0$$' \
		'include/wifi.h:_STATS_REFUSED_TEMPORARILY_[[:space:]]+= 30,' 'include/wifi.h:_RSON_CLS2_[[:space:]]+= 6,' \
		'include/wifi.h:_STATS_FAILURE_[[:space:]]+= 1,' 'include/wifi.h:#define _ASOCREQ_IE_OFFSET_[[:space:]]+4' \
		'include/wifi.h:#define _REASOCREQ_IE_OFFSET_[[:space:]]+10' 'include/wifi.h:WIFI_REASSOCREQ[[:space:]]+= \(BIT\(5\) \| WIFI_MGT_TYPE\),' \
		'include/wifi.h:WIFI_REASSOCRSP[[:space:]]+= \(BIT\(5\) \| BIT\(4\) \| WIFI_MGT_TYPE\),' 'include/wifi.h:WIFI_ASSOCRSP[[:space:]]+= \(BIT\(4\) \| WIFI_MGT_TYPE\),' \
		'include/ieee80211.h:#define WLAN_STA_HT BIT\(11\)$$' 'include/ieee80211.h:#define WLAN_STA_VHT BIT\(14\)$$'; do \
		f=$${c%%:*}; p=$${c#*:}; grep -Eq "$$p" $(INC)/../$$f || { echo "shim.h: '$$p' not in $$f"; exit 1; }; done
	@grep -q '^	dot11AuthAlgrthm_Open = 0,$$' $(INC)/rtw_mlme.h || { echo "shim.h: dot11AuthAlgrthmNum differs"; exit 1; }
	awk '/^unsigned int OnAuth\(/ || /^unsigned int OnAction_sa_query\(/ || /^unsigned int OnAssocReq\(/ || \
	     /^int rtw_sae_preprocess\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme_ext.c > $@
	awk '/^static void expire_auth_list\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_ap.c >> $@
	awk '/^static struct sta_info \*rtw_sta_entry_get\(/ || /^static void rtw_sta_entry_put\(/ || \
	     /^static struct sta_info \*rtw_alloc_stainfo_entry\(/ || /^struct\tsta_info \*rtw_alloc_stainfo\(/ || /^void _rtw_init_stainfo\(struct sta_info \*psta\)$$/ || \
	     /^u32\trtw_free_stainfo\(/ || /^struct sta_info \*rtw_get_stainfo_locked\(/ || \
	     /^struct sta_info \*rtw_get_stainfo\(/ || /^struct sta_info \*rtw_get_stainfo_session\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_sta_mgt.c >> $@
	@for f in 'static struct sta_info \*rtw_sta_entry_get\(' 'static void rtw_sta_entry_put\(' 'static struct sta_info \*rtw_alloc_stainfo_entry\(' 'unsigned int OnAuth\(' 'unsigned int OnAction_sa_query\(' 'unsigned int OnAssocReq\(' 'struct	sta_info \*rtw_alloc_stainfo\(' 'void _rtw_init_stainfo\(' 'u32	rtw_free_stainfo\(' \
		'int rtw_sae_preprocess\(' 'static void expire_auth_list\(' \
		'struct sta_info \*rtw_get_stainfo_locked\(' 'struct sta_info \*rtw_get_stainfo\(' 'struct sta_info \*rtw_get_stainfo_session\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract.h: '$$f' not found once in the sources"; rm -f $@; exit 1; }; done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h *.dSYM mutant.tmp
