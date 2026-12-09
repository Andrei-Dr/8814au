# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the WEXT setters of the security settings and of the
# scan event builder that hands a scanned network's WPS elements out
# (CONFIG_RTW_LEGACY_IOCTL). It compiles rtw_set_wpa_ie(),
# wpa_set_auth_algs(), rtw_wx_set_enc() and iwe_stream_wps_process() cut
# out of os_dep/linux/ioctl_linux.c, the setting epoch's entry cut out of
# os_dep/linux/mlme_linux.c, and the element getters of
# core/rtw_ieee80211.c (../rx-parser-test makes those), not copies.
#
#   make check          the requests a caller can make, under ASan and UBSan:
#                       an element run handed over is read only inside its
#                       buffer, an element that runs past it is refused, the
#                       WPA and RSN elements are found and parsed anywhere
#                       in the run (the RSN element in force when both), a
#                       refused request begins no setting and writes none,
#                       a scanned element is handed out only whole;
#                       and in the source: rtw_set_encryption() refuses a
#                       key-less WEP key before it begins a setting
#   make mutants        undo one of those rules at a time in a scratch copy
#                       of the source; every such run of make check must fail
#
CC ?= cc
export LC_ALL := C
INC ?= ../../include
OSDEP ?= ../../os_dep/linux
CORE ?= ../../core
RXP ?= ../rx-parser-test

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-missing-field-initializers
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer -fno-inline $(WARN) $(SAN) -iquote . -iquote $(RXP) -iquote $(INC) -idirafter $(INC)
OUT := wext_setter_test

.PHONY: check sources mutants clean FORCE

check: $(OUT) sources
	./$(OUT)

# rtw_set_encryption() (the legacy hostapd interface) is not compiled here.
# A default WEP key for a BSS that is not up begins the start's settings
# (rtw_sec_next_setting()); a key with no key bytes is refused before that,
# and nothing after it can fail for want of memory, so no refusal leaves the
# settings waiting for a start that does not come.
sources: $(OSDEP)/ioctl_linux.c
	@awk '/^static int rtw_set_encryption[(]/ { p = 1 } \
	     p && /strcmp[(]param->u[.]crypt[.]alg, "WEP"[)] == 0 && param->u[.]crypt[.]key_len == 0[)] [{]$$/ { if (!b) r = 1 } \
	     p && /rtw_sec_next_setting[(]padapter[)];/ { b = 1 } \
	     p && b && /rtw_z?malloc[(]/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(r && b && !bad) }' $< || \
		{ echo "sources: rtw_set_encryption() can refuse a WEP key after it began the start's settings"; exit 1; }

$(OUT): main.c wext_shim.h setters_defs.h setters_extract.h $(RXP)/getters_extract.h $(INC)/rtw_rx_ie.h $(INC)/rtw_sec_epoch.h
	$(CC) $(CFLAGS) -o $@ main.c

# the element getters the setters call, made by the parser test from core/rtw_ieee80211.c
$(RXP)/getters_extract.h: FORCE
	@$(MAKE) -s -C $(RXP) getters_extract.h CORE=$(abspath $(CORE)) PARSER_INC=$(abspath $(INC))

# The constants and types the handlers use, cut out of the headers that
# define them: the macros by name (the first definition of each), and the
# enumerations and the WEP key struct as blocks.
DEF_MACROS := MAX_WPA_IE_LEN MAX_WPS_IE_LEN RSN_HEADER_LEN WEP_KEYS AUTH_ALG_OPEN_SYSTEM AUTH_ALG_SHARED_KEY \
	AUTH_ALG_LEAP MFP_INVALID MFP_OPTIONAL MFP_REQUIRED WIFI_UNDER_WPS _NO_PRIVACY_ _WEP40_ _TKIP_ \
	_TKIP_WTMIC_ _AES_ _WEP104_ Ndis802_11AuthModeWPA2PSK _BEACON_IE_OFFSET_ _FIXED_IE_LENGTH_ \
	RTW_IE_DST_SIZE rtw_get_wps_ie
DEF_HDRS := $(addprefix $(INC)/,ieee80211.h rtw_mlme.h rtw_security.h wifi.h)
DEF_BLOCKS := 'typedef enum _NDIS_802_11_AUTHENTICATION_MODE {' 'typedef enum _NDIS_802_11_WEP_STATUS {' \
	'typedef struct _NDIS_802_11_WEP {' 'enum dot11AuthAlgrthmNum {' 'typedef enum _rt_rf_power_state {' 'enum bss_type {'
setters_defs.h: $(DEF_HDRS) $(INC)/wlan_bssdef.h $(INC)/rtw_pwrctrl.h Makefile
	awk -v names="$(DEF_MACROS)" 'BEGIN { n = split(names, a, " "); for (i = 1; i <= n; i++) want[a[i]] = 1 } \
	     c { print; c = /\\$$/; next } \
	     /^#define[ \t]/ { s = $$2; sub(/[(].*/, "", s); if ((s in want) && !(s in got)) { print; got[s] = 1; c = /\\$$/ } } \
	     END { for (k in want) if (!(k in got)) { print "setters_defs.h: macro " k " not found" > "/dev/stderr"; bad = 1 } \
	           exit bad }' $(DEF_HDRS) > $@ || { rm -f $@; exit 1; }
	@for b in $(DEF_BLOCKS); do \
		awk -v b="$$b" '!done && $$0 == b { p = 1 } p { print } p && /^}/ { c = 1 } p && c && /;[ \t]*$$/ { p = 0; c = 0; done = 1 } \
		     END { if (!done) { print "setters_defs.h: \"" b "\" not found" > "/dev/stderr"; exit 1 } }' \
			$(INC)/wlan_bssdef.h $(INC)/rtw_mlme.h $(INC)/rtw_pwrctrl.h >> $@ || { rm -f $@; exit 1; }; \
	done

# The handlers, cut out of their source files whole.
setters_extract.h: $(OSDEP)/ioctl_linux.c $(OSDEP)/mlme_linux.c $(INC)/rtw_security.h Makefile
	: > $@
	@for f in '^static inline u32 rtw_wep_key_len[(]' "$(INC)/rtw_security.h" \
	          '^void rtw_sec_next_setting[(]' "$(OSDEP)/mlme_linux.c" \
	          '^static int rtw_set_wpa_ie[(]' "$(OSDEP)/ioctl_linux.c" \
	          '^static int wpa_set_auth_algs[(]' "$(OSDEP)/ioctl_linux.c" \
	          '^static int rtw_wx_set_enc[(]' "$(OSDEP)/ioctl_linux.c" \
	          '^static inline char [*]iwe_stream_wps_process[(]' "$(OSDEP)/ioctl_linux.c"; do \
		if [ -z "$$re" ]; then re=$$f; continue; fi; \
		awk -v re="$$re" '!n && $$0 ~ re { p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" } \
		     END { exit !n }' "$$f" >> $@ || { echo "setters_extract.h: $$re not found in $$f"; rm -f $@; exit 1; }; \
		re=; \
	done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) setters_defs.h setters_extract.h *.dSYM mutant.tmp
