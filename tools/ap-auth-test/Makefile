# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a received Authentication frame may do to an AP's
# station table, and of whom an SA Query request is answered: the module's
# own OnAuth(), OnAction_sa_query(), OnAssocReq(), the two functions by which
# a data frame finds its sender's entry (sta2ap_data_frame(),
# sta2sta_data_frame()), two action handlers that go on with the sender's entry
# (OnAction_back(), rtw_process_public_act_bsscoex()), what a station's leave
# gives back of the BSS's counts (bss_cap_update_on_sta_leave()), what the link's key says
# about a data frame and the gate its MSDU passes (rtw_rx_frame_trust(),
# rtw_rx_gate()), a peer's ADDBA request from the frame to its answer
# (process_addba_req(), add_ba_rsp_hdl(), the record of the answer in
# include/rtw_recv.h and its end with the session, rtw_rx_reorder_end_drop()),
# the expiry of the
# authentication list, the first step of an AP's stop (rtw_ap_close_all_ports()),
# the port an association stores for its entry (rtw_ap_assoc_port_set()),
# the port of the group entry and the end of a key hand-over
# (rtw_ap_group_port_open(), rtw_tx_key_handover_end()),
# the daemon's removal of a station (cfg80211_rtw_del_station(), rtw_cfg80211_del_authed_sta()),
# the hold of an SAE frame (rtw_sae_preprocess()) and
# the station table functions they call (allocation, lookup, free), cut out
# of the source whole and run against frames, with the rest of the driver
# as recorders (shim.h).
#
#   make check          the frames of each case through OnAuth(); ASan and UBSan.
#                       Twice: as the module is built, and with the handler of
#                       an ADDBA request's answer cut as a build with
#                       CONFIG_XMIT_ACK has it (SHIM_XMIT_ACK)
#   make mutants        remove each rule from a scratch copy of the source in
#                       turn; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux
# the header that says which entry of an AP is associated (the mutants hand in a scratch copy)
STAH ?= $(INC)/sta_info.h
# the header of the security macros, taken as they are (a scratch copy too)
SECH ?= $(INC)/rtw_security.h
# the header that says which ADDBA response answers a request of ours (a scratch copy too)
HTH ?= $(INC)/rtw_ht.h
# the header of the answer a peer's ADDBA request waits for (a scratch copy too)
RECVH ?= $(INC)/rtw_recv.h

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
# -Wno-sign-compare: the driver code extract.h cuts out compares a uint length with int offsets, as the kernel build
# (no -Wsign-compare) allows; gcc warns on it, clang does not
# -Wno-shadow: rtw_cfg80211_external_auth_status() re-declares _irqL irqL inside its else block, under the same
# name as the outer one; the extraction stays verbatim, so the shadow it shows is the driver's own
WARN := -Wall -Wextra -Werror -Wshadow -Wno-shadow -Wno-unused-parameter -Wno-unused-but-set-variable -Wno-unused-variable -Wno-sign-compare
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC) -iquote $(INC)/../tools/rx-parser-test
OUT := ap_auth_test

.PHONY: check mutants clean

check: $(OUT) $(OUT)_ack
	./$(OUT)
	./$(OUT)_ack

$(OUT): main.c shim.h extract.h extract_ba.h $(INC)/rtw_pmf.h $(INC)/rtw_rx_ie.h $(INC)/rtw_sta_session.h $(INC)/rtw_sta_evict.h
	$(CC) $(CFLAGS) -o $@ main.c

# the same cases with add_ba_rsp_hdl() as a build with CONFIG_XMIT_ACK compiles it
$(OUT)_ack: main.c shim.h extract.h extract_ba.h $(INC)/rtw_pmf.h $(INC)/rtw_rx_ie.h $(INC)/rtw_sta_session.h
	$(CC) $(CFLAGS) -DSHIM_XMIT_ACK -o $@ main.c

# The record of the answer a peer's ADDBA request waits for, with the three
# functions that write it, and the parameters of the command that sends it:
# the shim's station entry holds the first, so they come ahead of it.
extract_ba.h: $(RECVH) $(INC)/rtw_cmd.h
	awk '/^struct rtw_addba_answer \{$$/ { p = 1 } p { print } p && /^};$$/ { p = 0; print "" } \
	     /^static inline (void|int) rtw_addba_answer_(store|take|forget)\(/ { q = 1 } q { print } q && /^}/ { q = 0; print "" }' $(RECVH) > $@
	awk '/^struct addBa(Rsp|Req)_parm \{$$/ { p = 1 } p { print } p && /^};$$/ { p = 0; print "" }' $(INC)/rtw_cmd.h >> $@
	@for f in 'struct rtw_addba_answer \{' 'static inline int rtw_addba_answer_store\(' 'static inline int rtw_addba_answer_take\(' \
		'static inline void rtw_addba_answer_forget\(' 'struct addBaRsp_parm \{' 'struct addBaReq_parm \{'; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract_ba.h: '$$f' not found once in the headers"; rm -f $@; exit 1; }; done
	@grep -q '^	struct rtw_addba_answer addba_rsp;' $(RECVH) || { echo "shim.h: struct recv_reorder_ctrl has no addba_rsp in $(RECVH)"; rm -f $@; exit 1; }

# The constants of shim.h, as the driver's headers have them; then the
# module's functions, cut out whole.
extract.h: $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_mlme.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_ap.c $(CORE)/rtw_recv.c $(CORE)/rtw_xmit.c $(CORE)/rtw_wlan_util.c $(CORE)/rtw_cmd.c $(OSDEP)/ioctl_cfg80211.c $(STAH) $(SECH) $(HTH) shim.h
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
		'include/ieee80211.h:#define WLAN_STA_HT BIT\(11\)$$' 'include/ieee80211.h:#define WLAN_STA_VHT BIT\(14\)$$' \
		'include/rtw_mlme.h:#define WIFI_AP_STATE[[:space:]]+0x00000010$$' 'include/rtw_mlme.h:#define WIFI_STATION_STATE[[:space:]]+0x00000008$$' \
		'include/wifi.h:#define WLAN_STATUS_SUCCESS 0$$' 'include/wifi.h:#define WLAN_STATUS_UNSPECIFIED_FAILURE 1$$' \
		'include/ieee80211.h:#define PMKID_LEN 16$$' 'include/wifi.h:#define WLAN_SSID_MAXLEN[[:space:]]+32$$' \
		'include/rtw_cmd.h:RTW_CMDF_DIRECTLY = BIT0,$$' \
		'include/rtw_mlme.h:#define WIFI_ADHOC_STATE[[:space:]]+0x00000020$$' 'include/rtw_mlme.h:#define WIFI_ADHOC_MASTER_STATE[[:space:]]+0x00000040$$' \
		'include/rtw_mlme.h:#define WIFI_MP_STATE[[:space:]]+0x00010000$$' 'include/osdep_service.h:#define RTW_RX_HANDLED[[:space:]]+2$$' \
		'include/wifi.h:#define WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA 7$$' \
		'include/wifi.h:#define WLAN_REASON_DEAUTH_LEAVING[[:space:]]+3$$' \
		'include/rtw_mlme_ext.h:#define ADDBA_TO[[:space:]]+\(2000\)$$' \
		'include/wifi.h:WIFI_QOS_DATA_TYPE[[:space:]]+= \(BIT\(7\) \| BIT\(3\)\),' 'include/rtw_mlme.h:#define _FW_LINKED[[:space:]]+WIFI_ASOC_STATE$$' \
		'include/ieee80211.h:RTW_WLAN_CATEGORY_BACK = 3,' 'include/ieee80211.h:RTW_WLAN_ACTION_ADDBA_REQ = 0,' \
		'include/ieee80211.h:RTW_WLAN_ACTION_ADDBA_RESP = 1,' 'include/ieee80211.h:RTW_WLAN_ACTION_DELBA = 2,' \
		'include/rtw_mlme.h:#define WIFI_STA_ALIVE_CHK_STATE[[:space:]]+0x00000400$$' 'include/rtw_mlme_ext.h:#define RX_AMPDU_SIZE_INVALID 0xFF$$' \
		'include/wifi.h:EID_BSSCoexistence[[:space:]]+= 72,' 'include/wifi.h:EID_BSSIntolerantChlReport[[:space:]]+= 73,' \
		'include/ieee80211.h:#define RTW_WLAN_20_40_BSS_COEX_40MHZ_INTOL[[:space:]]+BIT\(1\)$$' \
		'include/ieee80211.h:#define RTW_WLAN_20_40_BSS_COEX_20MHZ_WIDTH_REQ[[:space:]]+BIT\(2\)$$' \
		'include/wifi.h:#define _HT_ADD_INFO_IE_[[:space:]]+61[[:space:]]' 'include/sta_info.h:STA_INFO_UPDATE_BW = BIT\(0\),' \
		'include/rtw_mlme_ext.h:#define _HW_STATE_STATION_[[:space:]]+0x02$$' 'include/autoconf.h:^#define CONFIG_80211N_HT' \
		'include/autoconf.h:^#define CONFIG_RECV_REORDERING_CTRL' 'include/autoconf.h:^/\* #define CONFIG_XMIT_ACK \*/$$' \
		'include/rtw_cmd.h:#define H2C_SUCCESS[[:space:]]+0x00$$' 'include/ieee80211.h:#define TID_NUM[[:space:]]+16$$' \
		'include/sta_info.h:^	struct recv_reorder_ctrl recvreorder_ctrl\[TID_NUM\];$$' \
		'include/rtw_mlme.h:#define RTW_DYNAMIC_CHECK_MS 2000$$' 'include/rtw_security.h:#define _NO_PRIVACY_[[:space:]]+0x0$$' 'include/rtw_security.h:#define _WEP40_[[:space:]]+0x1$$' 'include/rtw_security.h:#define _AES_[[:space:]]+0x4$$' \
		'include/wifi.h:#define WLAN_REASON_PREV_AUTH_NOT_VALID 2$$' 'include/wifi.h:#define WLAN_REASON_DEAUTH_LEAVING[[:space:]]+3$$' 'include/rtw_mlme.h:#define WIFI_MESH_STATE[[:space:]]+0x00000200$$' 'include/rtw_cmd.h:RTW_CMDF_WAIT_ACK = BIT1,$$' \
		'include/wifi.h:#define _TIM_IE_[[:space:]]+5$$' 'include/wifi.h:#define _ERPINFO_IE_[[:space:]]+42$$' \
		'include/wifi.h:#define _HT_CAPABILITY_IE_[[:space:]]+45$$' 'include/ieee80211.h:^	WIRELESS_11B = BIT\(0\),'; do \
		f=$${c%%:*}; p=$${c#*:}; grep -Eq "$$p" $(INC)/../$$f || { echo "shim.h: '$$p' not in $$f"; exit 1; }; done
	@# the shim's PS_DENY_MGNT_TX: the value the enum in rtw_pwrctrl.h gives it, by position
	@[ "$$(awk 'BEGIN{p=0;n=0} /typedef enum _PS_DENY_REASON \{/{p=1;next} p&&/^\}/{p=0} p&&/^\tPS_DENY_/{if(index($$0,"PS_DENY_MGNT_TX,")==2){print n;exit} n++}' $(INC)/rtw_pwrctrl.h)" = 6 ] \
		|| { echo "shim.h: PS_DENY_MGNT_TX is not 6 in the driver's enum"; exit 1; }
	@grep -q '^	dot11AuthAlgrthm_Open = 0,$$' $(INC)/rtw_mlme.h || { echo "shim.h: dot11AuthAlgrthmNum differs"; exit 1; }
	@[ "$$(awk '/dot11AuthAlgrthm_Open = 0,/ { p = 1 } p { printf "%s", $$1 } /dot11AuthAlgrthm_WAPI,/ { exit }' $(INC)/rtw_mlme.h)" = 'dot11AuthAlgrthm_Opendot11AuthAlgrthm_Shared,dot11AuthAlgrthm_8021X,dot11AuthAlgrthm_Auto,dot11AuthAlgrthm_WAPI,' ] \
		|| { echo "shim.h: dot11AuthAlgrthmNum differs up to WAPI"; exit 1; }
	@# the security macros first: the functions below use them
	awk '/^#define (RTW_STA_AUTH_ALGO|GET_ENCRY_ALGO|rtw_ap_bss_keyed|rtw_ap_stopping)\(/ { p = 1 } p { print } p && !/\\$$/ { p = 0; print "" }' $(SECH) > $@
	awk '/^unsigned int OnAuth\(/ || /^unsigned int OnAction_sa_query\(/ || /^unsigned int OnAssocReq\(/ || \
	     /^int rtw_sae_preprocess\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme_ext.c >> $@
	grep -E '^#define RTW_AP_EVICT_(AUTH_PASSES|AUTH_FLOOR_MS|NOKEY_FLOOR_MS|OWED_MS)' $(CORE)/rtw_ap.c >> $@
	awk '/^static void expire_auth_list\(/ || /^static void rtw_ap_assoc_port_set\(/ || /^static void rtw_ap_close_all_ports\(/ || \
	     /^void rtw_ap_group_port_open\(/ || /^static enum rtw_sta_evict_tier rtw_ap_sta_evict_tier\(/ || \
	     /^static enum rtw_ap_evict rtw_ap_sta_evict\(/ || /^struct sta_info \*rtw_ap_sta_alloc\(/ || /^enum rtw_ap_evict \{/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_ap.c >> $@
	awk '/^void rtw_tx_key_handover_end\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_xmit.c >> $@
	grep -E '^#define rtw_ap_sta_associated\(psta\) ' $(STAH) >> $@
	awk '/^sint sta2sta_data_frame\($$/ || /^sint sta2ap_data_frame\($$/ || /^void rtw_rx_answer_deauth\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_recv.c >> $@
	@# what the link's key says about a data frame, and the delivery gate (without block ack sessions: the frames of the test have none)
	@# with the one question both ask: whether a key is expected for the frame (its TDLS part stands under
	@# CONFIG_TDLS, which the module's default build leaves out, as this test does)
	awk '/^static int rtw_rx_frame_key_expected\(/ || /^static enum rtw_rx_trust rtw_rx_frame_trust\(/ || /^static int rtw_rx_gate\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_recv.c >> $@
	@# which ADDBA response answers a request of ours, as the header has it: the block ack handler asks it
	awk '/^#define RTW_ADDBA_TIDS\t/ { print; print "" } /^static inline (void|int) rtw_addba_(req_sent|req_queued|rsp_awaited)\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(HTH) >> $@
	@# the two action handlers, with the driver's CONFIG_80211N_HT (the body of the first stands under it)
	echo '#define CONFIG_80211N_HT' >> $@
	awk '/^unsigned int OnAction_back\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme_ext.c >> $@
	@# the report's handler with what it keeps, and the one question of the narrowing and its way back
	awk '/^static bool rtw_ap_ht40_blocked\(/ || /^static u8 rtw_ap_coex_report_take\(/ || /^void rtw_process_public_act_bsscoex\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_ap.c >> $@
	@# a peer's ADDBA request: from the frame to the one command that answers it, the command's handler (as the
	@# module's build has it, without CONFIG_XMIT_ACK; with it for the second binary), and the end of a TID's
	@# reordering, which ends the answer too
	awk '/^void process_addba_req\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_wlan_util.c >> $@
	@# our own ADDBA request's command, under the same CONFIG_80211N_HT
	awk '/^u8 add_ba_hdl\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme_ext.c >> $@
	printf '#ifdef SHIM_XMIT_ACK\n#define CONFIG_XMIT_ACK\n#endif\n' >> $@
	awk '/^u8 add_ba_rsp_hdl\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme_ext.c >> $@
	printf '#undef CONFIG_XMIT_ACK\n#define CONFIG_RECV_REORDERING_CTRL\n' >> $@
	awk '/^void rtw_rx_reorder_end_drop\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_recv.c >> $@
	echo '#undef CONFIG_RECV_REORDERING_CTRL' >> $@
	@# what a station's leave gives back of the BSS's counts
	awk '/^u8 bss_cap_update_on_sta_leave\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_ap.c >> $@
	echo '#undef CONFIG_80211N_HT' >> $@
	awk '/^#define RTW_EXT_AUTH_STATUS_CMD_LEN/ || /^void rtw_set_external_auth_status\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme_ext.c >> $@
	awk '/^void rtw_cfg80211_external_auth_status\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(OSDEP)/ioctl_cfg80211.c >> $@
	awk '/^static bool rtw_cfg80211_del_authed_sta\(/ || /^static int\tcfg80211_rtw_del_station\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(OSDEP)/ioctl_cfg80211.c >> $@
	@# the free whole: from its table of structures to the end of rtw_sta_entry_free()
	awk '/^struct rtw_sta_drain_arg \{/ { r = 1 } \
	     r { print; if (/^static bool rtw_sta_entry_free\(/) e = 1; if (e && /^}/) { r = e = 0; print "" }; next } \
	     /^static bool rtw_sta_owed_to\(/ || /^static bool rtw_sta_owed_walk\(/ || /^bool rtw_sta_owe\(/ || /^bool rtw_sta_owed_pending\(/ || \
	     /^static struct sta_info \*rtw_sta_entry_get\(/ || /^static void rtw_sta_entry_put\(/ || \
	     /^static void rtw_stainfo_start_use\(/ || \
	     /^static struct sta_info \*rtw_alloc_stainfo_entry\(/ || /^struct\tsta_info \*rtw_alloc_stainfo\(/ || /^void _rtw_init_stainfo\(struct sta_info \*psta\)$$/ || \
	     /^u32\trtw_free_stainfo\(/ || /^bool rtw_free_stainfo_session\(/ || \
	     /^static void rtw_sta_session_move\(/ || /^void rtw_sta_session_restart\(/ || \
	     /^struct sta_info \*rtw_get_stainfo_locked\(/ || \
	     /^struct sta_info \*rtw_get_stainfo\(/ || /^struct sta_info \*rtw_get_stainfo_session\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_sta_mgt.c >> $@
	@# the data path's request for aggregation: it marks the class and queues the request
	awk '/^void rtw_issue_addbareq_cmd\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme.c >> $@
	awk '/^static void rtw_addba(rsp|req)_cmd_not_run\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_cmd.c >> $@
	@for f in 'static bool rtw_sta_owed_to\(' 'static bool rtw_sta_owed_walk\(' 'bool rtw_sta_owe\(' 'bool rtw_sta_owed_pending\(' 'static struct sta_info \*rtw_sta_entry_get\(' 'static void rtw_sta_entry_put\(' 'static void rtw_stainfo_start_use\(' 'static struct sta_info \*rtw_alloc_stainfo_entry\(' 'unsigned int OnAuth\(' 'unsigned int OnAction_sa_query\(' 'unsigned int OnAssocReq\(' 'struct	sta_info \*rtw_alloc_stainfo\(' 'void _rtw_init_stainfo\(' 'u32	rtw_free_stainfo\(' 'struct rtw_sta_drain_arg \{' 'static bool rtw_sta_retire\(' 'static void rtw_sta_reap\(' 'static bool rtw_sta_entry_free\(' 'bool rtw_free_stainfo_session\(' 'static void rtw_sta_session_move\(' 'void rtw_sta_session_restart\(' \
		'int rtw_sae_preprocess\(' 'static void expire_auth_list\(' 'static void rtw_ap_assoc_port_set\(' 'void rtw_ap_group_port_open\(' 'void rtw_tx_key_handover_end\(' 'static void rtw_ap_close_all_ports\(' '#define rtw_ap_sta_associated\(psta\) ' 'sint sta2sta_data_frame\(' 'sint sta2ap_data_frame\(' 'void rtw_rx_answer_deauth\(' 'unsigned int OnAction_back\(' 'void rtw_process_public_act_bsscoex\(' 'u8 bss_cap_update_on_sta_leave\(' \
		'static bool rtw_ap_ht40_blocked\(' 'static u8 rtw_ap_coex_report_take\(' \
		'static int rtw_rx_frame_key_expected\(' 'static enum rtw_rx_trust rtw_rx_frame_trust\(' 'static int rtw_rx_gate\(' '#define RTW_STA_AUTH_ALGO\(' '#define GET_ENCRY_ALGO\(' '#define rtw_ap_bss_keyed\(adapter\) ' '#define rtw_ap_stopping\(adapter\) ' \
		'#define RTW_EXT_AUTH_STATUS_CMD_LEN[[:space:]]+\(' 'void rtw_set_external_auth_status\(' 'void rtw_cfg80211_external_auth_status\(' 'static int[[:space:]]cfg80211_rtw_del_station\(' \
		'struct sta_info \*rtw_get_stainfo_locked\(' 'struct sta_info \*rtw_get_stainfo\(' 'struct sta_info \*rtw_get_stainfo_session\(' \
		'#define RTW_ADDBA_TIDS[[:space:]]' 'static inline void rtw_addba_req_sent\(' 'static inline void rtw_addba_req_queued\(' 'static inline int rtw_addba_rsp_awaited\(' \
		'void rtw_issue_addbareq_cmd\(' 'void process_addba_req\(' 'u8 add_ba_rsp_hdl\(' 'u8 add_ba_hdl\(' 'void rtw_rx_reorder_end_drop\(' \
		'static void rtw_addbarsp_cmd_not_run\(' 'static void rtw_addbareq_cmd_not_run\(' \
		'#define RTW_AP_EVICT_AUTH_PASSES ' '#define RTW_AP_EVICT_AUTH_FLOOR_MS ' '#define RTW_AP_EVICT_NOKEY_FLOOR_MS\(' '#define RTW_AP_EVICT_OWED_MS\(' 'enum rtw_ap_evict \{' 'static enum rtw_sta_evict_tier rtw_ap_sta_evict_tier\(' 'static enum rtw_ap_evict rtw_ap_sta_evict\(' 'struct sta_info \*rtw_ap_sta_alloc\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract.h: '$$f' not found once in the sources"; rm -f $@; exit 1; }; done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OUT)_ack extract.h extract_ba.h *.dSYM mutant.tmp
