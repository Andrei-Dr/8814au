# SPDX-License-Identifier: GPL-2.0
#
# The reassembly in core/rtw_recv.c goes by include/rtw_rx_defrag.h:
#
# - recvframe_frag_of() describes a fragment by every field the rule
#   compares, each from the fragment itself;
# - recvframe_defrag_continues() asks rtw_rx_frag_follows() about the last
#   queued fragment and the new one, with the time since the first;
# - recvframe_chk_defrag() drops a group-addressed fragment before it looks
#   for a station, starts the clock at a first fragment, and queues any other
#   only when it continues the MSDU;
# - recvframe_defrag() joins only the run of fragment numbers of one MSDU,
#   copies only through rtw_rx_defrag_append() within the cap of
#   rtw_rx_defrag_max_len(), and drops an MSDU whose packet numbers lie too
#   far apart.
#
# usage: awk -f defrag_sites.awk core/rtw_recv.c
function fail(msg) { print "wiring: " msg; bad = 1 }

/^static void recvframe_frag_of\(const struct recv_frame_hdr \*h, struct rtw_rx_frag \*f\)$/ { fn = "of"; next }
/^static u8 recvframe_defrag_continues\(/ { fn = "cont"; next }
/^union recv_frame \*recvframe_chk_defrag\(PADAPTER padapter, union recv_frame \*precv_frame\)$/ { fn = "chk"; next }
/^union recv_frame \*recvframe_defrag\(_adapter \*adapter, _queue \*defrag_q\)$/ { fn = "join"; next }
/^}/ { fn = ""; next }

fn == "of" && /^\tf->ta = h->attrib\.ta;$/ { of++ }
fn == "of" && /^\tf->key = h->rx_key;$/ { of++ }
fn == "of" && /^\tf->pn = h->attrib\.pn;$/ { of++ }
fn == "of" && /^\tf->seq = h->attrib\.seq_num;$/ { of++ }
fn == "of" && /^\tf->frag = h->attrib\.frag_num;$/ { of++ }
fn == "of" && /^\tf->ftype = GetFrameType\(h->rx_data\);$/ { of++ }
fn == "of" && /^\tf->privacy = h->attrib\.privacy;$/ { of++ }
fn == "of" && /^\tf->encrypt = h->attrib\.encrypt;$/ { of++ }
fn == "of" && /^\tf->ccmp = h->attrib\.encrypt == _AES_;$/ { of++ }

fn == "cont" && /^\trecvframe_frag_of\(ptail, &tail\);$/ { ct++ }
fn == "cont" && /^\trecvframe_frag_of\(pfhdr, &f\);$/ { ct++ }
fn == "cont" && /^\treturn rtw_rx_frag_follows\(&tail, &f, rtw_get_passing_time_ms\(start\)\);$/ { ct++ }
fn == "cont" && /^\treturn / && !/rtw_rx_frag_follows|_FALSE/ { fail("recvframe_defrag_continues() decides by something else") }

fn == "chk" && /^\tif \(IS_MCAST\(pfhdr->attrib\.ra\)\) \{$/ { mc = 1; next }
fn == "chk" && mc == 1 && /^\t\treturn NULL;$/ { mc = 2 }
fn == "chk" && /rtw_get_stainfo_session\(/ { if (mc != 2) fail("recvframe_chk_defrag() looks for a station before it drops a group-addressed fragment"); look = 1 }
fn == "chk" && /^\t\trecvframe_defrag_q_drop\(padapter, pdefrag_q\);$/ && !first { first = 1; next }
fn == "chk" && first == 1 { first = /^\t\tpsta->sta_recvpriv\.defrag_start = rtw_get_current_time\(\);$/ ? 2 : -1 }
fn == "chk" && /^\t\} else if \(!recvframe_defrag_continues\(pdefrag_q, pfhdr, psta->sta_recvpriv\.defrag_start\)\) \{$/ { cq = 1 }
fn == "chk" && /defrag_start = / && !/^\t\tpsta->sta_recvpriv\.defrag_start = rtw_get_current_time\(\);$/ { fail("recvframe_chk_defrag() sets the clock of an MSDU elsewhere") }

fn == "join" && /^\tif \(!rtw_rx_defrag_in_order\(curfragnum, pfhdr->attrib\.seq_num, pfhdr->attrib\.frag_num, pfhdr->attrib\.seq_num\)\)$/ { j1 = 1; next }
fn == "join" && j1 == 1 { j1 = /^\t\tgoto drop;$/ ? 2 : 0 }
fn == "join" && /^\tmax_len = rtw_rx_defrag_max_len\(pfhdr->attrib\.hdrlen, pfhdr->attrib\.iv_len\);$/ { jm = 1 }
fn == "join" && /^\t\tif \(!rtw_rx_defrag_in_order\(curfragnum, pfhdr->attrib\.seq_num, pnfhdr->attrib\.frag_num, pnfhdr->attrib\.seq_num\)\)$/ { j2 = 1; next }
fn == "join" && j2 == 1 { j2 = /^\t\t\tgoto drop;$/ ? 2 : 0 }
fn == "join" && /^\t\tif \(!rtw_rx_defrag_append\(pfhdr->rx_tail, \(u32\)\(pfhdr->rx_end - pfhdr->rx_tail\), pfhdr->len, max_len,$/ { ja = 1; next }
fn == "join" && ja == 1 { ja = /^\t\t\t\t\t  pnfhdr->rx_data, pnfhdr->len\)\)$/ ? 2 : 0; next }
fn == "join" && ja == 2 { ja = /^\t\t\tgoto drop;$/ ? 3 : 0; next }
fn == "join" && ja == 3 && /^\t\trecvframe_put\(prframe, pnfhdr->len\);$/ { ja = 4 }
fn == "join" && /_rtw_memcpy\(|memcpy\(/ { fail("recvframe_defrag() copies outside rtw_rx_defrag_append()") }
fn == "join" && /^\tif \(pfhdr->rx_key && !rtw_rx_defrag_pn_span\(pfhdr->attrib\.pn, last_pn, &pfhdr->attrib\.pn_span\)\)$/ { jp = 1; next }
fn == "join" && jp == 1 { jp = /^\t\tgoto drop;$/ ? 2 : 0 }
fn == "join" && /pn_span = / { fail("recvframe_defrag() sets the packet number span itself") }

END {
	if (of != 9) fail("recvframe_frag_of() sets " of " of the 9 fields of a fragment from the fragment")
	if (ct != 3) fail("recvframe_defrag_continues() does not ask rtw_rx_frag_follows() about the last fragment and the new one")
	if (mc != 2 || !look) fail("recvframe_chk_defrag() does not drop a group-addressed fragment")
	if (first != 2) fail("recvframe_chk_defrag() does not start the clock of an MSDU at its first fragment")
	if (!cq) fail("recvframe_chk_defrag() queues a fragment without recvframe_defrag_continues()")
	if (j1 != 2 || j2 != 2) fail("recvframe_defrag() does not join only the run of fragment numbers of one MSDU")
	if (!jm) fail("recvframe_defrag() does not cap the MSDU by rtw_rx_defrag_max_len()")
	if (ja != 4) fail("recvframe_defrag() does not append through rtw_rx_defrag_append() and drop what does not fit")
	if (jp != 2) fail("recvframe_defrag() does not drop an MSDU whose packet numbers lie too far apart")
	exit bad
}
