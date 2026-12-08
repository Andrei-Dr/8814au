# SPDX-License-Identifier: GPL-2.0
#
# The reassembly in core/rtw_recv.c goes by include/rtw_rx_defrag.h (code
# read through sites_lib.awk: tokens and their order, not layout):
#
# - recvframe_frag_of() describes a fragment by every field the rule
#   compares, each from the fragment itself;
# - recvframe_defrag_continues() asks rtw_rx_frag_follows() about the last
#   queued fragment and the new one, with the time since the first;
# - recvframe_chk_defrag() drops a group-addressed fragment before it looks
#   for a station, starts the clock at a first fragment, and queues any other
#   only when it continues the MSDU; a fragment whose station left, or whose
#   association ended, is counted under rx_drop_assoc_end;
# - recvframe_defrag() joins only the run of fragment numbers of one MSDU,
#   copies only through rtw_rx_defrag_append() within the cap of
#   rtw_rx_defrag_max_len(), and drops an MSDU whose packet numbers lie too
#   far apart.
#
# usage: awk -f sites_lib.awk -f defrag_sites.awk core/rtw_recv.c
BEGIN {
	want["recvframe_frag_of"] = 1
	want["recvframe_defrag_continues"] = 1
	want["recvframe_chk_defrag"] = 1
	want["recvframe_defrag"] = 1
}

END {
	for (f in want)
		if (body[f] == "")
			fail(f "() not found")

	b = body["recvframe_frag_of"]
	of = 0
	n = split("f->ta=h->attrib.ta; f->key=h->rx_key; f->pn=h->attrib.pn; f->seq=h->attrib.seq_num; " \
		  "f->frag=h->attrib.frag_num; f->ftype=GetFrameType(h->rx_data); f->privacy=h->attrib.privacy; " \
		  "f->encrypt=h->attrib.encrypt; f->ccmp=h->attrib.encrypt==_AES_;", field, " ")
	for (i = 1; i <= n; i++)
		if (pos_tok(b, field[i], 1))
			of++
	if (of != 9)
		fail("recvframe_frag_of() sets " of " of the 9 fields of a fragment from the fragment")

	b = body["recvframe_defrag_continues"]
	ct = !!pos_tok(b, "recvframe_frag_of(ptail,&tail);", 1) + !!pos_tok(b, "recvframe_frag_of(pfhdr,&f);", 1) \
	     + !!pos_tok(b, "return rtw_rx_frag_follows(&tail,&f,rtw_get_passing_time_ms(start));", 1)
	if (ct != 3)
		fail("recvframe_defrag_continues() does not ask rtw_rx_frag_follows() about the last fragment and the new one")
	from = 1
	while ((p = pos_tok(b, "return", from)) > 0) {
		r = substr(b, p + 6)
		sub(/^ /, "", r)
		if (r !~ /^(rtw_rx_frag_follows\(|_FALSE;)/)
			fail("recvframe_defrag_continues() decides by something else")
		from = p + 1
	}

	b = body["recvframe_chk_defrag"]
	m = pos_tok(b, "if(IS_MCAST(pfhdr->attrib.ra)){", 1)
	r = m ? pos_from(b, "return NULL;}", m) : 0
	mc = r && substr(b, m, r - m) !~ /}/
	look = pos_tok(b, "rtw_get_stainfo_session(", 1)
	if (look && (!mc || look < r))
		fail("recvframe_chk_defrag() looks for a station before it drops a group-addressed fragment")
	if (!mc || !look)
		fail("recvframe_chk_defrag() does not drop a group-addressed fragment")
	q = pos_tok(b, "recvframe_defrag_q_drop(padapter,pdefrag_q);", 1)
	if (!q || substr(b, q) !~ /^recvframe_defrag_q_drop\(padapter,pdefrag_q\);psta->sta_recvpriv\.defrag_start=rtw_get_current_time\(\);/)
		fail("recvframe_chk_defrag() does not start the clock of an MSDU at its first fragment")
	if (assigns(b, "defrag_start") > 1)
		fail("recvframe_chk_defrag() sets the clock of an MSDU elsewhere")
	if (!pos_tok(b, "}else if(!recvframe_defrag_continues(pdefrag_q,pfhdr,psta->sta_recvpriv.defrag_start)){", 1))
		fail("recvframe_chk_defrag() queues a fragment without recvframe_defrag_continues()")
	if (!pos_tok(b, "if(psta==NULL){rtw_rx_drop(&padapter->recvpriv,RTW_RX_DROP_ASSOC_END);rtw_free_recvframe(precv_frame,pfree_recv_queue);return NULL;}", 1) \
	    || !pos_tok(b, "if(!rtw_sta_session_same(READ_ONCE(psta->session),session)){_exit_critical_bh(&pdefrag_q->lock,&irqL);rtw_rx_drop(&padapter->recvpriv,RTW_RX_DROP_ASSOC_END);rtw_free_recvframe(precv_frame,pfree_recv_queue);return NULL;}", 1))
		fail("recvframe_chk_defrag() drops a fragment whose station left, or whose association ended, without counting it")

	b = body["recvframe_defrag"]
	if (!pos_tok(b, "if(!rtw_rx_defrag_in_order(curfragnum,pfhdr->attrib.seq_num,pfhdr->attrib.frag_num,pfhdr->attrib.seq_num))goto drop;", 1) \
	    || !pos_tok(b, "if(!rtw_rx_defrag_in_order(curfragnum,pfhdr->attrib.seq_num,pnfhdr->attrib.frag_num,pnfhdr->attrib.seq_num))goto drop;", 1))
		fail("recvframe_defrag() does not join only the run of fragment numbers of one MSDU")
	if (!pos_tok(b, "max_len=rtw_rx_defrag_max_len(pfhdr->attrib.hdrlen,pfhdr->attrib.iv_len);", 1))
		fail("recvframe_defrag() does not cap the MSDU by rtw_rx_defrag_max_len()")
	if (!pos_tok(b, "if(!rtw_rx_defrag_append(pfhdr->rx_tail,(u32)(pfhdr->rx_end-pfhdr->rx_tail),pfhdr->len,max_len,pnfhdr->rx_data,pnfhdr->len))goto drop;recvframe_put(prframe,pnfhdr->len);", 1))
		fail("recvframe_defrag() does not append through rtw_rx_defrag_append() and drop what does not fit")
	if (b ~ /memcpy\(/)
		fail("recvframe_defrag() copies outside rtw_rx_defrag_append()")
	if (!pos_tok(b, "if(pfhdr->rx_key&&!rtw_rx_defrag_pn_span(pfhdr->attrib.pn,last_pn,&pfhdr->attrib.pn_span))goto drop;", 1))
		fail("recvframe_defrag() does not drop an MSDU whose packet numbers lie too far apart")
	if (assigns(b, "pn_span"))
		fail("recvframe_defrag() sets the packet number span itself")

	exit bad
}
