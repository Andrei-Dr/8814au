# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the length rules the RX path applies to the body of a
# frame behind the parser (../../include/rtw_rx_body.h). They compile the
# header the module itself is built from, not a copy, and run every rule on
# buffers of exactly the length it allows, under ASan and UBSan.
#
#   make check          fixed cases + ITERS random rounds; the cases of the
#                       functions cut out of the source (test_cut.c); and in
#                       the source, the readers go by the rules (make wiring)
#   make mutants        remove each rule from a scratch copy of the header or
#                       of the source in turn; every such run must fail
#
CC ?= cc
ITERS ?= 200000
SEED ?= 0
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-missing-field-initializers
# rxparse_host.h: the kernel types the RX parser headers use, in user space
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC) -iquote ../rx-parser-test

SRCS := test_eapol.c test_tcp.c test_mic.c test_llc.c test_mgmt.c test_defrag.c
HDRS := t.h $(INC)/rtw_rx_body.h $(INC)/rtw_sta_session.h $(INC)/rtw_rx_frame.h $(INC)/rtw_rx_defrag.h $(INC)/rtw_rx_pn.h
OUT ?= rxbody_test

# The reassembly of fragments and the Michael MIC check, cut out of
# core/rtw_recv.c whole (with the helpers of include/rtw_recv.h and
# rtw_security.h they call), run by test_cut.c on the frames of a station it
# stands in for (cut_shim.h). The cut functions keep locals and arguments
# the stand-ins do not use.
CUT ?= rxbody_cut_test
CUT_DEFS := $(CUT).defs.h
CUT_FNS := $(CUT).fns.h
CUT_FROM := $(CORE)/rtw_recv.c $(INC)/rtw_recv.h $(INC)/rtw_security.h $(INC)/osdep_service.h $(INC)/wifi.h \
	$(INC)/ieee80211.h $(INC)/rtw_ethtool_stats.h $(INC)/rtw_rx_trust.h $(INC)/rtw_memneq.h
CUT_CFLAGS = $(CFLAGS) -Wno-unused-parameter -Wno-unused-variable -Wno-unused-but-set-variable
# an opening and a closing parenthesis in a cut_block pattern, out of make's sight
LPAREN := [(]
RPAREN := [)]

# name file out: the line "#define name ..." or "#define name(...) ..." of the file, once
define cut_define
	awk -v n="$(1)" '$$1 == "#define" && ($$2 == n || index($$2, n "(") == 1) { print; c++ } END { if (c != 1) { print "rx-body-test: " n " not defined once in $(2)" > "/dev/stderr"; exit 1 } }' $(2) >> $(3) || { rm -f $(3); exit 1; }
endef
# start-regex file out: from the line matching it to the first line starting
# with "}" after, once (the drop reasons' table is included from here)
define cut_block
	awk -v re="$(1)" '$$0 ~ re { p = 1; c++ } p { sub(/^#include <rtw_ethtool_stats[.]h>$$/, "#include \"rtw_ethtool_stats.h\""); print } p && /^}/ { p = 0 } END { if (c != 1) { print "rx-body-test: " re " not found once in $(2)" > "/dev/stderr"; exit 1 } }' $(2) >> $(3) || { rm -f $(3); exit 1; }
endef

.PHONY: check wiring mutants clean

check: wiring $(OUT) $(CUT)
	./$(OUT) $(ITERS) $(SEED)
	./$(CUT)

$(OUT): main.c $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ main.c $(SRCS)

$(CUT): test_cut.c cut_shim.h t.h $(HDRS) $(CUT_FROM)
	: > $(CUT_DEFS)
	$(call cut_define,_FAIL,$(INC)/osdep_service.h,$(CUT_DEFS))
	$(call cut_define,_SUCCESS,$(INC)/osdep_service.h,$(CUT_DEFS))
	$(call cut_define,_TRUE,$(INC)/osdep_service.h,$(CUT_DEFS))
	$(call cut_define,_FALSE,$(INC)/osdep_service.h,$(CUT_DEFS))
	$(call cut_define,_TKIP_,$(INC)/rtw_security.h,$(CUT_DEFS))
	$(call cut_define,_AES_,$(INC)/rtw_security.h,$(CUT_DEFS))
	$(call cut_define,WEP_KEYS,$(INC)/ieee80211.h,$(CUT_DEFS))
	$(call cut_define,NR_RECVFRAME,$(INC)/rtw_recv.h,$(CUT_DEFS))
	$(call cut_define,GetFrameType,$(INC)/wifi.h,$(CUT_DEFS))
	$(call cut_block,^enum rtw_rx_drop_reason [{],$(INC)/rtw_recv.h,$(CUT_DEFS))
	: > $(CUT_FNS)
	$(call cut_block,^static inline void rtw_rx_drop_n$(LPAREN),$(INC)/rtw_recv.h,$(CUT_FNS))
	$(call cut_block,^static inline void rtw_rx_drop$(LPAREN),$(INC)/rtw_recv.h,$(CUT_FNS))
	$(call cut_block,^__inline static u8 [*]recvframe_pull$(LPAREN),$(INC)/rtw_recv.h,$(CUT_FNS))
	$(call cut_block,^__inline static u8 [*]recvframe_put$(LPAREN),$(INC)/rtw_recv.h,$(CUT_FNS))
	$(call cut_block,^__inline static u8 [*]recvframe_pull_tail$(LPAREN),$(INC)/rtw_recv.h,$(CUT_FNS))
	$(call cut_block,^static inline bool rtw_group_key_slot_ready$(LPAREN),$(INC)/rtw_security.h,$(CUT_FNS))
	$(call cut_block,^sint recvframe_chkmic$(LPAREN).*$(RPAREN)$$,$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static ATOMIC_T [*]rtw_rx_defrag_parked$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static int defrag_parked_full$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static void defrag_q_park$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static void defrag_q_unpark$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static void defrag_q_free$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^union recv_frame [*]recvframe_defrag$(LPAREN).*$(RPAREN)$$,$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static void recvframe_defrag_q_drop$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static void recvframe_defrag_q_expire$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static int recvframe_defrag_q_trusted$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static void recvframe_frag_of$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static u8 recvframe_defrag_continues$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^static int recvframe_defrag_copy$(LPAREN),$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(call cut_block,^union recv_frame [*]recvframe_chk_defrag$(LPAREN).*$(RPAREN)$$,$(CORE)/rtw_recv.c,$(CUT_FNS))
	$(CC) $(CUT_CFLAGS) -DCUT_DEFS='"$(abspath $(CUT_DEFS))"' -DCUT_FNS='"$(abspath $(CUT_FNS))"' -o $@ test_cut.c

# The readers go by the rules, and by nothing else for the length
# (body_sites.awk); the reassembly goes by include/rtw_rx_defrag.h
# (defrag_sites.awk). Both read the code of the functions, not its layout
# (sites_lib.awk).
wiring: sites_lib.awk body_sites.awk defrag_sites.awk $(CORE)/rtw_wlan_util.c $(CORE)/rtw_recv.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_mlme.c $(CORE)/rtw_security.c
	@awk -f sites_lib.awk -f body_sites.awk $(CORE)/rtw_wlan_util.c $(CORE)/rtw_recv.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_mlme.c $(CORE)/rtw_security.c
	@awk -f sites_lib.awk -f defrag_sites.awk $(CORE)/rtw_recv.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(CUT) $(CUT_DEFS) $(CUT_FNS) *.dSYM mutant.*
