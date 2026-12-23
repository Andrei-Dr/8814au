// SPDX-License-Identifier: GPL-2.0
/*
 * When a received data frame is answered with a deauthentication.
 *
 * A data frame from a peer the interface has no association with is a frame
 * of a class the peer may not send it, and the answer is a deauthentication
 * with reason 7. Four places of the receive path send it. Each must stay
 * silent while a scan has the radio (the answer would go out on the channel
 * the scan dwells on, a listen-only one included) and on an interface with no
 * operating channel (no link, no running AP), and each answers at most once
 * per interval per interface.
 */
#include "shim.h"

static struct { int deauth; u8 da[ETH_ALEN]; u16 reason; } tx;
static unsigned long clock_ms = 5000;
static struct sta_info *lookup_sta;
static int failures;

int issue_deauth(_adapter *padapter, unsigned char *da, unsigned short reason)
{
	(void)padapter;
	tx.deauth++;
	tx.reason = reason;
	memcpy(tx.da, da, ETH_ALEN);
	return _SUCCESS;
}
systime rtw_get_current_time(void) { return clock_ms; }
u32 rtw_get_passing_time_ms(systime start) { return (u32)(clock_ms - start); }
struct sta_info *recv_get_stainfo(_adapter *adapter, const u8 *addr, u32 *session)
{
	(void)adapter; (void)addr; (void)session;
	return lookup_sta;
}
struct sta_info *rtw_get_stainfo_session(struct sta_priv *pstapriv, const u8 *addr, u32 *session)
{
	(void)pstapriv; (void)addr; (void)session;
	return lookup_sta;
}
void count_rx_stats(_adapter *adapter, union recv_frame *prframe, struct sta_info *sta) { (void)adapter; (void)prframe; (void)sta; }
void process_pwrbit_data(_adapter *adapter, union recv_frame *prframe, struct sta_info *sta) { (void)adapter; (void)prframe; (void)sta; }
void process_wmmps_data(_adapter *adapter, union recv_frame *prframe, struct sta_info *sta) { (void)adapter; (void)prframe; (void)sta; }

/*
 * The SA Query procedure with one station: the requests it sent, how many
 * of them while the radio was away from the operating channel (as the test
 * set it), the verdicts, and a lock that must be let go each time.
 */
static struct sta_info sq_sta;
static struct { int requests, away, verdicts; u16 tid; } sq;
static int sq_away;
/* the entry changes hands inside the resend (between the handler's two holds), and what the new association has then */
static int sq_hop;
/* the module's own test of a request to a dozing station, run ahead of the model's draw (sq_doze set) */
static int sq_doze;
/* the request of issue_action_SA_Query() gets no frame: nothing is put on record or armed */
static int sq_noframe;
static int rtw_sa_query_owed(_adapter *padapter, const u8 *raddr);
static u32 rtw_sa_query_arm_ms(_adapter *padapter, struct sta_info *psta, u32 ms);
static struct sta_info sq_hop_snap;

void _enter_critical_bh(_lock *plock, _irqL *pirqL)
{
	(void)pirqL;
	if ((*plock)++)
		failures++, printf("FAIL the station's lock taken twice\n");
}
void _exit_critical_bh(_lock *plock, _irqL *pirqL)
{
	(void)pirqL;
	if (--(*plock))
		failures++, printf("FAIL the station's lock let go but not held once\n");
}
/* the request of issue_action_SA_Query(): on record with the station, the first one's time kept, the timer armed to the deadline at most */
void issue_action_SA_Query(_adapter *padapter, unsigned char *raddr, unsigned char action, unsigned short tid, u8 key_type)
{
	_irqL irqL;
	struct sta_info *psta = &sq_sta;

	(void)tid;
	if (action != 0 || key_type != IEEE80211W_RIGHT_KEY || memcmp(raddr, psta->cmn.mac_addr, ETH_ALEN)) {
		failures++, printf("FAIL an SA Query frame other than a request to the station\n");
		return;
	}
	if (sq_hop) {
		/* freed and handed to a new association, which begins its own procedure; this resend does not go out */
		sq_hop = 0;
		psta->session += 2;
		psta->sa_query_session = psta->session;
		psta->sa_query.sent = 1;
		psta->sa_query.tid[0] = 900;
		psta->sa_query_since = rtw_get_current_time();
		psta->dot11w_expire_timer.armed = 0;
		sq_hop_snap = *psta;
		return;
	}
	/* as issue_action_SA_Query() asks first: a request to a station that dozes is owed to it */
	if (sq_doze && rtw_sa_query_owed(padapter, raddr))
		return;
	if (sq_noframe)
		return;
	sq.requests++;
	sq.away += sq_away;
	_enter_critical_bh(&psta->lock, &irqL);
	rtw_sa_query_sent(&psta->sa_query, rtw_sta_timer_due(psta, psta->sa_query_session), ++sq.tid);
	if (psta->sa_query.sent == 1)
		psta->sa_query_since = rtw_get_current_time();
	_exit_critical_bh(&psta->lock, &irqL);
	rtw_sta_set_timer(padapter, psta, raddr, &psta->dot11w_expire_timer, &psta->sa_query_session,
		rtw_sa_query_arm_ms(padapter, psta, RTW_SA_QUERY_RETRY_MS));
}
bool rtw_sta_set_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr, _timer *timer, u32 *session, u32 ms)
{
	(void)padapter; (void)addr;
	timer->armed = 1;
	timer->ms = ms;
	*session = psta->session;
	return _TRUE;
}
/* the wake arms a station's timer itself (rtw_sa_query_wake()) */
void _set_timer(_timer *ptimer, u32 delay_time)
{
	ptimer->armed = 1;
	ptimer->ms = delay_time;
}
/* rtw_sta_rearm_timer(): armed again only for the association it was armed for */
bool rtw_sta_rearm_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr, _timer *timer, u32 session, u32 ms)
{
	(void)padapter; (void)addr;
	if (!rtw_sta_timer_due(psta, session))
		return _FALSE;
	timer->armed = 1;
	timer->ms = ms;
	return _TRUE;
}
void clnt_sa_query_timeout(_adapter *padapter) { (void)padapter; sq.verdicts++; }
/* the release's frame (issue_sa_query_req()): counted with its identifier, or refused as a frame that could not be had */
static struct { int sent, refuse, beacons; u16 tid; } rel;
static int issue_sa_query_req(_adapter *padapter, const u8 *raddr, u16 req_tid)
{
	(void)padapter;
	if (memcmp(raddr, sq_sta.cmn.mac_addr, ETH_ALEN))
		failures++, printf("FAIL a released request to another station\n");
	if (sq_sta.lock)
		failures++, printf("FAIL a released request sent in the station's lock hold\n");
	if (rel.refuse)
		return _FAIL;
	rel.sent++;
	rel.tid = req_tid;
	return _SUCCESS;
}
void update_beacon(_adapter *padapter, u8 ie_id, u8 *oui, u8 tx_, u8 flags)
{
	(void)padapter; (void)ie_id; (void)oui; (void)tx_; (void)flags;
	rel.beacons++;
}
struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr)
{
	(void)pstapriv;
	return memcmp(hwaddr, sq_sta.cmn.mac_addr, ETH_ALEN) ? NULL : &sq_sta;
}
void report_sta_timeout_event(_adapter *padapter, u8 *MacAddr, unsigned short reason, u32 session)
{
	(void)padapter; (void)reason;
	if (memcmp(MacAddr, sq_sta.cmn.mac_addr, ETH_ALEN) || session != sq_sta.session)
		failures++, printf("FAIL the timeout event names another association\n");
	sq.verdicts++;
}

/* the driver declares locals it does not read (its build turns that warning off) */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#include "extract.h"
#pragma GCC diagnostic pop

#define CHECK(cond, what) do { if (!(cond)) { failures++; printf("FAIL %s:%d %s: %s\n", __func__, __LINE__, what, #cond); } } while (0)

static const u8 AP_LINKED[ETH_ALEN] = { 2, 0, 0, 0, 1, 0 };
static const u8 AP_OTHER[ETH_ALEN] = { 2, 0, 0, 0, 2, 0 };
static const u8 PEER[ETH_ALEN] = { 2, 0, 0, 0, 3, 0 };

/* one radio with two interfaces; the second is an idle station unless a test says otherwise */
struct rig { struct dvobj_priv dv; _adapter a[2]; };

static void rig_init(struct rig *r, u32 state)
{
	int i;

	memset(r, 0, sizeof(*r));
	r->dv.iface_nums = 2;
	for (i = 0; i < 2; i++) {
		r->dv.padapters[i] = &r->a[i];
		r->a[i].dvobj = &r->dv;
		r->a[i].mac_addr[0] = 2;
		r->a[i].mac_addr[5] = (u8)(i + 1);
		r->a[i].mlmepriv.fw_state = WIFI_STATION_STATE;
	}
	r->a[0].mlmepriv.fw_state = state;
	if (state & WIFI_AP_STATE)
		memcpy(r->a[0].mlmepriv.bssid, r->a[0].mac_addr, ETH_ALEN);
	else if (state & (_FW_LINKED | _FW_UNDER_LINKING))
		memcpy(r->a[0].mlmepriv.bssid, AP_LINKED, ETH_ALEN);
	memset(&tx, 0, sizeof(tx));
	lookup_sta = NULL;
	clock_ms += 100000;
}

static void scan(struct rig *r, int iface, int on)
{
	r->a[iface].mlmeextpriv.sitesurvey_res.state = on ? SCAN_PROCESS : SCAN_DISABLE;
	r->dv.rf_ctl.offch_state = on ? OFFCHS_LEAVE_OP : OFFCHS_NONE;
}

/* a data frame to the DS that names the interface as its receiver, from PEER; the answers it drew */
static int to_ds(_adapter *a)
{
	u8 hdr[32] = { 0 };
	union recv_frame f;
	struct sta_info *sta = NULL;
	int before = tx.deauth;

	memset(&f, 0, sizeof(f));
	f.u.hdr.rx_data = hdr;
	memcpy(f.u.hdr.attrib.ra, a->mac_addr, ETH_ALEN);
	memcpy(f.u.hdr.attrib.bssid, a->mac_addr, ETH_ALEN);
	memcpy(f.u.hdr.attrib.src, PEER, ETH_ALEN);
	memcpy(f.u.hdr.attrib.ta, PEER, ETH_ALEN);
	sta2ap_data_frame(a, &f, &sta);
	return tx.deauth - before;
}

/* a data frame from the DS for the interface, sent in the name of an AP it has no link with */
static int from_ds(_adapter *a)
{
	u8 hdr[32] = { 0 };
	union recv_frame f;
	struct sta_info *sta = NULL;
	int before = tx.deauth;

	memset(&f, 0, sizeof(f));
	f.u.hdr.rx_data = hdr;
	memcpy(f.u.hdr.attrib.dst, a->mac_addr, ETH_ALEN);
	memcpy(f.u.hdr.attrib.ra, a->mac_addr, ETH_ALEN);
	memcpy(f.u.hdr.attrib.bssid, AP_OTHER, ETH_ALEN);
	memcpy(f.u.hdr.attrib.ta, AP_OTHER, ETH_ALEN);
	memcpy(f.u.hdr.attrib.src, PEER, ETH_ALEN);
	ap2sta_data_frame(a, &f, &sta);
	return tx.deauth - before;
}

/*
 * One place that answers, in a state with an operating channel: the first
 * frame is answered, a second within the interval is not, one after it is;
 * no frame is answered while a scan has the radio, and the frames refused
 * then do not use up the interval.
 */
static void test_place(const char *what, u32 state, int (*frame)(_adapter *), u32 interval_ms, const u8 *answer_to)
{
	struct rig r;

	rig_init(&r, state);
	CHECK(frame(&r.a[0]) == 1, what);
	CHECK(tx.reason == WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA && !memcmp(tx.da, answer_to, ETH_ALEN), what);
	clock_ms += interval_ms;
	CHECK(frame(&r.a[0]) == 0, what);
	clock_ms += 1;
	CHECK(frame(&r.a[0]) == 1, what);

	rig_init(&r, state);
	scan(&r, 0, 1);
	CHECK(frame(&r.a[0]) == 0, what);
	CHECK(frame(&r.a[0]) == 0, what);
	scan(&r, 0, 0);
	CHECK(frame(&r.a[0]) == 1, what);

	/* the scan of another interface of the radio takes the channel away as well */
	rig_init(&r, state);
	scan(&r, 1, 1);
	CHECK(frame(&r.a[0]) == 0, what);

	/* a detected radar and a pending channel switch keep the radio quiet */
	rig_init(&r, state);
	r.dv.rf_ctl.radar_detected = 1;
	CHECK(frame(&r.a[0]) == 0, what);
	rig_init(&r, state);
	r.dv.rf_ctl.csa_ch = 36;
	CHECK(frame(&r.a[0]) == 0, what);
}

/* a state without an operating channel: never an answer, scanning or not */
static void test_silent(const char *what, u32 state, int (*frame)(_adapter *))
{
	struct rig r;

	rig_init(&r, state);
	CHECK(frame(&r.a[0]) == 0, what);
	clock_ms += 60000;
	CHECK(frame(&r.a[0]) == 0, what);
	scan(&r, 0, 1);
	CHECK(frame(&r.a[0]) == 0, what);
}

static void test_places(void)
{
	/* to the DS, the interface is no AP */
	test_place("to-DS, linked station", WIFI_STATION_STATE | _FW_LINKED, to_ds, 10000, PEER);
	test_place("to-DS, ad hoc", WIFI_ADHOC_STATE | _FW_LINKED, to_ds, 10000, PEER);
	test_silent("to-DS, idle station", WIFI_STATION_STATE, to_ds);
	test_silent("to-DS, joining station", WIFI_STATION_STATE | _FW_UNDER_LINKING, to_ds);
	/* from the DS, a linked or joining station, another AP's name (an idle station does not come this way) */
	test_place("from-DS, linked station", WIFI_STATION_STATE | _FW_LINKED, from_ds, 10000, AP_OTHER);
	test_silent("from-DS, joining station", WIFI_STATION_STATE | _FW_UNDER_LINKING, from_ds);
	/* from the DS, neither a linked station nor an AP (a linked station does not come this way) */
	test_silent("from-DS, idle station", WIFI_STATION_STATE, from_ds);
	test_place("from-DS, ad hoc", WIFI_ADHOC_STATE | _FW_LINKED, from_ds, 10000, AP_OTHER);
	/* to the DS, an AP, a sender without an association */
	test_place("to-DS, running AP", WIFI_AP_STATE | _FW_LINKED, to_ds, 100, PEER);
	test_silent("to-DS, AP not started", WIFI_AP_STATE, to_ds);
}

/* the interval is kept per interface: what one interface answered does not silence another */
static void test_per_interface(void)
{
	struct rig r, r2;

	rig_init(&r, WIFI_STATION_STATE | _FW_LINKED);
	r.a[1].mlmepriv.fw_state = WIFI_STATION_STATE | _FW_LINKED;
	memcpy(r.a[1].mlmepriv.bssid, AP_LINKED, ETH_ALEN);
	CHECK(to_ds(&r.a[0]) == 1, "first interface");
	CHECK(to_ds(&r.a[1]) == 1, "second interface of the radio");
	CHECK(from_ds(&r.a[0]) == 0, "the places of one interface share its interval");
	rig_init(&r2, WIFI_STATION_STATE | _FW_LINKED);
	clock_ms -= 100000;
	CHECK(from_ds(&r2.a[0]) == 1, "an interface of another radio");
}

/* the hold on the data queues, for every input, against what it was before the scan part moved out of it */
static void test_ac_blocked(void)
{
	struct rig r;
	int offch, st0, st1, resume, drain, radar, csa;

	for (offch = OFFCHS_NONE; offch <= OFFCHS_BACKING_OP; offch++)
	for (st0 = 0; st0 < SCAN_STATE_MAX; st0++)
	for (st1 = 0; st1 < SCAN_STATE_MAX; st1 += SCAN_BACK_OP)
	for (resume = 0; resume < 2; resume++)
	for (drain = 0; drain < 2; drain++)
	for (radar = 0; radar < 2; radar++)
	for (csa = 0; csa < 2; csa++) {
		bool held, want;

		rig_init(&r, WIFI_STATION_STATE | _FW_LINKED);
		r.dv.rf_ctl.offch_state = (u8)offch;
		r.dv.rf_ctl.tx_key_drain.v = drain;
		r.dv.rf_ctl.radar_detected = (u8)radar;
		r.dv.rf_ctl.csa_ch = csa ? 36 : 0;
		r.a[0].mlmeextpriv.sitesurvey_res.state = (u8)st0;
		r.a[1].mlmeextpriv.sitesurvey_res.state = (u8)st1;
		r.a[0].mlmeextpriv.sitesurvey_res.backop_flags = resume ? SS_BACKOP_TX_RESUME : 0;
		r.a[1].mlmeextpriv.sitesurvey_res.backop_flags = SS_BACKOP_TX_RESUME;
		held = offch != OFFCHS_NONE || radar || csa
			|| (st0 != SCAN_DISABLE && st0 != SCAN_BACK_OP) || (st0 == SCAN_BACK_OP && !resume)
			|| (st1 != SCAN_DISABLE && st1 != SCAN_BACK_OP);
		want = held || drain;
		CHECK((rtw_xmit_ac_blocked(&r.a[0]) == _TRUE) == want, "data queues");
		CHECK((rtw_xmit_ac_blocked(&r.a[1]) == _TRUE) == want, "data queues, the other interface");
		/* an answer waits for nothing: it is dropped where data is held, a key change aside */
		CHECK((rtw_rx_may_answer(&r.a[0]) == _TRUE) == !held, "answer, linked");
		CHECK(rtw_rx_may_answer(&r.a[1]) != _TRUE, "answer, no link");
	}
}

/*
 * The test for a frame of the link's own, for every input: yes when nothing
 * holds the radio; while something does, only for an interface with an
 * operating channel (a link, a running AP) whose channel the radio is tuned
 * to: the operating channel's own turn in a scan, the return between scan
 * steps. A radar or a pending channel switch holds the radio on the
 * operating channel itself, and the test says yes then.
 */
static void test_oper_ch(void)
{
	struct rig r;
	int offch, st0, st1, resume, radar, csa, oper, ap;

	for (offch = OFFCHS_NONE; offch <= OFFCHS_BACKING_OP; offch++)
	for (st0 = 0; st0 < SCAN_STATE_MAX; st0++)
	for (st1 = 0; st1 < SCAN_STATE_MAX; st1 += SCAN_BACK_OP)
	for (resume = 0; resume < 2; resume++)
	for (radar = 0; radar < 2; radar++)
	for (csa = 0; csa < 2; csa++)
	for (oper = 0; oper < 2; oper++)
	for (ap = 0; ap < 2; ap++) {
		bool held;

		rig_init(&r, (ap ? WIFI_AP_STATE : WIFI_STATION_STATE) | _FW_LINKED);
		r.dv.rf_ctl.offch_state = (u8)offch;
		r.dv.rf_ctl.radar_detected = (u8)radar;
		r.dv.rf_ctl.csa_ch = csa ? 36 : 0;
		r.a[0].mlmeextpriv.sitesurvey_res.state = (u8)st0;
		r.a[1].mlmeextpriv.sitesurvey_res.state = (u8)st1;
		r.a[0].mlmeextpriv.sitesurvey_res.backop_flags = resume ? SS_BACKOP_TX_RESUME : 0;
		r.a[1].mlmeextpriv.sitesurvey_res.backop_flags = SS_BACKOP_TX_RESUME;
		r.a[0].mlmeextpriv.cur_channel = 6;
		r.a[1].mlmeextpriv.cur_channel = 6;
		r.dv.oper_channel = oper ? 6 : 11;
		held = offch != OFFCHS_NONE || radar || csa
			|| (st0 != SCAN_DISABLE && st0 != SCAN_BACK_OP) || (st0 == SCAN_BACK_OP && !resume)
			|| (st1 != SCAN_DISABLE && st1 != SCAN_BACK_OP);
		CHECK((rtw_radio_on_oper_ch(&r.a[0]) == _TRUE) == (!held || oper), "operating channel, linked");
		CHECK((rtw_radio_on_oper_ch(&r.a[1]) == _TRUE) == !held, "operating channel, no link");
	}
}

/* --- the SA Query procedure's retry timer (sa_query_timer_hdl()) ---------- */

static void sq_init(struct rig *r, u32 state)
{
	int i, j;

	rig_init(r, state);
	r->a[0].mlmeextpriv.cur_channel = 6;
	r->dv.oper_channel = 6;
	memset(&sq_sta, 0, sizeof(sq_sta));
	/* the station is the one entry of the first interface's table, which the wake walks */
	for (i = 0; i < 2; i++)
		for (j = 0; j < NUM_STA; j++)
			r->a[i].stapriv.sta_hash[j].next = r->a[i].stapriv.sta_hash[j].prev = &r->a[i].stapriv.sta_hash[j];
	sq_sta.hash_list.next = sq_sta.hash_list.prev = &r->a[0].stapriv.sta_hash[1];
	r->a[0].stapriv.sta_hash[1].next = r->a[0].stapriv.sta_hash[1].prev = &sq_sta.hash_list;
	sq_sta.padapter = &r->a[0];
	memcpy(sq_sta.cmn.mac_addr, PEER, ETH_ALEN);
	sq_sta.session = 7;
	memset(&sq, 0, sizeof(sq));
	sq_away = 0;
}

/* where the radio is: 0 on the operating channel, 1 a scan dwells on another channel, 2 the operating channel's turn in a scan */
static void sq_where(struct rig *r, int where)
{
	scan(r, 0, where != 0);
	r->dv.oper_channel = where == 1 ? 11 : 6;
	sq_away = where == 1;
}

/* what rtw_sa_query_start() does: a procedure begins with its first request, sent at once */
static void sq_start(void)
{
	if (rtw_sa_query_begin(&sq_sta.sa_query, rtw_sta_timer_due(&sq_sta, sq_sta.sa_query_session)))
		issue_action_SA_Query(sq_sta.padapter, sq_sta.cmn.mac_addr, 0, 0, IEEE80211W_RIGHT_KEY);
}

/* the answer to one of the requests: OnAction_sa_query() settles the procedure and stops the timer */
static void sq_answer(void)
{
	CHECK(rtw_sa_query_answer(&sq_sta.sa_query, 1, sq.tid) == 1, "the answer matches a request");
	sq_sta.dot11w_expire_timer.armed = 0;
}

/* the timer fires once, if it is armed */
static int sq_fire(void)
{
	if (!sq_sta.dot11w_expire_timer.armed)
		return 0;
	sq_sta.dot11w_expire_timer.armed = 0;
	clock_ms += sq_sta.dot11w_expire_timer.ms;
	sa_query_timer_hdl(&sq_sta);
	CHECK(sq_sta.lock == 0, "the station's lock let go");
	return 1;
}

/*
 * The return to the operating channel as the driver makes it: the time of
 * the hand-back recorded (rf_ctl_t.opch_back_time), the hold ended, then
 * the wake (rtw_sa_query_wake()). The wake fires the timer at once, and
 * that firing gives the request out a full retry interval on the channel
 * before the next request or the verdict.
 */
static void sq_back(struct rig *r)
{
	int requests = sq.requests;

	r->dv.rf_ctl.opch_back_time = clock_ms;
	sq_where(r, 0);
	rtw_sa_query_wake(&r->a[0]);
	CHECK(sq_sta.dot11w_expire_timer.armed && sq_sta.dot11w_expire_timer.ms == 0, "the wake fires the timer at once");
	CHECK(sq_fire() == 1 && sq.requests == requests && sq.verdicts == 0 && sq_sta.dot11w_expire_timer.armed
	      && sq_sta.dot11w_expire_timer.ms == RTW_SA_QUERY_RETRY_MS, "the wake's firing: a full retry interval on the channel first");
}

/* the procedure on the channel, from where it is now: the requests left, then the verdict at the next firing */
static void sq_finish(const char *what, int requests)
{
	int i;

	for (i = sq.requests; i < requests; i++)
		CHECK(sq_fire() == 1 && sq.verdicts == 0, what);
	CHECK(sq.requests == requests && sq.verdicts == 0, what);
	CHECK(sq_fire() == 1 && sq.verdicts == 1, what);
	CHECK(!sq_sta.dot11w_expire_timer.armed && sq_sta.sa_query.sent == 0, what);
}

static void test_sa_query_role(u32 state)
{
	struct rig r;
	unsigned long start, back;
	int i, n;
	struct sta_info snap;

	/* on the channel: five requests, the verdict at the timer's fifth firing */
	sq_init(&r, state);
	sq_start();
	CHECK(sq.requests == 1, "on the channel: the first request at once");
	sq_finish("on the channel", RTW_SA_QUERY_TRIES);
	CHECK(sq.away == 0, "on the channel");

	/*
	 * The operating channel's own turn in a scan: the first request may go
	 * out there (rtw_sa_query_start()), but the timer waits as it does away:
	 * the station announced power save before the scan left, and the AP
	 * holds the answer until the return. Back, the procedure goes on.
	 */
	sq_init(&r, state);
	sq_where(&r, 2);
	sq_start();
	for (i = 0; i < 5; i++)
		CHECK(sq_fire() == 1, "the operating channel's turn: the timer asks again");
	CHECK(sq.requests == 1 && sq.verdicts == 0 && sq_sta.sa_query.sent == 1, "the operating channel's turn: no request, no verdict");
	sq_back(&r);
	sq_finish("back from the operating channel's turn", RTW_SA_QUERY_TRIES);

	/*
	 * Away from the start: the first request goes out (the timer does not
	 * send it); then no request, no verdict and no try spent until the
	 * return, and on the channel the four others and the verdict. (A
	 * procedure begun as sq_start() begins one; whether the module's own
	 * start sends while away is test_sa_query_start()'s.)
	 */
	sq_init(&r, state);
	sq_where(&r, 1);
	sq_start();
	for (i = 0; i < 20; i++)
		CHECK(sq_fire() == 1, "away: the timer asks again");
	CHECK(sq.requests == 1 && sq.verdicts == 0 && sq_sta.sa_query.sent == 1, "away: no request, no verdict, no try spent");
	sq_where(&r, 0);
	sq_finish("back on the channel", RTW_SA_QUERY_TRIES);
	CHECK(sq.away == 1, "away: only the first request went out away");

	/* away between two requests: the requests left wait for the return */
	sq_init(&r, state);
	sq_start();
	sq_fire();
	sq_fire();
	sq_where(&r, 1);
	for (i = 0; i < 10; i++)
		sq_fire();
	CHECK(sq.requests == 3 && sq.verdicts == 0 && sq_sta.sa_query.sent == 3, "away between requests: none sent, none spent");
	sq_where(&r, 0);
	sq_finish("back between requests", RTW_SA_QUERY_TRIES);
	CHECK(sq.away == 0, "away between requests");

	/*
	 * Answered after the return: the next procedure, started away a second
	 * later, waits its own bound, not what is left of the first one's.
	 */
	sq_init(&r, state);
	sq_where(&r, 1);
	sq_start();
	for (i = 0; i < 45; i++)
		sq_fire();
	sq_where(&r, 0);
	sq_fire();
	CHECK(sq.requests == 2 && sq.verdicts == 0, "answered after the return");
	sq_answer();
	clock_ms += 1000;
	sq_where(&r, 1);
	sq_start();
	for (i = 0; i < 45; i++)
		CHECK(sq_fire() == 1, "a second procedure away: the timer asks again");
	CHECK(sq.requests == 3 && sq.verdicts == 0, "a second procedure away waits its own bound");

	/* no procedure open (answered while the timer ran): nothing is armed again */
	sq_init(&r, state);
	sq_where(&r, 1);
	sq_start();
	sq_answer();
	sq_sta.dot11w_expire_timer.armed = 1;
	CHECK(sq_fire() == 1 && !sq_sta.dot11w_expire_timer.armed && sq.verdicts == 0, "no procedure open: nothing armed");

	/*
	 * The wake at the return: the timer of the open procedure fires at
	 * once, its firing grants the request out a full retry interval on the
	 * channel, and the next firing sends the next request.
	 */
	sq_init(&r, state);
	sq_start();
	sq_where(&r, 1);
	sq_fire();
	sq_fire();
	sq_back(&r);
	CHECK(sq_fire() == 1 && sq.requests == 2 && sq.verdicts == 0, "after the wake's interval: the next request");
	sq_finish("after the wake", RTW_SA_QUERY_TRIES);

	/* the wake leaves a timer armed for an earlier association alone */
	sq_init(&r, state);
	sq_start();
	sq_sta.dot11w_expire_timer.armed = 0;
	sq_sta.session++;
	rtw_sa_query_wake(&r.a[0]);
	CHECK(!sq_sta.dot11w_expire_timer.armed, "the wake arms the timer of an earlier association");

	/*
	 * The wake fires the timer of every station due for its present
	 * association, a procedure open or not. With none open, the handler
	 * ends at once: no request, no verdict, nothing armed, and no state of
	 * the entry changed.
	 */
	sq_init(&r, state);
	sq_start();
	sq_answer();
	snap = sq_sta;
	r.dv.rf_ctl.opch_back_time = clock_ms;
	sq_where(&r, 0);
	rtw_sa_query_wake(&r.a[0]);
	CHECK(sq_sta.dot11w_expire_timer.armed && sq_sta.dot11w_expire_timer.ms == 0, "the wake fires a due timer with no procedure open");
	CHECK(sq_fire() == 1 && sq.requests == 1 && sq.verdicts == 0 && !sq_sta.dot11w_expire_timer.armed,
	      "a wake with no procedure open: no request, no verdict, nothing armed");
	CHECK(memcmp(&snap.sa_query, &sq_sta.sa_query, sizeof(snap.sa_query)) == 0 && snap.sa_query_since == sq_sta.sa_query_since
	      && snap.sa_query_session == sq_sta.sa_query_session && snap.session == sq_sta.session,
	      "a wake with no procedure open: the entry unchanged");

	/*
	 * The entry changes hands between the handler's two holds, inside the
	 * resend: freed and handed to a new association (here the same
	 * station's), which begins its own procedure. The old association's
	 * firing writes nothing of the new one's procedure and arms nothing for
	 * it.
	 */
	sq_init(&r, state);
	sq_start();
	sq_hop = 1;
	CHECK(sq_fire() == 1 && sq_hop == 0 && sq.requests == 1 && sq.verdicts == 0, "the resend across a change of hands: no request, no verdict");
	CHECK(memcmp(&sq_hop_snap.sa_query, &sq_sta.sa_query, sizeof(sq_sta.sa_query)) == 0
	      && sq_sta.sa_query_since == sq_hop_snap.sa_query_since && sq_sta.sa_query_session == sq_hop_snap.sa_query_session,
	      "an association begun between the timer's two holds: its procedure untouched by the old one's firing");
	CHECK(!sq_sta.dot11w_expire_timer.armed, "an association begun between the timer's two holds: nothing armed for it by the old one's firing");

	/*
	 * Away longer than the procedure's whole timeout, within its last retry
	 * interval: the time away is not charged. Back on the channel, the last
	 * request still has a full retry interval before the verdict, and an
	 * answer in it completes the procedure; with none, the verdict comes at
	 * the end of that interval.
	 */
	for (n = 0; n < 3; n++) {
		sq_init(&r, state);
		sq_start();
		for (i = 1; i < RTW_SA_QUERY_TRIES; i++)
			sq_fire();
		CHECK(sq.requests == RTW_SA_QUERY_TRIES && sq.verdicts == 0, "the last interval: every request out");
		sq_where(&r, 1);
		for (i = 0; i < 15; i++)
			CHECK(sq_fire() == 1 && sq.verdicts == 0, "away in the last interval: no verdict");
		if (n == 2) {
			/* a return with no wake, mid-interval: the first firing on the channel gives the rest of a full interval from the hand-back */
			clock_ms += 100;
			sq_sta.dot11w_expire_timer.ms -= 100;
			r.dv.rf_ctl.opch_back_time = clock_ms;
			back = clock_ms;
			sq_where(&r, 0);
			CHECK(sq_fire() == 1 && sq.verdicts == 0 && sq_sta.dot11w_expire_timer.ms == RTW_SA_QUERY_RETRY_MS - 101,
			      "a return with no wake: the rest of a full interval from the hand-back");
		} else {
			sq_back(&r);
			back = clock_ms;
		}
		CHECK(sq.verdicts == 0 && sq_sta.sa_query.sent == RTW_SA_QUERY_TRIES, "back in the last interval: no verdict at the return");
		if (n == 0) {
			clock_ms += RTW_SA_QUERY_RETRY_MS - 50;
			sq_answer();
			CHECK(sq.verdicts == 0 && sq_sta.sa_query.sent == 0, "an answer after the return completes the procedure");
			continue;
		}
		CHECK(sq_fire() == 1 && sq.verdicts == 1 && clock_ms - back == RTW_SA_QUERY_RETRY_MS,
		      "no answer: the verdict a full retry interval after the return");
		CHECK(sq.requests == RTW_SA_QUERY_TRIES && sq.away == 0, "the last interval: no request away");
	}

	/*
	 * Held away past the bound from the first request: the procedure is
	 * abandoned. No request goes out away, also not then, and there is no
	 * verdict: the peer was never asked. The timer is not armed again and the
	 * link stays as it was; back on the channel, the next cause starts a new
	 * procedure.
	 */
	sq_init(&r, state);
	sq_start();
	sq_where(&r, 1);
	start = clock_ms;
	for (i = 0; i < 200 && sq_fire(); i++)
		;
	CHECK(sq.requests == 1 && sq.away == 0 && sq.verdicts == 0, "held away past the bound: no request away, no verdict");
	CHECK(sq_sta.sa_query.sent == 0 && !sq_sta.dot11w_expire_timer.armed, "held away past the bound: abandoned, the timer not armed");
	CHECK(clock_ms - start >= RTW_SA_QUERY_DEFER_MAX_MS && clock_ms - start < RTW_SA_QUERY_DEFER_MAX_MS + RTW_SA_QUERY_RETRY_MS,
	      "held away: abandoned at its bound, not before");
	sq_where(&r, 0);
	sq_start();
	CHECK(sq.requests == 2 && sq_sta.sa_query.sent == 1, "back after the abandonment: a new procedure with its first request");
	sq_finish("a new procedure after the abandoned one", RTW_SA_QUERY_TRIES + 1);
}

/*
 * The module's start of a procedure (rtw_sa_query_start()): on the operating
 * channel, its own turn in a scan included, the first request goes out at
 * once and the procedure is open; away from it nothing starts, no request,
 * no procedure, no timer, and a later start on the channel begins as ever.
 */
static void test_sa_query_start_role(u32 state)
{
	struct rig r;

	sq_init(&r, state);
	rtw_sa_query_start(sq_sta.padapter, &sq_sta);
	CHECK(sq.requests == 1 && sq_sta.sa_query.sent == 1 && sq_sta.dot11w_expire_timer.armed,
	      "start on the channel: the first request, the procedure open");
	CHECK(sq_sta.lock == 0, "start: the station's lock let go");
	sq_finish("start on the channel", RTW_SA_QUERY_TRIES);

	sq_init(&r, state);
	sq_where(&r, 2);
	rtw_sa_query_start(sq_sta.padapter, &sq_sta);
	CHECK(sq.requests == 1 && sq_sta.sa_query.sent == 1, "start in the operating channel's turn: the first request");

	sq_init(&r, state);
	sq_where(&r, 1);
	rtw_sa_query_start(sq_sta.padapter, &sq_sta);
	CHECK(sq.requests == 0 && sq.away == 0, "start away: a request went out");
	CHECK(sq_sta.sa_query.sent == 0 && !sq_sta.dot11w_expire_timer.armed,
	      "start away: a procedure opened");
	CHECK(sq_sta.lock == 0, "start away: the station's lock let go");
	sq_where(&r, 0);
	rtw_sa_query_start(sq_sta.padapter, &sq_sta);
	CHECK(sq.requests == 1 && sq_sta.sa_query.sent == 1, "start back on the channel: the first request");
	sq_finish("start back on the channel", RTW_SA_QUERY_TRIES);
}

/*
 * An AP's request owed to a dozing station (rtw_sa_query_owed()): the timer
 * waits the station's own wait (rtw_sa_query_wait()), here 20 beacons of
 * 100 TU, 410 ms. Away from the channel, nothing is charged; back, the try
 * is charged only after that wait from the return, not after the retry
 * interval. Once the station is seen awake (the mark taken), the wait is
 * the retry interval again.
 */
static void test_sa_query_owed_role(u32 state)
{
	struct rig r;
	unsigned long back;
	int i;

	for (i = 0; i < 2; i++) {
		sq_init(&r, state);
		r.a[0].mlmeextpriv.mlmext_info.network.Configuration.BeaconPeriod = 100;
		sq_sta.listen_interval = 20;
		sq_start();
		sq_sta.sa_query.owed = 1;
		sq_where(&r, 1);
		sq_fire();
		sq_fire();
		CHECK(sq.requests == 1 && sq.verdicts == 0 && sq_sta.sa_query.sent == 1, "owed, away: no request, no try spent");
		if (i == 0) {
			r.dv.rf_ctl.opch_back_time = clock_ms;
			back = clock_ms;
			sq_where(&r, 0);
			rtw_sa_query_wake(&r.a[0]);
			CHECK(sq_fire() == 1 && sq.requests == 1 && sq_sta.dot11w_expire_timer.armed
			      && sq_sta.dot11w_expire_timer.ms == 410, "owed, the wake's firing: the station's wait on the channel first");
		} else {
			/* a return with no wake, mid-interval: the rest of the station's wait from the hand-back */
			clock_ms += 100;
			sq_sta.dot11w_expire_timer.ms -= 100;
			r.dv.rf_ctl.opch_back_time = clock_ms;
			back = clock_ms;
			sq_where(&r, 0);
			CHECK(sq_fire() == 1 && sq.requests == 1 && sq_sta.dot11w_expire_timer.ms == 100,
			      "owed, a return with no wake: the rest of the station's wait from the hand-back");
		}
		CHECK(sq_fire() == 1 && sq.requests == 2 && sq.verdicts == 0 && clock_ms - back == 410,
		      "owed: the try charged only after the station's wait from the return");
	}

	/* the station seen awake: the mark taken, the next return waits the retry interval */
	sq_init(&r, state);
	r.a[0].mlmeextpriv.mlmext_info.network.Configuration.BeaconPeriod = 100;
	sq_sta.listen_interval = 20;
	sq_start();
	sq_sta.sa_query.owed = 1;
	sq_where(&r, 1);
	sq_fire();
	sq_sta.sa_query.owed = 0;
	sq_back(&r);
	sq_finish("the station seen awake", RTW_SA_QUERY_TRIES);
}

/*
 * The module's own mark and release (rtw_sa_query_owed(),
 * rtw_sa_query_release()). A request to a station that dozes is put on
 * record, owed, the station told in the TIM (one beacon update) and the
 * timer armed for the station's wait; nothing is sent. To an awake
 * station, as a station, or to an address with no entry, nothing of that
 * runs. At the release: on the operating channel only, the newest
 * identifier sent outside the station's lock, the mark taken and the
 * timer armed again for the retry interval; a frame that could not be had
 * leaves the request owed, and a procedure that ended, or an entry handed
 * to another association, sends nothing.
 */
static int owe(void)
{
	return rtw_sa_query_owed(sq_sta.padapter, sq_sta.cmn.mac_addr);
}

static void park_init(struct rig *r, u32 state)
{
	sq_init(r, state);
	r->a[0].mlmeextpriv.mlmext_info.network.Configuration.BeaconPeriod = 100;
	r->a[0].mlmeextpriv.sa_query_seq = 0x40;
	sq_sta.listen_interval = 20;
	sq_sta.cmn.aid = 5;
	sq_sta.state = WIFI_SLEEP_STATE;
	memset(&rel, 0, sizeof(rel));
}

static void test_sa_query_park_role(void)
{
	static const u8 nobody[ETH_ALEN] = { 2, 0, 0, 0, 9, 0 };
	struct rig r;
	u32 session;

	/* an awake station: nothing owed, a mark of an earlier doze taken away, nothing armed or told */
	park_init(&r, WIFI_AP_STATE | _FW_LINKED);
	sq_sta.state = 0;
	sq_sta.sa_query.owed = 1;
	CHECK(owe() == 0 && !sq_sta.sa_query.owed && sq_sta.sa_query.sent == 0, "an awake station: its request is owed");
	CHECK(!sq_sta.dot11w_expire_timer.armed && !rtw_tim_map_is_set(&r.a[0], r.a[0].stapriv.tim_bitmap, 5) && rel.beacons == 0,
	      "an awake station: armed or told");
	CHECK(r.a[0].mlmeextpriv.sa_query_seq == 0x40, "an awake station: an identifier drawn for the owed path");
	CHECK(sq_sta.lock == 0 && r.a[0].xmitpriv.lock == 0, "an awake station: a lock left held");

	/* a station, or an address with no entry: not an AP's request to a station it serves */
	park_init(&r, WIFI_STATION_STATE | _FW_LINKED);
	CHECK(owe() == 0 && sq_sta.sa_query.sent == 0 && !sq_sta.sa_query.owed, "as a station: a request owed to its AP");
	park_init(&r, WIFI_AP_STATE | _FW_LINKED);
	CHECK(rtw_sa_query_owed(&r.a[0], nobody) == 0 && rtw_sa_query_owed(&r.a[0], NULL) == 0 && sq_sta.sa_query.sent == 0,
	      "an address with no entry: a request owed");

	/* a dozing station: on record and owed, told once, the station's wait armed, nothing sent */
	park_init(&r, WIFI_AP_STATE | _FW_LINKED);
	clock_ms = 7000;
	CHECK(owe() == 1, "a dozing station: its request goes out at once");
	CHECK(sq_sta.sa_query.sent == 1 && sq_sta.sa_query.owed && sq_sta.sa_query.tid[0] == 0x40 && sq_sta.sa_query_since == 7000,
	      "a dozing station: the request not on record as the procedure's first");
	CHECK(rtw_tim_map_is_set(&r.a[0], r.a[0].stapriv.tim_bitmap, 5) && rel.beacons == 1, "a dozing station: not told in the TIM");
	CHECK(sq_sta.dot11w_expire_timer.armed && sq_sta.dot11w_expire_timer.ms == 410 && sq_sta.sa_query_session == sq_sta.session,
	      "a dozing station: its wait not armed");
	CHECK(rel.sent == 0 && sq.requests == 0, "a dozing station: a request sent while it dozes");
	CHECK(sq_sta.lock == 0 && r.a[0].xmitpriv.lock == 0, "a dozing station: a lock left held");

	/* a retry while it dozes: a new identifier on record, the bit already set, no beacon update, the mark kept */
	clock_ms += 410;
	CHECK(owe() == 1 && sq_sta.sa_query.sent == 2 && sq_sta.sa_query.owed && sq_sta.sa_query_since == 7000,
	      "a retry while it dozes: not on record as the second try");
	CHECK(rel.beacons == 1 && sq_sta.dot11w_expire_timer.ms == 410 && rel.sent == 0, "a retry while it dozes: told again or sent");

	/* the release away from the operating channel: nothing sent, still owed */
	sq_where(&r, 1);
	CHECK(rtw_sa_query_release(&r.a[0], &sq_sta) == 0 && rel.sent == 0 && sq_sta.sa_query.owed, "released away from the channel");
	sq_where(&r, 0);

	/* no frame to be had: still owed, the timer left as it was */
	rel.refuse = 1;
	sq_sta.dot11w_expire_timer.ms = 410;
	CHECK(rtw_sa_query_release(&r.a[0], &sq_sta) == 0 && sq_sta.sa_query.owed && sq_sta.dot11w_expire_timer.ms == 410,
	      "a release with no frame: the request dropped, or the timer moved");
	CHECK(sq_sta.lock == 0, "a release with no frame: the station's lock left held");
	rel.refuse = 0;

	/* the release: the newest identifier, the mark taken, the retry interval armed */
	CHECK(rtw_sa_query_release(&r.a[0], &sq_sta) == 1 && rel.sent == 1 && rel.tid == 0x41, "the release: not sent, or not the newest identifier");
	CHECK(!sq_sta.sa_query.owed && sq_sta.sa_query.sent == 2 && sq_sta.dot11w_expire_timer.armed
	      && sq_sta.dot11w_expire_timer.ms == RTW_SA_QUERY_RETRY_MS, "the release: still owed, or not the retry interval armed");
	CHECK(rtw_sa_query_release(&r.a[0], &sq_sta) == 0 && rel.sent == 1, "the release twice");
	CHECK(rtw_sa_query_answer(&sq_sta.sa_query, 1, 0x40) && sq_sta.sa_query.sent == 0, "the answer to an older owed try");

	/* an owed request whose procedure ended before the release: nothing sent, the mark gone */
	park_init(&r, WIFI_AP_STATE | _FW_LINKED);
	owe();
	rtw_sa_query_settled(&sq_sta.sa_query);
	sq_sta.sa_query.owed = 1;
	CHECK(rtw_sa_query_release(&r.a[0], &sq_sta) == 0 && rel.sent == 0 && !sq_sta.sa_query.owed, "a release after the procedure ended");

	/* the entry handed to another association before the release: nothing sent, the new one's record clean */
	park_init(&r, WIFI_AP_STATE | _FW_LINKED);
	owe();
	session = sq_sta.session;
	sq_sta.session = session + 2;
	CHECK(rtw_sa_query_release(&r.a[0], &sq_sta) == 0 && rel.sent == 0 && !sq_sta.sa_query.owed && sq_sta.sa_query.sent == 0,
	      "a release for an earlier association");

	/* a request that went out at once to an awake station is not released again */
	park_init(&r, WIFI_AP_STATE | _FW_LINKED);
	sq_start();
	CHECK(sq.requests == 1 && rtw_sa_query_release(&r.a[0], &sq_sta) == 0 && rel.sent == 0, "an awake station's request released again");
}

/*
 * The longest one procedure stays open for a dozing station, whatever it
 * claims: the largest listen interval, every request owed, the answer
 * never comes. With no poll, five waits of 410 ms (2050). With each
 * request released at the last moment of its wait, the retry interval
 * more each time, the procedure meets its deadline, 2500 ms after its
 * first request: the fifth try is cut short and the verdict comes then.
 * So too when the station is awake for its fifth try, which goes out at
 * once. Every timer armed ends by the deadline. A station that never
 * dozes keeps its five retry intervals (1005 ms).
 */
static void test_sa_query_doze_longest(void)
{
	struct rig r;
	unsigned long t0;
	int fires, mode, released;

	for (mode = 0; mode < 3; mode++) {
		park_init(&r, WIFI_AP_STATE | _FW_LINKED);
		sq_sta.listen_interval = 65535;
		sq_doze = 1;
		released = 0;
		t0 = clock_ms;
		sq_start();
		CHECK(sq_sta.sa_query.owed && sq_sta.dot11w_expire_timer.ms == 410, "the longest procedure: the first request not owed at 410 ms");
		for (fires = 0; fires < 2 * RTW_SA_QUERY_TRIES && sq.verdicts == 0; fires++) {
			if (mode && sq_sta.sa_query.owed) {
				clock_ms += sq_sta.dot11w_expire_timer.ms - 1;
				released += rtw_sa_query_release(&r.a[0], &sq_sta);
				/* awake from then on: the fifth try goes out at once */
				if (mode == 2 && sq_sta.sa_query.sent == RTW_SA_QUERY_TRIES - 1)
					sq_sta.state = 0;
			}
			CHECK(!sq_sta.dot11w_expire_timer.armed || clock_ms + sq_sta.dot11w_expire_timer.ms <= t0 + 2500,
			      "the longest procedure: a timer armed past the deadline");
			if (!sq_fire())
				break;
		}
		sq_doze = 0;
		CHECK(sq.verdicts == 1 && sq_sta.sa_query.sent == 0, "the longest procedure: no verdict");
		CHECK(released == (mode == 0 ? 0 : mode == 1 ? RTW_SA_QUERY_TRIES : RTW_SA_QUERY_TRIES - 1) && rel.sent == released,
		      "the longest procedure: not every owed request released");
		CHECK(sq.requests == (mode == 2), "the longest procedure: a request sent at once to a dozing station");
		CHECK(clock_ms - t0 == (mode == 0 ? RTW_SA_QUERY_TRIES * 410 : 2500), "the longest procedure: open for another time");
		CHECK(clock_ms - t0 <= 2500, "the longest procedure: open past its deadline");
	}

	/* a station that never dozes, whatever it claims: five requests at once, the verdict a retry interval after the fifth */
	park_init(&r, WIFI_AP_STATE | _FW_LINKED);
	sq_sta.listen_interval = 65535;
	sq_sta.state = 0;
	sq_doze = 1;
	t0 = clock_ms;
	sq_start();
	for (fires = 0; fires < 2 * RTW_SA_QUERY_TRIES && sq.verdicts == 0; fires++)
		if (!sq_fire())
			break;
	sq_doze = 0;
	CHECK(sq.requests == RTW_SA_QUERY_TRIES && sq.verdicts == 1 && rel.sent == 0, "a station awake: not five requests, then the verdict");
	CHECK(clock_ms - t0 == RTW_SA_QUERY_TRIES * RTW_SA_QUERY_RETRY_MS, "a station awake: not five retry intervals");
}
/*
 * The radio away for longer than the deadline right after the first
 * request: the timer polls for the channel with no request and no verdict.
 * The time away is not charged: back on the channel, the deadline counts
 * from the return, every try gets its wait (none armed for 0 ms before the
 * fifth), and the longest procedure ends 2500 ms after the return.
 */
static void test_sa_query_doze_away(void)
{
	struct rig r;
	unsigned long back;
	int fires, released = 0;

	park_init(&r, WIFI_AP_STATE | _FW_LINKED);
	sq_sta.listen_interval = 65535;
	sq_doze = 1;
	sq_start();
	back = clock_ms;
	sq_where(&r, 1);
	for (fires = 0; fires < 20 && clock_ms - back < 3000; fires++)
		CHECK(sq_fire() == 1 && sq.verdicts == 0 && rel.sent == 0 && sq_sta.sa_query.sent == 1, "away: a request or a verdict");
	CHECK(clock_ms - back >= 3000 && sq_sta.dot11w_expire_timer.armed, "away: the timer stopped polling");

	back = clock_ms;
	r.dv.rf_ctl.opch_back_time = back;
	sq_where(&r, 0);
	rtw_sa_query_wake(&r.a[0]);
	for (fires = 0; fires < 2 * RTW_SA_QUERY_TRIES && sq.verdicts == 0; fires++) {
		if (sq_sta.sa_query.owed && sq_sta.dot11w_expire_timer.ms > 0) {
			clock_ms += sq_sta.dot11w_expire_timer.ms - 1;
			released += rtw_sa_query_release(&r.a[0], &sq_sta);
		}
		CHECK(!sq_sta.dot11w_expire_timer.armed || sq_sta.dot11w_expire_timer.ms > 0 || fires == 0
		      || sq_sta.sa_query.sent == RTW_SA_QUERY_TRIES, "back: a try before the fifth armed for 0 ms");
		CHECK(!sq_sta.dot11w_expire_timer.armed || clock_ms + sq_sta.dot11w_expire_timer.ms <= back + 2500,
		      "back: a timer armed past the deadline counted from the return");
		if (!sq_fire())
			break;
	}
	sq_doze = 0;
	CHECK(sq.verdicts == 1 && released == RTW_SA_QUERY_TRIES && rel.sent == released, "back: not five tries released, then the verdict");
	CHECK(clock_ms - back == 2500, "back: the procedure did not end at the deadline counted from the return");
}

/*
 * A station awake for its fifth try, which cannot be sent (no frame to be
 * had): the try is spent all the same, and the retry timer's re-arm for it
 * meets the deadline too.
 */
static void test_sa_query_doze_missed(void)
{
	struct rig r;
	unsigned long t0;
	int fires, released = 0;

	park_init(&r, WIFI_AP_STATE | _FW_LINKED);
	sq_sta.listen_interval = 65535;
	sq_doze = 1;
	t0 = clock_ms;
	sq_start();
	for (fires = 0; fires < 2 * RTW_SA_QUERY_TRIES && sq.verdicts == 0; fires++) {
		if (sq_sta.sa_query.owed) {
			clock_ms += sq_sta.dot11w_expire_timer.ms - 1;
			released += rtw_sa_query_release(&r.a[0], &sq_sta);
			if (sq_sta.sa_query.sent == RTW_SA_QUERY_TRIES - 1) {
				sq_sta.state = 0;
				sq_noframe = 1;
			}
		}
		CHECK(!sq_sta.dot11w_expire_timer.armed || clock_ms + sq_sta.dot11w_expire_timer.ms <= t0 + 2500,
		      "a fifth try not sent: a timer armed past the deadline");
		if (!sq_fire())
			break;
	}
	sq_doze = 0;
	sq_noframe = 0;
	CHECK(sq.verdicts == 1 && sq.requests == 0 && released == RTW_SA_QUERY_TRIES - 1, "a fifth try not sent: not four released, none sent, then the verdict");
	CHECK(clock_ms - t0 == 2500, "a fifth try not sent: the procedure did not end at the deadline");
}

static void test_sa_query(void)
{
	test_sa_query_role(WIFI_STATION_STATE | _FW_LINKED);
	test_sa_query_role(WIFI_AP_STATE | _FW_LINKED);
	test_sa_query_start_role(WIFI_STATION_STATE | _FW_LINKED);
	test_sa_query_start_role(WIFI_AP_STATE | _FW_LINKED);
	test_sa_query_owed_role(WIFI_AP_STATE | _FW_LINKED);
	test_sa_query_park_role();
	test_sa_query_doze_longest();
	test_sa_query_doze_away();
	test_sa_query_doze_missed();
}

/*
 * An AP's refusal of an association request of a station that has not
 * authenticated (OnAssocReq(), a class 2 frame, reason 6) is the same kind
 * of answer: it goes out through rtw_rx_answer_deauth() with its own
 * reason and takes the interface's one stamp, so a class 3 answer right
 * after it waits for the interval and the other way round, and it is
 * refused where the class 3 answer is (a scan holds the radio, the
 * interface is not linked).
 */
static void test_class2(void)
{
	struct rig r;

	rig_init(&r, WIFI_AP_STATE | _FW_LINKED);
	rtw_rx_answer_deauth(&r.a[0], (u8 *)PEER, WLAN_REASON_CLASS2_FRAME_FROM_NONAUTH_STA);
	CHECK(tx.deauth == 1 && tx.reason == WLAN_REASON_CLASS2_FRAME_FROM_NONAUTH_STA && !memcmp(tx.da, PEER, ETH_ALEN),
	      "class 2 answer: not sent, or not with its reason");
	CHECK(to_ds(&r.a[0]) == 0, "class 3 answer within the AP's interval after a class 2 one");
	clock_ms += 101;
	CHECK(to_ds(&r.a[0]) == 1 && tx.reason == WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA, "class 3 answer past the interval");
	rtw_rx_answer_deauth(&r.a[0], (u8 *)PEER, WLAN_REASON_CLASS2_FRAME_FROM_NONAUTH_STA);
	CHECK(tx.deauth == 2, "class 2 answer within the AP's interval after a class 3 one");
	clock_ms += 101;
	scan(&r, 0, 1);
	rtw_rx_answer_deauth(&r.a[0], (u8 *)PEER, WLAN_REASON_CLASS2_FRAME_FROM_NONAUTH_STA);
	CHECK(tx.deauth == 2, "class 2 answer while a scan holds the radio");
	scan(&r, 0, 0);
	rtw_rx_answer_deauth(&r.a[0], (u8 *)PEER, WLAN_REASON_CLASS2_FRAME_FROM_NONAUTH_STA);
	CHECK(tx.deauth == 3, "class 2 answer after the scan, past the interval");

	rig_init(&r, WIFI_AP_STATE);
	rtw_rx_answer_deauth(&r.a[0], (u8 *)PEER, WLAN_REASON_CLASS2_FRAME_FROM_NONAUTH_STA);
	CHECK(tx.deauth == 0, "class 2 answer from an AP that is not linked");
}

int main(void)
{
	test_places();
	test_per_interface();
	test_class2();
	test_ac_blocked();
	test_oper_ch();
	test_sa_query();
	if (failures) {
		printf("rx-answer-test: %d check(s) failed\n", failures);
		return 1;
	}
	printf("rx-answer-test: ok\n");
	return 0;
}
