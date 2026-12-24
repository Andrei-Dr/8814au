// SPDX-License-Identifier: GPL-2.0
/*
 * The sleep queues of an access point, run on the driver's own code (see the
 * Makefile). What must stay as it is: frames parked for a station in power
 * save leave in the order they came, on wake, one per PS-Poll, and the
 * delivery-enabled ones on a trigger frame, and the TIM bit says whether
 * frames wait. What bounds them: one station's queue holds half the pool at
 * most and gives its oldest frame back for a new one; all queues together
 * leave a quarter of the pool to the stations that are awake.
 */
#include "shim.h"

/* the numbers of the bound, written out: the test does not take them from the code it tests */
#define T_STA_MAX 128
#define T_RESERVE 64
#define T_ALL_MAX (NR_XMITFRAME - T_RESERVE)

static _adapter ad;
static struct sta_info *stas;	/* NUM_STA entries; entry 0 is the group's */
static struct xmit_frame frames[NR_XMITFRAME];
static u8 frame_free[NR_XMITFRAME];
static int pkts_freed, beacons, bmc_cmds, nulls, seq_no, held;
/* what went out, in order: F a parked frame, N a null, Q a QoS null, R an owed SA Query request (rtw_sa_query_release()) */
static char tx_log[64];
static unsigned int tx_logged;
static int released_awake;
/*
 * The module's record of a request owed to a station (rtw_sa_query_owed()),
 * per entry, in the cases that model it (owe_model); release_fails: the
 * release finds no frame to send it in, and the request stays owed.
 */
static int owe_model, release_fails;
static u8 owes[NUM_STA];

static void tx_log_add(char what)
{
	if (tx_logged < sizeof(tx_log) - 1)
		tx_log[tx_logged++] = what;
}
static struct {
	int seq;
	u8 mdata, eosp, triggered;
} sent[2 * NR_XMITFRAME];
static int nsent;
static int checks, fails;

#define CHECK(c, ...) do { \
	checks++; \
	if (!(c)) { \
		fails++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

struct sta_info *rtw_get_stainfo(struct sta_priv *stapriv, const u8 *addr)
{
	int i;

	if (IS_MCAST(addr))
		return stapriv->bcmc_entry;
	for (i = 1; i < NUM_STA; i++)
		if (stas[i].cmn.aid && !memcmp(stas[i].cmn.mac_addr, addr, ETH_ALEN))
			return &stas[i];
	return NULL;
}

struct sta_info *rtw_get_bcmc_stainfo(_adapter *padapter)
{
	return padapter->stapriv.bcmc_entry;
}

struct tx_servq *rtw_get_sta_pending(_adapter *padapter, struct sta_info *psta, sint up, u8 *ac)
{
	(void)padapter;
	switch (up) {
	case 1:
	case 2:
		*ac = 3;
		return &psta->sta_xmitpriv.bk_q;
	case 4:
	case 5:
		*ac = 1;
		return &psta->sta_xmitpriv.vi_q;
	case 6:
	case 7:
		*ac = 0;
		return &psta->sta_xmitpriv.vo_q;
	default:
		*ac = 2;
		return &psta->sta_xmitpriv.be_q;
	}
}

int rtw_free_xmitframe(struct xmit_priv *pxmitpriv, struct xmit_frame *f)
{
	if (!f)
		return _SUCCESS;
	CHECK(!frame_free[f - frames], "frame %d given back twice", f->seq);
	if (f->pkt) {
		free(f->pkt);
		f->pkt = NULL;
		pkts_freed++;
	}
	rtw_list_delete(&f->list);
	rtw_list_insert_tail(&f->list, get_list_head(&pxmitpriv->free_xmit_queue));
	pxmitpriv->free_xmitframe_cnt++;
	frame_free[f - frames] = 1;
	memset(&f->attrib, 0xa5, sizeof(f->attrib));	/* another sender's from here on: nothing may read it */
	return _SUCCESS;
}

/* the bus code takes the frame: logged, then sent (back to the pool) */
int rtw_hal_xmitframe_enqueue(_adapter *padapter, struct xmit_frame *f)
{
	if (nsent >= (int)(sizeof(sent) / sizeof(sent[0])))
		exit(2);
	sent[nsent].seq = f->seq;
	sent[nsent].mdata = f->attrib.mdata;
	sent[nsent].eosp = f->attrib.eosp;
	sent[nsent].triggered = f->attrib.triggered;
	nsent++;
	tx_log_add('F');
	rtw_free_xmitframe(&padapter->xmitpriv, f);
	return _TRUE;
}

bool xmitframe_hiq_filter(struct xmit_frame *xmitframe)
{
	(void)xmitframe;
	return _FALSE;
}

void _update_beacon(_adapter *padapter, u8 ie_id, u8 *oui, u8 tx, u8 flags, const char *tag)
{
	(void)padapter; (void)ie_id; (void)oui; (void)tx; (void)flags; (void)tag;
	beacons++;
}

void update_beacon(_adapter *padapter, u8 ie_id, u8 *oui, u8 tx, u8 flags)
{
	_update_beacon(padapter, ie_id, oui, tx, flags, "");
}

u8 chk_bmc_sleepq_cmd(_adapter *padapter)
{
	(void)padapter;
	bmc_cmds++;
	return _SUCCESS;
}

int issue_nulldata(_adapter *padapter, unsigned char *da, unsigned int power_mode, int try_cnt, int wait_ms)
{
	(void)padapter; (void)da; (void)power_mode; (void)try_cnt; (void)wait_ms;
	nulls++;
	tx_log_add('N');
	return _SUCCESS;
}

int issue_qos_nulldata(_adapter *padapter, unsigned char *da, u16 tid, u8 ps, int try_cnt, int wait_ms)
{
	(void)padapter; (void)da; (void)tid; (void)ps; (void)try_cnt; (void)wait_ms;
	tx_log_add('Q');
	return _SUCCESS;
}

/* the module's release sends an owed request now; here it is logged, with whether the station was awake then */
int rtw_sa_query_release(_adapter *padapter, struct sta_info *psta)
{
	(void)padapter;
	if (owe_model) {
		if (!owes[psta - stas] || release_fails)
			return 0;
		owes[psta - stas] = 0;
	}
	tx_log_add('R');
	released_awake = !(psta->state & WIFI_SLEEP_STATE);
	return 1;
}

/* the module's look at its record: a request owed to the station */
int rtw_sa_query_owes(struct sta_info *psta)
{
	return owe_model && owes[psta - stas];
}

/* while a scan has the radio away from the operating channel */
static bool radio_away;
bool rtw_radio_on_oper_ch(_adapter *adapter)
{
	(void)adapter;
	return radio_away ? _FALSE : _TRUE;
}

#include "xmit_extract.h"
#include "ps_extract.h"

/* the PS-Poll branch of validate_recv_ctrl_frame(), with the names it uses there */
static sint pspoll_branch(_adapter *padapter, struct sta_info *psta, u8 *pframe)
{
	struct sta_priv *pstapriv = &padapter->stapriv;

#include "pspoll_extract.h"
	return _SUCCESS;
}

static void init_servq(struct tx_servq *q)
{
	_rtw_init_listhead(&q->tx_pending);
	_rtw_init_listhead(&q->sta_pending.queue);
}

static void reset(void)
{
	int i;

	free(stas);
	for (i = 0; i < NR_XMITFRAME; i++) {
		free(frames[i].pkt);
		frames[i].pkt = NULL;
	}
	memset(&ad, 0, sizeof(ad));
	stas = calloc(NUM_STA, sizeof(*stas));
	if (!stas)
		exit(2);
	ad.stapriv.pstainfo_buf = (u8 *)stas;
	ad.stapriv.expire_to = 3;
	for (i = 0; i < NUM_STA; i++) {
		_rtw_init_listhead(&stas[i].sleep_q.queue);
		init_servq(&stas[i].sta_xmitpriv.be_q);
		init_servq(&stas[i].sta_xmitpriv.bk_q);
		init_servq(&stas[i].sta_xmitpriv.vi_q);
		init_servq(&stas[i].sta_xmitpriv.vo_q);
	}
	memset(stas[0].cmn.mac_addr, 0xff, ETH_ALEN);
	stas[0].state = _FW_LINKED;
	ad.stapriv.bcmc_entry = &stas[0];
	_rtw_init_listhead(&ad.xmitpriv.free_xmit_queue.queue);
	for (i = 0; i < NR_XMITFRAME; i++) {
		_rtw_init_listhead(&frames[i].list);
		rtw_list_insert_tail(&frames[i].list, get_list_head(&ad.xmitpriv.free_xmit_queue));
		frame_free[i] = 1;
	}
	ad.xmitpriv.free_xmitframe_cnt = NR_XMITFRAME;
	pkts_freed = beacons = bmc_cmds = nulls = seq_no = held = nsent = 0;
	memset(tx_log, 0, sizeof(tx_log));
	tx_logged = 0;
	released_awake = 0;
	owe_model = release_fails = 0;
	memset(owes, 0, sizeof(owes));
}

/* an associated station; uapsd: its delivery-enabled categories (bit 0 vo, 1 vi, 2 bk, 3 be) */
static struct sta_info *station(int id, u8 uapsd)
{
	struct sta_info *s = &stas[id];

	s->cmn.aid = id;
	s->cmn.mac_addr[0] = 2;
	s->cmn.mac_addr[5] = id;
	s->state = _FW_LINKED;
	s->uapsd_vo = uapsd & 1 ? BIT(0) | BIT(1) : 0;
	s->uapsd_vi = uapsd & 2 ? BIT(0) | BIT(1) : 0;
	s->uapsd_bk = uapsd & 4 ? BIT(0) | BIT(1) : 0;
	s->uapsd_be = uapsd & 8 ? BIT(0) | BIT(1) : 0;
	s->has_legacy_ac = uapsd != 0xf;
	return s;
}

static struct xmit_frame *new_frame(struct sta_info *s, u8 prio)
{
	struct xmit_priv *xp = &ad.xmitpriv;
	_list *head = get_list_head(&xp->free_xmit_queue);
	struct xmit_frame *f;

	if (rtw_end_of_queue_search(head, get_next(head)))
		return NULL;
	f = LIST_CONTAINOR(get_next(head), struct xmit_frame, list);
	rtw_list_delete(&f->list);
	xp->free_xmitframe_cnt--;
	frame_free[f - frames] = 0;
	memset(&f->attrib, 0, sizeof(f->attrib));
	memcpy(f->attrib.ra, s->cmn.mac_addr, ETH_ALEN);
	f->attrib.psta = s;
	f->attrib.priority = prio;
	f->pkt = malloc(1);
	f->seq = ++seq_no;
	return f;
}

/* a data frame of the stack for s, as rtw_xmit_posthandle() hands it on; _TRUE: taken by the sleep-queue code */
static sint tx(struct sta_info *s, u8 prio)
{
	struct xmit_frame *f = new_frame(s, prio);
	_irqL irqL = 0;
	sint ret;

	CHECK(f, "the pool is empty");
	if (!f)
		return _FALSE;
	_enter_critical_bh(&ad.xmitpriv.lock, &irqL);
	ret = xmitframe_enqueue_for_sleeping_sta(&ad, f);
	_exit_critical_bh(&ad.xmitpriv.lock, &irqL);
	if (ret != _TRUE) {
		CHECK(!frame_free[f - frames] && f->pkt, "frame %d not taken, but given back", f->seq);
		rtw_hal_xmitframe_enqueue(&ad, f);	/* sent at once */
	}
	return ret;
}

static void pspoll(struct sta_info *s)
{
	u8 frame[16] = { 0 };

	frame[2] = s->cmn.aid & 0xff;
	frame[3] = s->cmn.aid >> 8;
	pspoll_branch(&ad, s, frame);
}

static unsigned int list_len(_queue *q)
{
	unsigned int n = 0;
	_list *l;

	for (l = get_next(get_list_head(q)); l != get_list_head(q); l = get_next(l))
		n++;
	return n;
}

static bool tim(struct sta_info *s)
{
	return rtw_tim_map_is_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
}

static bool dozing(struct sta_info *s)
{
	return rtw_tim_map_is_set(&ad, ad.stapriv.sta_dz_bitmap, s->cmn.aid);
}

/* what holds at every step of every case */
static void invariant(const char *when)
{
	unsigned int parked = 0, group, i;

	for (i = 1; i < NUM_STA; i++) {
		CHECK(stas[i].sleepq_len == list_len(&stas[i].sleep_q), "%s: station %u counts %u parked, its queue holds %u",
		      when, i, stas[i].sleepq_len, list_len(&stas[i].sleep_q));
		CHECK(stas[i].sleepq_len <= T_STA_MAX, "%s: station %u holds %u frames, over the bound", when, i, stas[i].sleepq_len);
		parked += stas[i].sleepq_len;
	}
	group = list_len(&stas[0].sleep_q);
	CHECK(parked <= T_ALL_MAX, "%s: %u frames parked for stations, into the reserve", when, parked);
	CHECK(list_len(&ad.xmitpriv.free_xmit_queue) == ad.xmitpriv.free_xmitframe_cnt, "%s: the free count %u is not the free list",
	      when, ad.xmitpriv.free_xmitframe_cnt);
	CHECK(NR_XMITFRAME - ad.xmitpriv.free_xmitframe_cnt == parked + group + (unsigned int)held,
	      "%s: %u frames out of the pool, %u parked + %u group + %d held: a frame leaked", when,
	      NR_XMITFRAME - ad.xmitpriv.free_xmitframe_cnt, parked, group, held);
	CHECK(ad.xmitpriv.lock == 0, "%s: the xmit lock is held", when);
	for (i = 0; i < NUM_STA; i++)
		CHECK(stas[i].sleep_q.lock == 0, "%s: the queue lock of %u is held", when, i);
}

/* the frames first..last were handed to the bus code since nsent was cleared, in order, each but the last with "more data" */
static void sent_in_order(const char *what, int first, int last)
{
	int i;

	CHECK(nsent == last - first + 1, "%s: %d frames sent, not %d", what, nsent, last - first + 1);
	for (i = 0; i < nsent && i <= last - first; i++) {
		CHECK(sent[i].seq == first + i, "%s: frame %d sent at place %d, not frame %d", what, sent[i].seq, i, first + i);
		CHECK(sent[i].mdata == (i < last - first), "%s: frame %d sent with more-data %d", what, sent[i].seq, sent[i].mdata);
		CHECK(sent[i].triggered == 1, "%s: frame %d not marked as released", what, sent[i].seq);
	}
}

static void keep_wake(void)
{
	struct sta_info *s;
	int i;

	reset();
	s = station(1, 0);
	CHECK(tx(s, 0) == _FALSE && nsent == 1, "a frame for a station that is awake was parked");
	nsent = 0;
	stop_sta_xmit(&ad, s);
	CHECK((s->state & WIFI_SLEEP_STATE) && dozing(s) && !tim(s), "asleep, nothing parked: state %x", s->state);
	for (i = 0; i < 5; i++) {
		CHECK(tx(s, 0) == _TRUE, "frame %d for a sleeper not parked", i);
		CHECK(tim(s) && beacons == 1, "parked %d: TIM bit %d, %d beacon updates", i + 1, tim(s), beacons);
		invariant("park");
	}
	CHECK(s->sleepq_len == 5 && nsent == 0 && s->sleepq_ac_len == 0, "5 parked: %u, %d sent", s->sleepq_len, nsent);
	wakeup_sta_to_xmit(&ad, s);
	sent_in_order("wake", 2, 6);
	CHECK(!tim(s) && !dozing(s) && !(s->state & WIFI_SLEEP_STATE) && beacons == 2, "after wake: TIM %d, state %x, %d beacon updates",
	      tim(s), s->state, beacons);
	CHECK(ad.xmitpriv.free_xmitframe_cnt == NR_XMITFRAME && pkts_freed == 6 && ad.xmitpriv.tx_drop == 0, "after wake: %u free, %llu dropped",
	      ad.xmitpriv.free_xmitframe_cnt, ad.xmitpriv.tx_drop);
	invariant("wake");
}

static void keep_pspoll(void)
{
	struct sta_info *s;
	int i;

	reset();
	s = station(2, 0);
	stop_sta_xmit(&ad, s);
	for (i = 0; i < 3; i++)
		tx(s, 0);
	for (i = 0; i < 3; i++) {
		nsent = 0;
		pspoll(s);
		CHECK(nsent == 1 && sent[0].seq == i + 1 && sent[0].mdata == (i < 2), "poll %d: %d sent, frame %d, more-data %d",
		      i, nsent, sent[0].seq, sent[0].mdata);
		CHECK(tim(s) == (i < 2) && s->sleepq_len == (unsigned int)(2 - i), "poll %d: TIM %d with %u parked", i, tim(s), s->sleepq_len);
		invariant("poll");
	}
	CHECK(dozing(s) && (s->state & WIFI_SLEEP_STATE), "a poll woke the station");
	CHECK(ad.xmitpriv.free_xmitframe_cnt == NR_XMITFRAME && ad.xmitpriv.tx_drop == 0, "after the polls: %u free", ad.xmitpriv.free_xmitframe_cnt);
}

/*
 * A PS-Poll of a station with nothing parked whose TIM bit is still on is
 * answered with a null frame without more data, on the operating channel
 * only: one taken while a scan has the radio away gets none (the station
 * polls again or reads the next beacon's TIM). The TIM bit goes either way.
 */
static void pspoll_away(void)
{
	struct sta_info *s;

	reset();
	s = station(3, 0);
	stop_sta_xmit(&ad, s);
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	radio_away = 1;
	pspoll(s);
	radio_away = 0;
	CHECK(nulls == 0 && nsent == 0 && !tim(s), "away: %d null frames, %d sent, TIM %d", nulls, nsent, tim(s));
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	pspoll(s);
	CHECK(nulls == 1 && nsent == 0 && !tim(s), "on the channel: %d null frames, %d sent, TIM %d", nulls, nsent, tim(s));
	invariant("poll away");
}

static void keep_trigger(void)
{
	struct sta_info *s;

	reset();
	s = station(3, 0xf);		/* every category delivery-enabled */
	stop_sta_xmit(&ad, s);
	tx(s, 6);
	tx(s, 0);
	tx(s, 5);
	CHECK(s->sleepq_len == 3 && s->sleepq_ac_len == 3 && tim(s), "3 parked: %u, %u delivery-enabled, TIM %d", s->sleepq_len, s->sleepq_ac_len, tim(s));
	xmit_delivery_enabled_frames(&ad, s);
	CHECK(nsent == 3 && sent[0].seq == 1 && sent[1].seq == 2 && sent[2].seq == 3, "trigger: %d sent, first %d", nsent, sent[0].seq);
	CHECK(sent[0].eosp == 0 && sent[1].eosp == 0 && sent[2].eosp == 1 && sent[2].mdata == 0, "trigger: end of the service period not on the last frame");
	CHECK(!tim(s) && s->sleepq_len == 0 && s->sleepq_ac_len == 0 && dozing(s), "after the trigger: TIM %d, %u parked", tim(s), s->sleepq_len);
	invariant("trigger");

	reset();
	s = station(4, 1);		/* voice delivery-enabled, the rest by PS-Poll */
	stop_sta_xmit(&ad, s);
	tx(s, 6);
	tx(s, 0);
	tx(s, 7);
	CHECK(s->sleepq_len == 3 && s->sleepq_ac_len == 2 && tim(s), "mixed: %u parked, %u delivery-enabled, TIM %d", s->sleepq_len, s->sleepq_ac_len, tim(s));
	xmit_delivery_enabled_frames(&ad, s);
	CHECK(nsent == 2 && sent[0].seq == 1 && sent[1].seq == 3 && sent[1].eosp == 1, "mixed trigger: %d sent (%d, %d)", nsent, sent[0].seq, sent[1].seq);
	CHECK(tim(s) && s->sleepq_len == 1 && s->sleepq_ac_len == 0, "mixed: TIM %d with %u parked", tim(s), s->sleepq_len);
	invariant("mixed trigger");
}

/* n frames of one priority wait in the station's pending queue, as they do while it is awake */
static void pend(struct sta_info *s, int n, u8 prio)
{
	while (n--) {
		struct xmit_frame *f = new_frame(s, prio);
		struct tx_servq *q;
		u8 ac;

		if (!f)
			exit(2);
		q = rtw_get_sta_pending(&ad, s, prio, &ac);
		rtw_list_insert_tail(&f->list, get_list_head(&q->sta_pending));
		q->qcnt++;
		ad.xmitpriv.hwxmits[ac].accnt++;
	}
}

static void keep_pending(void)
{
	struct sta_info *s;

	reset();
	s = station(5, 0);
	pend(s, 3, 0);
	stop_sta_xmit(&ad, s);
	CHECK(s->sleepq_len == 3 && s->sta_xmitpriv.be_q.qcnt == 0 && ad.xmitpriv.hwxmits[2].accnt == 0 && tim(s),
	      "going to sleep with 3 pending: %u parked, %d pending", s->sleepq_len, s->sta_xmitpriv.be_q.qcnt);
	invariant("sleep with pending");
	wakeup_sta_to_xmit(&ad, s);
	sent_in_order("wake after pending", 1, 3);
}

static void bound_station(u8 uapsd)
{
	struct sta_info *s;
	int i;

	reset();
	s = station(6, uapsd);
	stop_sta_xmit(&ad, s);
	for (i = 0; i < T_STA_MAX; i++)
		tx(s, uapsd == 1 && i == 0 ? 0 : 6);	/* voice alone delivery-enabled: the oldest frame is the one legacy frame */
	CHECK(s->sleepq_len == T_STA_MAX && ad.xmitpriv.tx_drop == 0 && pkts_freed == 0, "at the bound: %u parked, %llu dropped", s->sleepq_len,
	      ad.xmitpriv.tx_drop);
	invariant("at the bound");
	for (i = 0; i < 10; i++) {
		CHECK(tx(s, 6) == _TRUE, "frame over the bound not taken");
		invariant("over the bound");
	}
	CHECK(s->sleepq_len == T_STA_MAX && ad.xmitpriv.free_xmitframe_cnt == NR_XMITFRAME - T_STA_MAX && pkts_freed == 10,
	      "10 over the bound: %u parked, %u free, %d packets freed", s->sleepq_len, ad.xmitpriv.free_xmitframe_cnt, pkts_freed);
	CHECK(ad.xmitpriv.tx_drop == 10, "10 over the bound: %llu counted as dropped", ad.xmitpriv.tx_drop);
	CHECK(s->sleepq_ac_len == (uapsd ? T_STA_MAX : 0) && tim(s), "over the bound: %u delivery-enabled counted, TIM %d", s->sleepq_ac_len, tim(s));
	wakeup_sta_to_xmit(&ad, s);
	sent_in_order("wake after the bound", 11, T_STA_MAX + 10);	/* the oldest ten gave way */
	CHECK(!tim(s) && s->sleepq_ac_len == 0 && ad.xmitpriv.free_xmitframe_cnt == NR_XMITFRAME, "after the bound and wake: %u free",
	      ad.xmitpriv.free_xmitframe_cnt);
	invariant("wake after the bound");
}

static void bound_pending(void)
{
	struct sta_info *s;

	reset();
	s = station(7, 0);
	pend(s, 200, 0);
	stop_sta_xmit(&ad, s);
	CHECK(s->sleepq_len == T_STA_MAX && s->sta_xmitpriv.be_q.qcnt == 0 && ad.xmitpriv.hwxmits[2].accnt == 0,
	      "going to sleep with 200 pending: %u parked, %d pending", s->sleepq_len, s->sta_xmitpriv.be_q.qcnt);
	CHECK(ad.xmitpriv.free_xmitframe_cnt == NR_XMITFRAME - T_STA_MAX && pkts_freed == 200 - T_STA_MAX, "200 pending: %u free",
	      ad.xmitpriv.free_xmitframe_cnt);
	invariant("sleep with 200 pending");
	wakeup_sta_to_xmit(&ad, s);
	sent_in_order("wake after 200 pending", 200 - T_STA_MAX + 1, 200);
}

static void reserve(void)
{
	struct sta_info *a, *b, *c, *awake;
	int i;

	reset();
	a = station(8, 0);
	b = station(9, 0);
	c = station(10, 0);
	awake = station(11, 0);
	stop_sta_xmit(&ad, a);
	stop_sta_xmit(&ad, b);
	stop_sta_xmit(&ad, c);
	for (i = 0; i < T_STA_MAX; i++)
		tx(a, 0);
	for (i = 0; i < T_ALL_MAX - T_STA_MAX; i++)
		tx(b, 0);
	CHECK(a->sleepq_len + b->sleepq_len == T_ALL_MAX && ad.xmitpriv.tx_drop == 0 && ad.xmitpriv.free_xmitframe_cnt == T_RESERVE,
	      "up to the reserve: %u + %u parked, %llu dropped", a->sleepq_len, b->sleepq_len, ad.xmitpriv.tx_drop);
	invariant("up to the reserve");

	/* a station with frames parked: the new one takes the place of its oldest */
	CHECK(tx(b, 0) == _TRUE && b->sleepq_len == T_ALL_MAX - T_STA_MAX && ad.xmitpriv.free_xmitframe_cnt == T_RESERVE && ad.xmitpriv.tx_drop == 1,
	      "at the reserve, frames parked: %u parked, %u free", b->sleepq_len, ad.xmitpriv.free_xmitframe_cnt);
	invariant("at the reserve, own oldest");
	/* a station with none: the frame is dropped, nothing announced */
	nsent = 0;
	CHECK(tx(c, 0) == _TRUE && c->sleepq_len == 0 && !tim(c) && nsent == 0 && ad.xmitpriv.free_xmitframe_cnt == T_RESERVE && ad.xmitpriv.tx_drop == 2,
	      "at the reserve, none parked: %u parked, TIM %d, %d sent, %u free", c->sleepq_len, tim(c), nsent, ad.xmitpriv.free_xmitframe_cnt);
	invariant("at the reserve, none parked");
	/* a station that is awake: its frame is not the sleep queues' to drop */
	CHECK(tx(awake, 0) == _FALSE && nsent == 1 && ad.xmitpriv.tx_drop == 2, "at the reserve, awake: %d sent, %llu dropped", nsent, ad.xmitpriv.tx_drop);
	invariant("at the reserve, awake");
	/* the reserve is there for it: the frames of the awake station fit */
	for (i = 0; i < T_RESERVE; i++)
		CHECK(new_frame(awake, 0), "no frame %d of the reserve for the station that is awake", i);
	held = T_RESERVE;
	invariant("the reserve taken by the awake station");

	/* room again once a sleeper is served */
	wakeup_sta_to_xmit(&ad, b);
	CHECK(tx(c, 0) == _TRUE && c->sleepq_len == 1 && tim(c), "room again: %u parked, TIM %d", c->sleepq_len, tim(c));
	invariant("room again");
}

/* a station goes to sleep with frames pending while the sleep queues are full: they go back to the pool, off the counts of their own category */
static void reserve_pending(void)
{
	struct sta_info *a, *b, *c;
	int i;

	reset();
	a = station(15, 0);
	b = station(16, 0);
	c = station(17, 0);
	stop_sta_xmit(&ad, a);
	stop_sta_xmit(&ad, b);
	for (i = 0; i < T_STA_MAX; i++)
		tx(a, 0);
	for (i = 0; i < T_ALL_MAX - T_STA_MAX; i++)
		tx(b, 0);
	pend(c, 3, 6);
	stop_sta_xmit(&ad, c);
	CHECK(c->sleepq_len == 0 && !tim(c) && ad.xmitpriv.tx_drop == 3 && ad.xmitpriv.free_xmitframe_cnt == T_RESERVE,
	      "asleep with 3 pending, queues full: %u parked, %llu dropped, %u free", c->sleepq_len, ad.xmitpriv.tx_drop,
	      ad.xmitpriv.free_xmitframe_cnt);
	CHECK(c->sta_xmitpriv.vo_q.qcnt == 0 && ad.xmitpriv.hwxmits[0].accnt == 0 && c->sta_xmitpriv.be_q.qcnt == 0 &&
	      ad.xmitpriv.hwxmits[2].accnt == 0,
	      "asleep with 3 voice frames pending, queues full: pending counts voice %d/%d, best effort %d/%d", c->sta_xmitpriv.vo_q.qcnt,
	      ad.xmitpriv.hwxmits[0].accnt, c->sta_xmitpriv.be_q.qcnt, ad.xmitpriv.hwxmits[2].accnt);
	invariant("asleep with pending, queues full");
}

/* the station's delivery flags changed between the park and the drop: the count of delivery-enabled frames does not wrap */
static void flags_changed(void)
{
	struct sta_info *s;
	int i;

	reset();
	s = station(18, 0);
	stop_sta_xmit(&ad, s);
	for (i = 0; i < T_STA_MAX; i++)
		tx(s, 6);
	CHECK(s->sleepq_len == T_STA_MAX && s->sleepq_ac_len == 0, "parked as legacy: %u parked, %u counted delivery-enabled", s->sleepq_len,
	      s->sleepq_ac_len);
	s->uapsd_vo = BIT(0) | BIT(1);	/* voice delivery-enabled from here on, as a new association request can say */
	CHECK(tx(s, 0) == _TRUE, "flags changed: frame over the bound not taken");
	CHECK(s->sleepq_len == T_STA_MAX && s->sleepq_ac_len == 0 && ad.xmitpriv.tx_drop == 1,
	      "flags changed, the oldest voice frame gave way: %u parked, %u counted delivery-enabled, %llu dropped", s->sleepq_len,
	      s->sleepq_ac_len, ad.xmitpriv.tx_drop);
	invariant("flags changed");
}

/* the pool is low because of traffic to stations that are awake: a station in power save parks as ever */
static void busy_pool(void)
{
	struct sta_info *s, *awake;
	int i;

	reset();
	s = station(12, 0);
	awake = station(13, 0);
	stop_sta_xmit(&ad, s);
	for (i = 0; i < NR_XMITFRAME - 6; i++)
		if (!new_frame(awake, 0))
			exit(2);
	held = NR_XMITFRAME - 6;
	for (i = 0; i < 5; i++)
		CHECK(tx(s, 0) == _TRUE, "busy pool: frame %d of the sleeper not parked", i);
	CHECK(s->sleepq_len == 5 && ad.xmitpriv.tx_drop == 0 && pkts_freed == 0 && tim(s), "busy pool: %u parked, %llu dropped", s->sleepq_len,
	      ad.xmitpriv.tx_drop);
	invariant("busy pool");
	nsent = 0;
	wakeup_sta_to_xmit(&ad, s);
	sent_in_order("busy pool, wake", NR_XMITFRAME - 6 + 1, NR_XMITFRAME - 6 + 5);
}

/*
 * A sleeper whose entry is retired (the first half of its free ran, under
 * the transmit lock): a frame bound to it before is not parked on the
 * entry, whose queue the second half empties for the last time, and its
 * TIM bit is not set again. The frame is not taken; the caller sends it on
 * (the transmit path refuses it there, rtw_xmit_classifier()).
 */
static void retired_sleeper(void)
{
	struct sta_info *s;

	reset();
	s = station(3, 0);
	stop_sta_xmit(&ad, s);
	s->xmit_retired = 1;
	CHECK(tx(s, 0) == _FALSE, "a frame for a retired sleeper was parked");
	CHECK(s->sleepq_len == 0 && !tim(s) && beacons == 0, "retired sleeper: %u parked, TIM bit %d, %d beacon updates",
	      s->sleepq_len, tim(s), beacons);
	CHECK(tx(&stas[0], 0) == _TRUE, "a group frame not parked beside a retired sleeper");
	invariant("retired sleeper");
}

/* frames to a group address wait on the group's queue and do not count against the stations */
static void group(void)
{
	struct sta_info *s;
	int i;

	reset();
	s = station(14, 0);
	stop_sta_xmit(&ad, s);
	for (i = 0; i < 100; i++)
		CHECK(tx(&stas[0], 0) == _TRUE, "group frame %d not parked", i);
	CHECK(stas[0].sleepq_len == 100 && rtw_tim_map_is_set(&ad, ad.stapriv.tim_bitmap, 0) && beacons == 1 && bmc_cmds == 99,
	      "group: %u parked, %d beacon updates, %d drain requests", stas[0].sleepq_len, beacons, bmc_cmds);
	for (i = 0; i < T_STA_MAX; i++)
		tx(s, 0);
	CHECK(s->sleepq_len == T_STA_MAX && ad.xmitpriv.tx_drop == 0, "group and a station: %u parked, %llu dropped", s->sleepq_len, ad.xmitpriv.tx_drop);
	invariant("group");
}

/* a frame of s with its power-management bit, or a QoS data frame of priority prio as a trigger */
static void rx_pwrbit(struct sta_info *s, int pwrbit)
{
	u8 frame[32] = { 0 };
	union recv_frame rf;

	frame[1] = pwrbit ? 0x10 : 0;
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = frame;
	process_pwrbit_data(&ad, &rf, s);
}

static void rx_trigger(struct sta_info *s, u8 prio)
{
	u8 frame[32] = { 0 };
	union recv_frame rf;

	frame[WLAN_HDR_A3_LEN] = prio;
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = frame;
	process_wmmps_data(&ad, &rf, s);
}

static void log_clear(void)
{
	memset(tx_log, 0, sizeof(tx_log));
	tx_logged = 0;
	nsent = 0;
}

/*
 * An SA Query request owed to a dozing station (rtw_sa_query_release())
 * goes out at the three places the station shows it listens: when it wakes,
 * after the wake; at a trigger of a delivery-enabled category, ahead of the
 * frames or the QoS null that answer it; at a PS-Poll with nothing parked,
 * ahead of the null. Nowhere else: not to a station that stays dozing or is
 * awake, not at a trigger of a category that is not delivery-enabled, and
 * a PS-Poll with frames parked gets its frame.
 */
static void owed_release(void)
{
	struct sta_info *s;

	/* the wake: the parked frames, then the request, to the station awake */
	reset();
	s = station(1, 0);
	stop_sta_xmit(&ad, s);
	tx(s, 0);
	tx(s, 0);
	log_clear();
	rx_pwrbit(s, 0);
	CHECK(!strcmp(tx_log, "FFR") && released_awake, "the wake: sent %s, the station awake %d", tx_log, released_awake);
	invariant("the wake");

	/* the wake with nothing parked: the request alone */
	reset();
	s = station(1, 0);
	stop_sta_xmit(&ad, s);
	log_clear();
	rx_pwrbit(s, 0);
	CHECK(!strcmp(tx_log, "R") && released_awake, "the wake, nothing parked: sent %s", tx_log);

	/* a station that stays dozing, or that is awake: nothing */
	reset();
	s = station(1, 0);
	stop_sta_xmit(&ad, s);
	log_clear();
	rx_pwrbit(s, 1);
	CHECK(tx_logged == 0, "a frame of a dozing station that dozes on: sent %s", tx_log);
	reset();
	s = station(1, 0);
	log_clear();
	rx_pwrbit(s, 0);
	rx_pwrbit(s, 1);
	stop_sta_xmit(&ad, s);
	CHECK(tx_logged == 0, "a frame of an awake station: sent %s", tx_log);

	/* a trigger of a delivery-enabled category: the request, then the frames */
	reset();
	s = station(2, 0xf);
	s->qos_option = 1;
	s->qos_info = 0xf;
	stop_sta_xmit(&ad, s);
	tx(s, 6);
	tx(s, 0);
	log_clear();
	rx_trigger(s, 6);
	CHECK(!strcmp(tx_log, "RFF"), "a trigger with frames parked: sent %s", tx_log);
	invariant("a trigger");

	/* a trigger with nothing parked: the request, then the QoS null */
	log_clear();
	rx_trigger(s, 0);
	CHECK(!strcmp(tx_log, "RQ"), "a trigger with nothing parked: sent %s", tx_log);

	/* a trigger of a category that is not delivery-enabled, or of a station without U-APSD: nothing */
	reset();
	s = station(3, 1);
	s->qos_option = 1;
	s->qos_info = 0x1;
	stop_sta_xmit(&ad, s);
	log_clear();
	rx_trigger(s, 0);
	CHECK(tx_logged == 0, "a frame of a category that is not delivery-enabled: sent %s", tx_log);
	s->qos_info = 0;
	rx_trigger(s, 6);
	CHECK(tx_logged == 0, "a trigger of a station without U-APSD: sent %s", tx_log);

	/* a PS-Poll with nothing parked, the station told in the TIM (rtw_sa_query_owed()): the request, then the null */
	reset();
	s = station(4, 0);
	stop_sta_xmit(&ad, s);
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	pspoll(s);
	CHECK(!strcmp(tx_log, "RN") && !tim(s), "a PS-Poll with nothing parked: sent %s, TIM %d", tx_log, tim(s));

	invariant("polls");
}

/*
 * The TIM bit that tells a dozing station of a request owed to it
 * (rtw_sa_query_owed()) is not cleared while the request is owed. A PS-Poll
 * that takes the last parked frame marks it More Data and keeps the bit,
 * so the station polls again and gets the request; a poll whose request
 * could not go out keeps the bit too. With nothing owed, the poll that
 * empties the queue clears the bit, and its frame has no More Data.
 */
static void owed_tim_pspoll(void)
{
	struct sta_info *s;

	/* the last parked frame, a request owed: the frame with More Data, the bit kept */
	reset();
	owe_model = 1;
	s = station(4, 0);
	stop_sta_xmit(&ad, s);
	tx(s, 0);
	owes[4] = 1;
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	pspoll(s);
	CHECK(!strcmp(tx_log, "F") && nsent == 1 && sent[0].mdata == 1 && tim(s),
	      "the last parked frame, a request owed: sent %s, More Data %d, TIM %d", tx_log, nsent ? sent[0].mdata : -1, tim(s));
	/* the next poll: the request, the null, and the bit cleared */
	log_clear();
	pspoll(s);
	CHECK(!strcmp(tx_log, "RN") && !owes[4] && !tim(s), "the poll behind the last frame: sent %s, TIM %d", tx_log, tim(s));
	invariant("a request owed behind the last frame");

	/* frames still parked behind the one a poll takes: More Data and the bit, owed or not */
	reset();
	owe_model = 1;
	s = station(4, 0);
	stop_sta_xmit(&ad, s);
	tx(s, 0);
	tx(s, 0);
	owes[4] = 1;
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	pspoll(s);
	CHECK(!strcmp(tx_log, "F") && nsent == 1 && sent[0].mdata == 1 && tim(s),
	      "a frame of two, a request owed: sent %s, TIM %d", tx_log, tim(s));

	/* nothing owed: the last frame without More Data, the bit cleared */
	reset();
	owe_model = 1;
	s = station(4, 0);
	stop_sta_xmit(&ad, s);
	tx(s, 0);
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	pspoll(s);
	CHECK(!strcmp(tx_log, "F") && nsent == 1 && sent[0].mdata == 0 && !tim(s),
	      "the last parked frame, nothing owed: sent %s, More Data %d, TIM %d", tx_log, nsent ? sent[0].mdata : -1, tim(s));
	log_clear();
	pspoll(s);
	CHECK(tx_logged == 0, "a poll behind the last frame, nothing owed, the bit clear: sent %s", tx_log);

	/* nothing parked, the request could not go out: the bit kept, the request owed; the next poll takes it */
	reset();
	owe_model = 1;
	s = station(4, 0);
	stop_sta_xmit(&ad, s);
	owes[4] = 1;
	release_fails = 1;
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	pspoll(s);
	CHECK(owes[4] && tim(s), "a poll whose request could not go out: owed %d, TIM %d", owes[4], tim(s));
	release_fails = 0;
	log_clear();
	pspoll(s);
	CHECK(!strcmp(tx_log, "RN") && !owes[4] && !tim(s), "the poll behind it: sent %s, TIM %d", tx_log, tim(s));

	/* nothing parked, nothing owed: the null, the bit cleared */
	reset();
	owe_model = 1;
	s = station(4, 0);
	stop_sta_xmit(&ad, s);
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	pspoll(s);
	CHECK(!strcmp(tx_log, "N") && !tim(s), "a poll with nothing parked or owed: sent %s, TIM %d", tx_log, tim(s));
	invariant("polls with a request owed");
}

/*
 * A trigger of a delivery-enabled category whose request could not go out
 * (rtw_sa_query_release()): the last delivery-enabled frame leaves the TIM
 * bit set while the request is owed, so the next trigger takes it. With
 * nothing owed, that frame clears the bit as before.
 */
static void owed_tim_trigger(void)
{
	struct sta_info *s;

	reset();
	owe_model = 1;
	s = station(2, 0xf);
	s->qos_option = 1;
	s->qos_info = 0xf;
	stop_sta_xmit(&ad, s);
	tx(s, 6);
	owes[2] = 1;
	release_fails = 1;
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	rx_trigger(s, 6);
	CHECK(!strcmp(tx_log, "F") && owes[2] && tim(s), "a trigger whose request could not go out: sent %s, owed %d, TIM %d",
	      tx_log, owes[2], tim(s));
	invariant("a trigger whose request could not go out");
	/* the next trigger: the request, then the QoS null */
	release_fails = 0;
	log_clear();
	rx_trigger(s, 6);
	CHECK(!strcmp(tx_log, "RQ") && !owes[2], "the trigger behind it: sent %s, owed %d", tx_log, owes[2]);

	/* nothing owed: the last delivery-enabled frame clears the bit */
	reset();
	owe_model = 1;
	s = station(2, 0xf);
	s->qos_option = 1;
	s->qos_info = 0xf;
	stop_sta_xmit(&ad, s);
	tx(s, 6);
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	rx_trigger(s, 6);
	CHECK(!strcmp(tx_log, "F") && !tim(s), "a trigger, nothing owed: sent %s, TIM %d", tx_log, tim(s));
	invariant("triggers with a request owed");
}

/*
 * A delivery-enabled trigger with nothing parked for those categories is
 * answered with a QoS null. The TIM bit then told the station of a request
 * owed (rtw_sa_query_owed()), or asked it for a frame to show it is still
 * there (the expire check): once no request is owed (sent, the procedure
 * over, or none ever) and nothing at all is parked, the trigger clears it,
 * or a station whose categories all deliver on a trigger, which never
 * polls, would be told of traffic at every beacon. A request still owed,
 * or a frame parked in a category that is polled for, keeps it.
 */
static void owed_tim_qosnull(void)
{
	struct sta_info *s;

	/* the request goes out with the QoS null: the bit cleared */
	reset();
	owe_model = 1;
	s = station(2, 0xf);
	s->qos_option = 1;
	s->qos_info = 0xf;
	stop_sta_xmit(&ad, s);
	owes[2] = 1;
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	rx_trigger(s, 6);
	CHECK(!strcmp(tx_log, "RQ") && !tim(s), "a trigger with nothing parked, its request sent: sent %s, TIM %d", tx_log, tim(s));
	invariant("a trigger that takes the request");

	/* the request kept by a trigger whose release failed, taken by the next one: the bit cleared then */
	reset();
	owe_model = 1;
	s = station(2, 0xf);
	s->qos_option = 1;
	s->qos_info = 0xf;
	stop_sta_xmit(&ad, s);
	tx(s, 6);
	owes[2] = 1;
	release_fails = 1;
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	rx_trigger(s, 6);
	release_fails = 0;
	log_clear();
	rx_trigger(s, 6);
	CHECK(!strcmp(tx_log, "RQ") && !tim(s), "the trigger that takes a kept request: sent %s, TIM %d", tx_log, tim(s));

	/* the procedure over while the station dozed, or the bit set by the expire check: nothing owed, nothing parked, the bit cleared */
	reset();
	owe_model = 1;
	s = station(2, 0xf);
	s->qos_option = 1;
	s->qos_info = 0xf;
	stop_sta_xmit(&ad, s);
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	rx_trigger(s, 6);
	CHECK(!strcmp(tx_log, "Q") && !tim(s), "a trigger with nothing parked or owed: sent %s, TIM %d", tx_log, tim(s));

	/* the release fails: the request owed, the bit kept */
	reset();
	owe_model = 1;
	s = station(2, 0xf);
	s->qos_option = 1;
	s->qos_info = 0xf;
	stop_sta_xmit(&ad, s);
	owes[2] = 1;
	release_fails = 1;
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	rx_trigger(s, 6);
	CHECK(!strcmp(tx_log, "Q") && owes[2] && tim(s), "a trigger whose request could not go out, nothing parked: sent %s, TIM %d",
	      tx_log, tim(s));

	/* a frame parked in a category that is polled for: the bit kept */
	reset();
	owe_model = 1;
	s = station(2, 0x1);
	s->qos_option = 1;
	s->qos_info = 0x1;
	stop_sta_xmit(&ad, s);
	tx(s, 0);
	rtw_tim_map_set(&ad, ad.stapriv.tim_bitmap, s->cmn.aid);
	log_clear();
	rx_trigger(s, 6);
	CHECK(!strcmp(tx_log, "Q") && tim(s) && s->sleepq_len == 1, "a trigger with a polled-for frame parked: sent %s, TIM %d",
	      tx_log, tim(s));
	invariant("triggers answered with a QoS null");
}

int main(void)
{
	keep_wake();
	keep_pspoll();
	pspoll_away();
	keep_trigger();
	keep_pending();
	bound_station(0);
	bound_station(0xf);
	bound_station(1);
	bound_pending();
	reserve();
	reserve_pending();
	flags_changed();
	busy_pool();
	retired_sleeper();
	group();
	owed_release();
	owed_tim_pspoll();
	owed_tim_trigger();
	owed_tim_qosnull();
	reset();
	free(stas);
	printf("ap-sleepq-test: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
