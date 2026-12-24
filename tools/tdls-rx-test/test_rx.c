// SPDX-License-Identifier: GPL-2.0
/*
 * The TDLS receive functions on the module's own text (cut out of
 * core/rtw_tdls.c and core/rtw_recv.c by the Makefile): the receive path
 * hands a frame to the handlers only once the reassembly and the integrity
 * check have given it back; the teardown and the traffic indication
 * handlers, and the dispatcher ahead of the handlers with its
 * vendor-specific case, read only what the frame holds in front of its
 * ICV, and act only on a frame that holds what they read.
 * Each frame is copied into a buffer of exactly its length, so the address
 * sanitizer stops a read past it.
 */
#include "rx_shim.h"
#include "t.h"
#include RX_EXTRACT

unsigned long t_checks, t_failures;

/* 802.11 header, IV: then LLC/SNAP, the type, the payload type, the body */
#define HDR	24
#define IV	8

static struct {
	int teardowns;		/* rtw_tdls_cmd(..., TDLS_TEARDOWN_STA_LOCALLY_POST) */
	int pre_hdl;
	int answers;		/* issue_tdls_peer_traffic_rsp() */
	u8 token;
} s;

int rtw_tdls_is_driver_setup(_adapter *padapter) { return 1; }
void rtw_tdls_teardown_pre_hdl(_adapter *padapter, struct sta_info *psta) { s.pre_hdl++; }

u8 rtw_tdls_cmd(_adapter *padapter, u8 *addr, u8 option)
{
	if (option == TDLS_TEARDOWN_STA_LOCALLY_POST)
		s.teardowns++;
	return 1;
}

int issue_tdls_peer_traffic_rsp(_adapter *padapter, struct sta_info *psta, struct tdls_txmgmt *ptxmgmt)
{
	s.answers++;
	s.token = ptxmgmt->dialog_token;
	return _SUCCESS;
}

static _adapter adapter;
static struct sta_info peer;

/*
 * A frame whose body (category on) is body bytes of 0x40 + offset, with a
 * tail of tail bytes behind it (the ICV, and a TKIP frame's MIC), in a heap
 * buffer of exactly that length. The caller frees f->u.hdr.rx_data.
 */
static void frame(union recv_frame *f, u8 encrypt, u8 iv, u8 icv, u32 body, u32 tail)
{
	u8 b[256];
	u32 n = HDR + iv, i;

	memset(b, 0, sizeof(b));
	memset(f, 0, sizeof(*f));
	b[n++] = 0xaa; b[n++] = 0xaa; b[n++] = 0x03; b[n++] = 0; b[n++] = 0; b[n++] = 0;
	b[n++] = 0x89; b[n++] = 0x0d;
	b[n++] = 2;
	for (i = 0; i < body; i++)
		b[n++] = (u8)(0x40 + i);
	for (i = 0; i < tail; i++)
		b[n++] = 0xee;
	f->u.hdr.attrib.hdrlen = HDR;
	f->u.hdr.attrib.iv_len = iv;
	f->u.hdr.attrib.icv_len = icv;
	f->u.hdr.attrib.encrypt = encrypt;
	f->u.hdr.len = n;
	f->u.hdr.rx_data = t_exact(b, n);
}

static void done(union recv_frame *f)
{
	t_exact_free(f->u.hdr.rx_data, f->u.hdr.len);
}

/* the body (category on) as the handlers count it: the frame without its header, IV, ICV and LLC/SNAP part */
static int tbody(union recv_frame *f)
{
	return (int)f->u.hdr.len - f->u.hdr.attrib.hdrlen - f->u.hdr.attrib.iv_len - f->u.hdr.attrib.icv_len
		- LLC_HEADER_SIZE - ETH_TYPE_LEN - PAYLOAD_TYPE_LEN;
}

/*
 * each cipher: what follows the body when the handlers are to get the frame
 * (an open frame has no IV and no ICV; the integrity check takes a TKIP
 * frame's MIC off, recvframe_chkmic(): recvframe_pull_tail())
 */
static const struct { const char *name; u8 encrypt, iv, icv, tail; } link[] = {
	{ "open", 0, 0, 0, 0 },
	{ "CCMP", _AES_, IV, 8, 8 },
	{ "TKIP", _TKIP_, IV, 4, 4 },
};

static void test_teardown(void)
{
	union recv_frame f;
	u32 l, body;

	for (l = 0; l < sizeof(link) / sizeof(link[0]); l++) {
		/* category, action and the reason: the link goes */
		for (body = 4; body <= 6; body++) {
			memset(&s, 0, sizeof(s));
			frame(&f, link[l].encrypt, link[l].iv, link[l].icv, body, link[l].tail);
			CHECK(tbody(&f) == (int)body, "the body of a %s frame: %d bytes, not %u", link[l].name, tbody(&f), body);
			CHECK(On_TDLS_Teardown(&adapter, &f, &peer) == _SUCCESS, "%s teardown", link[l].name);
			CHECK(s.teardowns == 1 && s.pre_hdl == 1, "an honest %s teardown of %u bytes ends the link (%d)",
			      link[l].name, body, s.teardowns);
			done(&f);
		}
		/* without the byte of the reason the handler reads: read past nothing, change nothing */
		memset(&s, 0, sizeof(s));
		frame(&f, link[l].encrypt, link[l].iv, link[l].icv, 2, link[l].tail);
		On_TDLS_Teardown(&adapter, &f, &peer);
		CHECK(s.teardowns == 0 && s.pre_hdl == 0, "a %s teardown without its reason ended the link", link[l].name);
		done(&f);
	}
}

static void test_traffic_indication(void)
{
	union recv_frame f;
	u32 l, body;

	for (l = 0; l < sizeof(link) / sizeof(link[0]); l++) {
		/* category, action and the dialog token: answered with that token */
		for (body = 3; body <= 5; body++) {
			memset(&s, 0, sizeof(s));
			frame(&f, link[l].encrypt, link[l].iv, link[l].icv, body, link[l].tail);
			CHECK(On_TDLS_Peer_Traffic_Indication(&adapter, &f, &peer) == _SUCCESS, "%s indication",
			      link[l].name);
			CHECK(s.answers == 1 && s.token == 0x42, "an honest %s indication of %u bytes is answered with its token (%d, %#x)",
			      link[l].name, body, s.answers, s.token);
			done(&f);
		}
		/* without the token: read past nothing, not answered */
		memset(&s, 0, sizeof(s));
		frame(&f, link[l].encrypt, link[l].iv, link[l].icv, 2, link[l].tail);
		On_TDLS_Peer_Traffic_Indication(&adapter, &f, &peer);
		CHECK(s.answers == 0, "a %s indication without its token was answered (with %#x)", link[l].name, s.token);
		done(&f);
	}
}

/*
 * recv_func_posthandle(): the calls it makes, stood in for. The
 * reassembly's stand-in does what recvframe_chk_defrag() does to a frame
 * for each case (core/rtw_recv.c): a frame whose integrity check fails is
 * freed and NULL returned (recvframe_chkmic() at its call there); a
 * fragment that is not the last stays queued and NULL is returned; a TKIP
 * frame that passes loses its MIC at its tail; the last fragment of a
 * reassembly is freed and the MSDU, another frame, given back. A freed
 * frame is overwritten, as the pool's next use of it would be.
 */
enum defrag_case { D_PASS, D_CHECK_FAILS, D_QUEUED, D_TKIP_PASS, D_REASSEMBLED };

static struct {
	enum defrag_case defrag;
	sint ontdls_ret;
	int ontdls_calls;
	int ontdls_id;		/* the frame the handlers were given */
	int ontdls_body;	/* its body, as the handlers count it */
	int up_calls;		/* recv_process_mpdu(): handed on */
	int up_id;
	int freed[4];		/* rtw_free_recvframe() per frame id */
	int drops[3];		/* rtw_rx_drop() per reason */
	union recv_frame *unkeyed_frame;	/* the frame rtw_tdls_rx_unkeyed() was asked of */
	union recv_frame *msdu;
} p;

union recv_frame *decryptor(_adapter *padapter, union recv_frame *f) { return f; }
/* what rtw_rx_frame_trust() answers for the frame (RTW_RX_TRUSTED unless a case says otherwise) */
static u8 ptrust;
u8 rtw_rx_frame_trust(_adapter *padapter, union recv_frame *f) { return ptrust; }
void rtw_rx_drop(struct recv_priv *recvpriv, enum rtw_rx_drop_reason why) { p.drops[why]++; }
static u8 punkeyed;
u8 rtw_tdls_rx_unkeyed(_adapter *padapter, union recv_frame *f) { p.unkeyed_frame = f; return punkeyed; }
int recv_decache(union recv_frame *f) { return _SUCCESS; }
void count_rx_stats(_adapter *padapter, union recv_frame *f, struct sta_info *sta) { }
void recv_set_iseq_before_mpdu_process(struct recv_reorder_ctrl *c, u16 seq, const char *caller) { }
void recv_set_iseq_after_mpdu_process(struct recv_reorder_ctrl *c, u16 seq, const char *caller) { }
void rtw_rx_reorder_note_trusted(struct recv_reorder_ctrl *c, u8 trust, u16 seq) { }

void rtw_free_recvframe(union recv_frame *f, _queue *q)
{
	p.freed[f->u.hdr.id]++;
	memset(&f->u.hdr.attrib, 0xff, sizeof(f->u.hdr.attrib));
	memset(f->u.hdr.rx_data, 0, f->u.hdr.len);
	f->u.hdr.len = 0;
}

int recv_process_mpdu(_adapter *padapter, union recv_frame *f)
{
	p.up_calls++;
	p.up_id = f->u.hdr.id;
	return _SUCCESS;
}

sint OnTDLS(_adapter *padapter, union recv_frame *f)
{
	p.ontdls_calls++;
	p.ontdls_id = f->u.hdr.id;
	p.ontdls_body = tbody(f);
	return p.ontdls_ret;
}

union recv_frame *recvframe_chk_defrag(_adapter *padapter, union recv_frame *f)
{
	switch (p.defrag) {
	case D_PASS:
		return f;
	case D_CHECK_FAILS:
		rtw_free_recvframe(f, &padapter->recvpriv.free_recv_queue);
		return NULL;
	case D_QUEUED:
		return NULL;
	case D_TKIP_PASS:
		f->u.hdr.len -= 8;
		return f;
	case D_REASSEMBLED:
		rtw_free_recvframe(f, &padapter->recvpriv.free_recv_queue);
		return p.msdu;
	}
	return NULL;
}

static const u8 tdls_type[2] = { 0x89, 0x0d };
static const u8 ipv4_type[2] = { 0x08, 0x00 };
static union recv_frame pf[3];
static u32 plen[3];		/* the length each was allocated with */

/* frame id of the given type as it reaches recv_func_posthandle() */
static union recv_frame *pframe(int id, const u8 type[2], u32 l, u32 body, u32 tail)
{
	union recv_frame *f = &pf[id];

	frame(f, link[l].encrypt, link[l].iv, link[l].icv, body, tail);
	f->u.hdr.id = id;
	plen[id] = f->u.hdr.len;
	memcpy(f->u.hdr.rx_data + HDR + link[l].iv + SNAP_SIZE, type, 2);
	/* the category behind the payload type (in the tail when the frame has no body) */
	f->u.hdr.rx_data[HDR + link[l].iv + SNAP_SIZE + ETH_TYPE_LEN + PAYLOAD_TYPE_LEN] = RTW_WLAN_CATEGORY_TDLS;
	return f;
}

static void pdone(union recv_frame *f)
{
	t_exact_free(f->u.hdr.rx_data, plen[f->u.hdr.id]);
}

static int run(enum defrag_case dc, sint ontdls_ret, union recv_frame *f, union recv_frame *msdu)
{
	memset(&p, 0, sizeof(p));
	p.defrag = dc;
	p.ontdls_ret = ontdls_ret;
	p.ontdls_id = -1;
	p.up_id = -1;
	p.msdu = msdu;
	return recv_func_posthandle(&adapter, f);
}

enum { OPEN, CCMP, TKIP };

static void test_posthandle(void)
{
	union recv_frame *f, *m;
	u32 l;

	CHECK(_rtw_memcmp(SNAP_ETH_TYPE_TDLS, tdls_type, 2), "the TDLS ether type of the driver");

	/* a TKIP frame whose integrity check fails: freed by the check, never handled */
	f = pframe(0, tdls_type, TKIP, 40, 8 + 4);
	run(D_CHECK_FAILS, _SUCCESS, f, NULL);
	CHECK(p.ontdls_calls == 0, "a frame that fails its integrity check reached the handlers");
	CHECK(p.freed[0] == 1 && p.up_calls == 0, "and it is freed once (%d), not handed on (%d)", p.freed[0], p.up_calls);
	pdone(f);

	/* a fragment that is not the last: queued, never handled, not freed here */
	for (l = CCMP; l <= TKIP; l++) {
		f = pframe(0, tdls_type, l, 40, link[l].tail + (l == TKIP ? 8 : 0));
		run(D_QUEUED, _SUCCESS, f, NULL);
		CHECK(p.ontdls_calls == 0, "a %s fragment alone reached the handlers", link[l].name);
		CHECK(p.freed[0] == 0 && p.up_calls == 0, "and it is neither freed (%d) nor handed on (%d)",
		      p.freed[0], p.up_calls);
		pdone(f);
	}

	/* an honest whole TKIP frame: its whole body, without what follows it */
	f = pframe(0, tdls_type, TKIP, 40, 8 + 4);
	run(D_TKIP_PASS, _SUCCESS, f, NULL);
	CHECK(p.ontdls_calls == 1 && p.ontdls_id == 0, "an honest TKIP frame is handled once (%d)", p.ontdls_calls);
	CHECK(p.ontdls_body == 40, "with its body of 40 bytes, not %d", p.ontdls_body);
	CHECK(p.up_calls == 1 && p.freed[0] == 0, "and handed on as before (%d, freed %d)", p.up_calls, p.freed[0]);
	CHECK(p.drops[RTW_RX_DROP_PLAINTEXT] + p.drops[RTW_RX_DROP_REPLAY] == 0, "and it is counted as no drop");
	pdone(f);

	/* honest CCMP and open frames: unchanged */
	for (l = OPEN; l <= CCMP; l++) {
		f = pframe(0, tdls_type, l, 40, link[l].tail);
		run(D_PASS, _SUCCESS, f, NULL);
		CHECK(p.ontdls_calls == 1 && p.ontdls_body == 40, "an honest %s frame: handled with 40 bytes, not %d",
		      link[l].name, p.ontdls_body);
		CHECK(p.up_calls == 1, "and handed on");
		pdone(f);
	}

	/* the last fragment: the handlers see the MSDU the reassembly gives back */
	f = pframe(1, tdls_type, CCMP, 20, 8);
	m = pframe(2, tdls_type, CCMP, 60, 8);
	run(D_REASSEMBLED, _SUCCESS, f, m);
	CHECK(p.ontdls_calls == 1 && p.ontdls_id == 2, "the reassembled frame is handled (%d calls, frame %d)",
	      p.ontdls_calls, p.ontdls_id);
	CHECK(p.ontdls_body == 60, "with the reassembled body of 60 bytes, not %d", p.ontdls_body);
	CHECK(p.up_id == 2 && p.freed[1] == 1 && p.freed[2] == 0, "the MSDU handed on, the fragment freed once");
	pdone(f);
	pdone(m);

	/* a frame the handlers refuse is not received, and goes back to the pool once */
	f = pframe(0, tdls_type, CCMP, 40, 8);
	CHECK(run(D_PASS, _FAIL, f, NULL) == _FAIL && p.ontdls_calls == 1 && p.up_calls == 0,
	      "a frame the handlers refuse is handed on (%d)", p.up_calls);
	CHECK(p.freed[0] == 1, "a frame the handlers refuse is freed once, not %d times", p.freed[0]);
	pdone(f);

	/* the same after a reassembly: the MSDU goes back, the fragment is not freed again */
	f = pframe(1, tdls_type, CCMP, 20, 8);
	m = pframe(2, tdls_type, CCMP, 60, 8);
	run(D_REASSEMBLED, _FAIL, f, m);
	CHECK(p.ontdls_id == 2 && p.up_calls == 0, "a refused MSDU is handed on (%d)", p.up_calls);
	CHECK(p.freed[1] == 1 && p.freed[2] == 1, "a refused MSDU: the fragment freed %d times, the MSDU %d times",
	      p.freed[1], p.freed[2]);
	pdone(f);
	pdone(m);

	/* not a TDLS frame, or one without its category in front of its ICV: not handled, handed on */
	f = pframe(0, ipv4_type, CCMP, 40, 8);
	run(D_PASS, _SUCCESS, f, NULL);
	CHECK(p.ontdls_calls == 0 && p.up_calls == 1, "an IPv4 frame is not handled, and handed on");
	pdone(f);
	f = pframe(0, tdls_type, CCMP, 0, 8);
	run(D_PASS, _SUCCESS, f, NULL);
	CHECK(p.ontdls_calls == 0 && p.up_calls == 1, "a TDLS frame without its category is handled (%d)", p.ontdls_calls);
	pdone(f);
	f = pframe(0, tdls_type, CCMP, 1, 8);
	run(D_PASS, _SUCCESS, f, NULL);
	CHECK(p.ontdls_calls == 1 && p.ontdls_body == 1, "one with its category is, with 1 byte (%d)", p.ontdls_body);
	pdone(f);

	/*
	 * A frame its link does not vouch for: unprotected on a link that has a
	 * key for it, or a copy behind its packet number. The handlers act on a
	 * frame at once (a direct link set up, one torn down), ahead of the
	 * delivery gate and the reordering that would turn it away, so it is
	 * dropped in front of them: counted once for what it is, freed once, not
	 * handed on.
	 */
	for (l = OPEN; l <= TKIP; l++) {
		u8 t;

		for (t = RTW_RX_UNVOUCHED; t <= RTW_RX_STALE; t++) {
			int why = t == RTW_RX_STALE ? RTW_RX_DROP_REPLAY : RTW_RX_DROP_PLAINTEXT;
			int other = t == RTW_RX_STALE ? RTW_RX_DROP_PLAINTEXT : RTW_RX_DROP_REPLAY;
			const char *what = t == RTW_RX_STALE ? "a copied" : "an unvouched";

			f = pframe(0, tdls_type, l, 40, link[l].tail + (l == TKIP ? 8 : 0));
			ptrust = t;
			CHECK(run(l == TKIP ? D_TKIP_PASS : D_PASS, _SUCCESS, f, NULL) == _FAIL,
			      "%s %s frame is received", what, link[l].name);
			ptrust = RTW_RX_TRUSTED;
			CHECK(p.ontdls_calls == 0, "%s %s frame reached the handlers", what, link[l].name);
			CHECK(p.freed[0] == 1 && p.up_calls == 0, "%s %s frame: freed %d times, handed on %d times",
			      what, link[l].name, p.freed[0], p.up_calls);
			CHECK(p.drops[why] == 1 && p.drops[other] == 0, "%s %s frame is counted %d times as what it is, %d as the other",
			      what, link[l].name, p.drops[why], p.drops[other]);
			pdone(f);
		}
	}

	/* the same for a reassembled MSDU: its trust is the one its fragments joined under */
	f = pframe(1, tdls_type, CCMP, 20, 8);
	m = pframe(2, tdls_type, CCMP, 60, 8);
	m->u.hdr.trust = RTW_RX_UNVOUCHED;
	ptrust = RTW_RX_UNVOUCHED;
	run(D_REASSEMBLED, _SUCCESS, f, m);
	ptrust = RTW_RX_TRUSTED;
	m->u.hdr.trust = RTW_RX_TRUSTED;
	CHECK(p.ontdls_calls == 0 && p.up_calls == 0, "an unvouched MSDU reached the handlers (%d) or was handed on (%d)",
	      p.ontdls_calls, p.up_calls);
	CHECK(p.freed[1] == 1 && p.freed[2] == 1 && p.drops[RTW_RX_DROP_PLAINTEXT] == 1,
	      "an unvouched MSDU: the fragment freed %d times, the MSDU %d times, counted %d times",
	      p.freed[1], p.freed[2], p.drops[RTW_RX_DROP_PLAINTEXT]);
	pdone(f);
	pdone(m);

	/*
	 * One its link vouches for that came by the direct path unprotected
	 * from a peer whose entry holds no key, on a protected BSS
	 * (rtw_tdls_rx_unkeyed()): nothing vouches for it. Dropped in front of
	 * the handlers as plaintext, freed once, not handed on; the question is
	 * asked of the frame the handlers would get.
	 */
	for (l = OPEN; l <= TKIP; l++) {
		f = pframe(0, tdls_type, l, 40, link[l].tail + (l == TKIP ? 8 : 0));
		punkeyed = _TRUE;
		CHECK(run(l == TKIP ? D_TKIP_PASS : D_PASS, _SUCCESS, f, NULL) == _FAIL,
		      "an unkeyed direct %s frame is received", link[l].name);
		punkeyed = _FALSE;
		CHECK(p.unkeyed_frame == f, "an unkeyed direct %s frame: the hand-off did not ask of it", link[l].name);
		CHECK(p.ontdls_calls == 0, "an unkeyed direct %s frame reached the handlers", link[l].name);
		CHECK(p.freed[0] == 1 && p.up_calls == 0, "an unkeyed direct %s frame: freed %d times, handed on %d times",
		      link[l].name, p.freed[0], p.up_calls);
		CHECK(p.drops[RTW_RX_DROP_PLAINTEXT] == 1 && p.drops[RTW_RX_DROP_REPLAY] == 0,
		      "an unkeyed direct %s frame is counted %d times as plaintext, %d as a copy",
		      link[l].name, p.drops[RTW_RX_DROP_PLAINTEXT], p.drops[RTW_RX_DROP_REPLAY]);
		pdone(f);
	}

	/* reassembled: asked of the MSDU */
	f = pframe(1, tdls_type, CCMP, 20, 8);
	m = pframe(2, tdls_type, CCMP, 60, 8);
	punkeyed = _TRUE;
	run(D_REASSEMBLED, _SUCCESS, f, m);
	punkeyed = _FALSE;
	CHECK(p.unkeyed_frame == m, "an unkeyed direct MSDU: the hand-off did not ask of the MSDU");
	CHECK(p.ontdls_calls == 0 && p.up_calls == 0, "an unkeyed direct MSDU reached the handlers (%d) or was handed on (%d)",
	      p.ontdls_calls, p.up_calls);
	CHECK(p.freed[1] == 1 && p.freed[2] == 1 && p.drops[RTW_RX_DROP_PLAINTEXT] == 1,
	      "an unkeyed direct MSDU: the fragment freed %d times, the MSDU %d times, counted %d times",
	      p.freed[1], p.freed[2], p.drops[RTW_RX_DROP_PLAINTEXT]);
	pdone(f);
	pdone(m);
}

/* OnTDLS() itself, ahead of the handlers: what it calls */
static struct {
	int answers;		/* issue_tunneled_probe_rsp() */
	int handled;		/* the handlers not cut */
} d;

u8 hal_chk_wl_func(_adapter *padapter, int func) { return 1; }
u8 rtw_is_tdls_enabled(_adapter *padapter) { return 1; }
static int no_entry;	/* rtw_get_stainfo() finds no entry */
struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *addr) { return no_entry ? NULL : &peer; }
int On_TDLS_Setup_Req(_adapter *a, union recv_frame *f, struct sta_info *sta) { d.handled++; return _SUCCESS; }
int On_TDLS_Setup_Rsp(_adapter *a, union recv_frame *f, struct sta_info *sta) { d.handled++; return _SUCCESS; }
int On_TDLS_Setup_Cfm(_adapter *a, union recv_frame *f, struct sta_info *sta) { d.handled++; return _SUCCESS; }
int On_TDLS_Dis_Req(_adapter *a, union recv_frame *f) { d.handled++; return _SUCCESS; }
int On_TDLS_Peer_Traffic_Rsp(_adapter *a, union recv_frame *f, struct sta_info *sta) { d.handled++; return _SUCCESS; }
int issue_tunneled_probe_rsp(_adapter *padapter, union recv_frame *f) { d.answers++; return _SUCCESS; }

/*
 * A frame whose body is the first n bytes of b and whose tail (what follows
 * the body when the handlers get it) starts with the rest of b, in a heap
 * buffer of exactly that length. The caller frees it with done().
 */
static void vframe(union recv_frame *f, u32 l, const u8 *b, u32 len, u32 n)
{
	u8 v[256];
	u32 i, k = HDR + link[l].iv;

	memset(v, 0, sizeof(v));
	memset(f, 0, sizeof(*f));
	v[k++] = 0xaa; v[k++] = 0xaa; v[k++] = 0x03; v[k++] = 0; v[k++] = 0; v[k++] = 0;
	v[k++] = 0x89; v[k++] = 0x0d;
	v[k++] = 2;
	for (i = 0; i < n; i++)
		v[k++] = b[i];
	for (i = 0; i < link[l].tail; i++)
		v[k++] = n + i < len ? b[n + i] : 0xee;
	f->u.hdr.attrib.hdrlen = HDR;
	f->u.hdr.attrib.iv_len = link[l].iv;
	f->u.hdr.attrib.icv_len = link[l].icv;
	f->u.hdr.attrib.encrypt = link[l].encrypt;
	f->u.hdr.len = k;
	f->u.hdr.rx_data = t_exact(v, k);
}

static void test_dispatch(void)
{
	/* the category, the vendor's identifier, the type: a tunneled probe request, and a response */
	static const u8 req[] = { RTW_WLAN_CATEGORY_P2P, 0x50, 0x6f, 0x9a, 0x04 };
	static const u8 rsp[] = { RTW_WLAN_CATEGORY_P2P, 0x50, 0x6f, 0x9a, 0x05 };
	/* the category and a teardown's action */
	static const u8 td[] = { RTW_WLAN_CATEGORY_TDLS, TDLS_TEARDOWN };
	union recv_frame f;
	u32 l, n;

	/* the protected links first: their short frames read into the tail, the open one past the buffer */
	for (l = sizeof(link) / sizeof(link[0]); l-- > 0;) {
		memset(&d, 0, sizeof(d));
		adapter.tdlsinfo.dev_discovered = 0;
		vframe(&f, l, req, sizeof(req), sizeof(req));
		CHECK(rx_test_OnTDLS(&adapter, &f) == _SUCCESS, "a %s tunneled probe request", link[l].name);
		CHECK(d.answers == 1 && adapter.tdlsinfo.dev_discovered, "an honest %s tunneled probe request is answered (%d)",
		      link[l].name, d.answers);
		done(&f);

		memset(&d, 0, sizeof(d));
		adapter.tdlsinfo.dev_discovered = 0;
		vframe(&f, l, rsp, sizeof(rsp), sizeof(rsp));
		rx_test_OnTDLS(&adapter, &f);
		CHECK(d.answers == 0 && adapter.tdlsinfo.dev_discovered, "an honest %s tunneled probe response is noted, not answered",
		      link[l].name);
		done(&f);

		/* shorter than its type: refused, and what follows it is not read as the rest */
		for (n = 1; n < sizeof(req); n++) {
			memset(&d, 0, sizeof(d));
			adapter.tdlsinfo.dev_discovered = 0;
			vframe(&f, l, req, sizeof(req), n);
			CHECK(rx_test_OnTDLS(&adapter, &f) == _FAIL, "a %s vendor frame of %u bytes is not refused", link[l].name, n);
			CHECK(d.answers == 0 && !adapter.tdlsinfo.dev_discovered,
			      "a %s vendor frame of %u bytes is taken for a whole one (%d answers)", link[l].name, n, d.answers);
			done(&f);
		}

		/* a frame with its category only: refused before its action is read */
		memset(&s, 0, sizeof(s));
		vframe(&f, l, td, sizeof(td), 1);
		CHECK(rx_test_OnTDLS(&adapter, &f) == _FAIL, "a %s frame without its action is not refused", link[l].name);
		CHECK(s.teardowns == 0, "a %s frame without its action was taken for a teardown", link[l].name);
		done(&f);
	}
}

/*
 * OnTDLS() hands a setup response, a setup confirm, a teardown and a setup
 * request on to the entry their source names only when that entry is the
 * one the frame belongs to: a response to a station that sent a request (in
 * the driver's naming its entry carries TDLS_RESPONDER_STATE), a confirm to
 * one that answered a request (TDLS_INITIATOR_STATE), a teardown to an
 * entry in a TDLS state, a request to no entry of the AP or of a group
 * address. Any other frame is refused and the entry left as it is. On a
 * direct link already set up a response or a confirm belongs to it only
 * while it set the link up again (it sent a request again, or answered one).
 */
/*
 * A setup request whose source has no entry goes on to its handler, which
 * makes one, only from a station: one from any group address gets none and
 * is refused.
 */
static void test_no_entry(const u8 *req, u32 len)
{
	static const struct {
		const char *what;
		u8 sa[ETH_ALEN];
		int taken;
	} c[] = {
		{ "a request from a station with no entry", { 0x02, 0x00, 0x00, 0x00, 0x00, 0x03 }, 1 },
		{ "a request from a group address with no entry", { 0x03, 0x00, 0x00, 0x00, 0x00, 0x03 }, 0 },
		{ "a request from the broadcast address with no entry", { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff }, 0 },
	};
	union recv_frame f;
	u32 l, i;
	sint ret;

	no_entry = 1;
	for (l = 0; l < sizeof(link) / sizeof(link[0]); l++) {
		for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
			memset(&d, 0, sizeof(d));
			memset(&s, 0, sizeof(s));
			vframe(&f, l, req, len, len);
			memcpy(f.u.hdr.rx_data + 10, c[i].sa, ETH_ALEN);
			ret = rx_test_OnTDLS(&adapter, &f);
			if (c[i].taken)
				CHECK(d.handled == 1, "%s (%s) is not taken", c[i].what, link[l].name);
			else
				CHECK(ret == _FAIL && d.handled == 0, "%s (%s) is not refused (%d handled)", c[i].what,
				      link[l].name, d.handled);
			done(&f);
		}
	}
	no_entry = 0;
}

static void test_entry(void)
{
	static const u8 ap[ETH_ALEN] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 };
	static const u8 other[ETH_ALEN] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x02 };
	static const u8 group[ETH_ALEN] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
	/* the category, the action, a status of success (a request: its token), a token */
	static const u8 rsp[] = { RTW_WLAN_CATEGORY_TDLS, TDLS_SETUP_RESPONSE, 0, 0, 1 };
	static const u8 cfm[] = { RTW_WLAN_CATEGORY_TDLS, TDLS_SETUP_CONFIRM, 0, 0, 1 };
	static const u8 req[] = { RTW_WLAN_CATEGORY_TDLS, TDLS_SETUP_REQUEST, 1, 0, 0 };
	/* the category, the action and a reason */
	static const u8 td[] = { RTW_WLAN_CATEGORY_TDLS, TDLS_TEARDOWN, 3, 0 };
	static const struct {
		const char *what;
		const u8 *body;
		u32 len;
		const u8 *addr;
		u32 state;
		int taken;
	} c[] = {
		{ "a response to a station that sent a request", rsp, sizeof(rsp), other, TDLS_RESPONDER_STATE, 1 },
		{ "a response to a station that answered one", rsp, sizeof(rsp), other, TDLS_INITIATOR_STATE, 0 },
		{ "a response to an entry in no TDLS state", rsp, sizeof(rsp), ap, 0, 0 },
		{ "a response to a link set up from the other side", rsp, sizeof(rsp), other, TDLS_LINKED_STATE, 0 },
		{ "a response to a direct link that sent no request again", rsp, sizeof(rsp), other,
		  TDLS_RESPONDER_STATE | TDLS_LINKED_STATE, 0 },
		{ "a confirm to a direct link that answered no request again", cfm, sizeof(cfm), other,
		  TDLS_INITIATOR_STATE | TDLS_LINKED_STATE, 0 },
		{ "a response to a direct link that sent a request again", rsp, sizeof(rsp), other,
		  TDLS_RESPONDER_STATE | TDLS_LINKED_STATE | TDLS_RESETUP_RSP_STATE, 1 },
		{ "a confirm to a direct link that answered a request again", cfm, sizeof(cfm), other,
		  TDLS_INITIATOR_STATE | TDLS_LINKED_STATE | TDLS_RESETUP_CFM_STATE, 1 },
		{ "a response to a direct link that answered a request again", rsp, sizeof(rsp), other,
		  TDLS_INITIATOR_STATE | TDLS_RESPONDER_STATE | TDLS_LINKED_STATE | TDLS_RESETUP_CFM_STATE, 0 },
		{ "a confirm to a direct link that sent a request again", cfm, sizeof(cfm), other,
		  TDLS_INITIATOR_STATE | TDLS_RESPONDER_STATE | TDLS_LINKED_STATE | TDLS_RESETUP_RSP_STATE, 0 },
		{ "a confirm to a station that answered a request", cfm, sizeof(cfm), other, TDLS_INITIATOR_STATE, 1 },
		{ "a confirm to a station that sent one", cfm, sizeof(cfm), other, TDLS_RESPONDER_STATE, 0 },
		{ "a confirm to an entry in no TDLS state", cfm, sizeof(cfm), ap, 0, 0 },
		{ "a teardown of a direct link", td, sizeof(td), other, TDLS_RESPONDER_STATE | TDLS_LINKED_STATE, 1 },
		{ "a teardown of a setup under way", td, sizeof(td), other, TDLS_INITIATOR_STATE, 1 },
		{ "a teardown of an entry in no TDLS state", td, sizeof(td), ap, 0, 0 },
		{ "a teardown of the group entry", td, sizeof(td), group, 0, 0 },
		{ "a request from a station", req, sizeof(req), other, 0, 1 },
		{ "a request from the AP", req, sizeof(req), ap, 0, 0 },
		{ "a request from a group address", req, sizeof(req), group, 0, 0 },
	};
	union recv_frame f;
	u32 l, i;
	sint ret;

	memcpy(adapter.mlmepriv.bssid, ap, ETH_ALEN);
	for (l = 0; l < sizeof(link) / sizeof(link[0]); l++) {
		for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
			memset(&d, 0, sizeof(d));
			memset(&s, 0, sizeof(s));
			memcpy(peer.cmn.mac_addr, c[i].addr, ETH_ALEN);
			peer.tdls_sta_state = c[i].state;
			vframe(&f, l, c[i].body, c[i].len, c[i].len);
			ret = rx_test_OnTDLS(&adapter, &f);
			if (c[i].taken) {
				CHECK(d.handled + s.teardowns == 1, "%s (%s) is not taken", c[i].what, link[l].name);
			} else {
				CHECK(ret == _FAIL, "%s (%s) is not refused", c[i].what, link[l].name);
				CHECK(d.handled == 0 && s.teardowns == 0 && s.pre_hdl == 0,
				      "%s (%s) acts on the entry (%d handled, %d teardowns)", c[i].what, link[l].name,
				      d.handled, s.teardowns);
			}
			CHECK(peer.tdls_sta_state == c[i].state, "%s (%s) changed the entry's state", c[i].what, link[l].name);
			done(&f);
		}
	}
	memset(&peer, 0, sizeof(peer));
	memset(adapter.mlmepriv.bssid, 0, ETH_ALEN);
	test_no_entry(req, sizeof(req));
}

int main(void)
{
	test_teardown();
	test_traffic_indication();
	test_posthandle();
	test_dispatch();
	test_entry();
	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
