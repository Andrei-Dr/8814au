# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the length rules the RX path applies to the body of a
# frame behind the parser (../../include/rtw_rx_body.h). They compile the
# header the module itself is built from, not a copy, and run every rule on
# buffers of exactly the length it allows, under ASan and UBSan.
#
#   make check          fixed cases + ITERS random rounds; and in the source,
#                       the readers go by the rules (make wiring)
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
HDRS := t.h $(INC)/rtw_rx_body.h $(INC)/rtw_rx_frame.h $(INC)/rtw_rx_defrag.h $(INC)/rtw_rx_pn.h
OUT ?= rxbody_test

.PHONY: check wiring mutants clean

check: wiring $(OUT)
	./$(OUT) $(ITERS) $(SEED)

$(OUT): main.c $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ main.c $(SRCS)

# The readers go by the rules, and by nothing else for the length:
#
# parsing_eapol_packet() tells the messages apart by rtw_eapol_kind() over the
# length it was handed, and a group key 2/2 alone ends the key handshake of a
# WPA-PSK station. The RX path hands it what follows the Ethernet header of a
# frame that has one.
#
# rtw_st_ctl_rx() reads the IP and TCP headers of a received frame for the
# session tracker only where rtw_rx_ipv4_tcp_off() found them.
#
# recvframe_chkmic() takes the length the MIC covers from
# rtw_rx_tkip_mic_body() over the frame's own length, and drops the frame
# when it is too short, before it reads anything of the body.
#
# wlanhdr_to_ethhdr() asks rtw_rx_llc_kind() about the body behind the
# header, IV and mesh control, once the ICV is off, drops what it refuses,
# and strips the LLC/SNAP header exactly when the rule says so.
#
# validate_mgmt_protect() takes the body of a protected management frame
# from rtw_rx_mgmt_prot_body() over the frame's own length and subtype, and
# drops a frame it refuses before it reads the key index or decrypts.
#
# The reassembly goes by include/rtw_rx_defrag.h (defrag_sites.awk).
wiring: $(CORE)/rtw_wlan_util.c $(CORE)/rtw_recv.c $(CORE)/rtw_sta_mgt.c defrag_sites.awk
	@awk -f defrag_sites.awk $(CORE)/rtw_recv.c
	@awk '/^void parsing_eapol_packet\(/ { p = 1 } \
	     p && /^\tswitch \(rtw_eapol_kind\(key_payload, len\)\) \{$$/ { s = 1 } \
	     p && /^\tcase RTW_EAPOL_/ { c = $$2 } \
	     p && /WIFI_UNDER_KEY_HANDSHAKE/ { if (c == "RTW_EAPOL_GROUP_2:") g++; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(s && g == 1 && !bad) }' $(CORE)/rtw_wlan_util.c || \
		{ echo "wiring: parsing_eapol_packet() does not go by rtw_eapol_kind(key_payload, len), or ends the handshake on another message than group 2/2"; exit 1; }
	@awk '/^static int rtw_recv_indicatepkt_check\(/ { p = 1 } \
	     p && /^\tif \(ntohs\(ehdr->h_proto\) == 0x888e && pkt_len >= ETH_HLEN\)$$/ { c = 1; next } \
	     p && c == 1 { if (/^\t\tparsing_eapol_packet\(adapter, ehdr_pos \+ ETH_HLEN, pkt_len - ETH_HLEN, /) ok = 1; c = 0 } \
	     p && /parsing_eapol_packet\(/ { n++ } \
	     p && /^}/ { exit } \
	     END { exit !(ok && n == 1) }' $(CORE)/rtw_recv.c || \
		{ echo "wiring: the RX path does not hand parsing_eapol_packet() the bytes behind the Ethernet header of a frame that has one"; exit 1; }
	@awk '/^void rtw_st_ctl_rx\(/ { p = 1 } \
	     p && /^\tu32 tcp_off = rtw_rx_ipv4_tcp_off\(ehdr_pos, pkt_len\);$$/ { o = 1 } \
	     p && o && /^\tif \(!tcp_off \|\| / { g = 1 } \
	     p && g && /^\ttcp = ehdr_pos \+ tcp_off;$$/ { ok = 1 } \
	     p && /GET_IPV4_IHL|ip \+ / { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_sta_mgt.c || \
		{ echo "wiring: rtw_st_ctl_rx() reads the TCP header without rtw_rx_ipv4_tcp_off()"; exit 1; }
	@awk '/^sint recvframe_chkmic\(_adapter \*adapter,  union recv_frame \*precvframe\)$$/ { p = 1 } \
	     p && /^\t\t\tif \(!rtw_rx_tkip_mic_body\(precvframe->u\.hdr\.len, prxattrib->hdrlen, prxattrib->iv_len,$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\t\t\t\t  prxattrib->icv_len, &datalen\)\) \{$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t\t\trtw_rx_drop\(/ ? 3 : 0; next } \
	     p && c == 3 { c = /^\t\t\t\tres = _FAIL;$$/ ? 4 : 0; next } \
	     p && c == 4 { if (/^\t\t\t\tgoto exit;$$/) ok = 1; c = 0 } \
	     p && /datalen = / { bad = 1 } \
	     p && /payload = / && !ok { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_recv.c || \
		{ echo "wiring: recvframe_chkmic() does not take the MIC's length from rtw_rx_tkip_mic_body() and drop a short frame first"; exit 1; }
	@awk '/^sint recvframe_chkmic\(_adapter \*adapter,  union recv_frame \*precvframe\)$$/ { p = 1 } \
	     p && /^\t\tstainfo = rtw_get_stainfo\(/ { s = 1; next } \
	     p && s == 1 && /^\t\tif \(stainfo == NULL\) \{$$/ { s = 2; next } \
	     p && s == 2 { s = /^\t\t\tres = _FAIL;$$/ ? 3 : -1; next } \
	     p && s == 3 { s = /^\t\t\tgoto exit;$$/ ? 4 : -1; next } \
	     p && s == 1 && /mickey|rtw_seccalctkipmic|recvframe_pull_tail/ { s = -1 } \
	     p && /^}/ { exit } \
	     END { exit s != 4 }' $(CORE)/rtw_recv.c || \
		{ echo "wiring: recvframe_chkmic() takes a TKIP frame whose station is gone without checking its MIC"; exit 1; }
	@awk '/^sint wlanhdr_to_ethhdr\(union recv_frame \*precvframe\)$$/ { p = 1 } \
	     p && /^\t\trecvframe_pull_tail\(precvframe, pattrib->icv_len\);$$/ { t = 1 } \
	     p && t && /^\tllc = rtw_rx_llc_kind\(ptr, precvframe->u\.hdr\.len,$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\t      pattrib->hdrlen \+ pattrib->iv_len \+ RATTRIB_GET_MCTRL_LEN\(pattrib\)\);$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\tif \(llc == RTW_RX_LLC_SHORT\) \{$$/ ? 3 : 0; next } \
	     p && c == 3 { c = /^\t\trtw_rx_drop\(/ ? 4 : 0; next } \
	     p && c == 4 { if (/^\t\treturn _FAIL;$$/) g = 1; c = 0 } \
	     p && g && /^\tbsnaphdr = llc == RTW_RX_LLC_STRIP;$$/ { ok = 1 } \
	     p && /bsnaphdr = / && !/^\tbsnaphdr = llc == RTW_RX_LLC_STRIP;$$/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_recv.c || \
		{ echo "wiring: wlanhdr_to_ethhdr() does not go by rtw_rx_llc_kind() for the body behind the header, IV and mesh control"; exit 1; }
	@awk '/^static sint validate_mgmt_protect\(/ { p = 1 } \
	     p && /^\tSET_ICE_IV_LEN\(pattrib->iv_len, pattrib->icv_len, pattrib->encrypt\);$$/ { s = 1 } \
	     p && s && /^\tif \(!rtw_rx_mgmt_prot_body\(precv_frame->u\.hdr\.len, pattrib->hdrlen, pattrib->iv_len, pattrib->icv_len,$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\t\t   subtype, &data_len\)\) \{$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\trtw_rx_drop\(&adapter->recvpriv, RTW_RX_DROP_MGMT_SHORT\);$$/ ? 3 : 0; next } \
	     p && c == 3 { if (/^\t\tgoto fail;$$/) ok = 1; c = 0 } \
	     p && /data_len = / && !/^\tu32 data_len = 0;$$/ { bad = 1 } \
	     p && /pattrib->key_index = |rtw_aes_decrypt\(/ && !ok { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $(CORE)/rtw_recv.c || \
		{ echo "wiring: validate_mgmt_protect() does not take the body from rtw_rx_mgmt_prot_body() and drop a short frame before it decrypts"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
