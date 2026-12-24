# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the TDLS receive path: where recv_func_posthandle(),
# cut out of core/rtw_recv.c whole, hands a frame to the TDLS handlers;
# OnTDLS(), cut out of the same file whole and renamed so that the
# posthandle tests keep their stand-in; and the teardown and traffic
# indication handlers, cut out of core/rtw_tdls.c whole. They run on
# frames copied into buffers of exactly their length under ASan and UBSan.
# They compile the files the module is built from, not copies (CONFIG_TDLS
# and CONFIG_WFD set, as only those builds compile these lines), with the
# calls the functions make stood in for by test_rx.c.
#
#   make check          the cases
#   make mutants        remove each test from a scratch copy of the sources
#                       in turn; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
# the cut functions keep locals and arguments the stand-ins do not use
WARN := -Wall -Wextra -Werror -Wshadow -Wno-missing-field-initializers -Wno-unused-parameter \
	-Wno-unused-variable -Wno-unused-but-set-variable
# rxparse_host.h: the kernel types; t.h: the checks
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC) \
	-iquote ../rx-parser-test -DCONFIG_TDLS -DCONFIG_WFD

OUT ?= tdls_rx_test
EXTRACT := $(OUT).extract.h
SRC := test_rx.c rx_shim.h t.h
CUT_FROM := $(CORE)/rtw_tdls.c $(CORE)/rtw_recv.c $(INC)/ethernet.h $(INC)/ieee80211.h $(INC)/rtw_security.h \
	$(INC)/osdep_service.h $(INC)/rtw_mlme.h $(INC)/rtw_mlme_ext.h $(INC)/rtw_tdls.h $(INC)/rtw_rx_trust.h
# an opening parenthesis in a cut_block pattern, out of make's sight
LPAREN := [(]

# name file: the line "#define name ..." of the file, once
define cut_define
	awk -v n="$(1)" '$$1 == "#define" && $$2 == n { print; c++ } END { if (c != 1) { print "tdls-rx-test: " n " not defined once in $(2)" > "/dev/stderr"; exit 1 } }' $(2) >> $(EXTRACT) || { rm -f $(EXTRACT); exit 1; }
endef
# name file: an enum value "name = v," as a define
define cut_enum
	awk -v n="$(1)" '$$1 == n && $$2 == "=" { v = $$3; sub(/,.*/, "", v); print "#define", n, v; c++ } END { if (c != 1) { print "tdls-rx-test: " n " not found once in $(2)" > "/dev/stderr"; exit 1 } }' $(2) >> $(EXTRACT) || { rm -f $(EXTRACT); exit 1; }
endef
# start-regex file: from the line matching it to the first line starting with "}" after
define cut_block
	awk -v re="$(1)" '$$0 ~ re { p = 1; c++ } p { print } p && /^}/ { p = 0 } END { if (c != 1) { print "tdls-rx-test: " re " not found once in $(2)" > "/dev/stderr"; exit 1 } }' $(2) >> $(EXTRACT) || { rm -f $(EXTRACT); exit 1; }
endef

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): $(SRC) $(CUT_FROM)
	: > $(EXTRACT)
	$(call cut_define,_FAIL,$(INC)/osdep_service.h)
	$(call cut_define,_SUCCESS,$(INC)/osdep_service.h)
	$(call cut_define,_TRUE,$(INC)/osdep_service.h)
	$(call cut_define,_FALSE,$(INC)/osdep_service.h)
	$(call cut_define,_TKIP_,$(INC)/rtw_security.h)
	$(call cut_define,_AES_,$(INC)/rtw_security.h)
	$(call cut_define,TDLS_INITIATOR_STATE,$(INC)/rtw_tdls.h)
	$(call cut_define,TDLS_RESPONDER_STATE,$(INC)/rtw_tdls.h)
	$(call cut_define,TDLS_LINKED_STATE,$(INC)/rtw_tdls.h)
	$(call cut_define,TDLS_RESETUP_RSP_STATE,$(INC)/rtw_tdls.h)
	$(call cut_define,TDLS_RESETUP_CFM_STATE,$(INC)/rtw_tdls.h)
	$(call cut_define,LLC_HEADER_SIZE,$(INC)/ethernet.h)
	$(call cut_define,ETH_TYPE_LEN,$(INC)/ieee80211.h)
	$(call cut_define,PAYLOAD_TYPE_LEN,$(INC)/ieee80211.h)
	$(call cut_define,P80211_OUI_LEN,$(INC)/ieee80211.h)
	$(call cut_block,^struct ieee80211_snap_hdr [{],$(INC)/ieee80211.h)
	$(call cut_define,SNAP_SIZE,$(INC)/ieee80211.h)
	$(call cut_enum,RTW_WLAN_CATEGORY_TDLS,$(INC)/ieee80211.h)
	$(call cut_enum,RTW_WLAN_CATEGORY_P2P,$(INC)/ieee80211.h)
	awk '/^static u8 SNAP_ETH_TYPE_TDLS\[2\] = [{][^}]*[}];/ { print; c++ } END { exit c != 1 }' \
		$(CORE)/rtw_recv.c >> $(EXTRACT) || { echo "tdls-rx-test: SNAP_ETH_TYPE_TDLS not found once"; rm -f $(EXTRACT); exit 1; }
	$(call cut_block,^enum TDLS_ACTION_FIELD [{],$(INC)/ieee80211.h)
	$(call cut_block,^enum TDLS_option [{],$(INC)/rtw_mlme_ext.h)
	$(call cut_block,^struct tdls_txmgmt [{],$(INC)/rtw_mlme.h)
	awk '/^int On_TDLS_Teardown[(]/ { p = 1; c++ } p && /RTW_INFO[(].*Reason code/ && /, reason[)];$$/ { sub(/RTW_INFO[(].*/, "rx_test_sink(reason);"); r++ } p { print } p && /^}/ { p = 0 } END { exit c != 1 || r != 1 }' \
		$(CORE)/rtw_tdls.c >> $(EXTRACT) || { echo "tdls-rx-test: On_TDLS_Teardown or its reason print not found once"; rm -f $(EXTRACT); exit 1; }
	$(call cut_block,^int On_TDLS_Peer_Traffic_Indication$(LPAREN),$(CORE)/rtw_tdls.c)
	$(call cut_block,^u8 rtw_tdls_frame_for_entry$(LPAREN),$(CORE)/rtw_tdls.c)
	awk '/^sint OnTDLS[(]/ { p = 1; c++; sub(/OnTDLS/, "rx_test_OnTDLS") } p { print } p && /^}/ { p = 0 } END { exit c != 1 }' \
		$(CORE)/rtw_recv.c >> $(EXTRACT) || { echo "tdls-rx-test: OnTDLS not found once"; rm -f $(EXTRACT); exit 1; }
	$(call cut_block,^enum rtw_rx_trust [{],$(INC)/rtw_rx_trust.h)
	$(call cut_block,^static int recv_func_posthandle$(LPAREN),$(CORE)/rtw_recv.c)
	$(CC) $(CFLAGS) -DRX_EXTRACT='"$(abspath $(EXTRACT))"' -o $@ test_rx.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(EXTRACT) *.dSYM mutant.*
