# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the frames the module parameter rtw_inject_raw lets the
# injection entry send. They compile the header the module itself is built
# from (../../include/rtw_inject_raw.h), the functions that read an injected
# frame once it is in a management buffer and the entry that places it,
# cut out of the driver's own source files, not copies.
#
#   make check          the source check (raw-sites), then the length rule
#                       for every length and parameter value, the readers on
#                       frames of every length from one byte up in buffers of
#                       exactly the room the driver gives them, the rate a
#                       radiotap header asks for over every value of its
#                       fields, the entry on frames of every length from none
#                       up placed every way it places them, and ITERS random
#                       transfers of short frames, under ASan and UBSan; and
#                       make untouched: a frame that asks for no newer field
#                       built byte for byte as 31b3976ea built it
#   make mutants        proof that the tests can fail: every change mutants.sh
#                       makes to the header or to the driver must fail the run
#
CC ?= cc
ITERS ?= 20000
SEED ?= 0
INC ?= ../../include
CORE ?= ../../core
HAL ?= ../../hal
USB ?= $(HAL)/rtl8814a/usb
# where the cut functions go: mutants.sh builds from a scratch copy of the driver into a directory of its own
GEN ?= gen

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
# a queue chosen per injected frame (rtw_inject_queue.h) is in some trees and not in others: the tests take either
QUEUE_H := $(wildcard $(INC)/rtw_inject_queue.h)
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC) -iquote $(GEN) \
	$(if $(QUEUE_H),-DSHIM_INJECT_QUEUE)
OUT := inject_raw_test
# the same tests on a build without CONFIG_BEAMFORMING, which has no VHT group fields to write
OUT_NOBF := inject_raw_test_nobf
EXTRACTS := $(GEN)/xmit_extract.h $(GEN)/mlme_extract.h $(GEN)/rate_extract.h $(GEN)/entry_extract.h $(GEN)/desc_extract.h

.PHONY: check raw-sites mutants clean untouched untouched-record

check: raw-sites $(OUT) $(OUT_NOBF) untouched
	./$(OUT) $(ITERS) $(SEED)
	./$(OUT_NOBF) $(ITERS) $(SEED)

# An injected frame that asks for none of the newer fields, against the tree
# it was first sent from: untouched.c, built from this tree, must print the
# lines it printed built from 31b3976ea, byte for byte (untouched.31b3976ea.txt,
# written by make untouched-record BASE=<a git archive of 31b3976ea>).
UNTOUCHED := untouched_test
UNTOUCHED_BASE := 31b3976ea
UNTOUCHED_EXTRACTS := $(GEN)/xmit_common.h $(GEN)/mlme_extract.h $(GEN)/rate_extract.h $(GEN)/desc_extract.h

$(UNTOUCHED): untouched.c shim.h $(UNTOUCHED_EXTRACTS) $(INC)/rtw_inject_raw.h $(INC)/rtw_mgnt_agg.h $(QUEUE_H)
	$(CC) $(CFLAGS) -o $@ untouched.c

untouched: $(UNTOUCHED)
	$(abspath $(UNTOUCHED)) > $(GEN)/untouched.out
	@diff -u untouched.$(UNTOUCHED_BASE).txt $(GEN)/untouched.out > $(GEN)/untouched.diff || \
		{ head -20 $(GEN)/untouched.diff; echo "untouched: a frame that asks for no newer field is not built as at $(UNTOUCHED_BASE)"; exit 1; }
	@echo "untouched: $$(wc -l < $(GEN)/untouched.out | tr -d ' ') frames built as at $(UNTOUCHED_BASE), byte for byte"

untouched-record:
	@[ -f "$(BASE)/core/rtw_xmit.c" ] || { echo "untouched-record: BASE=<a git archive of $(UNTOUCHED_BASE)>"; exit 2; }
	$(MAKE) INC=$(abspath $(BASE))/include CORE=$(abspath $(BASE))/core HAL=$(abspath $(BASE))/hal \
		GEN=$(abspath $(GEN))/base UNTOUCHED=$(abspath $(GEN))/base/$(UNTOUCHED) $(abspath $(GEN))/base/$(UNTOUCHED)
	$(abspath $(GEN))/base/$(UNTOUCHED) > untouched.$(UNTOUCHED_BASE).txt

# The readers above as both trees have them, for untouched.c: the cut of
# xmit_extract.h without the radiotap field reader (the requests here are
# filled by hand), required to hold only what 31b3976ea has.
$(GEN)/xmit_common.h: $(CORE)/rtw_xmit.c
	@mkdir -p $(GEN)
	awk '/^#define RTW_INJECT_(SEQ_END|FCS_LEN|RETRY_LIMIT_MAX|RETRY_LIMIT_ACK|IGN_[A-Z_]+|GROUP_ID_MAX|PARTIAL_AID_MAX)[ \t]/ { print } \
	     /^enum rtw_inject_rate_kind \{/ || /^struct rtw_inject_(req|rate) \{/ { s = 1 } \
	     s { print } s && /^};/ { s = 0; print "" } \
	     /^static (bool|int|void|u8) rtw_inject_(rts_answered|sc|group_ok|legacy_rate|resolve_rate|set_rate|fill_attrib)\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@for f in 'enum rtw_inject_rate_kind {' 'struct rtw_inject_req {' 'struct rtw_inject_rate {' \
		'static bool rtw_inject_legacy_rate(' 'static int rtw_inject_resolve_rate(' \
		'static void rtw_inject_set_rate(' 'static void rtw_inject_fill_attrib(' '#define RTW_INJECT_SEQ_END'; do \
		grep -qF "$$f" $@ || { echo "xmit_common.h: $$f not found in $<"; rm -f $@; exit 1; }; done

# Source checks: what the tests take from the driver.
#
# The parameter is read in one place in core and hal: the entry, which
# test_entry() in main.c runs on the host (once per frame, ahead of every
# read of the frame, the skb read up to the frame's end only, the header
# room cleared on both ways a frame is placed: all of it checked on what
# the entry does, not on how its lines read). What the stand-ins in shim.h
# and entry.h take from elsewhere: the HAL reserves at least a
# three-address header for a frame in a shared transfer, the management
# frame protection is not run on injected frames, and the values copied
# from driver headers.
raw-sites: $(CORE)/rtw_xmit.c $(USB)/rtl8814au_xmit.c $(HAL)/hal_intf.c $(INC)/hal_com.h $(INC)/wifi.h $(INC)/ieee80211.h $(INC)/rtw_xmit.h $(INC)/rtw_rf.h $(INC)/cmn_info/rtw_sta_info.h
	@r=$$(cat $(CORE)/*.c $(HAL)/*.c $(USB)/*.c | grep -Ec 'rtw_inject_raw([^._a-z]|$$)'); \
	 [ "$$r" = 1 ] || \
		{ echo "raw-sites: the parameter is read at $$r places in core and hal (1 wanted: the entry)"; exit 1; }
	@awk '/^u8 \*rtl8814au_mgnt_agg_reserve\(/ { p = 1 } \
	      p && /^}/ { exit } \
	      p && /^\tif \(len < WLAN_HDR_A3_LEN\)$$/ { c = 1; next } \
	      p && c == 1 { c = /^\t\tlen = WLAN_HDR_A3_LEN;$$/ ? 2 : -1; next } \
	      p && c == 2 && /^\tif \(!rtw_mgnt_agg_layout_fits\(layout, TXDESC_SIZE, len, XMIT_EXTBUF_SHARE_SZ\)\)$$/ { c = 3; next } \
	      END { exit c != 3 }' $(USB)/rtl8814au_xmit.c || \
		{ echo "raw-sites: a frame added to a shared transfer does not get at least the room of a three-address header reserved (entry.h reserves that much)"; exit 1; }
	@awk '/^s32[ \t]+rtw_hal_mgnt_xmit\(/ { p = 1 } \
	      p && /^}/ { exit } \
	      p && /^\tif \(!pmgntframe->attrib.inject.injected &&$$/ { c = 1 } \
	      p && !/^[ \t]*\/?\*/ && /rtw_mgmt_xmitframe_coalesce\(/ { if (c != 1) bad = 1; n++ } \
	      END { exit !(c == 1 && n == 1 && !bad) }' $(HAL)/hal_intf.c || \
		{ echo "raw-sites: rtw_hal_mgnt_xmit() does not keep injected frames away from the management frame protection, which does header arithmetic on the frame"; exit 1; }
	@for c in \
		'wifi.h:^[[:space:]]*#define[[:space:]]+WLAN_HDR_A3_LEN[[:space:]]+24[[:space:]]*$$' \
		'wifi.h:^[[:space:]]*#define[[:space:]]+GetSequence\(pbuf\)[[:space:]]+\(cpu_to_le16\(\*\(unsigned[[:space:]]+short[[:space:]]+\*\)\(\(SIZE_PTR\)\(pbuf\)[[:space:]]+\+[[:space:]]+22\)\)[[:space:]]+>>[[:space:]]+4\)[[:space:]]*$$' \
		'wifi.h:^[[:space:]]*#define[[:space:]]+GetAddr1Ptr\(pbuf\)[[:space:]]+\(\(unsigned[[:space:]]+char[[:space:]]+\*\)\(\(SIZE_PTR\)\(pbuf\)[[:space:]]+\+[[:space:]]+4\)\)[[:space:]]*$$' \
		'wifi.h:^[[:space:]]*#define[[:space:]]+get_addr2_ptr\(pbuf\)[[:space:]]+\(\(unsigned[[:space:]]+char[[:space:]]+\*\)\(\(SIZE_PTR\)\(pbuf\)[[:space:]]+\+[[:space:]]+10\)\)[[:space:]]*$$' \
		'ieee80211.h:^[[:space:]]*#define[[:space:]]+RTW_IEEE80211_FCTL_FTYPE[[:space:]]+0x000c[[:space:]]*$$' \
		'ieee80211.h:^[[:space:]]*#define[[:space:]]+RTW_IEEE80211_FTYPE_CTL[[:space:]]+0x0004[[:space:]]*$$' \
		'rtw_xmit.h:^[[:space:]]*#define[[:space:]]+TXDESC_SIZE[[:space:]]+40[[:space:]]*$$' \
		'rtw_xmit.h:^[[:space:]]*#define[[:space:]]+PACKET_OFFSET_SZ[[:space:]]+\(8\)[[:space:]]*$$' \
		'rtw_xmit.h:^[[:space:]]*#define[[:space:]]+TXDESC_OFFSET[[:space:]]+\(TXDESC_SIZE[[:space:]]+\+[[:space:]]+PACKET_OFFSET_SZ\)[[:space:]]*$$' \
		'rtw_xmit.h:^[[:space:]]*#define[[:space:]]+WLANHDR_OFFSET[[:space:]]+64[[:space:]]*$$' \
		'rtw_xmit.h:^[[:space:]]*#define[[:space:]]+XMIT_EXTBUF_ALLOC_SZ[[:space:]]+\(2048\)[[:space:]]*$$' \
		'rtw_xmit.h:^[[:space:]]*#define[[:space:]]+XMIT_EXTBUF_SHARE_SZ[[:space:]]+\(7680\)[[:space:]]*$$' \
		'rtw_xmit.h:^[[:space:]]*#define[[:space:]]+DATA_FRAMETAG[[:space:]]+0x01[[:space:]]*$$' \
		'rtw_xmit.h:^[[:space:]]*#define[[:space:]]+MGNT_FRAMETAG[[:space:]]+0x03[[:space:]]*$$' \
		'hal_com.h:^[[:space:]]*#define[[:space:]]+QSLT_MGNT[[:space:]]+0x12[[:space:]]*$$' \
		'rtw_rf.h:^[[:space:]]*BAND_ON_2_4G[[:space:]]+=[[:space:]]+0,[[:space:]]*$$' \
		'rtw_rf.h:^[[:space:]]*BAND_ON_5G[[:space:]]+=[[:space:]]+1,[[:space:]]*$$' \
		'cmn_info/rtw_sta_info.h:^[[:space:]]*CHANNEL_WIDTH_20[[:space:]]+=[[:space:]]+0,[[:space:]]*$$' \
		'cmn_info/rtw_sta_info.h:^[[:space:]]*CHANNEL_WIDTH_40[[:space:]]+=[[:space:]]+1,[[:space:]]*$$' \
		'cmn_info/rtw_sta_info.h:^[[:space:]]*CHANNEL_WIDTH_80[[:space:]]+=[[:space:]]+2,[[:space:]]*$$' \
		'cmn_info/rtw_sta_info.h:^[[:space:]]*CHANNEL_WIDTH_160[[:space:]]+=[[:space:]]+3,[[:space:]]*$$'; do \
		grep -Eq "$${c#*:}" "$(INC)/$${c%%:*}" || { echo "raw-sites: shim.h differs from $${c%%:*}: $${c#*:}"; exit 1; }; done

$(OUT): main.c shim.h entry.h $(EXTRACTS) $(INC)/rtw_inject_raw.h $(INC)/rtw_mgnt_agg.h $(QUEUE_H)
	$(CC) $(CFLAGS) -o $@ main.c

$(OUT_NOBF): main.c shim.h entry.h $(EXTRACTS) $(INC)/rtw_inject_raw.h $(INC)/rtw_mgnt_agg.h $(QUEUE_H)
	$(CC) $(CFLAGS) -DINJECT_TEST_NO_BEAMFORMING -o $@ main.c

# The injection entry, cut out whole: rtw_monitor_xmit_one() and the two
# functions of the same file it calls to place a frame in a shared transfer
# and to drop one, with the values it returns.
$(GEN)/entry_extract.h: $(CORE)/rtw_xmit.c
	@mkdir -p $(GEN)
	awk '/^#define RTW_MON_XMIT_(DONE|NOBUF)[ \t]/ { print } \
	     /^static (bool|int|void) (rtw_mon_agg_append|rtw_mon_xmit_drop|rtw_monitor_xmit_one)\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@for f in '#define RTW_MON_XMIT_DONE' '#define RTW_MON_XMIT_NOBUF' 'static bool rtw_mon_agg_append(' \
		'static void rtw_mon_xmit_drop(' 'static int rtw_monitor_xmit_one('; do \
		grep -qF "$$f" $@ || { echo "entry_extract.h: $$f not found in $<"; rm -f $@; exit 1; }; done

# The readers of an injected frame, cut out of their source files whole: the
# rate the frame asks for, its attributes, and the addresses the descriptor
# is filled from.
$(GEN)/xmit_extract.h: $(CORE)/rtw_xmit.c
	@mkdir -p $(GEN)
	awk '/^#define RTW_INJECT_(SEQ_END|FCS_LEN|RETRY_LIMIT_MAX|RETRY_LIMIT_ACK|IGN_[A-Z_]+|GROUP_ID_MAX|PARTIAL_AID_MAX)[ \t]/ { print } \
	     /^enum rtw_inject_rate_kind \{/ || /^struct rtw_inject_(req|rate) \{/ { s = 1 } \
	     s { print } s && /^};/ { s = 0; print "" } \
	     /^static (bool|int|void|u8) rtw_inject_(ignored_field|req_field|req_done|rts_answered|sc|group_ok|legacy_rate|resolve_rate|set_rate|fill_attrib)\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@for f in 'enum rtw_inject_rate_kind {' 'struct rtw_inject_req {' 'struct rtw_inject_rate {' \
		'static u8 rtw_inject_ignored_field(' 'static void rtw_inject_req_field(' \
		'static void rtw_inject_req_done(' 'static bool rtw_inject_rts_answered(' \
		'static u8 rtw_inject_sc(' 'static bool rtw_inject_group_ok(' \
		'static bool rtw_inject_legacy_rate(' 'static int rtw_inject_resolve_rate(' \
		'static void rtw_inject_set_rate(' 'static void rtw_inject_fill_attrib(' \
		'#define RTW_INJECT_SEQ_END' '#define RTW_INJECT_IGN_TX_POWER' '#define RTW_INJECT_GROUP_ID_MAX'; do \
		grep -qF "$$f" $@ || { echo "xmit_extract.h: $$f not found in $<"; rm -f $@; exit 1; }; done

# The descriptor an injected frame gets from what it asked for: the fill of
# the injection settings and the bandwidth and sub-channel mappings it
# calls, cut out of the HAL whole, with the descriptor's field macros and
# the sub-channel codes of the driver's headers.
$(GEN)/desc_extract.h: $(USB)/rtl8814au_xmit.c $(HAL)/rtl8814a/rtl8814a_xmit.c $(INC)/rtl8814a_xmit.h $(INC)/rtw_rf.h $(INC)/wlan_bssdef.h $(INC)/hal_com.h
	@mkdir -p $(GEN)
	{ awk '/^#define SET_TX_DESC_[A-Z0-9_]+_8814A\(/ { print }' $(INC)/rtl8814a_xmit.h; \
	  awk '/^#define HAL_PRIME_CHNL_OFFSET_(DONT_CARE|LOWER|UPPER)[ \t]/ { print } \
	       /^typedef enum _VHT_DATA_SC \{/ { s = 1 } s { print } s && /^}/ { s = 0; print "" }' $(INC)/rtw_rf.h; \
	  awk '/^enum VCS_TYPE \{/ { s = 1 } s { print } s && /^};/ { s = 0; print "" }' $(INC)/wlan_bssdef.h; \
	  awk '/^#define DESC_RATE24M[ \t]/ { print }' $(INC)/hal_com.h; \
	  awk '/^u8$$/ { u = 1; next } u && /^(BW|SC)Mapping_8814\($$/ { print "u8"; p = 1 } { u = 0 } \
	       p { print } p && /^}/ { p = 0; print "" }' $(HAL)/rtl8814a/rtl8814a_xmit.c; \
	  awk '/^static void rtl8814au_fill_txdesc_inject\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(USB)/rtl8814au_xmit.c; \
	} > $@
	@for f in 'static void rtl8814au_fill_txdesc_inject(' 'BWMapping_8814(' 'SCMapping_8814(' \
		'VHT_DATA_SC_40_LOWER_OF_80MHZ' '#define HAL_PRIME_CHNL_OFFSET_UPPER' 'CTS_TO_SELF' '#define DESC_RATE24M' \
		'#define SET_TX_DESC_DATA_SC_8814A(' '#define SET_TX_DESC_RTS_ENABLE_8814A(' '#define SET_TX_DESC_CTS2SELF_8814A('; do \
		grep -qF "$$f" $@ || { echo "desc_extract.h: $$f not found in the HAL or its headers"; rm -f $@; exit 1; }; done

$(GEN)/mlme_extract.h: $(CORE)/rtw_mlme_ext.c
	@mkdir -p $(GEN)
	awk '/^void update_mgntframe_attrib_addr\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q '^void update_mgntframe_attrib_addr(' $@ || \
		{ echo "mlme_extract.h: update_mgntframe_attrib_addr() not found in $<"; rm -f $@; exit 1; }

$(GEN)/rate_extract.h: $(INC)/ieee80211.h
	@mkdir -p $(GEN)
	awk '/^enum MGN_RATE \{/ { s = 1 } s { print } s && /^};/ { s = 0; print "" } \
	     /^#define IS_(HT|VHT|CCK|OFDM)_RATE\(/ { print }' $< > $@
	@grep -q '^enum MGN_RATE {' $@ && [ "$$(grep -c '^#define IS_' $@)" = 4 ] || \
		{ echo "rate_extract.h: enum MGN_RATE or the IS_*_RATE() tests not found in $<"; rm -f $@; exit 1; }

mutants:
	sh mutants.sh

clean:
	rm -rf $(OUT) $(OUT_NOBF) $(UNTOUCHED) gen *.dSYM mutant.*
