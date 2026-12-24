# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the lifetime of a station entry: the module's own table
# functions (allocation, lookup, the free, the table's teardown) and the
# holders that use an entry they looked up, cut out of the source whole, with
# a free put by hand between a holder's lookup and its use (main.c says how,
# shim.h what stands in for the rest of the driver).
#
# This file is named GNUmakefile, not Makefile, on purpose: the root
# `make check` runs every tools/*/Makefile, and the cases here are red until
# the free of an entry waits for its holders. When they are green this file
# is renamed Makefile, and from then on `make check` runs it.
#
#   make check          every case, each in a process of its own; ASan and UBSan.
#                       One line per case; a red case names its reason.
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
# -fno-inline -fno-optimize-sibling-calls: a sanitizer report names the driver function that made the access, on clang and gcc alike
# -Wno-sign-compare: the driver code extract.h cuts out compares signed with unsigned, as the kernel build allows
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-but-set-variable -Wno-unused-variable -Wno-sign-compare -Wno-unused-function
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer -fno-inline -fno-optimize-sibling-calls $(WARN) $(SAN) -iquote . -iquote $(INC)
OUT := sta_life_test

.PHONY: check clean consts

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h extract_txkey.h extract_pool.h extract.h $(INC)/rtw_sta_session.h $(INC)/rtw_zero_keep.h
	$(CC) $(CFLAGS) -o $@ main.c

# The values shim.h takes from the driver's headers, checked against them.
consts:
	@for c in 'include/rtw_mlme.h:#define WIFI_ASOC_STATE[[:space:]]+0x00000001' 'include/rtw_mlme.h:#define WIFI_SLEEP_STATE[[:space:]]+0x00000004' \
		'include/rtw_mlme.h:#define WIFI_AP_STATE[[:space:]]+0x00000010' 'include/rtw_mlme.h:#define _FW_LINKED[[:space:]]+WIFI_ASOC_STATE' \
		'include/rtw_mlme_ext.h:#define _HW_STATE_AP_[[:space:]]+0x03' 'include/rtw_mlme_ext.h:#define WIFI_FW_PRE_LINK[[:space:]]+0x00000800' \
		'include/sta_info.h:#define NUM_STA MACID_NUM_SW_LIMIT$$' 'include/drv_conf.h:^#define MACID_NUM_SW_LIMIT 32$$' 'include/ieee80211.h:#define TID_NUM[[:space:]]+16' \
		'include/autoconf.h:^#define CONFIG_AP_MODE[[:space:]]+1' 'include/autoconf.h:^[[:space:]]*#define CONFIG_NATIVEAP_MLME' \
		'include/drv_conf.h:^[[:space:]]*#define CONFIG_TX_MCAST2UNI' 'include/sta_info.h:^[[:space:]]*#define CONFIG_RTW_PRE_LINK_STA 0' \
		'Makefile:^ccflags-y \+= -DCONFIG_IEEE80211W$$' 'Makefile:^CONFIG_TDLS = n$$' \
		'include/rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_AUTH_NULL[[:space:]]+0x00000100$$' \
		'include/rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_AUTH_STATE[[:space:]]+0x00000200$$' \
		'include/rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_AUTH_SUCCESS[[:space:]]+0x00000400$$' \
		'include/ieee80211.h:#define WLAN_STA_MFP BIT\(10\)$$' 'include/ieee80211.h:#define WLAN_AUTH_SAE 3$$' \
		'include/wifi.h:#define WLAN_HDR_A3_LEN[[:space:]]+24$$' 'include/rtw_security.h:#define _WEP40_[[:space:]]+0x1$$' \
		'include/rtw_security.h:#define _WEP104_[[:space:]]+0x5$$' 'include/wifi.h:_STATS_SUCCESSFUL_[[:space:]]+= 0,' \
		'include/wifi.h:_STATS_NO_SUPP_ALG_[[:space:]]+= 13,' 'include/wifi.h:_STATS_OUT_OF_AUTH_SEQ_[[:space:]]+= 14,' \
		'include/wifi.h:_STATS_CHALLENGE_FAIL_[[:space:]]+= 15,' 'include/wifi.h:_STATS_UNABLE_HANDLE_STA_[[:space:]]+= 17,' \
		'include/wifi.h:#define get_addr2_ptr\(pbuf\)[[:space:]]+\(\(unsigned char \*\)\(\(SIZE_PTR\)\(pbuf\) \+ 10\)\)' \
		'include/rtw_mlme.h:#define WIFI_STA_ALIVE_CHK_STATE[[:space:]]+0x00000400$$' \
		'include/rtw_mlme_ext.h:#define[[:space:]]+WIFI_FW_ASSOC_SUCCESS[[:space:]]+0x00004000$$' \
		'include/autoconf.h:^/\* #define CONFIG_XMIT_ACK \*/$$' 'include/autoconf.h:^#define CONFIG_80211N_HT$$' \
		'include/rtw_mlme.h:^[[:space:]]dot11AuthAlgrthm_8021X,$$'; do \
		f=$${c%%:*}; p=$${c#*:}; grep -Eq "$$p" $(INC)/../$$f || { echo "shim.h: '$$p' not in $$f"; exit 1; }; done

# The transmit key's byte and the packet number's floor: the decisions
# include/rtw_tx_key.h makes, cut out whole (the header's other parts need
# the receive parser's host shim).
extract_txkey.h: $(INC)/rtw_tx_key.h
	awk '/^#define RTW_TX_KEY_HOLD\t/ { print } \
	     /^static inline (int|u8|u64) rtw_tx_key_(held|hold|release|bump|switch|frame_stale|pn_floor)\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(INC)/rtw_tx_key.h > $@
	@for f in '#define RTW_TX_KEY_HOLD' 'static inline int rtw_tx_key_held\(' 'static inline u8 rtw_tx_key_hold\(' \
		'static inline u8 rtw_tx_key_release\(' 'static inline u8 rtw_tx_key_bump\(' 'static inline u8 rtw_tx_key_switch\(' \
		'static inline int rtw_tx_key_frame_stale\(' 'static inline u64 rtw_tx_key_pn_floor\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract_txkey.h: '$$f' not found once in the header"; rm -f $@; exit 1; }; done

# The pool: the reset of a slot, its setup, and the two functions that take a
# slot out of the pool and put it back. main.c wraps the last two (the poison).
extract_pool.h: $(CORE)/rtw_sta_mgt.c consts
	awk '/^#define STA_KEEP_(TIMERS|LOCKS|MAX|IN_PLACE) / { print } \
	     /^static void rtw_stainfo_keep_one\(/ || /^static int rtw_stainfo_keep\(/ || /^static void rtw_stainfo_zero\(/ || \
	     /^static void rtw_stainfo_zero_in_place\(/ || /^void _rtw_init_stainfo\(struct sta_info \*psta\)$$/ || \
	     /^static bool rtw_sta_owed_to\(/ || /^static bool rtw_sta_owed_walk\(/ || \
	     /^static struct sta_info \*rtw_sta_entry_get\(/ || /^static void rtw_sta_entry_put\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_sta_mgt.c > $@
	@for f in '#define STA_KEEP_TIMERS ' '#define STA_KEEP_LOCKS ' '#define STA_KEEP_MAX ' '#define STA_KEEP_IN_PLACE ' 'static void rtw_stainfo_keep_one\(' 'static int rtw_stainfo_keep\(' \
		'static void rtw_stainfo_zero\(' 'static void rtw_stainfo_zero_in_place\(' \
		'void _rtw_init_stainfo\(' 'static bool rtw_sta_owed_to\(' 'static bool rtw_sta_owed_walk\(' 'static struct sta_info \*rtw_sta_entry_get\(' 'static void rtw_sta_entry_put\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract_pool.h: '$$f' not found once in the source"; rm -f $@; exit 1; }; done

# The table functions and the holders, whole.
extract.h: $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_ap.c $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_xmit.c $(CORE)/rtw_cmd.c $(CORE)/rtw_mlme.c $(INC)/sta_info.h consts
	grep -E '^#define stainfo_offset_valid\(offset\) ' $(INC)/sta_info.h > $@
	@# the free whole: from its table of structures to the end of rtw_sta_entry_free()
	awk '/^struct rtw_sta_drain_arg \{/ { r = 1 } \
	     r { print; if (/^static bool rtw_sta_entry_free\(/) e = 1; if (e && /^}/) { r = e = 0; print "" }; next } \
	     /^inline int rtw_stainfo_offset\(/ || /^inline struct sta_info \*rtw_get_stainfo_by_offset\(/ || \
	     /^static void rtw_stainfo_start_use\(/ || /^static struct sta_info \*rtw_alloc_stainfo_entry\(/ || /^struct\tsta_info \*rtw_alloc_stainfo\(/ || \
	     /^u32\trtw_free_stainfo\(/ || /^bool rtw_free_stainfo_session\(/ || \
	     /^struct sta_info \*rtw_get_stainfo_locked\(/ || /^struct sta_info \*rtw_get_stainfo\(/ || \
	     /^struct sta_info \*rtw_get_stainfo_session\(/ || /^bool rtw_sta_session_is_locked\(/ || /^struct sta_info \*rtw_get_bcmc_stainfo\(/ || \
	     /^void rtw_free_all_stainfo\(/ || /^u16 rtw_aid_alloc\(/ || /^void rtw_stainfo_shutdown_all\(/ || /^u32\t_rtw_free_sta_priv\(/ || /^u32 rtw_init_bcmc_stainfo\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_sta_mgt.c >> $@
	awk '/^void stop_sta_xmit\(/ || /^static u8 xmit_enqueue\(/ || /^static void xmit_dequeue\(/ || \
	     /^void rtw_xmit_dequeue_callback\(/ || /^void rtw_xmit_queue_set\(/ || /^void rtw_xmit_queue_clear\(/ || \
	     /^u64 rtw_tx_key_sta_end\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_xmit.c >> $@
	@# the command thread's stop and its requests (rtw_cmd_request()), the session a queued command carries, and the three queued commands that carry an entry's pointer: their makers and handlers
	awk '/^void rtw_stop_cmd_thread\(/ || /^void rtw_cmd_request\(/ || /^bool rtw_sta_cmd_session\(/ || /^bool rtw_sta_cmd_due\(/ || /^static void rtw_cmd_run_requests\(/ || /^static void rtw_ssmps_set\(/ || /^u8 rtw_ssmps_wk_hdl\(/ || /^u8 rtw_ssmps_wk_cmd\(/ || \
	     /^u8 rtw_dm_ra_mask_wk_cmd\(/ || /^void rtw_dm_ra_mask_hdl\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_cmd.c >> $@
	awk '/^u8 rtw_sta_media_status_rpt_cmd\(/ || /^inline void rtw_sta_media_status_rpt_cmd_hdl\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme.c >> $@
	@# the expiry: the authentication list's, and the walk of the associated stations
	awk '/^u8 chk_sta_is_alive\(struct sta_info \*psta\)$$/ || /^static void expire_auth_list\(/ || /^void\texpire_timeout_chk\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_ap.c >> $@
	@# the receive walk's handlers of an Authentication frame and an Association Request
	awk '/^unsigned int OnAuth\(/ || /^unsigned int OnAssocReq\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme_ext.c >> $@
	@for f in 'u8 chk_sta_is_alive\(struct sta_info \*psta\)$$' 'static void expire_auth_list\(' 'void	expire_timeout_chk\(' 'unsigned int OnAuth\(' 'unsigned int OnAssocReq\(' 'u16 rtw_aid_alloc\(' 'u8 rtw_ssmps_wk_hdl\(' 'u8 rtw_ssmps_wk_cmd\(' 'u8 rtw_dm_ra_mask_wk_cmd\(' 'void rtw_dm_ra_mask_hdl\(' \
		'u8 rtw_sta_media_status_rpt_cmd\(' 'inline void rtw_sta_media_status_rpt_cmd_hdl\(' '#define stainfo_offset_valid\(offset\) ' 'inline int rtw_stainfo_offset\(' 'inline struct sta_info \*rtw_get_stainfo_by_offset\(' \
		'static void rtw_stainfo_start_use\(' 'static struct sta_info \*rtw_alloc_stainfo_entry\(' 'void rtw_bcmc_sta_restart\(' 'struct	sta_info \*rtw_alloc_stainfo\(' \
		'struct rtw_sta_drain_arg \{' 'static const struct rtw_sta_drain rtw_sta_drains\[\] = \{' 'static bool rtw_sta_retire\(' 'static void rtw_sta_reap\(' 'static bool rtw_sta_entry_free\(' \
		'u32	rtw_free_stainfo\(' 'bool rtw_free_stainfo_session\(' 'struct sta_info \*rtw_get_stainfo_locked\(' 'struct sta_info \*rtw_get_stainfo\(' \
		'struct sta_info \*rtw_get_stainfo_session\(' 'struct sta_info \*rtw_get_bcmc_stainfo\(' 'void rtw_free_all_stainfo\(' \
		'void rtw_stainfo_shutdown_all\(' 'u32	_rtw_free_sta_priv\(' 'u32 rtw_init_bcmc_stainfo\(' 'void stop_sta_xmit\(' 'static u8 xmit_enqueue\(' 'static void xmit_dequeue\(' 'void rtw_xmit_dequeue_callback\(' \
		'void rtw_xmit_queue_set\(' 'void rtw_xmit_queue_clear\(' 'u64 rtw_tx_key_sta_end\(' 'void rtw_stop_cmd_thread\(' 'void rtw_cmd_request\(' 'static void rtw_cmd_run_requests\(' \
		'bool rtw_sta_session_is_locked\(' 'bool rtw_sta_cmd_session\(' 'bool rtw_sta_cmd_due\(' 'static void rtw_ssmps_set\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract.h: '$$f' not found once in the sources"; rm -f $@; exit 1; }; done

clean:
	rm -rf $(OUT) extract_txkey.h extract_pool.h extract.h *.dSYM
