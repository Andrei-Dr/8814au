# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a channel switch request of a TDLS peer may do:
# the module's own On_TDLS_Ch_Switch_Req() and the helper it walks a frame's
# elements with, cut out of core/rtw_tdls.c whole (not copied) and run
# against frames, with the
# rest of the driver as recorders (shim.h); the rule of the channel set it
# answers by is the driver's own text again (rtw_chset_ch_rule(), cut out of
# core/rtw_mlme_ext.c). Only a build with CONFIG_TDLS and
# CONFIG_TDLS_CH_SW compiles the handler, and the default build has
# neither: this test is what runs it.
#
#   make check     every case in a process of its own, under ASan and UBSan:
#                  a request is stored only when the channel set has what it
#                  names, off the link's own channel only where the station
#                  may be the first to transmit, and a refused request
#                  stores nothing, also one refused for how its frame ends
#   make mutants   take each of those rules out of a scratch copy of the
#                  source in turn; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
# the host's types for the driver's own text (rxparse_host.h)
RXP ?= ../rx-parser-test

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
# the cut-out functions keep locals and parameters the recorders leave unused
CUT_WARN := -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-parameter -Wno-unused-function -Wno-sign-compare
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(CUT_WARN) $(SAN) -iquote . -iquote $(INC) -iquote $(RXP)
OUT := tdls_chsw_test

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h extract.h rule_extract.h $(RXP)/rxparse_host.h $(INC)/rtw_chplan_rules.h
	$(CC) $(CFLAGS) -o $@ main.c

# The constants of shim.h, as the driver's headers have them, and the element
# header it copies, text for text; then the handler and its helper, cut out
# whole.
extract.h: $(CORE)/rtw_tdls.c shim.h
	@for c in 'wifi.h:EID_SecondaryChnlOffset[[:space:]]+= 62,' 'wifi.h:#define _LINK_ID_IE_[[:space:]]+101$$' \
		'wifi.h:#define _CH_SWITCH_TIMING_[[:space:]]+104$$' 'rtw_rf.h:EXTCHNL_OFFSET_UPPER = 1,' 'rtw_rf.h:EXTCHNL_OFFSET_LOWER = 3,' \
		'rtw_rf.h:#define HAL_PRIME_CHNL_OFFSET_DONT_CARE[[:space:]]+0$$' 'rtw_rf.h:#define HAL_PRIME_CHNL_OFFSET_LOWER[[:space:]]+1$$' \
		'rtw_rf.h:#define HAL_PRIME_CHNL_OFFSET_UPPER[[:space:]]+2$$' 'rtw_rf.h:BAND_ON_5G = 1,' \
		'ethernet.h:#define LLC_HEADER_SIZE[[:space:]]+6[[:space:]]' 'ieee80211.h:#define ETH_TYPE_LEN[[:space:]]+2$$' \
		'ieee80211.h:#define PAYLOAD_TYPE_LEN[[:space:]]+1$$' 'rtw_tdls.h:#define[[:space:]]+TDLS_CH_SWITCH_TIME[[:space:]]+15$$' \
		'rtw_tdls.h:#define[[:space:]]+TDLS_CH_SWITCH_TIMEOUT[[:space:]]+30$$' 'osdep_service.h:#define _FAIL[[:space:]]+0$$' \
		'osdep_service.h:#define _SUCCESS[[:space:]]+1$$' 'cmn_info/rtw_sta_info.h:CHANNEL_WIDTH_20[[:space:]]+= 0,' \
		'cmn_info/rtw_sta_info.h:CHANNEL_WIDTH_40[[:space:]]+= 1,' 'rtw_tdls.h:#define[[:space:]]+TDLS_CH_SWITCH_PREPARE_STATE[[:space:]]+BIT\(15\)' \
		'rtw_tdls.h:#define[[:space:]]+TDLS_CH_SW_INITIATOR_STATE[[:space:]]+BIT\(18\)' \
		'osdep_service.h:#define RTW_GET_LE16\(a\) \(\(u16\) \(\(\(a\)\[1\] << 8\) \| \(a\)\[0\]\)\)'; do \
		f=$${c%%:*}; p=$${c#*:}; grep -Eq "$$p" $(INC)/$$f || { echo "shim.h: '$$p' not in include/$$f"; exit 1; }; done
	@a=$$(awk '/^typedef struct _NDIS_802_11_VARIABLE_IEs \{/ { p = 1 } p { print } p && /^}/ { exit }' $(INC)/wlan_bssdef.h); b=$$(awk '/^typedef struct _NDIS_802_11_VARIABLE_IEs \{/ { p = 1 } p { print } p && /^}/ { exit }' shim.h); \
	 [ -n "$$a" ] && [ "$$a" = "$$b" ] || { echo "shim.h: struct _NDIS_802_11_VARIABLE_IEs is not the text of include/wlan_bssdef.h"; exit 1; }
	LC_ALL=C awk '/^static PNDIS_802_11_VARIABLE_IEs rtw_tdls_ie_at\(/ || /^sint On_TDLS_Ch_Switch_Req\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_tdls.c > $@
	@for f in 'static PNDIS_802_11_VARIABLE_IEs rtw_tdls_ie_at\(' 'sint On_TDLS_Ch_Switch_Req\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract.h: '$$f' not found once in $(CORE)/rtw_tdls.c"; exit 1; }; done

# the rule of the set, cut out whole
rule_extract.h: $(CORE)/rtw_mlme_ext.c
	LC_ALL=C awk '/^unsigned int rtw_chset_ch_rule\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@[ "$$(grep -Ec '^unsigned int rtw_chset_ch_rule\(' $@)" = 1 ] || { echo "$@: rtw_chset_ch_rule() not found once in $<"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OUT).dSYM extract.h rule_extract.h mutant.tmp
