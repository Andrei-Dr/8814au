// SPDX-License-Identifier: GPL-2.0
/*
 * The reassembly of fragments (recvframe_chk_defrag() and the helpers it
 * calls) and the Michael MIC check (recvframe_chkmic()), cut out of
 * core/rtw_recv.c whole by the Makefile, run on the frames of one station:
 * what each returns, which frames it frees, what waits on the station's
 * defrag queue, and what it counts, under each drop reason.
 *
 *   rxbody_cut_test
 */
#include "t.h"
#include "rtw_rx_body.h"
#include "rtw_rx_defrag.h"
#include "rtw_rx_trust.h"
#include "rtw_memneq.h"
/* none of the options the rows of the drop reasons depend on is set here */
#define RTW_RECV_STAT_OPTIONS_DECIDED
#include CUT_DEFS
#include "cut_shim.h"
#include CUT_FNS

unsigned long t_checks, t_failures;

/* the station the frames come from, the adapter, the clock */
static _adapter ad;
static struct sta_info sta;
static u32 session_last;
static systime now = 1000;
static unsigned long reclaims, mics, reports;
static const u8 peer[ETH_ALEN] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const u8 self[ETH_ALEN] = { 0x02, 0x66, 0x77, 0x88, 0x99, 0xaa };

#define BUF	512	/* each frame's buffer: room for a reassembled MSDU of a few fragments */
#define HDR	24
#define IV	8
#define ICV	8
#define BODY	32

struct tframe {
	union recv_frame f;
	u8 *buf;
	int freed;
};
static struct tframe fr[8];

static void list_init(_list *l)
{
	l->next = l->prev = l;
}

/* the station is associated (a live session) with its pairwise key in place */
static void setup(void)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(fr); i++) {
		free(fr[i].buf);
		memset(&fr[i], 0, sizeof(fr[i]));
	}
	memset(&ad, 0, sizeof(ad));
	memset(&sta, 0, sizeof(sta));
	session_last = 0;
	list_init(&ad.recvpriv.free_recv_queue.queue);
	list_init(&sta.sta_recvpriv.defrag_q.queue);
	memcpy(sta.hwaddr, peer, ETH_ALEN);
	sta.session = rtw_sta_session_issue(&session_last);
	sta.rx_key.installed = 1;
	ad.stapriv.sta = &sta;
	reclaims = mics = reports = 0;
}

/* the station associates again in place: its session moves, its queue is not emptied yet */
static void session_moves(void)
{
	sta.session = rtw_sta_session_issue(&session_last);
}

/*
 * A CCMP data frame of the station, decrypted, trusted, bound to the station's
 * present session: fragment frag of MSDU seq, more fragments to follow when
 * mfrag, packet number pn; its body bytes are 0x10 * frag + seq.
 */
static union recv_frame *frag(int i, u16 seq, u8 frag, u8 mfrag, u64 pn)
{
	struct tframe *t = &fr[i];
	struct recv_frame_hdr *h = &t->f.u.hdr;

	t->buf = calloc(1, BUF);
	if (!t->buf)
		abort();
	t->buf[0] = 0x08;	/* frame control: a data frame */
	memset(t->buf + HDR + IV, 0x10 * frag + seq, BODY);
	h->rx_data = t->buf;
	h->len = HDR + IV + BODY + ICV;
	h->rx_tail = t->buf + h->len;
	h->rx_end = t->buf + BUF;
	memcpy(h->attrib.ta, peer, ETH_ALEN);
	memcpy(h->attrib.ra, self, ETH_ALEN);
	h->attrib.seq_num = seq;
	h->attrib.frag_num = frag;
	h->attrib.mfrag = mfrag;
	h->attrib.hdrlen = HDR;
	h->attrib.iv_len = IV;
	h->attrib.icv_len = ICV;
	h->attrib.privacy = 1;
	h->attrib.encrypt = _AES_;
	h->attrib.bdecrypted = 1;
	h->attrib.pn = pn;
	h->trust = RTW_RX_TRUSTED;
	h->rx_key = &sta.rx_key;
	h->psta = &sta;
	h->sta_session = sta.session;
	return &t->f;
}

static struct tframe *tframe_of(union recv_frame *f)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(fr); i++)
		if (&fr[i].f == f)
			return &fr[i];
	return NULL;
}

/* --- the calls the cut functions make --- */

struct sta_info *rtw_get_stainfo_session(struct sta_priv *pstapriv, const u8 *hwaddr, u32 *session)
{
	if (!pstapriv->sta || memcmp(hwaddr, pstapriv->sta->hwaddr, ETH_ALEN) != 0)
		return NULL;
	*session = READ_ONCE(pstapriv->sta->session);
	return pstapriv->sta;
}

/* a frame goes back once, and never while it still waits on a queue */
void rtw_free_recvframe(union recv_frame *f, _queue *q)
{
	struct tframe *t = tframe_of(f);
	_list *l = &f->u.hdr.list;

	CHECK(t != NULL, "a frame the test did not make is freed");
	if (!t)
		return;
	CHECK(t->freed == 0, "frame %d freed twice", (int)(t - fr));
	CHECK(l->next == NULL || l->next == l, "frame %d freed while it waits on a queue", (int)(t - fr));
	CHECK(q == &ad.recvpriv.free_recv_queue, "frame %d freed to another queue", (int)(t - fr));
	t->freed++;
}

systime rtw_get_current_time(void)
{
	return now;
}

u32 rtw_get_passing_time_ms(systime start)
{
	return (u32)(now - start);
}

static void rtw_rx_defrag_reclaim(_adapter *adapter, int trusted)
{
	reclaims++;
}

/* not Michael: a MIC of the key, the body and the class, enough to tell right from wrong */
void rtw_seccalctkipmic(u8 *key, u8 *header, u8 *data, u32 data_len, u8 *mic_code, u8 pri)
{
	u32 i;

	mics++;
	for (i = 0; i < 8; i++)
		mic_code[i] = key[i] ^ (u8)data_len ^ pri ^ (u8)i ^ (data_len ? data[0] : 0);
}

void rtw_handle_tkip_mic_err(_adapter *padapter, const u8 *ta, u8 bgroup)
{
	reports++;
}

/* --- what the cases read --- */

static u64 dropped(enum rtw_rx_drop_reason why)
{
	return (u64)ad.recvpriv.rx_drop_cnt[why];
}

static u64 dropped_all(void)
{
	u64 n = 0;
	size_t i;

	for (i = 0; i < ARRAY_SIZE(ad.recvpriv.rx_drop_cnt); i++)
		n += (u64)ad.recvpriv.rx_drop_cnt[i];
	return n;
}

static int queued(void)
{
	_queue *q = &sta.sta_recvpriv.defrag_q;
	_list *l;
	int n = 0;

	for (l = q->queue.next; l != &q->queue; l = l->next)
		n++;
	return n;
}

/* every call returns with the queue's lock given back and the count matching the queue */
static void held_nothing(const char *what)
{
	CHECK(sta.sta_recvpriv.defrag_q.lock == 0, "%s: the defrag queue's lock is still held", what);
	CHECK(ad.recvpriv.defrag_parked == queued(), "%s: %d frames counted waiting, %d wait", what,
	      ad.recvpriv.defrag_parked, queued());
}

/*
 * Fragment 0 of an MSDU waits on the queue; then, with the station's
 * session moved (moved) or not, fragment 1 arrives, the next fragment of
 * that MSDU in every other respect: the same transmitter, sequence number,
 * key and protection, the next packet number, within the time limit, as
 * trusted as fragment 0. last: it is the MSDU's last fragment.
 */
static union recv_frame *second_fragment(const char *what, int moved, int last)
{
	union recv_frame *r;

	setup();
	r = recvframe_chk_defrag(&ad, frag(0, 7, 0, 1, 100));
	CHECK(r == NULL && queued() == 1, "%s: the first fragment does not wait on the queue", what);
	held_nothing(what);
	if (moved)
		session_moves();
	now += 5;
	r = recvframe_chk_defrag(&ad, frag(1, 7, 1, !last, 101));
	held_nothing(what);
	CHECK(dropped(RTW_RX_DROP_ASSOC_END) == 0, "%s: the fragment was taken for one of an association that is over", what);
	CHECK(reclaims == 0, "%s: room was made with none needed", what);
	return r;
}

/* the honest half: fragments of one association join, as before */
static void test_cut_join(void)
{
	union recv_frame *r;
	u8 *body;
	int i;

	r = second_fragment("one session, last fragment", 0, 1);
	CHECK(r == &fr[0].f, "one session: fragment 1 does not join fragment 0 (returned %p)", (void *)r);
	CHECK(fr[1].freed == 1 && fr[0].freed == 0, "one session: the join keeps the first fragment and frees the rest");
	CHECK(dropped_all() == 0, "one session: %llu frames counted dropped", (unsigned long long)dropped_all());
	CHECK(r && r->u.hdr.len == HDR + IV + 2 * BODY + ICV, "one session: the MSDU is %u bytes", r ? r->u.hdr.len : 0);
	if (r) {
		body = r->u.hdr.rx_data + HDR + IV;
		for (i = 0; i < 2 * BODY; i++)
			if (body[i] != (i < BODY ? 0x07 : 0x17))
				break;
		CHECK(i == 2 * BODY, "one session: byte %d of the MSDU is not its fragment's", i);
	}

	/* three fragments, and the queue holds two before the last */
	setup();
	CHECK(recvframe_chk_defrag(&ad, frag(0, 9, 0, 1, 200)) == NULL, "three fragments: fragment 0 returned");
	CHECK(recvframe_chk_defrag(&ad, frag(1, 9, 1, 1, 201)) == NULL && queued() == 2,
	      "three fragments: fragment 1 does not wait behind fragment 0");
	r = recvframe_chk_defrag(&ad, frag(2, 9, 2, 0, 202));
	CHECK(r == &fr[0].f && fr[1].freed == 1 && fr[2].freed == 1, "three fragments: they do not join");
	CHECK(dropped_all() == 0, "three fragments: a frame counted dropped");
	held_nothing("three fragments");
}

/*
 * The hostile half: the station's session moved while fragment 0 waited
 * (an association again in place, or a join that keeps the entry and
 * forgets its pairwise key, both of which empty the queue only after the
 * move). A fragment looked up in the new session joins nothing of the old
 * one: what waits is dropped, its MSDU counted lost once, and the fragment
 * is freed. The fragment is a perfect continuation otherwise, so nothing
 * but the session can refuse it.
 */
static void test_cut_session(void)
{
	union recv_frame *r;

	r = second_fragment("session moved, last fragment", 1, 1);
	CHECK(r == NULL, "session moved, last fragment: an MSDU of fragments of two associations is returned");
	CHECK(fr[0].freed == 1 && fr[1].freed == 1, "session moved, last fragment: the fragments are not both freed");
	CHECK(queued() == 0, "session moved, last fragment: %d fragments still wait", queued());
	CHECK(dropped(RTW_RX_DROP_DEFRAG) == 1 && dropped_all() == 1,
	      "session moved, last fragment: the lost MSDU is counted %llu times (%llu in all)",
	      (unsigned long long)dropped(RTW_RX_DROP_DEFRAG), (unsigned long long)dropped_all());

	r = second_fragment("session moved, more to come", 1, 0);
	CHECK(r == NULL, "session moved, more to come: a frame is returned");
	CHECK(queued() == 0, "session moved, more to come: the fragment waits behind the old association's (%d wait)",
	      queued());
	CHECK(fr[0].freed == 1 && fr[1].freed == 1, "session moved, more to come: the fragments are not both freed");
	CHECK(dropped(RTW_RX_DROP_DEFRAG) == 1 && dropped_all() == 1,
	      "session moved, more to come: the lost MSDU is counted %llu times (%llu in all)",
	      (unsigned long long)dropped(RTW_RX_DROP_DEFRAG), (unsigned long long)dropped_all());

	/* the new association's own MSDU still reassembles */
	now += 5;
	CHECK(recvframe_chk_defrag(&ad, frag(2, 8, 0, 1, 300)) == NULL && queued() == 1,
	      "session moved, new MSDU: its first fragment does not wait");
	now += 5;
	r = recvframe_chk_defrag(&ad, frag(3, 8, 1, 0, 301));
	CHECK(r == &fr[2].f && fr[3].freed == 1, "session moved, new MSDU: the new association's fragments do not join");
	CHECK(dropped_all() == 1, "session moved, new MSDU: more frames counted dropped");
	held_nothing("session moved, new MSDU");
}

#define AT_LIMIT	RTW_RX_DEFRAG_TIMEOUT_MS
#define PAST_LIMIT	(RTW_RX_DEFRAG_TIMEOUT_MS + 1)

/* fragments 0 to n - 1 of MSDU 7 wait (frames 0 to n - 1, packet numbers 100 on); ms pass since the first */
static void waits(const char *what, int n, u32 ms)
{
	int i;

	setup();
	for (i = 0; i < n; i++)
		CHECK(recvframe_chk_defrag(&ad, frag(i, 7, (u8)i, 1, 100 + (u64)i)) == NULL && queued() == i + 1,
		      "%s: fragment %d does not wait on the queue", what, i);
	held_nothing(what);
	now += ms;
}

/* the frame with another trust than the peer's own frames get */
static union recv_frame *as(union recv_frame *f, u8 trust)
{
	f->u.hdr.trust = trust;
	return f;
}

/*
 * What a fragment that is not a first one leaves when it meets n fragments
 * of an MSDU past the time limit: none of them waits, each went back once
 * and so did the fragment, the MSDU is counted lost in reassembly once, and
 * the fragment is counted under no reason, as one that finds nothing waiting.
 */
static void expired_gone(const char *what, union recv_frame *r, int n)
{
	int i;

	CHECK(r == NULL, "%s: a frame is returned", what);
	CHECK(queued() == 0, "%s: %d fragments of the MSDU past the limit still wait", what, queued());
	for (i = 0; i <= n; i++)
		CHECK(fr[i].freed == 1, "%s: frame %d was freed %d times", what, i, fr[i].freed);
	CHECK(dropped(RTW_RX_DROP_DEFRAG) == 1 && dropped_all() == 1,
	      "%s: the MSDU past the limit is counted lost in reassembly %llu times, %llu drops in all (replay %llu, plaintext %llu)",
	      what, (unsigned long long)dropped(RTW_RX_DROP_DEFRAG), (unsigned long long)dropped_all(),
	      (unsigned long long)dropped(RTW_RX_DROP_REPLAY), (unsigned long long)dropped(RTW_RX_DROP_PLAINTEXT));
	held_nothing(what);
}

/* at the limit the n fragments wait on, and the fragment is refused for what it is */
static void guarded(const char *what, union recv_frame *r, int n, enum rtw_rx_drop_reason why)
{
	int i;

	CHECK(r == NULL, "%s: a frame is returned", what);
	CHECK(queued() == n, "%s: %d fragments wait, not %d", what, queued(), n);
	for (i = 0; i < n; i++)
		CHECK(fr[i].freed == 0, "%s: waiting frame %d was freed", what, i);
	CHECK(fr[n].freed == 1, "%s: the refused fragment was freed %d times", what, fr[n].freed);
	CHECK(dropped(why) == 1 && dropped_all() == 1, "%s: not counted once under its reason (%llu, %llu in all)", what,
	      (unsigned long long)dropped(why), (unsigned long long)dropped_all());
	held_nothing(what);
}

/*
 * An MSDU waits unfinished and its time limit passes; no fragment can
 * continue it after that (rtw_rx_frag_follows()). The next fragment of the
 * station drops it, whatever that fragment is: one the key does not vouch
 * for, a copy of a fragment that waits, or the MSDU's next fragment come
 * late. Its fragments go back, its loss counts once, and the fragment is
 * judged as with nothing waiting: a first fragment starts an MSDU with its
 * own clock, any other is freed uncounted. At the limit each of them is
 * treated as before.
 */
static void test_cut_expired(void)
{
	union recv_frame *r;

	/* not a fragment of the peer */
	waits("past the limit, unvouched", 1, PAST_LIMIT);
	r = recvframe_chk_defrag(&ad, as(frag(1, 7, 1, 1, 101), RTW_RX_UNVOUCHED));
	expired_gone("past the limit, unvouched", r, 1);
	waits("past the limit, stale", 1, PAST_LIMIT);
	r = recvframe_chk_defrag(&ad, as(frag(1, 7, 1, 1, 101), RTW_RX_STALE));
	expired_gone("past the limit, stale", r, 1);

	/* a copy of a fragment that waits */
	waits("past the limit, copy", 2, PAST_LIMIT);
	r = recvframe_chk_defrag(&ad, frag(2, 7, 1, 1, 101));
	expired_gone("past the limit, copy", r, 2);

	/* the next fragment, late; the station's next MSDU reassembles after it */
	waits("past the limit, next fragment", 1, PAST_LIMIT);
	r = recvframe_chk_defrag(&ad, frag(1, 7, 1, 0, 101));
	expired_gone("past the limit, next fragment", r, 1);
	now += 5;
	CHECK(recvframe_chk_defrag(&ad, frag(2, 8, 0, 1, 300)) == NULL && queued() == 1,
	      "past the limit, new MSDU: its first fragment does not wait");
	now += 5;
	r = recvframe_chk_defrag(&ad, frag(3, 8, 1, 0, 301));
	CHECK(r == &fr[2].f && fr[3].freed == 1 && dropped_all() == 1, "past the limit, new MSDU: its fragments do not join");
	held_nothing("past the limit, new MSDU");

	/*
	 * A first fragment (here a copy of the one that waits) starts an MSDU
	 * in place of the one past the limit, and the limit of the new one
	 * runs from its own arrival.
	 */
	waits("past the limit, first fragment", 1, PAST_LIMIT);
	r = recvframe_chk_defrag(&ad, frag(1, 7, 0, 1, 100));
	CHECK(r == NULL && fr[0].freed == 1 && fr[1].freed == 0 && queued() == 1,
	      "past the limit, first fragment: it does not wait in place of the MSDU past the limit (%d wait)", queued());
	CHECK(dropped(RTW_RX_DROP_DEFRAG) == 1 && dropped_all() == 1,
	      "past the limit, first fragment: the MSDU past the limit is not counted lost once (%llu, %llu in all)",
	      (unsigned long long)dropped(RTW_RX_DROP_DEFRAG), (unsigned long long)dropped_all());
	held_nothing("past the limit, first fragment");
	now += AT_LIMIT;
	r = recvframe_chk_defrag(&ad, frag(2, 7, 1, 0, 101));
	CHECK(r == &fr[1].f && fr[2].freed == 1 && dropped_all() == 1,
	      "past the limit, first fragment: the MSDU it started does not join at its own limit");
	held_nothing("past the limit, first fragment, joined");

	waits("past the limit, unvouched first fragment", 1, PAST_LIMIT);
	r = recvframe_chk_defrag(&ad, as(frag(1, 9, 0, 1, 5), RTW_RX_UNVOUCHED));
	CHECK(r == NULL && fr[0].freed == 1 && fr[1].freed == 0 && queued() == 1,
	      "past the limit, unvouched first fragment: it does not wait in place of the MSDU past the limit");
	CHECK(dropped(RTW_RX_DROP_DEFRAG) == 1 && dropped_all() == 1,
	      "past the limit, unvouched first fragment: the MSDU past the limit is not counted lost once");
	held_nothing("past the limit, unvouched first fragment");

	/* at the limit: as before */
	waits("at the limit, unvouched", 1, AT_LIMIT);
	guarded("at the limit, unvouched", recvframe_chk_defrag(&ad, as(frag(1, 7, 1, 1, 101), RTW_RX_UNVOUCHED)), 1,
		RTW_RX_DROP_PLAINTEXT);
	waits("at the limit, stale", 1, AT_LIMIT);
	guarded("at the limit, stale", recvframe_chk_defrag(&ad, as(frag(1, 7, 1, 1, 101), RTW_RX_STALE)), 1,
		RTW_RX_DROP_REPLAY);
	waits("at the limit, copy", 2, AT_LIMIT);
	guarded("at the limit, copy", recvframe_chk_defrag(&ad, frag(2, 7, 1, 1, 101)), 2, RTW_RX_DROP_REPLAY);
	waits("at the limit, copy of the first fragment", 1, AT_LIMIT);
	guarded("at the limit, copy of the first fragment", recvframe_chk_defrag(&ad, frag(1, 7, 0, 1, 100)), 1,
		RTW_RX_DROP_REPLAY);
	waits("at the limit, next fragment", 1, AT_LIMIT);
	r = recvframe_chk_defrag(&ad, frag(1, 7, 1, 0, 101));
	CHECK(r == &fr[0].f && fr[1].freed == 1 && dropped_all() == 0, "at the limit, next fragment: it does not join");
	held_nothing("at the limit, next fragment");
}

#define TKIP_IV		8
#define TKIP_ICV	4
#define MIC		8

/*
 * A unicast TKIP data frame of the station, decrypted and not fragmented,
 * given trust; its MIC right or wrong under the station's MIC key. Every
 * other input of the MIC verdict is the one under which a wrong MIC is
 * reported toward the countermeasures: the frame's session is the
 * station's, the key is in place and no replacement waits.
 */
static union recv_frame *tkip(int i, u8 trust, int mic_right)
{
	union recv_frame *f = frag(i, 3, 0, 0, 500);
	struct recv_frame_hdr *h = &f->u.hdr;
	u8 *payload = h->rx_data + HDR + TKIP_IV;
	u8 mic[MIC];
	int k;

	h->attrib.encrypt = _TKIP_;
	h->attrib.iv_len = TKIP_IV;
	h->attrib.icv_len = TKIP_ICV;
	memset(payload, 0x5a, BODY);
	h->len = HDR + TKIP_IV + BODY + MIC + TKIP_ICV;
	h->rx_tail = h->rx_data + h->len;
	for (k = 0; k < MIC; k++)
		sta.rx_key.sw_mic[k] = (u8)(0xa0 + k);
	rtw_seccalctkipmic(sta.rx_key.sw_mic, h->rx_data, payload, BODY, mic, 0);
	mics = 0;
	if (!mic_right)
		mic[0] ^= 0xff;
	memcpy(payload + BODY, mic, MIC);
	h->trust = trust;
	return f;
}

/*
 * A TKIP frame whose packet number its key already took (given STALE when
 * its trust was given) is dropped as a replay before its MIC is computed:
 * a copy sent again changed reports no MIC failure toward the
 * countermeasures. The same frame with a packet number ahead has its MIC
 * checked and a wrong one reported, as before.
 */
static void test_cut_mic(void)
{
	union recv_frame *f;
	u32 len;

	setup();
	CHECK(recvframe_chkmic(&ad, tkip(0, RTW_RX_STALE, 0)) == _FAIL, "stale, wrong MIC: the frame is taken");
	CHECK(reports == 0, "stale, wrong MIC: %lu MIC failures reported toward the countermeasures", reports);
	CHECK(mics == 0, "stale, wrong MIC: its MIC is computed");
	CHECK(dropped(RTW_RX_DROP_REPLAY) == 1 && dropped_all() == 1,
	      "stale, wrong MIC: not counted once as a replay (%llu replays, %llu in all)",
	      (unsigned long long)dropped(RTW_RX_DROP_REPLAY), (unsigned long long)dropped_all());

	setup();
	CHECK(recvframe_chkmic(&ad, tkip(0, RTW_RX_STALE, 1)) == _FAIL, "stale, right MIC: the frame is taken");
	CHECK(reports == 0 && mics == 0, "stale, right MIC: its MIC is computed or reported");
	CHECK(dropped(RTW_RX_DROP_REPLAY) == 1 && dropped_all() == 1, "stale, right MIC: not counted once as a replay");

	/* the same frames with a packet number ahead: checked and reported as before */
	setup();
	CHECK(recvframe_chkmic(&ad, tkip(0, RTW_RX_TRUSTED, 0)) == _FAIL, "fresh, wrong MIC: the frame is taken");
	CHECK(mics == 1 && reports == 1, "fresh, wrong MIC: %lu MICs computed, %lu failures reported", mics, reports);
	CHECK(dropped(RTW_RX_SKIP_DECRYPT) == 1 && dropped_all() == 1, "fresh, wrong MIC: not counted once as a MIC failure");

	setup();
	f = tkip(0, RTW_RX_TRUSTED, 1);
	len = f->u.hdr.len;
	CHECK(recvframe_chkmic(&ad, f) == _SUCCESS, "fresh, right MIC: the frame is refused");
	CHECK(mics == 1 && reports == 0, "fresh, right MIC: %lu MICs computed, %lu failures reported", mics, reports);
	CHECK(f->u.hdr.len == len - MIC && dropped_all() == 0, "fresh, right MIC: its MIC is not taken off, or it is counted dropped");

	/* where the RX path checks the MIC: after reassembly, for a frame that is no fragment */
	setup();
	CHECK(recvframe_chk_defrag(&ad, tkip(0, RTW_RX_STALE, 0)) == NULL, "reassembly, stale: the frame goes on");
	CHECK(fr[0].freed == 1 && reports == 0 && mics == 0, "reassembly, stale: not freed, or its MIC computed or reported");
	CHECK(dropped(RTW_RX_DROP_REPLAY) == 1 && dropped_all() == 1, "reassembly, stale: not counted once as a replay");
	held_nothing("reassembly, stale");

	setup();
	CHECK(recvframe_chk_defrag(&ad, tkip(0, RTW_RX_TRUSTED, 0)) == NULL && reports == 1,
	      "reassembly, fresh, wrong MIC: the frame goes on, or no failure is reported");
	CHECK(fr[0].freed == 1, "reassembly, fresh, wrong MIC: the frame is not freed");

	setup();
	f = tkip(0, RTW_RX_TRUSTED, 1);
	CHECK(recvframe_chk_defrag(&ad, f) == f && fr[0].freed == 0 && dropped_all() == 0,
	      "reassembly, fresh, right MIC: the frame does not go on");
}

int main(void)
{
	test_cut_join();
	test_cut_session();
	test_cut_expired();
	test_cut_mic();
	setup();

	printf("%lu checks, %lu failures (the cut functions)\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
