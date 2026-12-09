# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the WEXT setters of the security settings
# (CONFIG_RTW_LEGACY_IOCTL). It compiles rtw_set_wpa_ie() cut out of
# os_dep/linux/ioctl_linux.c, the setting epoch's entry cut out of
# os_dep/linux/mlme_linux.c, and the element getters of
# core/rtw_ieee80211.c (../rx-parser-test makes those), not copies.
#
#   make check          the requests a caller can make, under ASan and UBSan:
#                       an element run handed over is read only inside its
#                       buffer, an element that runs past it is refused, a
#                       refused request begins no setting and writes none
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

.PHONY: check mutants clean FORCE

check: $(OUT)
	./$(OUT)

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
setters_extract.h: $(OSDEP)/ioctl_linux.c $(OSDEP)/mlme_linux.c Makefile
	: > $@
	@for f in '^void rtw_sec_next_setting[(]' "$(OSDEP)/mlme_linux.c" \
	          '^static int rtw_set_wpa_ie[(]' "$(OSDEP)/ioctl_linux.c"; do \
		if [ -z "$$re" ]; then re=$$f; continue; fi; \
		awk -v re="$$re" '!n && $$0 ~ re { p = 1; n = 1 } p { print } p && /^}/ { p = 0; print "" } \
		     END { exit !n }' "$$f" >> $@ || { echo "setters_extract.h: $$re not found in $$f"; rm -f $@; exit 1; }; \
		re=; \
	done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) setters_defs.h setters_extract.h *.dSYM mutant.tmp
