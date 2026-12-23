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

#include "extract.h"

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
#ifdef HAVE_RX_MAY_ANSWER
		/* an answer waits for nothing: it is dropped where data is held, a key change aside */
		CHECK((rtw_rx_may_answer(&r.a[0]) == _TRUE) == !held, "answer, linked");
		CHECK(rtw_rx_may_answer(&r.a[1]) != _TRUE, "answer, no link");
#endif
	}
}

int main(void)
{
	test_places();
	test_per_interface();
	test_ac_blocked();
	if (failures) {
		printf("rx-answer-test: %d check(s) failed\n", failures);
		return 1;
	}
	printf("rx-answer-test: ok\n");
	return 0;
}
