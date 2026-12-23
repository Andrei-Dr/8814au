// SPDX-License-Identifier: GPL-2.0
/*
 * The TDLS receive functions on the module's own text (cut out of
 * core/rtw_tdls.c and core/rtw_recv.c by the Makefile): the teardown and
 * the traffic indication handlers, and the dispatcher ahead of the
 * handlers with its vendor-specific case, read only what the frame holds
 * in front of its ICV, and act only on a frame that holds what they read.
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

/* OnTDLS() itself, ahead of the handlers: what it calls */
static struct {
	int answers;		/* issue_tunneled_probe_rsp() */
	int handled;		/* the handlers not cut */
} d;

u8 hal_chk_wl_func(_adapter *padapter, int func) { return 1; }
u8 rtw_is_tdls_enabled(_adapter *padapter) { return 1; }
struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *addr) { return &peer; }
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

int main(void)
{
	test_teardown();
	test_traffic_indication();
	test_dispatch();
	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
