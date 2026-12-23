# SPDX-License-Identifier: GPL-2.0
#
# The readers go by the rules of include/rtw_rx_body.h, and by nothing else
# for the length (code read through sites_lib.awk: tokens and their order,
# not layout):
#
# - parsing_eapol_packet() tells the messages apart by rtw_eapol_kind() over
#   the length it was handed, and a group key 2/2 alone ends the key
#   handshake of a WPA-PSK station, when it was received from that station
#   and not when it is on its way out to it. The RX path
#   (rtw_recv_indicatepkt_check()) hands it what follows the Ethernet header
#   of a frame that has one;
# - rtw_st_ctl_rx() reads the IP and TCP headers of a received frame for the
#   session tracker only where rtw_rx_ipv4_tcp_off() found them;
# - recvframe_chkmic() takes the length the MIC covers from
#   rtw_rx_tkip_mic_body() over the frame's own length, and drops the frame
#   when it is too short, before it reads anything of the body. It checks a
#   TKIP frame with the station it was validated with (no lookup), and takes
#   or reports it only by rtw_rx_tkip_mic_verdict() over the session
#   validate_recv_data_frame() recorded, after the last read of the MIC key;
#   it counts every frame it refuses, once, under its reason, and its caller
#   (recvframe_chk_defrag()) does not count them again. It asks whether a
#   unicast frame's pairwise key is in place, and whether a replacement of
#   it waits for its set-key command (then a wrong MIC is a rekey drop), with
#   the MIC key;
# - the session a data frame is bound in is the one the lookup of its
#   station read under its lock (rtw_get_stainfo_session()), or, for a
#   lookup reused within a NAPI poll (recv_get_stainfo()), one read before
#   a check that the hash generation has not moved;
# - a join that keeps a station's entry zeroes its pairwise key only through
#   rtw_sta_pairwise_key_forget(), which closes the station's 802.1X port
#   with the TX key zeroed in one hold of its tx_key_lock, and ends the
#   station's session before the first byte of the RX key and begins it
#   after the last, then drops the station's queued fragments (core/rtw_mlme.c
#   is read by line for the calls);
# - wlanhdr_to_ethhdr() asks rtw_rx_llc_kind() about the body behind the
#   header, IV and mesh control, once the ICV is off, drops what it refuses,
#   and strips the LLC/SNAP header exactly when the rule says so;
# - validate_mgmt_protect() takes the body of a protected management frame
#   from rtw_rx_mgmt_prot_body() over the frame's own length and subtype, and
#   drops a frame it refuses before it reads the key index or decrypts;
# - a unicast CCMP or TKIP frame, data (decryptor()) or management
#   (validate_mgmt_protect()), is decrypted only while its station's pairwise
#   key is in place, read after the session recorded at the lookup, and goes
#   on only by rtw_rx_pairwise_verdict() over the session read after the
#   key; the decryption takes the key from the station the frame was bound
#   to (rtw_tkip_decrypt(), rtw_aes_decrypt()), not from another lookup.
#
# usage: awk -f sites_lib.awk -f body_sites.awk core/rtw_wlan_util.c core/rtw_recv.c core/rtw_sta_mgt.c core/rtw_mlme.c core/rtw_security.c
BEGIN {
	want["parsing_eapol_packet"] = 1
	want["rtw_recv_indicatepkt_check"] = 1
	want["rtw_st_ctl_rx"] = 1
	want["recvframe_chkmic"] = 1
	want["wlanhdr_to_ethhdr"] = 1
	want["validate_mgmt_protect"] = 1
	want["validate_recv_data_frame"] = 1
	want["recvframe_chk_defrag"] = 1
	want["rtw_sta_pairwise_key_forget"] = 1
	want["sta2sta_data_frame"] = 1
	want["ap2sta_data_frame"] = 1
	want["sta2ap_data_frame"] = 1
	want["recv_get_stainfo"] = 1
	want["decryptor"] = 1
	want["rtw_tkip_decrypt"] = 1
	want["rtw_pairwise_key_remove"] = 1
	want["rtw_aes_decrypt"] = 1
	want["validate_recv_mgnt_frame"] = 1
}

# rtw_mlme.c is read by line (its join has #ifdef branches that each open a
# brace): a join zeroes a station's pairwise key only through
# rtw_sta_pairwise_key_forget(), and no file read here zeroes it elsewhere
FILENAME ~ /rtw_mlme\.c$/ && /rtw_sta_pairwise_key_forget\(padapter, psta\);/ { forget_calls++ }
/_rtw_memset\(.*(&psta->rx_key|dot118021x_UncstKey|dot11tkiprxmickey|dot11tkiptxmickey)/ { key_zero[FILENAME]++ }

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
	if (!pos_tok(b, "if(psta&&!trx_type&&psecuritypriv->ndisauthtype==Ndis802_11AuthModeWPAPSK)psta->state&=(~WIFI_UNDER_KEY_HANDSHAKE);", 1))
		fail("parsing_eapol_packet() ends the handshake of a station on a group 2/2 that was not received from it")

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
	l = pos_tok(b, "stainfo=precvframe->u.hdr.psta;if(stainfo==NULL){rtw_rx_drop(&adapter->recvpriv,RTW_RX_DROP_ASSOC_END);res=_FAIL;goto exit;}smp_rmb();", 1)
	if (!l || assigns(b, "stainfo") != 1 || b ~ /rtw_get_stainfo/ || l > pos_tok(b, "mickey=", 1))
		fail("recvframe_chkmic() does not check a TKIP frame with the station it was validated with, or takes one without")
	c = pos_tok(b, "rtw_seccalctkipmic(mickey,", 1)
	v = pos_tok(b, "smp_rmb();verdict=rtw_rx_tkip_mic_verdict(bmic_err==_FALSE,READ_ONCE(stainfo->session),precvframe->u.hdr.sta_session,keyed,replacing,prxattrib->bdecrypted==_TRUE,!IS_MCAST(prxattrib->ra)||prxattrib->key_index==pmlmeinfo->key_index);", 1)
	gt = "if(verdict==RTW_RX_MIC_GONE){rtw_rx_drop(&adapter->recvpriv,RTW_RX_DROP_ASSOC_END);res=_FAIL;goto exit;}if(verdict==RTW_RX_MIC_REKEY){rtw_rx_drop(&adapter->recvpriv,RTW_RX_DROP_REKEY);res=_FAIL;goto exit;}if(verdict!=RTW_RX_MIC_TAKE){if(verdict==RTW_RX_MIC_REPORT)rtw_handle_tkip_mic_err(adapter,prxattrib->ta,(u8)IS_MCAST(prxattrib->ra));"
	g = v ? pos_tok(b, gt, v) : 0
	e = g ? pos_from(b, "rtw_rx_drop(&adapter->recvpriv,RTW_RX_SKIP_DECRYPT);res=_FAIL;goto exit;}", g + length(gt)) : 0
	k = pos_tok(b, "psecuritypriv->bcheck_grpkey=_TRUE;", 1)
	p = pos_tok(b, "recvframe_pull_tail(precvframe,8);", 1)
	if (!c || !v || c > v || !g || !e || substr(b, g + length(gt), e - g - length(gt)) ~ /}/ \
	    || count(b, "rtw_handle_tkip_mic_err(") != 1 || assigns(b, "verdict") != 1 \
	    || b ~ /mickey/ && pos_last(b, "mickey", length(b) + 1) > v || !k || k < e || !p || p < e)
		fail("recvframe_chkmic() takes, or reports, a TKIP frame by its MIC without the verdict over the session it was validated in")
	# a unicast frame's key in place is read with its MIC key, before the session; a group frame's is checked before
	kd = pos_tok(b, "}else{keyed=READ_ONCE(stainfo->rx_key.installed);replacing=READ_ONCE(stainfo->rx_key.pending);mickey=&stainfo->rx_key.sw_mic[0];}", 1)
	if (!pos_tok(b, "u8 keyed=1;", 1) || !pos_tok(b, "u8 replacing=0;", 1) || !kd || assigns(b, "keyed") != 2 || assigns(b, "replacing") != 3 || !v || kd > v)
		fail("recvframe_chkmic() takes, or reports, a unicast TKIP frame without asking whether its pairwise key is in place, or whether a replacement of it waits")
	# a group frame's replacement: its key ID's, read once the key ID is found to hold a key, and before the verdict
	g0 = pos_tok(b, "if(!rtw_group_key_slot_ready(psecuritypriv,prxattrib->key_index)){", 1)
	g1 = g0 ? pos_from(b, "goto exit;}", g0) : 0
	gr = pos_tok(b, "replacing=READ_ONCE(psecuritypriv->grp_rx_key[prxattrib->key_index].pending);", 1)
	if (!g1 || !gr || gr < g1 || !kd || gr > kd)
		fail("recvframe_chkmic() reports a group TKIP frame's MIC failure while a replacement of its key ID's group key waits for its set-key command")

	# every frame it refuses is counted once, there and not by the caller
	if (count(b, "res=_FAIL;") != count(b, "rtw_rx_drop(") || count(b, "res=_FAIL;") != 6 \
	    || !pos_tok(b, "if(!rtw_group_key_slot_ready(psecuritypriv,prxattrib->key_index)){rtw_rx_drop(&adapter->recvpriv,RTW_RX_SKIP_DECRYPT);res=_FAIL;", 1) \
	    || !pos_tok(body["recvframe_chk_defrag"], "if(recvframe_chkmic(padapter,prtnframe)==_FAIL){rtw_free_recvframe(prtnframe,pfree_recv_queue);", 1) \
	    || count(body["recvframe_chk_defrag"], "recvframe_chkmic(") != 1)
		fail("recvframe_chkmic() does not count each frame it refuses once, under its reason")

	# the session a frame is bound in is the one its station's lookup read, under the lookup's lock
	b = body["validate_recv_data_frame"]
	if (!pos_tok(b, "precv_frame->u.hdr.psta=psta;", 1) || count(b, "sta_session") != 0)
		fail("validate_recv_data_frame() binds a frame to a session other than the one its station's lookup read")
	split("sta2sta_data_frame ap2sta_data_frame sta2ap_data_frame", vf, " ")
	for (i = 1; i <= 3; i++) {
		b = body[vf[i]]
		n = count(b, "*psta=") - count(b, "*psta==")
		if (!n || count(b, "rtw_get_stainfo(") || n != count(b, ",&precv_frame->u.hdr.sta_session);"))
			fail(vf[i] "() looks a station up without the session it binds the frame in")
	}
	b = body["recv_get_stainfo"]
	r = pos_tok(b, "if(psta!=NULL&&precvpriv->rx_poll_sta_gen==gen&&_rtw_memcmp(psta->cmn.mac_addr,ta,ETH_ALEN)){*session=READ_ONCE(psta->session);smp_rmb();if(READ_ONCE(pstapriv->sta_hash_gen)==gen){recv_sta_cache_check(pstapriv,psta,gen);return psta;}gen=READ_ONCE(pstapriv->sta_hash_gen);}psta=rtw_get_stainfo_session(pstapriv,ta,session);", 1)
	if (!r || count(b, "return psta;") != 2 || !pos_tok(b, "return rtw_get_stainfo_session(pstapriv,ta,session);", r) \
	    || count(b, "rtw_get_stainfo(") || assigns(b, "*session") != 1)
		fail("recv_get_stainfo() hands a station over without its session, or a reused one without the generation checked after it")

	# a join that keeps the entry zeroes its pairwise key with the session ended, and begins it after
	b = body["rtw_sta_pairwise_key_forget"]
	e = pos_tok(b, "_enter_critical_bh(&pstapriv->sta_hash_lock,&irqL);ended=rtw_sta_session_live(psta->session);if(ended)WRITE_ONCE(psta->session,rtw_sta_session_end(psta->session));", 1)
	# and closes the port with the TX key zeroed in one hold of tx_key_lock, inside sta_hash_lock
	t = e ? pos_tok(b, "spin_lock(&psta->sta_xmitpriv.tx_key_lock);psta->ieee8021x_blocked=_TRUE;psta->bpairwise_key_installed=_FALSE;_rtw_memset(&psta->dot118021x_UncstKey,0,sizeof(psta->dot118021x_UncstKey));_rtw_memset(&psta->dot11tkiptxmickey,0,sizeof(psta->dot11tkiptxmickey));spin_unlock(&psta->sta_xmitpriv.tx_key_lock);_exit_critical_bh(&pstapriv->sta_hash_lock,&irqL);smp_wmb();", e) : 0
	z = t ? pos_tok(b, "smp_wmb();_rtw_memset(&psta->rx_key,0,sizeof(psta->rx_key));_rtw_memset(&psta->dot11tkiprxmickey,0,sizeof(psta->dot11tkiprxmickey));smp_wmb();", t) : 0
	g = z ? pos_tok(b, "smp_wmb();_enter_critical_bh(&pstapriv->sta_hash_lock,&irqL);if(ended&&!rtw_sta_session_live(psta->session)&&rtw_get_stainfo_locked(pstapriv,psta->cmn.mac_addr)==psta)WRITE_ONCE(psta->session,rtw_sta_session_issue(&pstapriv->session_last));_exit_critical_bh(&pstapriv->sta_hash_lock,&irqL);rtw_rx_defrag_flush(padapter,psta);", z + 1) : 0
	if (!g || count(b, "_rtw_memset(") != 4 || count(b, "WRITE_ONCE(") != 2 || assigns(b, "ended") != 1 \
	    || count(b, "_exit_critical_bh(") != 2 || count(b, "tx_key_lock") != 2 || count(b, "rtw_rx_defrag_flush(") != 1)
		fail("rtw_sta_pairwise_key_forget() does not close the port with the TX key zeroed under tx_key_lock, and zero the RX key with the session ended, beginning it again only after and then dropping the station's fragments")
	# the other place a station's key bytes go: taken away by user space, inside the transmit hand-over; it leaves
	# the RX key state to the install that follows with the RX walk held
	r = body["rtw_pairwise_key_remove"]
	if (count(r, "_rtw_memset(") != 3 || count(r, "rx_key"))
		fail("rtw_pairwise_key_remove() zeroes something else than the station's key and its two TKIP MIC keys, or touches the RX key state outside the RX walk hold")
	for (f in key_zero)
		if (!(f ~ /rtw_sta_mgt\.c$/ && key_zero[f] == 4) && !(f ~ /rtw_security\.c$/ && key_zero[f] == 3))
			fail(f ": a station's pairwise key is zeroed outside rtw_sta_pairwise_key_forget() and rtw_pairwise_key_remove()")
	if (forget_calls != 2)
		fail("the join and the fast transition do not zero the pairwise key through rtw_sta_pairwise_key_forget()")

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

	# a unicast frame is decrypted with its station's pairwise key, and taken, only while one is in place
	kd = pos_tok(b, "smp_rmb();keyed=psta?READ_ONCE(psta->rx_key.installed):0;if(keyed&&rtw_aes_decrypt(adapter,(u8*)precv_frame)==_FAIL){", 1)
	v = kd ? pos_tok(b, "smp_rmb();verdict=rtw_rx_pairwise_verdict(keyed,keyed,keyed?READ_ONCE(psta->session):0,precv_frame->u.hdr.sta_session);if(verdict!=RTW_RX_PAIRWISE_TAKE){rtw_rx_drop(&adapter->recvpriv,verdict==RTW_RX_PAIRWISE_GONE?RTW_RX_DROP_ASSOC_END:RTW_RX_DROP_NO_KEY);goto fail;}pattrib->bdecrypted=_TRUE;", kd) : 0
	if (!v || count(b, "rtw_aes_decrypt(") != 1 || assigns(b, "keyed") != 1 || assigns(b, "verdict") != 1 \
	    || !pos_tok(b, "struct sta_info*psta=precv_frame->u.hdr.psta;", 1) || assigns(b, "psta") != 1 \
	    || !pos_tok(body["validate_recv_mgnt_frame"], "psta=precv_frame->u.hdr.psta=rtw_get_stainfo_session(&padapter->stapriv,get_addr2_ptr(precv_frame->u.hdr.rx_data),&precv_frame->u.hdr.sta_session);", 1) \
	    || count(body["validate_recv_mgnt_frame"], "rtw_get_stainfo("))
		fail("validate_mgmt_protect() decrypts or takes a unicast frame without its station's pairwise key in place, or outside the session of its lookup")

	b = body["decryptor"]
	p = pos_tok(b, "struct sta_info*psta=precv_frame->u.hdr.psta;", 1)
	kd = pos_tok(b, "int pairwise=!IS_MCAST(prxattrib->ra)&&(prxattrib->encrypt==_AES_||prxattrib->encrypt==_TKIP_);int sw=prxattrib->encrypt&&!prxattrib->bdecrypted;u8 keyed=1;", 1)
	k = kd ? pos_tok(b, "if(pairwise){smp_rmb();keyed=psta?READ_ONCE(psta->rx_key.installed):0;}", kd) : 0
	s = k ? pos_tok(b, "if(sw){", k) : 0
	d = s ? pos_tok(b, "switch(keyed?prxattrib->encrypt:_NO_PRIVACY_){", s) : 0
	v = d ? pos_tok(b, "if(res!=_FAIL&&pairwise){smp_rmb();verdict=rtw_rx_pairwise_verdict(keyed,sw&&keyed,keyed?READ_ONCE(psta->session):0,precv_frame->u.hdr.sta_session);if(verdict!=RTW_RX_PAIRWISE_TAKE){rtw_rx_drop(&padapter->recvpriv,verdict==RTW_RX_PAIRWISE_GONE?RTW_RX_DROP_ASSOC_END:RTW_RX_DROP_NO_KEY);rtw_free_recvframe(return_packet,&padapter->recvpriv.free_recv_queue);return NULL;}}if(res==_FAIL){", d) : 0
	if (!p || !v || assigns(b, "psta") != 1 || assigns(b, "keyed") != 2 || assigns(b, "sw") != 1 \
	    || assigns(b, "pairwise") != 1 || assigns(b, "verdict") != 1 || count(b, "switch(") != 2 \
	    || pos_last(b, "rtw_aes_decrypt(", length(b) + 1) > v || pos_last(b, "rtw_tkip_decrypt(", length(b) + 1) > v)
		fail("decryptor() decrypts or takes a unicast frame without its station's pairwise key in place, or outside the session it was bound in")
	split("rtw_tkip_decrypt rtw_aes_decrypt", df, " ")
	for (i = 1; i <= 2; i++) {
		b = body[df[i]]
		if (!pos_tok(b, "stainfo=((union recv_frame*)precvframe)->u.hdr.psta;", 1) || assigns(b, "stainfo") != 1 \
		    || count(b, "rtw_get_stainfo") || count(b, "prwskey=&stainfo->rx_key.sw_key[0];") != 1)
			fail(df[i] "() decrypts a unicast frame with the key of a station other than the one it was bound to")
	}

	exit bad
}
