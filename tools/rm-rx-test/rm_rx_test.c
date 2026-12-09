// SPDX-License-Identifier: GPL-2.0
/*
 * Test of the 802.11k code (CONFIG_RTW_80211K) that takes fields of received
 * frames, cut out of core/rtw_rm.c and core/rtw_mlme_ext.c whole
 * (rm_rx.awk), on frames and elements of exactly their length under ASan:
 *
 * - the RM Enabled Capabilities element of a station's association request
 *   (rtw_ap_parse_sta_rm_en_cap()), of the AP's association response
 *   (RM_IE_handler()) and of a scanned BSS (collect_bss_info()), at every
 *   length that matters (0, 1, 4, 5, 6, 255): the 5 bytes of capabilities
 *   are what the element holds, the rest zero, and nothing behind them is
 *   written;
 * - a radio measurement request (rm_recv_radio_mens_req()) of every body
 *   length OnAction() lets through, with a measurement request element of
 *   every length, inside the frame or not, of each type, and subelements
 *   that do or do not fit: nothing is read past the frame or the element,
 *   a request that does not hold its fields is dropped and freed;
 * - a beacon request whose SSID, reporting information or reporting detail
 *   subelement is the last thing in the frame, shorter or longer than its
 *   field: what it holds is taken, the rest of the field is zero, an SSID
 *   stops at 32 bytes;
 * - a neighbor report response (rm_radio_mens_nb_rep()): the neighbor
 *   reports handed on are the body behind its dialog token, no more;
 * - the Reported Frame Body of a beacon report (rm_gen_bcn_detail_elem()) of
 *   every BSS size and reporting detail: it fits the one-byte length of the
 *   report element, ends on a whole element, and its length is the one
 *   written.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int sint;
typedef unsigned int uint;
typedef unsigned long systime;
typedef struct list_head { struct list_head *next, *prev; } _list;

#define BIT(x)			(1u << (x))
#define _TRUE			1
#define _FALSE			0
#define _SUCCESS		1
#define _FAIL			0
#define ETH_ALEN		6
#define MAC_FMT			"%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC_ARG(x)		((u8 *)(x))[0], ((u8 *)(x))[1], ((u8 *)(x))[2], ((u8 *)(x))[3], ((u8 *)(x))[4], ((u8 *)(x))[5]
#define RM_CAP_ARG(x)		((u8 *)(x))[4], ((u8 *)(x))[3], ((u8 *)(x))[2], ((u8 *)(x))[1], ((u8 *)(x))[0]
#define RM_CAP_FMT		"%02x %02x%02x %02x%02x"
#define le16_to_cpu(x)		(x)
#define cpu_to_le16(x)		(x)
#define RTW_GET_LE16(a)		((u16) (((a)[1] << 8) | (a)[0]))
#define CONFIG_LAYER2_ROAMING	1
#define _MEAS_REQ_IE_		38
#define _EID_RRM_EN_CAP_IE_	70
#define _FIXED_IE_LENGTH_	12
#define _SSID_IE_		0
#define MAX_IE_SZ		768
#define MAX_XMIT_EXTBUF_SZ	1536
#define IW_ESSID_MAX_SIZE	32
#define RM_TIMER_NUM		32
#define RM_ALL_MEAS		BIT(1)

/* every argument of a log line is read, as the kernel's printk() reads it */
static char logbuf[4096];
static void rtw_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void rtw_log(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(logbuf, sizeof(logbuf), fmt, ap);
	va_end(ap);
}
#define RTW_INFO(...)		rtw_log(__VA_ARGS__)
#define RTW_ERR(...)		rtw_log(__VA_ARGS__)

static int allocs;
static void *rtw_malloc(u32 n)
{
	allocs++;
	return malloc(n ? n : 1);
}

static void rtw_mfree(void *p, u32 n)
{
	(void)n;
	if (p)
		allocs--;
	free(p);
}

#define _rtw_memcpy(d, s, n)	memcpy((d), (s), (n))
#define _rtw_memset(d, c, n)	memset((d), (c), (n))

typedef struct ndis_802_11_ssid {
	u32 SsidLength;
	u8 Ssid[32];
} NDIS_802_11_SSID;

struct rtw_ieee80211_channel {
	u16 hw_value;
	u32 flags;
};

struct rtw_ieee80211_hdr_3addr {
	u16 frame_ctl;
	u16 duration_id;
	u8 addr1[ETH_ALEN];
	u8 addr2[ETH_ALEN];
	u8 addr3[ETH_ALEN];
	u16 seq_ctl;
};

/* the capabilities are followed by guard bytes that must stay as they are */
#define GUARD 0xc5
struct sta_info {
	struct {
		u8 mac_addr[ETH_ALEN];
		u16 aid;
	} cmn;
	struct _ADAPTER *padapter;
	u8 rm_en_cap[5];
	u8 guard[3];
};

struct rm_priv {
	u8 rm_en_cap_assoc[5];
	u8 guard[3];
};

typedef struct _ADAPTER {
	struct rm_priv rmpriv;
} _adapter;

struct rm_clock;
struct rtw_ieee802_11_elems {
	u8 *rm_en_cap;
	u8 rm_en_cap_len;
};

typedef struct _NDIS_802_11_VARIABLE_IEs {
	u8 ElementID;
	u8 Length;
	u8 data[1];
} NDIS_802_11_VARIABLE_IEs, *PNDIS_802_11_VARIABLE_IEs;

typedef struct _WLAN_BSSID_EX {
	NDIS_802_11_SSID Ssid;
	u32 IELength;
	u8 IEs[MAX_IE_SZ];
	struct {
		u8 rm_en_cap[5];
		u8 guard[3];
	} PhyInfo;
} WLAN_BSSID_EX;

struct wlan_network {
	WLAN_BSSID_EX network;
};

union recv_frame {
	union {
		struct {
			u8 *rx_data;
			u32 len;
		} hdr;
	} u;
};

/* include/rtw_rm_fsm.h, include/rtw_rm.h, rtw_rm_copy_field() */
#include "rm_rx_extract_types.h"

/* the driver's IE helpers (core/rtw_ieee80211.c), with their contracts */
static u8 *set_fixed_ie(unsigned char *pbuf, unsigned int len, unsigned char *source, unsigned int *frlen)
{
	memcpy(pbuf, source, len);
	*frlen += len;
	return pbuf + len;
}

static u8 *rtw_set_ie(u8 *pbuf, sint index, uint len, const u8 *source, uint *frlen)
{
	pbuf[0] = (u8)index;
	pbuf[1] = (u8)len;
	if (len)
		memcpy(pbuf + 2, source, len);
	*frlen += len + 2;
	return pbuf + len + 2;
}

/* the driver passes an int counter as well as an unsigned one */
#define rtw_set_fixed_ie(p, l, s, f)	set_fixed_ie((p), (l), (s), (unsigned int *)(f))

/* the first whole element with the id inside limit bytes, as rtw_ie_find() takes them */
static u8 *rtw_get_ie(const u8 *pbuf, sint index, sint *len, sint limit)
{
	sint i = 0;

	*len = 0;
	while (limit - i >= 2 && limit - i - 2 >= pbuf[i + 1]) {
		if (pbuf[i] == index) {
			*len = pbuf[i + 1];
			return (u8 *)pbuf + i;
		}
		i += pbuf[i + 1] + 2;
	}
	return NULL;
}

/* the measurement objects: allocated, queued, freed */
static int queued;
static struct rm_obj *queue[64];

static struct rm_obj *rm_alloc_rmobj(_adapter *a)
{
	struct rm_obj *prm = rtw_malloc(sizeof(*prm));

	(void)a;
	if (prm)
		memset(prm, 0, sizeof(*prm));
	return prm;
}

static void rm_free_rmobj(struct rm_obj *prm)
{
	if (prm->q.opt.bcn.req_start)
		rtw_mfree(prm->q.opt.bcn.req_start, prm->q.opt.bcn.req_len);
	rtw_mfree(prm, sizeof(*prm));
}

static int rm_enqueue_rmobj(_adapter *a, struct rm_obj *prm, int to_head)
{
	(void)a; (void)to_head;
	queue[queued++] = prm;
	return _SUCCESS;
}

static struct rm_obj *rm_get_rmobj(_adapter *a, u32 rmid)
{
	int i;

	(void)a;
	for (i = 0; i < queued; i++)
		if (queue[i]->rmid == rmid)
			return queue[i];
	return NULL;
}

static void drain(void)
{
	while (queued)
		rm_free_rmobj(queue[--queued]);
}

static int rm_en_cap_chk_and_set(struct rm_obj *prm, enum rm_cap_en en)
{
	(void)prm; (void)en;
	return _SUCCESS;
}

static void rm_set_rep_mode(struct rm_obj *prm, u8 mode)
{
	prm->p.m_mode |= mode;
}

static int rm_post_event(_adapter *a, u32 rmid, enum RM_EV_ID evid)
{
	(void)a; (void)rmid; (void)evid;
	return _SUCCESS;
}

/* the neighbor reports handed on: every byte is read */
static u32 survey_len;
static volatile u32 sink;
static u32 rtw_wnm_btm_candidates_survey(_adapter *a, u8 *p, u32 len, u8 from_btm)
{
	u32 i, sum = 0;

	(void)a; (void)from_btm;
	for (i = 0; i < len; i++)
		sum += p[i];
	sink = sum;
	survey_len = len;
	return _SUCCESS;
}

static void rtw_cfg80211_rx_rrm_action(_adapter *a, union recv_frame *f)
{
	(void)a; (void)f;
}

#include "rm_rx_extract.h"

static int checks;

#define CHECK(c, ...) do { \
	checks++; \
	if (!(c)) { \
		fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
		fprintf(stderr, __VA_ARGS__); \
		fputc('\n', stderr); \
		exit(1); \
	} \
} while (0)

static u32 prng = 1;
static u8 rnd(void)
{
	prng = prng * 1103515245u + 12345u;
	return (u8)(prng >> 16);
}

/* a heap block of exactly n bytes: ASan stops a read past it */
static void *exact(u32 n)
{
	u8 *b = malloc(n ? n : 1);

	if (!b)
		abort();
	return b;
}

static void check_cap(const u8 *cap, const u8 *guard, const u8 *src, u32 len, const char *what)
{
	u32 i;

	for (i = 0; i < 5; i++)
		CHECK(cap[i] == (i < len ? src[i] : 0), "%s, %u bytes: capability byte %u is %02x", what, len, i, cap[i]);
	for (i = 0; i < 3; i++)
		CHECK(guard[i] == GUARD, "%s, %u bytes: written past the capabilities", what, len);
}

static void test_en_cap(void)
{
	static const u32 lens[] = { 0, 1, 4, 5, 6, 255 };
	unsigned int t;
	u32 i;

	for (t = 0; t < sizeof(lens) / sizeof(lens[0]); t++) {
		u32 len = lens[t];
		u8 *src = exact(len);
		struct sta_info *psta = exact(sizeof(*psta));
		_adapter *a = exact(sizeof(*a));
		u8 *ie = exact(2 + len);
		WLAN_BSSID_EX *bss = malloc(sizeof(*bss));
		struct rtw_ieee802_11_elems elems;

		for (i = 0; i < len; i++)
			src[i] = (u8)(0x10 + i);

		/* a station's association request */
		memset(psta, 0xee, sizeof(*psta));
		memset(psta->guard, GUARD, sizeof(psta->guard));
		elems.rm_en_cap = src;
		elems.rm_en_cap_len = (u8)len;
		rtw_ap_parse_sta_rm_en_cap(a, psta, &elems);
		check_cap(psta->rm_en_cap, psta->guard, src, len, "association request");

		/* the AP's association response */
		memset(a, 0xee, sizeof(*a));
		memset(a->rmpriv.guard, GUARD, sizeof(a->rmpriv.guard));
		ie[0] = _EID_RRM_EN_CAP_IE_;
		ie[1] = (u8)len;
		memcpy(ie + 2, src, len);
		RM_IE_handler(a, (PNDIS_802_11_VARIABLE_IEs)ie);
		check_cap(a->rmpriv.rm_en_cap_assoc, a->rmpriv.guard, src, len, "association response");

		/* a scanned BSS: the fixed fields, then the element last */
		if (!bss)
			abort();
		memset(bss, 0xee, sizeof(*bss));
		memset(bss->PhyInfo.guard, GUARD, sizeof(bss->PhyInfo.guard));
		memset(bss->IEs, 0, _FIXED_IE_LENGTH_);
		memcpy(bss->IEs + _FIXED_IE_LENGTH_, ie, 2 + len);
		bss->IELength = _FIXED_IE_LENGTH_ + 2 + len;
		bss_rm_en_cap(bss, _FIXED_IE_LENGTH_);
		check_cap(bss->PhyInfo.rm_en_cap, bss->PhyInfo.guard, src, len, "scanned BSS");

		free(bss);
		free(ie);
		free(a);
		free(psta);
		free(src);
	}
}

/*
 * A radio measurement request of body_len bytes behind its header: category,
 * action, dialog token, repetitions, then a measurement request element of
 * length elen (inside the frame or not) and type type, its fields and
 * subelements random, their lengths mostly small enough to fit.
 */
static void test_meas_req(void)
{
	static const u8 types[] = { ch_load_req, noise_histo_req, bcn_req, 9 };
	static const u8 sub_ids[] = { bcn_req_ssid, bcn_req_rep_info, bcn_req_rep_detail, bcn_req_req };
	struct sta_info sta;
	_adapter a;
	u32 body_len, elen, seed;
	unsigned int t;

	memset(&sta, 0, sizeof(sta));
	memset(&a, 0, sizeof(a));
	sta.cmn.aid = 1;
	sta.padapter = &a;
	for (body_len = 10; body_len <= 64; body_len++)
		for (elen = 0; elen <= 72; elen++)
			for (t = 0; t < sizeof(types); t++)
				for (seed = 0; seed < 6; seed++) {
					u32 hdr = sizeof(struct rtw_ieee80211_hdr_3addr), i;
					u8 *f = exact(hdr + body_len), *b = f + hdr;
					union recv_frame frame;
					int ret, whole, fields;

					prng = body_len * 7919u + elen * 131u + t * 17u + seed;
					for (i = 0; i < hdr + body_len; i++)
						f[i] = rnd();
					b[0] = 5;
					b[1] = 0;
					/* the last seed sends another element in its place */
					b[5] = seed == 5 ? _MEAS_REQ_IE_ + 1 : _MEAS_REQ_IE_;
					b[6] = (u8)elen;
					b[8] = seed % 3;
					b[9] = types[t];
					/*
					 * subelement headers: an id the walkers know (SSID, reporting
					 * information, reporting detail, request), a short length or,
					 * for seed 4, one past a 32-byte SSID
					 */
					for (i = 10; i < body_len; i++)
						if (rnd() & 1)
							b[i] = rnd() & 4 ? sub_ids[rnd() % sizeof(sub_ids)] :
							       rnd() % (seed == 4 ? 48 : seed + 3);
					frame.u.hdr.rx_data = f;
					frame.u.hdr.len = hdr + body_len;

					ret = rm_recv_radio_mens_req(&a, &frame, &sta);
					whole = 5 + 2 + elen <= body_len && seed != 5;
					fields = types[t] == bcn_req ? elen >= 16 :
						 types[t] == 9 ? elen >= 3 : elen >= 9;
					CHECK((ret == _SUCCESS) == (whole && fields) && queued == (ret == _SUCCESS),
					      "request of %u bytes, element of %u, type %u: %s", body_len, elen, types[t],
					      ret == _SUCCESS ? "taken" : "dropped");
					if (queued) {
						struct rm_obj *prm = queue[0];

						CHECK(prm->q.opt.bcn.ssid.SsidLength <= sizeof(prm->q.opt.bcn.ssid.Ssid) &&
						      prm->q.opt.bcn.opt_id_num <= BCN_REQ_OPT_MAX_NUM,
						      "request of %u bytes: SSID %u, %u options", body_len,
						      prm->q.opt.bcn.ssid.SsidLength, prm->q.opt.bcn.opt_id_num);
					}
					drain();
					CHECK(allocs == 0, "request of %u bytes, element of %u: %d blocks not freed",
					      body_len, elen, allocs);
					free(f);
				}
}

/*
 * A beacon request whose subelements are the sub_len bytes at sub, the last
 * byte of the frame being their last: it is taken, and its measurement is
 * returned (queued; drain() frees it). *frame is the frame, for free().
 */
static struct rm_obj *bcn_req_with(const u8 *sub, u32 sub_len, u8 **frame)
{
	static struct sta_info sta;
	static _adapter a;
	u32 hdr = sizeof(struct rtw_ieee80211_hdr_3addr), body_len = 23 + sub_len;
	u8 *f = exact(hdr + body_len), *b = f + hdr;
	union recv_frame rf;

	memset(&sta, 0, sizeof(sta));
	memset(&a, 0, sizeof(a));
	sta.cmn.aid = 1;
	sta.padapter = &a;
	memset(f, 0, hdr + body_len);
	b[0] = 5;
	b[5] = _MEAS_REQ_IE_;
	b[6] = (u8)(16 + sub_len);
	b[9] = bcn_req;
	memcpy(b + 23, sub, sub_len);
	rf.u.hdr.rx_data = f;
	rf.u.hdr.len = hdr + body_len;
	CHECK(rm_recv_radio_mens_req(&a, &rf, &sta) == _SUCCESS && queued == 1,
	      "a beacon request with %u bytes of subelements dropped", sub_len);
	*frame = f;
	return queue[0];
}

/*
 * Subelements cut short or too long, each the last thing in its frame: what
 * they hold is taken, the rest of the field zero, and nothing is read past
 * the frame or written past the field.
 */
static void test_bcn_req_fields(void)
{
	static const u8 rep0[] = { bcn_req_rep_info, 0 }, rep1[] = { bcn_req_rep_info, 1, 7 };
	static const u8 rep3[] = { bcn_req_rep_info, 3, 4, 9, 1 };
	static const u8 det0[] = { bcn_req_rep_detail, 0 }, det1[] = { bcn_req_rep_detail, 1, 1 };
	u8 sub[2 + 40], *f;
	struct rm_obj *prm;
	u32 i, n;

	for (n = 0; n <= 40; n++) {
		sub[0] = bcn_req_ssid;
		sub[1] = (u8)n;
		for (i = 0; i < n; i++)
			sub[2 + i] = (u8)('a' + i % 26);
		prm = bcn_req_with(sub, 2 + n, &f);
		CHECK(prm->q.opt.bcn.ssid.SsidLength == (n < 32 ? n : 32) &&
		      !memcmp(prm->q.opt.bcn.ssid.Ssid, sub + 2, n < 32 ? n : 32),
		      "an SSID of %u bytes: %u taken", n, prm->q.opt.bcn.ssid.SsidLength);
		for (i = n; i < 32; i++)
			CHECK(prm->q.opt.bcn.ssid.Ssid[i] == 0, "an SSID of %u bytes: byte %u not zero", n, i);
		drain();
		free(f);
	}

	prm = bcn_req_with(rep0, sizeof(rep0), &f);
	CHECK(prm->q.opt.bcn.rep_cond.cond == 0 && prm->q.opt.bcn.rep_cond.threshold == 0,
	      "an empty reporting information: %u:%u", prm->q.opt.bcn.rep_cond.cond, prm->q.opt.bcn.rep_cond.threshold);
	drain();
	free(f);
	prm = bcn_req_with(rep1, sizeof(rep1), &f);
	CHECK(prm->q.opt.bcn.rep_cond.cond == 7 && prm->q.opt.bcn.rep_cond.threshold == 0,
	      "a one-byte reporting information: %u:%u", prm->q.opt.bcn.rep_cond.cond, prm->q.opt.bcn.rep_cond.threshold);
	drain();
	free(f);
	prm = bcn_req_with(rep3, sizeof(rep3), &f);
	CHECK(prm->q.opt.bcn.rep_cond.cond == 4 && prm->q.opt.bcn.rep_cond.threshold == 9,
	      "a three-byte reporting information: %u:%u", prm->q.opt.bcn.rep_cond.cond, prm->q.opt.bcn.rep_cond.threshold);
	drain();
	free(f);
	prm = bcn_req_with(det0, sizeof(det0), &f);
	CHECK(prm->q.opt.bcn.rep_detail == 0, "an empty reporting detail: %u", prm->q.opt.bcn.rep_detail);
	drain();
	free(f);
	prm = bcn_req_with(det1, sizeof(det1), &f);
	CHECK(prm->q.opt.bcn.rep_detail == 1, "a reporting detail of 1: %u", prm->q.opt.bcn.rep_detail);
	drain();
	free(f);
	CHECK(allocs == 0, "beacon request fields: %d blocks not freed", allocs);
}

static void test_nb_rep(void)
{
	struct sta_info sta;
	_adapter a;
	u32 body_len;

	memset(&sta, 0, sizeof(sta));
	memset(&a, 0, sizeof(a));
	sta.cmn.aid = 1;
	sta.padapter = &a;
	for (body_len = 3; body_len <= 64; body_len++) {
		u32 hdr = sizeof(struct rtw_ieee80211_hdr_3addr), i;
		u8 *f = exact(hdr + body_len), *b = f + hdr;
		union recv_frame frame;
		struct rm_obj *prm = rm_alloc_rmobj(&a);

		if (!prm)
			abort();
		for (i = 0; i < hdr + body_len; i++)
			f[i] = rnd();
		b[0] = 5;
		b[1] = 5;
		b[2] = 7;
		prm->rmid = 1 << 16 | 7 << 8 | RM_MASTER;
		prm->psta = &sta;
		rm_enqueue_rmobj(&a, prm, _FALSE);
		frame.u.hdr.rx_data = f;
		frame.u.hdr.len = hdr + body_len;
		survey_len = ~0u;
		rm_radio_mens_nb_rep(&a, &frame, &sta);
		CHECK(survey_len == body_len - 3, "response of %u bytes: %u bytes of reports handed on", body_len, survey_len);
		CHECK(prm->p.e_id == (body_len > 3 ? b[3] : 0), "response of %u bytes: element id %u", body_len, prm->p.e_id);
		drain();
		free(f);
	}
}

/*
 * The Reported Frame Body of a BSS whose fixed fields are followed by
 * elements of random lengths, ielen bytes in all (the 4 of an FCS
 * included, as the builder takes them), for each reporting detail.
 */
static void test_bcn_detail(void)
{
	static const u8 req[] = { 0, 5, 48, 221, 70, 7, 61, 45 };
	struct rm_obj *prm = malloc(sizeof(*prm));
	struct wlan_network *net = malloc(sizeof(*net));
	u32 ielen, seed, i;
	u8 detail;

	if (!prm || !net)
		abort();
	for (ielen = 0; ielen <= MAX_IE_SZ; ielen += ielen < 40 ? 1 : 7)
		for (detail = 0; detail <= 3; detail++)
			for (seed = 0; seed < 4; seed++) {
				WLAN_BSSID_EX *bss = &net->network;
				u8 *out = exact(MAX_XMIT_EXTBUF_SZ), *end;
				unsigned int fr_len = 0;
				u32 pos, body, ies;

				prng = ielen * 31u + detail * 7u + seed;
				memset(prm, 0, sizeof(*prm));
				memset(net, 0, sizeof(*net));
				prm->q.opt.bcn.rep_detail = detail;
				/* odd seeds ask for the SSID last, when the elements may have filled the body */
				prm->q.opt.bcn.opt_id[seed & 1] = bcn_req_ssid;
				prm->q.opt.bcn.opt_id[!(seed & 1)] = bcn_req_req;
				prm->q.opt.bcn.opt_id_num = 2;
				prm->q.opt.bcn.req_start = (u8 *)req;
				prm->q.opt.bcn.req_len = sizeof(req);
				bss->Ssid.SsidLength = seed * 10;
				memset(bss->Ssid.Ssid, 'S', sizeof(bss->Ssid.Ssid));
				bss->IELength = ielen;
				for (i = 0; i < ielen; i++)
					bss->IEs[i] = rnd();
				/* whole elements behind the fixed fields, the last one cut by the end */
				for (pos = _FIXED_IE_LENGTH_; pos + 2 <= ielen; pos += 2 + bss->IEs[pos + 1]) {
					bss->IEs[pos] = req[rnd() % sizeof(req)];
					bss->IEs[pos + 1] = rnd() % (seed == 3 ? 255 : 60);
				}

				end = rm_gen_bcn_detail_elem(NULL, out, prm, net, &fr_len);
				CHECK(end == out + fr_len, "BSS of %u bytes, detail %u: %u bytes written, %ld advanced",
				      ielen, detail, fr_len, (long)(end - out));
				if (detail == 0 || detail > 2) {
					CHECK(fr_len == 0, "BSS of %u bytes, detail %u: a body reported", ielen, detail);
					free(out);
					continue;
				}
				body = fr_len - 2;
				CHECK(out[0] == 1 && out[1] == body && body <= 255 - 3 - 26 - 2,
				      "BSS of %u bytes, detail %u: a body of %u bytes, its length written %u",
				      ielen, detail, body, out[1]);
				ies = ielen > 4 ? ielen - 4 : 0;
				if (detail == 2) {
					u32 fixed = ies < _FIXED_IE_LENGTH_ ? ies : _FIXED_IE_LENGTH_;

					/* the frame's own bytes, from its start, and whole elements behind its fixed fields */
					CHECK(body <= ies && !memcmp(out + 2, bss->IEs, body) && body >= fixed,
					      "BSS of %u bytes, detail 2: a body of %u bytes is not the frame's", ielen, body);
					for (pos = fixed; pos < body; pos += 2 + out[2 + pos + 1])
						CHECK(pos + 2 <= body && pos + 2 + out[2 + pos + 1] <= body,
						      "BSS of %u bytes, detail 2: a cut element at %u", ielen, pos);
					/* the next element would not have fit */
					if (pos < ies && pos + 2 <= ies && pos + 2 + bss->IEs[pos + 1] <= ies)
						CHECK(body + 2 + bss->IEs[pos + 1] > 255 - 3 - 26 - 2,
						      "BSS of %u bytes, detail 2: an element left out that fits", ielen);
				} else {
					CHECK(!memcmp(out + 2, bss->IEs, _FIXED_IE_LENGTH_ < ielen ? _FIXED_IE_LENGTH_ : ielen),
					      "BSS of %u bytes, detail 1: the fixed fields are not the frame's", ielen);
					for (pos = _FIXED_IE_LENGTH_; pos < body; pos += 2 + out[2 + pos + 1])
						CHECK(pos + 2 <= body && pos + 2 + out[2 + pos + 1] <= body,
						      "BSS of %u bytes, detail 1: a cut element at %u", ielen, pos);
				}
				free(out);
			}
	free(net);
	free(prm);
}

/* all tests, or the one named: en_cap, meas_req, bcn_req_fields, nb_rep, bcn_detail */
int main(int argc, char **argv)
{
	static const struct {
		const char *name;
		void (*fn)(void);
	} tests[] = {
		{ "en_cap", test_en_cap },
		{ "meas_req", test_meas_req },
		{ "bcn_req_fields", test_bcn_req_fields },
		{ "nb_rep", test_nb_rep },
		{ "bcn_detail", test_bcn_detail },
	};
	unsigned int i, ran = 0;

	for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++)
		if (argc < 2 || !strcmp(argv[1], tests[i].name)) {
			tests[i].fn();
			ran++;
		}
	if (!ran) {
		fprintf(stderr, "no test named %s\n", argv[1]);
		return 2;
	}
	printf("rm-rx-test: %d checks passed\n", checks);
	return 0;
}
