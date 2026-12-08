# SPDX-License-Identifier: GPL-2.0
#
# The readers go by the rules of include/rtw_rx_body.h, and by nothing else
# for the length (code read through sites_lib.awk: tokens and their order,
# not layout):
#
# - parsing_eapol_packet() tells the messages apart by rtw_eapol_kind() over
#   the length it was handed, and a group key 2/2 alone ends the key
#   handshake of a WPA-PSK station. The RX path
#   (rtw_recv_indicatepkt_check()) hands it what follows the Ethernet header
#   of a frame that has one;
# - rtw_st_ctl_rx() reads the IP and TCP headers of a received frame for the
#   session tracker only where rtw_rx_ipv4_tcp_off() found them;
# - recvframe_chkmic() takes the length the MIC covers from
#   rtw_rx_tkip_mic_body() over the frame's own length, and drops the frame
#   when it is too short, before it reads anything of the body; and a TKIP
#   frame without a station is not taken without its MIC;
# - wlanhdr_to_ethhdr() asks rtw_rx_llc_kind() about the body behind the
#   header, IV and mesh control, once the ICV is off, drops what it refuses,
#   and strips the LLC/SNAP header exactly when the rule says so;
# - validate_mgmt_protect() takes the body of a protected management frame
#   from rtw_rx_mgmt_prot_body() over the frame's own length and subtype, and
#   drops a frame it refuses before it reads the key index or decrypts.
#
# usage: awk -f sites_lib.awk -f body_sites.awk core/rtw_wlan_util.c core/rtw_recv.c core/rtw_sta_mgt.c
BEGIN {
	want["parsing_eapol_packet"] = 1
	want["rtw_recv_indicatepkt_check"] = 1
	want["rtw_st_ctl_rx"] = 1
	want["recvframe_chkmic"] = 1
	want["wlanhdr_to_ethhdr"] = 1
	want["validate_mgmt_protect"] = 1
}

END {
	for (f in want)
		if (body[f] == "")
			fail(f "() not found")

	b = body["parsing_eapol_packet"]
	s = pos_tok(b, "switch(rtw_eapol_kind(key_payload,len)){", 1)
	g = 0; e = 0; from = 1
	while ((p = pos_from(b, "WIFI_UNDER_KEY_HANDSHAKE", from)) > 0) {
		c = pos_last(b, "case ", p)
		if (s && c > s && substr(b, c, 23) == "case RTW_EAPOL_GROUP_2:")
			g++
		else
			e = 1
		from = p + 1
	}
	if (!s || g != 1 || e)
		fail("parsing_eapol_packet() does not go by rtw_eapol_kind(key_payload, len), or ends the handshake on another message than group 2/2")

	b = body["rtw_recv_indicatepkt_check"]
	if (!pos_tok(b, "if(ntohs(ehdr->h_proto)==0x888e&&pkt_len>=ETH_HLEN)parsing_eapol_packet(adapter,ehdr_pos+ETH_HLEN,pkt_len-ETH_HLEN,", 1) \
	    || count(b, "parsing_eapol_packet(") != 1)
		fail("the RX path does not hand parsing_eapol_packet() the bytes behind the Ethernet header of a frame that has one")

	b = body["rtw_st_ctl_rx"]
	o = pos_tok(b, "u32 tcp_off=rtw_rx_ipv4_tcp_off(ehdr_pos,pkt_len);", 1)
	g = o ? pos_tok(b, "if(!tcp_off||", o) : 0
	ok = g ? pos_tok(b, "tcp=ehdr_pos+tcp_off;", g) : 0
	if (!ok || b ~ /GET_IPV4_IHL|(^|[^A-Za-z0-9_])ip\+/)
		fail("rtw_st_ctl_rx() reads the TCP header without rtw_rx_ipv4_tcp_off()")

	b = body["recvframe_chkmic"]
	ok = pos_tok(b, "if(!rtw_rx_tkip_mic_body(precvframe->u.hdr.len,prxattrib->hdrlen,prxattrib->iv_len,prxattrib->icv_len,&datalen)){rtw_rx_drop(&adapter->recvpriv,RTW_RX_DROP_DATA_SHORT);res=_FAIL;goto exit;}", 1)
	p = pos_tok(b, "payload=", 1)
	if (!ok || assigns(b, "datalen") || (p && p < ok))
		fail("recvframe_chkmic() does not take the MIC's length from rtw_rx_tkip_mic_body() and drop a short frame first")
	l = pos_tok(b, "stainfo=rtw_get_stainfo(", 1)
	i = l ? pos_from(b, "if(stainfo==NULL){res=_FAIL;goto exit;}", l) : 0
	if (!i || substr(b, l, i - l) ~ /mickey|rtw_seccalctkipmic\(|recvframe_pull_tail\(/)
		fail("recvframe_chkmic() takes a TKIP frame whose station is gone without checking its MIC")

	b = body["wlanhdr_to_ethhdr"]
	t = pos_tok(b, "recvframe_pull_tail(precvframe,pattrib->icv_len);", 1)
	c = t ? pos_tok(b, "llc=rtw_rx_llc_kind(ptr,precvframe->u.hdr.len,pattrib->hdrlen+pattrib->iv_len+RATTRIB_GET_MCTRL_LEN(pattrib));if(llc==RTW_RX_LLC_SHORT){rtw_rx_drop(&adapter->recvpriv,RTW_RX_DROP_DATA_SHORT);return _FAIL;}", t) : 0
	ok = c ? pos_tok(b, "bsnaphdr=llc==RTW_RX_LLC_STRIP;", c) : 0
	if (!ok || assigns(b, "bsnaphdr") != 1)
		fail("wlanhdr_to_ethhdr() does not go by rtw_rx_llc_kind() for the body behind the header, IV and mesh control")

	b = body["validate_mgmt_protect"]
	s = pos_tok(b, "SET_ICE_IV_LEN(pattrib->iv_len,pattrib->icv_len,pattrib->encrypt);", 1)
	ok = s ? pos_tok(b, "if(!rtw_rx_mgmt_prot_body(precv_frame->u.hdr.len,pattrib->hdrlen,pattrib->iv_len,pattrib->icv_len,subtype,&data_len)){rtw_rx_drop(&adapter->recvpriv,RTW_RX_DROP_MGMT_SHORT);goto fail;}", s) : 0
	k = pos_tok(b, "pattrib->key_index=", 1)
	a = pos_tok(b, "rtw_aes_decrypt(", 1)
	if (!ok || assigns(b, "data_len") != 1 || !pos_tok(b, "u32 data_len=0;", 1) || (k && k < ok) || (a && a < ok))
		fail("validate_mgmt_protect() does not take the body from rtw_rx_mgmt_prot_body() and drop a short frame before it decrypts")

	exit bad
}
