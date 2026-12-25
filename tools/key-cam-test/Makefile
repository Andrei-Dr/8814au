# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a group key or WEP default key puts into the
# security CAM, and what a deleted one takes out. It compiles rtw_set_key(),
# rtw_shared_key_delete() and rtw_shared_key_cam_remove_cmd() cut out of
# core/rtw_mlme.c, rtw_shared_key_remove() and rtw_shared_key_cam_cipher() of
# core/rtw_security.c and the key ID tests of include/rtw_security.h,
# setkey_remove() of core/rtw_mlme_ext.c (what the set-key handler does with
# the removal command) and the CAM cache's allocation and search of
# core/rtw_wlan_util.c, not copies, over a CAM cache filled as the set-key
# handlers fill it.
#
#   make check          under ASan and UBSan: an entry is written for a key
#                       a key ID holds, of that key's cipher, never from a key
#                       ID that holds none; a key ID's group key and WEP
#                       default key leave the table and the CAM whatever the
#                       cipher is now, each CAM entry found by the cipher it
#                       was written with; the pairwise entry under the same
#                       address and key ID, and an entry of another cipher,
#                       stay, on a station (dynamic WEP too) and on an AP. The
#                       WEP key requests of cfg80211 refuse a key for a WPA or
#                       RSN association or BSS in place, and an AP's WEP key
#                       and group key reach the CAM through rtw_set_key(),
#                       from what the key ID holds (wep_sites.awk)
#                       Every function that writes the CAM or hands a key to a
#                       writer is listed; a direct write elsewhere fails, and
#                       a group key writer around rtw_set_key() stands only
#                       where include/drv_conf.h stops every build that
#                       reaches it (cam_writers.awk)
#                       With CONFIG_CONCURRENT_MODE (key_cam_mi_test): the CAM
#                       entry an AP's broadcast station reserves stays its own
#                       until that station goes, whatever key leaves it; no key
#                       of another interface lands in it; it holds the WEP key
#                       of the TX key ID; nothing is written past the table
#                       A CAM with no free entry refuses a station's key with
#                       no kernel warning, and says so at most once per 5 s
#   make mutants       undo one of those rules at a time in a scratch copy
#                       of the source; every such run of make check must fail
#                       (MUTANT_ONLY=<text> narrows them to the names that
#                       hold it, MUTANT_JOBS=<n> runs n at once, each in a
#                       copy of its own), after the runner's own tests
#   make selftest      the runner's own tests (selftest.sh): mutants.sh on a
#                       small tree of its own
#
CC ?= cc
export LC_ALL := C
INC ?= ../../include
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux
SRC ?= ../..

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-missing-field-initializers \
	-Wno-pointer-sign -Wno-unused-function
# the CAM helpers are "inline" with external linkage: one definition each, as in the module.
# CONFIG_RTW_DEBUG as the default build sets it (the root Makefile); in the cut text only
# rtw_cam_full_log_ok() reads it.
CFLAGS := -std=gnu11 -fgnu89-inline -O1 -g -fno-omit-frame-pointer -fno-inline $(WARN) $(SAN) -iquote . \
	-DCONFIG_RTW_DEBUG
OUT := key_cam_test
MI_OUT := key_cam_mi_test

.PHONY: check wiring mutants selftest clean

check: $(OUT) $(MI_OUT) wiring
	./$(OUT)
	./$(MI_OUT)

# the WEP key requests of cfg80211, which are not compiled here (wep_sites.awk),
# and every writer of the security CAM in the whole source (cam_writers.awk)
wiring:
	@awk -f wep_sites.awk $(OSDEP)/ioctl_cfg80211.c $(OSDEP)/ioctl_linux.c
	@find $(SRC)/core $(SRC)/hal $(SRC)/os_dep $(SRC)/platform $(SRC)/include -name '*.[ch]' | sort | xargs awk -f cam_writers.awk

$(OUT): main.c cam_shim.h cam_defs.h cam_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# the same functions built with CONFIG_CONCURRENT_MODE, two interfaces on one CAM
$(MI_OUT): mi_test.c mi_shim.h cam_shim.h cam_defs.h mi_extract.h
	$(CC) $(CFLAGS) -DCONFIG_CONCURRENT_MODE -o $@ mi_test.c

# The constants by name (the first definition of each), and the structs of the
# CAM cache and of the set-key command as blocks.
DEF_MACROS := _NO_PRIVACY_ _WEP40_ _TKIP_ _AES_ _WEP104_ is_wep_enc WEP_KEYS BIP_MAX_KEYID \
	_HW_STATE_NOLINK_ _HW_STATE_ADHOC_ _HW_STATE_STATION_ _HW_STATE_AP_ WIFI_FW_NULL_STATE \
	WIFI_FW_STATION_STATE WIFI_FW_AP_STATE WIFI_FW_ADHOC_STATE WIFI_FW_ASSOC_SUCCESS \
	SEC_CAP_CHK_BMC SEC_CAM_ENT_NUM_SW_LIMIT H2C_SUCCESS H2C_PARAMETERS_ERROR MAC_FMT MAC_ARG BIT0 BIT6 \
	INVALID_SEC_MAC_CAM_ID RTW_DEFAULT_MGMT_MACID SEC_STATUS_STA_PK_GK_CONFLICT_DIS_BMC_SEARCH
DEF_HDRS := $(addprefix $(INC)/,rtw_security.h ieee80211.h rtw_mlme_ext.h drv_types.h drv_conf.h rtw_cmd.h \
	osdep_service.h)
DEF_BLOCKS := 'struct sec_cam_bmp {' 'struct cam_ctl_t {' 'struct sec_cam_ent {' 'struct setkey_parm {' \
	'struct set_stakey_parm {'
cam_defs.h: $(DEF_HDRS) Makefile
	awk -v names="$(DEF_MACROS)" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) want[a[i]] = 1 } \
	     c { print; c = /\\$$/; next } \
	     /^#define[ \t]/ { s = $$2; sub(/[(].*/, "", s); if ((s in want) && !(s in got)) { print; got[s] = 1; c = /\\$$/ } } \
	     END { for (k in want) if (!(k in got)) { print "cam_defs.h: macro " k " not found" > "/dev/stderr"; bad = 1 } \
	           exit bad }' $(DEF_HDRS) > $@ || { rm -f $@; exit 1; }
	@for b in $(DEF_BLOCKS); do \
		awk -v b="$$b" '!done && $$0 == b { p = 1 } p { print } p && /^}/ { c = 1 } p && c && /;[ \t]*$$/ { p = 0; c = 0; done = 1 } \
		     END { if (!done) { print "cam_defs.h: \"" b "\" not found" > "/dev/stderr"; exit 1 } }' \
			$(INC)/drv_types.h $(INC)/rtw_cmd.h >> $@ || { rm -f $@; exit 1; }; \
	done

# The functions, cut out of their source files whole, callees first. One marked ? may be
# absent: the rate limit of the full-CAM line, which a source from before it lacks (its
# rtw_get_camid() does not call it; one that does and lacks it does not compile).
CAM_FUNCS := '^inline bool rtw_sec_camid_is_set[(]' '^inline void rtw_sec_cam_map_set[(]' \
	'^inline void rtw_sec_cam_map_clr[(]' '^bool _rtw_sec_camid_is_used[(]' '^inline bool _rtw_camctl_chk_cap[(]' \
	'^inline bool _rtw_camid_is_gk[(]' '^bool cam_cache_chk[(]' '^s16 _rtw_camid_search[(]' \
	'^s16 rtw_camid_search[(]' '^s16 rtw_camid_search_cipher[(]' '?^static bool rtw_cam_full_log_ok[(]' \
	'^s16 rtw_get_camid[(]' \
	'^s16 rtw_camid_alloc[(]' '^void rtw_camid_free[(]'
cam_extract.h: $(INC)/rtw_security.h $(CORE)/rtw_security.c $(CORE)/rtw_wlan_util.c $(CORE)/rtw_mlme_ext.c \
		$(CORE)/rtw_mlme.c Makefile
	: > $@
	@for f in '^static inline bool rtw_group_key_slot_ready[(]' "$(INC)/rtw_security.h" \
	          '^static inline bool rtw_shared_key_in_place[(]' "$(INC)/rtw_security.h" \
	          '^static inline bool rtw_shared_key_tx_in_use[(]' "$(INC)/rtw_security.h" \
	          '^void rtw_shared_key_remove[(]' "$(CORE)/rtw_security.c" \
	          '^u8 rtw_shared_key_cam_cipher[(]' "$(CORE)/rtw_security.c"; do \
		if [ -z "$$re" ]; then re=$$f; continue; fi; \
		awk -v re="$$re" '!n && $$0 ~ re { p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" } \
		     END { exit !n }' "$$f" >> $@ || { echo "cam_extract.h: $$re not found in $$f"; rm -f $@; exit 1; }; \
		re=; \
	done
	@for re in $(CAM_FUNCS); do \
		opt=; case "$$re" in '?'*) opt=1; re=$${re#?};; esac; \
		awk -v re="$$re" '!n && $$0 ~ re { p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" } \
		     END { exit !n }' "$(CORE)/rtw_wlan_util.c" >> $@ || [ -n "$$opt" ] || \
			{ echo "cam_extract.h: $$re not found in $(CORE)/rtw_wlan_util.c"; rm -f $@; exit 1; }; \
	done
	@for f in '^static void setkey_remove[(]' "$(CORE)/rtw_mlme_ext.c" \
	          '^static void stakey_remove[(]' "$(CORE)/rtw_mlme_ext.c" \
	          '^sint rtw_set_key[(]' "$(CORE)/rtw_mlme.c" \
	          '^sint rtw_shared_key_cam_remove_cmd[(]' "$(CORE)/rtw_mlme.c" \
	          '^int rtw_shared_key_delete[(]' "$(CORE)/rtw_mlme.c"; do \
		if [ -z "$$re" ]; then re=$$f; continue; fi; \
		awk -v re="$$re" '!n && $$0 ~ re { p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" } \
		     END { exit !n }' "$$f" >> $@ || { echo "cam_extract.h: $$re not found in $$f"; rm -f $@; exit 1; }; \
		re=; \
	done

# What a CONFIG_CONCURRENT_MODE build adds, cut after the rest (cam_extract.h):
# the broadcast station's macid and CAM entry, setkey_hdl() itself, the
# entry's release, the id table's pointer to a station entry and its id
# (rtw_macid_unlink(), rtw_release_macid(): the option changes neither), and
# the TX key ID change of an AP's static WEP.
MI_FUNCS := '^inline bool rtw_sec_camid_is_used[(]' '^inline bool rtw_camid_is_gk[(]' \
	'^inline void rtw_iface_bcmc_id_set[(]' '^inline u8 rtw_iface_bcmc_id_get[(]' '^void rtw_alloc_macid[(]' \
	'^void rtw_macid_unlink[(]' '^void rtw_release_macid[(]' '^inline void rtw_macid_ctl_init[(]'
MI_OTHER := '^void rtw_ap_bcmc_sta_flush[(]' "$(CORE)/rtw_ap.c" '^u8 setkey_hdl[(]' "$(CORE)/rtw_mlme_ext.c" \
	'^void rtw_wep_tx_key_refresh[(]' "$(CORE)/rtw_mlme.c"
mi_extract.h: cam_extract.h $(CORE)/rtw_wlan_util.c $(CORE)/rtw_ap.c $(CORE)/rtw_mlme_ext.c $(CORE)/rtw_mlme.c Makefile
	cp cam_extract.h $@
	@for re in $(MI_FUNCS); do \
		awk -v re="$$re" '!n && $$0 ~ re { p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" } \
		     END { exit !n }' "$(CORE)/rtw_wlan_util.c" >> $@ || \
			{ echo "mi_extract.h: $$re not found in $(CORE)/rtw_wlan_util.c"; rm -f $@; exit 1; }; \
	done
	@for f in $(MI_OTHER); do \
		if [ -z "$$re" ]; then re=$$f; continue; fi; \
		awk -v re="$$re" '!n && $$0 ~ re { p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" } \
		     END { exit !n }' "$$f" >> $@ || { echo "mi_extract.h: $$re not found in $$f"; rm -f $@; exit 1; }; \
		re=; \
	done

mutants: selftest
	sh ./mutants.sh

selftest:
	sh ./selftest.sh

clean:
	rm -rf $(OUT) $(MI_OUT) cam_defs.h cam_extract.h mi_extract.h *.dSYM mutant.tmp
