// SPDX-License-Identifier: GPL-2.0
/*
 * The lifetime of a station entry: whether a holder that looked an entry up
 * can still use it after the entry was freed under it, and whether the table
 * is whole after every free.
 *
 * A station entry is one slot of the table's one block; a free hands the
 * slot back to the pool at once, in whatever context frees it, and the next
 * allocation zeroes it for another station. A holder that looked the entry
 * up before the free reads and writes the slot after it. The block stays
 * mapped, so no sanitizer sees that by itself: here a slot is poisoned while
 * it is in the pool (shim.h), and each case puts the free, by hand, between
 * a holder's lookup and its use. The module's own functions run: the
 * allocation, the lookups, the free and the table's teardown, and the
 * holders (extract.h, cut out of the source by the GNUmakefile).
 *
 * The free has two halves: one that takes the entry out of every structure
 * through which it can be found, in the caller's context
 * (rtw_sta_retire()), and one that hands the slot back (rtw_sta_reap()),
 * which is to run later, once no holder can still have it. A case that
 * needs those two by name calls sta_life_retire() and
 * sta_life_reap_pending(). On this source the free is the first half; the
 * table's work waits one grace period and asks the command thread, which
 * runs the second (rtw_sta_reap_work(), RTW_CMD_REQ_STA_REAP). A case that
 * looks between the halves calls them one by one (sta_life_retire_only(),
 * sta_life_reap_retired()).
 *
 * What stays unpoisoned in a slot of the pool is more than the node the pool
 * links through, because correct code reads more of a pooled slot:
 *   - the members rtw_stainfo_zero() keeps for the slot across stations (the
 *     adapter, the session, the timers, the queue work, the locks): the
 *     teardown walks every slot for its timers and work
 *     (rtw_stainfo_shutdown_all()), pooled or not;
 *   - what a free reads of an entry before its claim can tell the entry is
 *     no longer its caller's, so that a second free of the same entry, by
 *     session, is refused and not reported: the address, in
 *     "is_pre_link_sta = rtw_is_pre_link_sta(pstapriv, psta->cmn.mac_addr)",
 *     and the session and the hash node, in
 *     "!rtw_sta_session_live(psta->session) && rtw_is_list_empty(&psta->hash_list)"
 *     (rtw_sta_retire()).
 * Everything else of a station is poisoned (shim_pool_poison()).
 *
 * Cases named "guard" hold the windows that a free in two halves opens
 * (entries retired and not yet reaped when the command thread stops or the
 * table goes).
 *
 * Each case runs in a process of its own, so that a sanitizer report ends
 * that case only. The parent prints one line per case: green, or red with
 * the reason (a sanitizer report on a late access, a walk that does not
 * end, a slot, id or allocation not back at its baseline, a read section
 * still open where the grace period was waited for).
 */
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include "shim.h"

int shim_lock_errors;
int shim_warnings;
void (*enter_hook)(void);
_lock *enter_hook_at;
int enter_hook_skip;
long shim_live_allocs;
int shim_section_depth[CTX_NUM];
int shim_section_errors;
const char *shim_section_error;
/* the context a case runs now: a slot handed back while another context's section is open fails the case */
static enum shim_ctx shim_ctx_now = CTX_PROC;
static int shim_put_while_open;

/* declared without inline, as include/sta_info.h has them: the definitions below are then the external ones */
int rtw_stainfo_offset(struct sta_priv *stapriv, struct sta_info *sta);
struct sta_info *rtw_get_stainfo_by_offset(struct sta_priv *stapriv, int offset);
struct sta_info *rtw_get_stainfo_locked(struct sta_priv *pstapriv, const u8 *hwaddr);
struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr);
struct sta_info *rtw_get_bcmc_stainfo(_adapter *padapter);
u8 rtw_ssmps_wk_hdl(_adapter *adapter, struct ssmps_cmd_parm *ssmp_param);
void rtw_sta_media_status_rpt_cmd_hdl(_adapter *adapter, struct sta_media_status_rpt_cmd_parm *parm);
struct cmd_obj *shim_cmdq[SHIM_CMDS];
int shim_cmdq_n;
int shim_hal_calls;
int shim_auth_sent, shim_auth_status;
int shim_hal_xmits;
int shim_del_events;
u8 shim_del_addr[ETH_ALEN];
int shim_asocrsp_sent, shim_add_events;
struct sta_info shim_assoc_req_sta;
static void rtw_sta_session_restart(_adapter *a, struct sta_info *psta, bool asoc) { (void)a; (void)psta; (void)asoc; }

#include "extract_pool.h"

/* The pool's two functions, wrapped: a slot taken is unpoisoned, a slot given back is poisoned. */
static struct sta_info *shim_entry_get(struct sta_priv *pstapriv, const u8 *hwaddr, bool bcmc)
{
	struct sta_info *psta = rtw_sta_entry_get(pstapriv, hwaddr, bcmc);

	if (psta)
		shim_pool_unpoison(psta);
	return psta;
}

static void shim_entry_put(struct sta_priv *pstapriv, struct sta_info *psta)
{
	int c;

	for (c = 0; c < CTX_NUM; c++)
		if (c != (int)shim_ctx_now && shim_section_depth[c] > 0)
			shim_put_while_open++;
	rtw_sta_entry_put(pstapriv, psta);
	shim_pool_poison(psta);
}
#define rtw_sta_entry_get(p, a, b) shim_entry_get(p, a, b)
#define rtw_sta_entry_put(p, s) shim_entry_put(p, s)

void rtw_sta_reap_all(_adapter *padapter, bool table_goes);
void rtw_sta_reap_ripe(_adapter *padapter);
void rtw_cmd_request(_adapter *adapter, enum rtw_cmd_req req);
#include "extract.h"

#define UNPOISON(m) ASAN_UNPOISON_MEMORY_REGION(&(m), sizeof(m))
void shim_pool_poison(struct sta_info *psta)
{
	int i;

	ASAN_POISON_MEMORY_REGION(psta, sizeof(*psta));
	/* the members of struct sta_info's first group (shim.h says why each) */
	UNPOISON(psta->padapter);
	UNPOISON(psta->session);
	UNPOISON(psta->lock);
	UNPOISON(psta->list);
	UNPOISON(psta->hash_list);
	UNPOISON(psta->addba_retry_timer);
	UNPOISON(psta->dot11w_expire_timer);
	UNPOISON(psta->tx_q_work);
	UNPOISON(psta->cmn.mac_addr);
	/* the slot kept for a station: the pool reads it on the entries it holds (rtw_sta_entry_get()) */
	UNPOISON(psta->owed);
	UNPOISON(psta->owed_to);
	UNPOISON(psta->owed_until);
	/* the locks and per-TID members rtw_stainfo_zero() keeps */
	UNPOISON(psta->sta_recvpriv.lock);
	UNPOISON(psta->sta_recvpriv.defrag_q.lock);
	UNPOISON(psta->sta_xmitpriv.lock);
	UNPOISON(psta->sta_xmitpriv.tx_key_lock);
	UNPOISON(psta->sta_xmitpriv.vo_q.sta_pending.lock);
	UNPOISON(psta->sta_xmitpriv.vi_q.sta_pending.lock);
	UNPOISON(psta->sta_xmitpriv.be_q.sta_pending.lock);
	UNPOISON(psta->sta_xmitpriv.bk_q.sta_pending.lock);
	UNPOISON(psta->tx_queue.lock);
	UNPOISON(psta->sleep_q.lock);
	UNPOISON(psta->st_ctl.tracker_q.lock);
	for (i = 0; i < TID_NUM; i++) {
		UNPOISON(psta->recvreorder_ctrl[i].padapter);
		UNPOISON(psta->recvreorder_ctrl[i].reordering_ctrl_timer);
		UNPOISON(psta->recvreorder_ctrl[i].pending_recvframe_queue.lock);
	}
}

void shim_pool_unpoison(struct sta_info *psta)
{
	ASAN_UNPOISON_MEMORY_REGION(psta, sizeof(*psta));
}

/* the two names of the free's halves (see the head of this file): on this source, the free, and the work and the requests */
static bool sta_life_retire(_adapter *padapter, struct sta_info *psta, u32 session)
{
	return rtw_free_stainfo_session(padapter, psta, session);
}

/*
 * What runs after a free on its own, in order: the work queue gets to the
 * table's work (sta_life_work_run()), then the command thread, before its
 * next command, runs the requests made meanwhile (rtw_cmd_run_requests()).
 * The work runs in a process context of its own, with no section open.
 */
static void sta_life_work_run(_adapter *padapter)
{
	enum shim_ctx was = shim_ctx_now;

	shim_ctx_now = CTX_PROC;
	shim_work_run(&padapter->stapriv.sta_reap_work);
	shim_ctx_now = was;
}

static void sta_life_requests_run(_adapter *padapter)
{
	enum shim_ctx was = shim_ctx_now;

	shim_ctx_now = CTX_CMD;
	rtw_cmd_run_requests(padapter, &padapter->cmdpriv);
	shim_ctx_now = was;
}

static void sta_life_reap_pending(_adapter *padapter)
{
	sta_life_work_run(padapter);
	sta_life_requests_run(padapter);
}

/*
 * The first half alone and then the second, for a case that looks at the
 * entry between them: rtw_sta_retire(), and the second half as it comes
 * after a free (the work, then the requests).
 */
static struct rtw_sta_drain_arg retired_arg;

static bool sta_life_retire_only(_adapter *padapter, struct sta_info *psta, u32 session)
{
	return rtw_sta_retire(padapter, psta, &session, &retired_arg);
}

static void sta_life_reap_pending(_adapter *padapter);

static void sta_life_reap_retired(_adapter *padapter)
{
	sta_life_reap_pending(padapter);
}

/* ------------------------------------------------------------------ the table */

static _adapter *ad;
static const u8 bc_addr[ETH_ALEN] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

static void shim_timer_fn(void *ctx) { (void)ctx; }

/* A table as _rtw_init_sta_priv() sets it up for an AP, with the broadcast station taken. */
static void table_init(void)
{
	struct sta_priv *pstapriv;
	struct sta_info *psta;
	int i;

	ad = calloc(1, sizeof(*ad));
	ad->dvobj = calloc(1, sizeof(*ad->dvobj));
	ad->dvobj->padapters[0] = ad;
	ad->dvobj->iface_nums = 1;
	ad->dvobj->sta_tables = BIT(0);
	pstapriv = &ad->stapriv;
	pstapriv->padapter = ad;
	_rtw_init_listhead(&pstapriv->sta_retired);
	_rtw_init_listhead(&pstapriv->sta_ripe);
	pstapriv->sta_reap_work.func = rtw_sta_reap_work;
	ad->mlmeextpriv.mlmext_info.state = _HW_STATE_AP_;
	ad->mlmepriv.fw_state = WIFI_AP_STATE;
	ad->cmdThread = (void *)1;
	pstapriv->pallocated_stainfo_buf = rtw_zvmalloc(sizeof(struct sta_info) * NUM_STA + MEM_ALIGNMENT_OFFSET);
	pstapriv->pstainfo_buf = pstapriv->pallocated_stainfo_buf;
	_rtw_init_listhead(&pstapriv->free_sta_queue.queue);
	for (i = 0; i < NUM_STA; i++) {
		_rtw_init_listhead(&pstapriv->sta_hash[i]);
		psta = (struct sta_info *)(pstapriv->pstainfo_buf + i * sizeof(struct sta_info));
		_rtw_init_stainfo(psta);
		psta->padapter = ad;
		psta->addba_retry_timer.func = shim_timer_fn;
		psta->dot11w_expire_timer.func = shim_timer_fn;
		psta->tx_q_work.func = rtw_xmit_dequeue_callback; /* as rtw_stainfo_setup_deferred() sets it */
		rtw_list_insert_tail(&psta->list, get_list_head(&pstapriv->free_sta_queue));
		shim_pool_poison(psta);
	}
	_rtw_init_listhead(&pstapriv->asoc_list);
	_rtw_init_listhead(&pstapriv->auth_list);
	pstapriv->max_aid = NUM_STA;
	pstapriv->max_num_sta = NUM_STA;
	pstapriv->started_aid = 1;
	pstapriv->aid_bmp_len = NUM_STA / 8 + 1;
	pstapriv->sta_aid = rtw_zmalloc(pstapriv->max_aid * sizeof(struct sta_info *));
	pstapriv->sta_dz_bitmap = rtw_zmalloc(pstapriv->aid_bmp_len);
	pstapriv->tim_bitmap = rtw_zmalloc(pstapriv->aid_bmp_len);
	rtw_alloc_stainfo_entry(pstapriv, bc_addr, true);
}

/* what a case must leave as it found it */
struct table_state {
	int pool, asoc_sta_count, asoc_list_cnt, auth_list_cnt, macids, aids, bits;
};

static int walk_len(_list *head)
{
	_list *p = get_next(head);
	int n = 0;

	while (p != head && n <= NUM_STA) {
		p = get_next(p);
		n++;
	}
	return n;
}

static void table_state(struct table_state *s)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	int i;

	memset(s, 0, sizeof(*s));
	s->pool = walk_len(get_list_head(&pstapriv->free_sta_queue));
	s->asoc_sta_count = pstapriv->asoc_sta_count;
	s->asoc_list_cnt = pstapriv->asoc_list_cnt;
	s->auth_list_cnt = pstapriv->auth_list_cnt;
	for (i = 0; i < SHIM_MACID_NUM; i++)
		s->macids += ad->macid_ctl.used[i];
	for (i = 0; i < pstapriv->max_aid; i++)
		s->aids += pstapriv->sta_aid[i] != NULL;
	for (i = 0; i < pstapriv->aid_bmp_len; i++)
		s->bits += __builtin_popcount(pstapriv->sta_dz_bitmap[i]) + __builtin_popcount(pstapriv->tim_bitmap[i]);
}

static struct table_state baseline;
static long allocs_before;

/* a failure the parent turns into the case's line */
#define FAIL(...) do { fprintf(stderr, "case-fail: " __VA_ARGS__); fputc('\n', stderr); failed++; } while (0)
static int failed;

/* After a case: both lists end within NUM_STA steps, the table is back at its baseline, nothing is left allocated. */
static void table_check_and_free(void)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	struct table_state now;

	if (walk_len(&pstapriv->auth_list) > NUM_STA)
		FAIL("the authentication list does not walk back to its head");
	if (walk_len(&pstapriv->asoc_list) > NUM_STA)
		FAIL("the association list does not walk back to its head");
	table_state(&now);
	if (now.pool != baseline.pool)
		FAIL("%d slots in the pool, %d before", now.pool, baseline.pool);
	if (now.asoc_sta_count != baseline.asoc_sta_count)
		FAIL("station count %d, %d before", now.asoc_sta_count, baseline.asoc_sta_count);
	if (now.macids != baseline.macids)
		FAIL("%d HAL ids taken, %d before", now.macids, baseline.macids);
	if (now.aids != baseline.aids)
		FAIL("%d association ids taken, %d before", now.aids, baseline.aids);
	if (now.bits != baseline.bits)
		FAIL("%d bits set in the sleep and TIM bitmaps, %d before", now.bits, baseline.bits);
	if (shim_put_while_open)
		FAIL("a slot went back to the pool while a read section open at the free was still open");
	if (shim_section_errors)
		FAIL("%s", shim_section_error ? shim_section_error : "a read section closed that was not open");
	if (shim_lock_errors)
		FAIL("a lock taken twice or let go untaken");
	_rtw_free_sta_priv(pstapriv);
	if (shim_live_allocs != allocs_before)
		FAIL("%ld allocations left after the table went", shim_live_allocs - allocs_before);
	free(ad->dvobj);
	free(ad);
	ad = NULL;
}

/* ------------------------------------------------------------------ helpers */

static u8 sta_addr[NUM_STA + 8][ETH_ALEN];

static struct sta_info *sta_new(int n, u32 *session)
{
	struct sta_info *psta;

	sta_addr[n][0] = 0x02;
	sta_addr[n][4] = 0x10;
	sta_addr[n][5] = (u8)n;
	psta = rtw_alloc_stainfo(&ad->stapriv, sta_addr[n]);
	if (psta && session)
		*session = psta->session;
	return psta;
}

/* an associated station of the AP: on the association list, with its association id */
static struct sta_info *sta_assoc(int n, u32 *session)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	struct sta_info *psta = sta_new(n, session);

	psta->state |= _FW_LINKED;
	psta->cmn.aid = (u16)(n + 1);
	pstapriv->sta_aid[n] = psta;
	rtw_list_insert_tail(&psta->asoc_list, &pstapriv->asoc_list);
	pstapriv->asoc_list_cnt++;
	return psta;
}

/* the free a case puts between a holder's lookup and its use */
static struct sta_info *hook_sta;
static u32 hook_session;
static enum shim_ctx hook_ctx;

static void hook_retire(void)
{
	enum shim_ctx was = shim_ctx_now;

	shim_ctx_now = hook_ctx;
	shim_section_enter(hook_ctx);
	sta_life_retire(ad, hook_sta, hook_session);
	shim_section_exit(hook_ctx);
	shim_ctx_now = was;
}

static void arm_retire(_lock *at, enum shim_ctx ctx, struct sta_info *psta, u32 session)
{
	enter_hook_at = at;
	enter_hook = hook_retire;
	enter_hook_skip = 0;
	hook_ctx = ctx;
	hook_sta = psta;
	hook_session = session;
}

/*
 * The command thread: each queued command in order, through the handler
 * rtw_drvextra_cmd_hdl() calls for its id, then freed as rtw_free_cmd_obj()
 * frees it (the parameter's buffer when it has a size, as every one of these
 * three has: the entry and the session the command was made for).
 */
static void cmd_thread_run(void)
{
	int i;

	shim_ctx_now = CTX_CMD;
	for (i = 0; i < shim_cmdq_n; i++) {
		struct cmd_obj *c = shim_cmdq[i];
		struct drvextra_cmd_parm *p = (struct drvextra_cmd_parm *)c->parmbuf;

		switch (p->ec_id) {
		case SSMPS_WK_CID:
			rtw_ssmps_wk_hdl(ad, (struct ssmps_cmd_parm *)p->pbuf);
			break;
		case DM_RA_MSK_WK_CID:
			rtw_dm_ra_mask_hdl(ad, (struct rtw_sta_cmd_ref *)p->pbuf);
			break;
		case STA_MSTATUS_RPT_WK_CID:
			rtw_sta_media_status_rpt_cmd_hdl(ad, (struct sta_media_status_rpt_cmd_parm *)p->pbuf);
			break;
		}
		if (p->size)
			rtw_mfree(p->pbuf, p->size);
		rtw_mfree(p, sizeof(*p));
		rtw_mfree(c, sizeof(*c));
	}
	shim_cmdq_n = 0;
	shim_ctx_now = CTX_PROC;
}

/* ------------------------------------------------------------------ cases */

/*
 * A command made for an associated station carries the entry's pointer and
 * waits in the queue; the AP stops (the command thread frees every entry)
 * before the command runs. The handler then acts on a slot in the pool.
 */
static void queued_command_after_free(int which)
{
	u32 session;
	struct sta_info *psta = sta_assoc(1, &session);

	if (which == SSMPS_WK_CID)
		rtw_ssmps_wk_cmd(ad, psta, 1, 1);
	else if (which == DM_RA_MSK_WK_CID)
		rtw_dm_ra_mask_wk_cmd(ad, (u8 *)psta);
	else
		rtw_sta_media_status_rpt_cmd(ad, psta, session, 1);
	shim_ctx_now = CTX_CMD;
	rtw_free_all_stainfo(ad);
	shim_ctx_now = CTX_PROC;
	sta_life_reap_pending(ad);
	cmd_thread_run();
}

/*
 * A station that is on the authentication list sends an Authentication
 * frame again (open system, the first frame). The receive walk finds its
 * entry (OnAuth()); the expiry of the authentication list, in the timer,
 * frees the same entry by its session before the walk links it on the list
 * again. Failed, while the free gave the slot back at once, as a late
 * access to the slot; once the slot is handed out, the link cuts the list.
 */
static void case_auth_linked_after_free(void)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	union recv_frame rf;
	u8 frame[WLAN_HDR_A3_LEN + 6] = { 0xb0, 0x00 };
	u32 session;
	struct sta_info *psta = sta_new(1, &session);

	/* authenticated once: on the list, waiting for its association */
	psta->state = WIFI_FW_AUTH_SUCCESS;
	rtw_list_insert_tail(&psta->auth_list, &pstapriv->auth_list);
	pstapriv->auth_list_cnt++;
	pstapriv->auth_to = 3;
	pstapriv->assoc_to = 3;
	ad->mlmepriv.fw_state |= WIFI_ASOC_STATE;
	/* the frame: from the station, algorithm 0 (open system), sequence 1 */
	memcpy(frame + 10, sta_addr[1], ETH_ALEN);
	frame[WLAN_HDR_A3_LEN + 2] = 1;
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = frame;
	rf.u.hdr.len = sizeof(frame);

	shim_ctx_now = CTX_RX;
	shim_section_enter(CTX_RX);
	arm_retire(&pstapriv->auth_list_lock, CTX_TIMER, psta, session);
	OnAuth(ad, &rf);
	shim_section_exit(CTX_RX);
	shim_ctx_now = CTX_PROC;
	sta_life_reap_pending(ad);
	/* the station's entry, if the walk kept one, goes as an AP's stop frees it */
	rtw_free_all_stainfo(ad);
	sta_life_reap_pending(ad);
}

/*
 * An authenticated station sends its Association Request. The receive walk
 * finds its entry by address (OnAssocReq()), takes an association id for
 * it, takes it off the authentication list and links it on the association
 * list; the expiry of the authentication list frees the same entry by its
 * session, in the timer, before the walk takes the association list's
 * lock. Failed, while the free gave the slot back at once, as a late
 * access to the slot; once the slot is handed out, the link cuts the
 * association list.
 */
static void case_assoc_linked_after_free(void)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	WLAN_BSSID_EX *cur = &ad->mlmeextpriv.mlmext_info.network;
	union recv_frame rf;
	/* header, capability, listen interval, then one element: the SSID */
	u8 frame[WLAN_HDR_A3_LEN + 4 + 3] = { 0x00, 0x00 };
	u32 session;
	struct sta_info *psta = sta_new(1, &session);

	psta->state = WIFI_FW_AUTH_SUCCESS;
	rtw_list_insert_tail(&psta->auth_list, &pstapriv->auth_list);
	pstapriv->auth_list_cnt++;
	pstapriv->expire_to = 3;
	ad->mlmepriv.fw_state |= WIFI_ASOC_STATE;
	cur->Ssid.SsidLength = 1;
	cur->Ssid.Ssid[0] = 'a';
	memcpy(frame + 10, sta_addr[1], ETH_ALEN);
	frame[WLAN_HDR_A3_LEN + 4] = 0;
	frame[WLAN_HDR_A3_LEN + 5] = 1;
	frame[WLAN_HDR_A3_LEN + 6] = 'a';
	memset(&rf, 0, sizeof(rf));
	rf.u.hdr.rx_data = frame;
	rf.u.hdr.len = sizeof(frame);

	shim_ctx_now = CTX_RX;
	shim_section_enter(CTX_RX);
	arm_retire(&pstapriv->asoc_list_lock, CTX_TIMER, psta, session);
	OnAssocReq(ad, &rf);
	shim_section_exit(CTX_RX);
	shim_ctx_now = CTX_PROC;
	sta_life_reap_pending(ad);
	rtw_free_all_stainfo(ad);
	sta_life_reap_pending(ad);
}

/*
 * A station joins an AP: from the join's result until the join event, its
 * frames for the AP are held on the AP's entry's own queue
 * (rtw_xmit_queue_set()). The transmit path has the entry from the frame's
 * attribute; the disconnect, on the command thread, frees the entry before
 * the path takes the queue's lock (xmit_enqueue()). Failed, while the free
 * gave the slot back at once, as a late access to the slot; a frame queued
 * into a slot in the pool is lost when the next allocation starts the queue
 * over.
 */
static void case_frame_queued_after_free(void)
{
	u32 session;
	struct sta_info *psta = sta_new(1, &session);
	struct xmit_frame *f = rtw_zmalloc(sizeof(*f));

	rtw_xmit_queue_set(psta);
	f->attrib.psta = psta;
	shim_ctx_now = CTX_PROC;
	shim_section_enter(CTX_PROC);
	arm_retire(&psta->tx_queue.lock, CTX_CMD, psta, session);
	if (xmit_enqueue(ad, f) == _FALSE)
		rtw_hal_xmit(ad, f);
	/* the entry is retired and not yet reaped: nothing is held back on it from here */
	if (!rtw_is_list_empty(&psta->tx_queue.queue))
		FAIL("a frame was held back on a retired entry's queue");
	shim_section_exit(CTX_PROC);
	sta_life_reap_pending(ad);
	rtw_free_all_stainfo(ad);
	sta_life_reap_pending(ad);
}

/*
 * The join event lets the held frames go: it queues the entry's work
 * (rtw_xmit_queue_clear()). The disconnect, next on the command thread,
 * frees the entry; the work then runs on the slot (xmit_dequeue()), and once
 * the slot is handed out, it sends the next station's held frames. The
 * work runs after the free has been reaped: the reap leaves none queued.
 */
static void case_queue_work_after_free(void)
{
	u32 session;
	struct sta_info *psta = sta_new(1, &session);
	struct xmit_frame *f = rtw_zmalloc(sizeof(*f));

	rtw_xmit_queue_set(psta);
	f->attrib.psta = psta;
	if (xmit_enqueue(ad, f) == _FALSE)
		rtw_hal_xmit(ad, f);
	shim_ctx_now = CTX_CMD;
	rtw_xmit_queue_clear(psta);
	sta_life_retire(ad, psta, session);
	sta_life_reap_pending(ad);
	shim_ctx_now = CTX_PROC;
	shim_work_run(&psta->tx_q_work);
	rtw_free_all_stainfo(ad);
	sta_life_reap_pending(ad);
}

/*
 * The expiry walks the associated stations under the list's lock and keeps
 * the ones gone quiet by their offset in the table; after the unlock it
 * takes each back by that offset alone (rtw_get_stainfo_by_offset()), takes
 * it off the list, and has it deauthenticated and deleted. The station's
 * own leaving frees the entry between the walk and the delete loop, on the
 * command thread. The hook lets the walk's own acquisition of the list's
 * lock pass and fires on the delete loop's.
 */
static struct sta_info *expiry_quiet_station(u32 *session)
{
	struct sta_info *psta = sta_assoc(1, session);

	/* nothing received since the last pass, one pass left, awake, no aggregation */
	ad->stapriv.expire_to = 5;
	psta->expire_to = 1;
	return psta;
}

/* failed, while the free gave the slot back at once, as a late access to the slot */
static void case_expiry_after_free(void)
{
	u32 session;
	struct sta_info *psta = expiry_quiet_station(&session);

	shim_ctx_now = CTX_TIMER;
	arm_retire(&ad->stapriv.asoc_list_lock, CTX_CMD, psta, session);
	enter_hook_skip = 1;
	expire_timeout_chk(ad);
	shim_ctx_now = CTX_PROC;
	sta_life_reap_pending(ad);
	rtw_free_all_stainfo(ad);
	sta_life_reap_pending(ad);
}

/*
 * The same, with new stations drawn from the pool and associated while the
 * expiry runs, right after the free. Every timer of the driver runs its
 * callback in a read section (timer_hdl()), and a free's slot goes back to
 * the pool only one grace period after its first half (rtw_sta_reap_work()):
 * no draw hands the freed slot out while the expiry runs, so the offsets it
 * kept name no new station, and it deletes none. Once the section has
 * closed and the grace period passed, the slot comes back.
 */
/* the number of the last station drawn under the expiry */
static int drawn_n;

static void hook_retire_and_draw(void)
{
	struct sta_info *slot = hook_sta;
	int n;

	hook_retire();
	shim_ctx_now = CTX_CMD;
	for (n = 2; n < NUM_STA + 8; n++) {
		u32 s;
		struct sta_info *p = sta_new(n, &s);

		if (!p)
			break;
		if (p == slot)
			FAIL("the freed slot was handed out while the expiry ran");
		p->state |= _FW_LINKED;
		rtw_list_insert_tail(&p->asoc_list, &ad->stapriv.asoc_list);
		ad->stapriv.asoc_list_cnt++;
		drawn_n = n;
	}
	shim_ctx_now = CTX_TIMER;
}

static void case_expiry_after_reuse(void)
{
	u32 session;
	struct sta_info *psta = expiry_quiet_station(&session), *p;
	int n;

	shim_ctx_now = CTX_TIMER;
	arm_retire(&ad->stapriv.asoc_list_lock, CTX_CMD, psta, session);
	enter_hook = hook_retire_and_draw;
	enter_hook_skip = 1;
	/* the read section timer_hdl() holds around every timer's callback */
	shim_section_enter(CTX_TIMER);
	expire_timeout_chk(ad);
	shim_section_exit(CTX_TIMER);
	shim_ctx_now = CTX_PROC;
	if (drawn_n < 2)
		FAIL("no station was drawn from the pool while the expiry ran");
	if (shim_del_events)
		FAIL("the expiry deleted a station it did not find quiet");
	for (n = 2; n <= drawn_n; n++) {
		struct sta_info *next = rtw_get_stainfo(&ad->stapriv, sta_addr[n]);

		if (!next || rtw_is_list_empty(&next->asoc_list))
			FAIL("the expiry took a station drawn under it off the association list");
	}
	sta_life_reap_pending(ad);
	if (drawn_n + 1 < NUM_STA + 8) {
		u32 s;

		p = sta_new(drawn_n + 1, &s);
		if (p != psta)
			FAIL("the freed slot did not come back once the expiry was done");
	}
	rtw_free_all_stainfo(ad);
	sta_life_reap_pending(ad);
}

static void case_smps_command_after_free(void) { queued_command_after_free(SSMPS_WK_CID); }
static void case_rate_mask_command_after_free(void) { queued_command_after_free(DM_RA_MSK_WK_CID); }
static void case_media_status_command_after_free(void) { queued_command_after_free(STA_MSTATUS_RPT_WK_CID); }

/*
 * A data frame from an associated station says it goes to sleep, and the
 * receive walk marks the station asleep (stop_sta_xmit()): its state, its
 * bit in the sleep bitmap by its association id, its queued frames moved to
 * its sleep queue. The command thread ends the association between the
 * walk's lookup and that marking. Failed, while the free gave the slot back
 * at once, as a late access to the slot: the bit would then be set by an id
 * the free already released, and stay.
 */
static void case_sleep_bit_after_free(void)
{
	u32 session;
	struct sta_info *psta;

	sta_assoc(1, &session);
	shim_ctx_now = CTX_RX;
	shim_section_enter(CTX_RX);
	psta = rtw_get_stainfo(&ad->stapriv, sta_addr[1]);
	arm_retire(&ad->xmitpriv.lock, CTX_CMD, psta, session);
	stop_sta_xmit(ad, psta);
	shim_section_exit(CTX_RX);
	shim_ctx_now = CTX_PROC;
	sta_life_reap_pending(ad);
}

/*
 * The table's teardown while entries are retired and not yet reaped: every
 * one is back in the pool before the block goes, and nothing they held is
 * left allocated.
 */
/*
 * An AP's station is named by the two HAL tables indexed by its id from its
 * association on: phydm's station table (update_sta_info_apmode()) and the
 * id table's pointer (rtw_alloc_macid()). The first half of its free takes
 * it out of both, so no reader of either reaches the slot once the pool has
 * handed it to another station; the id and the association id stay the
 * entry's until the second half, so no other entry takes them while a late
 * holder can still use them.
 */
static void case_hal_slots_after_retire(void)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	u32 session;
	struct sta_info *psta = sta_assoc(3, &session);
	u8 id = psta->cmn.mac_id;

	rtw_hal_set_odm_var(ad, HAL_ODM_STA_INFO, psta, _TRUE);
	if (!id || ad->macid_ctl.sta[id] != psta || ad->phydm_sta_info[id] != &psta->cmn) {
		FAIL("setup: the station holds no id named in both tables");
		return;
	}
	if (!sta_life_retire_only(ad, psta, session)) {
		FAIL("setup: the retire did not take the entry");
		return;
	}
	if (ad->phydm_sta_info[id])
		FAIL("the phydm station table still names the entry after its retire");
	else if (ad->macid_ctl.sta[id])
		FAIL("the id table still names the entry after its retire");
	else if (!ad->macid_ctl.used[id])
		FAIL("the retire gave back the HAL id");
	else if (pstapriv->sta_aid[3] != psta)
		FAIL("the retire gave back the association id");
	sta_life_reap_retired(ad);
}

static void case_teardown_with_retired(void)
{
	u32 s1, s2;
	struct sta_info *a = sta_assoc(1, &s1), *b = sta_new(2, &s2);
	struct xmit_frame *f = rtw_zmalloc(sizeof(*f));

	rtw_list_insert_tail(&f->list, &a->tx_queue.queue);
	sta_life_retire(ad, a, s1);
	sta_life_retire(ad, b, s2);
	rtw_stainfo_shutdown_all(&ad->stapriv);
}

/*
 * The command thread stopped with entries retired: the stop leaves none of
 * them waiting for a reap that no thread will run.
 */
static void case_thread_stop_with_retired(void)
{
	u32 s1;
	struct sta_info *a = sta_assoc(1, &s1);

	sta_life_retire(ad, a, s1);
	rtw_stop_cmd_thread(ad);
}

/*
 * The removal path: the command thread stops for the last time, and the AP's
 * stop frees every entry after that (in process context). Those entries are
 * back in the pool before the block goes, though no thread runs a reap: by
 * the first step of the adapter's free (rtw_stainfo_shutdown_all(), from
 * rtw_free_drv_sw()), which the case runs before it counts the pool.
 */
static void case_retire_after_last_stop(void)
{
	u32 s1, s2;

	sta_assoc(1, &s1);
	sta_assoc(2, &s2);
	rtw_stop_cmd_thread(ad);
	rtw_stop_cmd_thread(ad);
	rtw_free_all_stainfo(ad);
	rtw_stainfo_shutdown_all(&ad->stapriv);
}

/*
 * The teardown's first step runs twice: at the head of the adapter's free
 * and again inside the table's free. An entry retired in between is reaped
 * by the second run, and the work of a table whose teardown began is not
 * scheduled again.
 */
static void case_shutdown_twice(void)
{
	u32 s1;
	struct sta_info *a = sta_assoc(1, &s1);

	rtw_stainfo_shutdown_all(&ad->stapriv);
	sta_life_retire(ad, a, s1);
	if (ad->stapriv.sta_reap_work.pending)
		FAIL("the work was scheduled on a table whose teardown began");
	rtw_stainfo_shutdown_all(&ad->stapriv);
}

/*
 * The init fails before the table was set up: its free runs on a table of
 * zeroes and touches nothing.
 */
static void case_init_error_path(void)
{
	struct sta_priv *empty = calloc(1, sizeof(*empty));

	rtw_stainfo_shutdown_all(empty);
	_rtw_free_sta_priv(empty);
	free(empty);
}

/*
 * A join's result through the entry the join's prehandle looked up, after
 * the free (rtw_joinbss_event_prehandle(), rtw_xmit_queue_set()): the queue
 * of an entry going back to the pool is never enabled, so no frame is held
 * on it. Failed, while the free gave the slot back at once, as a late
 * access to the slot.
 */
static void case_queue_set_after_free(void)
{
	u32 session;
	struct sta_info *psta = sta_new(1, &session);

	sta_life_retire(ad, psta, session);
	rtw_xmit_queue_set(psta);
	if (psta->tx_q_enable)
		FAIL("the transmit queue of a freed entry was enabled");
	sta_life_reap_pending(ad);
}

/*
 * The join event through the entry it looked up, after the free
 * (mlmeext_joinbss_event_callback(), rtw_xmit_queue_clear()): no work is
 * armed on an entry going back to the pool, and its queue is left as the
 * free left it. Failed, while the free gave the slot back at once, as a
 * late access to the slot.
 */
static void case_queue_clear_after_free(void)
{
	u32 session;
	struct sta_info *psta = sta_new(1, &session);

	rtw_xmit_queue_set(psta);
	sta_life_retire(ad, psta, session);
	rtw_xmit_queue_clear(psta);
	if (psta->tx_q_work.pending)
		FAIL("the queue's work was armed on a freed entry");
	else if (!psta->tx_q_enable)
		FAIL("the transmit queue of a freed entry was switched");
	sta_life_reap_pending(ad);
}

/*
 * phydm's row of an AP's station is set by a setter that looked the entry
 * up before its free (OnAssocReq()'s sta_info_update(), the join event's
 * callback): after the free, no row names the entry, wherever the setter
 * fell. Failed, while the free gave the slot back at once, as a late
 * access to the slot.
 */
static void case_hal_row_set_after_free(void)
{
	u32 session;
	struct sta_info *psta = sta_assoc(3, &session);
	u8 id = psta->cmn.mac_id;
	void *row = &psta->cmn;
	int i;

	sta_life_retire(ad, psta, session);
	rtw_hal_set_odm_var(ad, HAL_ODM_STA_INFO, psta, _TRUE);
	sta_life_reap_pending(ad);
	for (i = 0; i < SHIM_MACID_NUM; i++)
		if (ad->phydm_sta_info[i] == row)
			FAIL("phydm's row %d names the entry after its free (its id was %d)", i, id);
}

/*
 * Every slot taken, then freed one by one while the command thread is busy
 * (the work queue gets to the table's work once in between). A station's
 * frame in the meantime finds no slot, as with a full table: the frees do
 * not give their slots back before the command thread's next turn. That
 * turn gives back every one in one run of the requests, and leaves no
 * request standing.
 */
static void case_frees_while_thread_busy(void)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	struct sta_info *p[NUM_STA], *late;
	u32 s[NUM_STA];
	int n = 0, i;

	while (n < NUM_STA && (p[n] = sta_new(n + 1, &s[n])) != NULL)
		n++;
	shim_ctx_now = CTX_CMD;
	for (i = 0; i < n; i++) {
		sta_life_retire(ad, p[i], s[i]);
		if (i == n / 2)
			sta_life_work_run(ad);
	}
	shim_ctx_now = CTX_PROC;
	late = sta_new(n + 1, NULL);
	if (late) {
		FAIL("a station took a slot before the command thread's turn, %d frees in", n);
		rtw_free_stainfo(ad, late);
	}
	sta_life_work_run(ad);
	sta_life_requests_run(ad);
	if (walk_len(get_list_head(&pstapriv->free_sta_queue)) != baseline.pool)
		FAIL("%d slots in the pool after one run of the requests, %d before",
		     walk_len(get_list_head(&pstapriv->free_sta_queue)), baseline.pool);
	if (ad->cmdpriv.requests)
		FAIL("a request still set after the run: %#lx", ad->cmdpriv.requests);
}

/*
 * What a holder of the group entry does with its pointer, as the driver
 * does it: a group frame's packet number drawn by the robust management
 * path (xmitframe_coalesce(), AES_IV() under tx_key_lock, which does not
 * look at the hold), and a data frame bound to the entry
 * (rtw_xmit_set_key_sec_attrib()'s first lines: under tx_key_lock, a held
 * byte refuses the frame, else the frame carries the byte).
 */
static u64 group_draw(struct sta_info *psta)
{
	u64 pn;

	spin_lock_bh(&psta->sta_xmitpriv.tx_key_lock);
	pn = psta->dot11txpn.val;
	psta->dot11txpn.val = pn + 1;
	spin_unlock_bh(&psta->sta_xmitpriv.tx_key_lock);
	return pn;
}

static int group_bind(struct sta_info *psta, u8 *gen)
{
	int bound;

	spin_lock_bh(&psta->sta_xmitpriv.tx_key_lock);
	*gen = psta->sta_xmitpriv.tx_key_gen;
	bound = !rtw_tx_key_held(*gen);
	spin_unlock_bh(&psta->sta_xmitpriv.tx_key_lock);
	return bound;
}

/*
 * A restart, as its callers call it (rtw_init_bcmc_stainfo() on an adapter
 * that has its group entry): the table names the same entry after it, under
 * a new session (what tells a holder of the old one the restart came).
 */
static bool group_restart(struct sta_info *bcmc)
{
	u32 session = bcmc->session;

	if (rtw_init_bcmc_stainfo(ad) != _SUCCESS || ad->stapriv.bcmc_entry != bcmc) {
		FAIL("a restart of the group entry made a new one, or none");
		return false;
	}
	if (bcmc->session == session) {
		FAIL("a restart of the group entry kept its session");
		return false;
	}
	return true;
}

/*
 * The group entry is the table's for the adapter's whole life: an AP's stop
 * and start, and a change of mode, start it over in place
 * (rtw_init_bcmc_stainfo() on an adapter that has one), and nothing frees
 * it. With every slot taken and the command thread busy, so that the
 * stations the stop freed are not back in the pool yet, the AP stops (its
 * stations freed, its group entry started over) and starts at once (the
 * group entry started over again): the start asks for no slot, the entry is
 * the same one, still found by its address, and its bits in the power-save
 * maps (buffered group frames) went with its sleep queue.
 */
static void case_group_entry_full_table(void)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	struct sta_info *bcmc = rtw_get_bcmc_stainfo(ad);
	int n = 0;

	while (n < NUM_STA && sta_new(n + 1, NULL))
		n++;
	rtw_tim_map_set(ad, pstapriv->tim_bitmap, 0);
	rtw_tim_map_set(ad, pstapriv->sta_dz_bitmap, 0);
	shim_ctx_now = CTX_CMD;
	rtw_free_all_stainfo(ad);
	if (!group_restart(bcmc))
		goto out;
	shim_ctx_now = CTX_PROC;
	if (!group_restart(bcmc))
		goto out;
	if (rtw_get_stainfo(pstapriv, bc_addr) != bcmc)
		FAIL("the group entry is not found by its address after the AP's stop and start, %d stations in", n);
	else if ((pstapriv->tim_bitmap[0] & 1) || (pstapriv->sta_dz_bitmap[0] & 1))
		FAIL("the group's bits in the power-save maps outlived its sleep queue");
out:
	shim_ctx_now = CTX_PROC;
	sta_life_reap_pending(ad);
}

/*
 * A holder that looked the group entry up before a restart acts between
 * any two of its steps: at the entry to each lock the restart takes, each
 * time it takes it (enter_hook_skip counts them). hook_group_check() is
 * what the case checks there.
 */
static struct sta_info *hook_group;
static u32 hook_group_session;
static u64 hook_drawn_max;
static int hook_fired, hook_draw_low, hook_bound;

static void hook_group_check(void)
{
	u64 pn = group_draw(hook_group);
	u8 gen;

	hook_fired++;
	if (pn <= hook_drawn_max)
		hook_draw_low++;
	else
		hook_drawn_max = pn;
	/* under way: the session moved in the restart's first step, with the hold */
	if (hook_group->session != hook_group_session && group_bind(hook_group, &gen))
		hook_bound++;
}

/* the restart once per lock entry, the holder acting at that entry: the number of restarts run, -1 when one made a new entry */
static int group_restart_each_step(struct sta_info *bcmc)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	_lock *at[] = {
		&pstapriv->sta_hash_lock, &bcmc->sta_xmitpriv.tx_key_lock, &ad->xmitpriv.lock, &bcmc->lock,
		&bcmc->sta_recvpriv.defrag_q.lock, &bcmc->tx_queue.lock, &pstapriv->asoc_list_lock,
		&pstapriv->auth_list_lock, &bcmc->st_ctl.tracker_q.lock,
	};
	unsigned int i;
	int skip, runs = 0;
	bool restarted;

	hook_group = bcmc;
	for (i = 0; i < sizeof(at) / sizeof(at[0]); i++) {
		for (skip = 0; skip < 16; skip++) {
			hook_fired = 0;
			hook_group_session = bcmc->session;
			hook_drawn_max = group_draw(bcmc);
			enter_hook_at = at[i];
			enter_hook = hook_group_check;
			enter_hook_skip = skip;
			restarted = group_restart(bcmc);
			runs++;
			enter_hook_at = NULL;
			enter_hook = NULL;
			if (!restarted)
				return -1;
			if (!hook_fired)
				break;
		}
	}
	return runs;
}

/*
 * The group entry's packet number is one counter under one lock for the
 * table's whole life: a draw at any step of a restart, by a holder of the
 * entry, and every draw after it, by whoever looks the entry up then,
 * returns a number above every number drawn before. The robust management
 * path draws without looking at the hold, so nothing but the order of the
 * restart's steps keeps a number from coming twice under one key.
 */
static void case_group_restart_draws(void)
{
	struct sta_info *bcmc = rtw_get_bcmc_stainfo(ad);
	u64 before, after;

	bcmc->dot11txpn.val = 1000;
	hook_draw_low = 0;
	if (group_restart_each_step(bcmc) < 0)
		return;
	before = group_draw(bcmc);
	if (!group_restart(bcmc))
		return;
	after = group_draw(rtw_get_bcmc_stainfo(ad));
	if (after <= before)
		FAIL("a draw after the restart returned %llu, at or below %llu drawn before",
		     (unsigned long long)after, (unsigned long long)before);
	else if (hook_draw_low)
		FAIL("%d draws during a restart returned a number at or below one drawn before", hook_draw_low);
}

/*
 * A frame bound to the group entry before a restart carries a byte that the
 * restart leaves behind: the frame is stale after it (encrypted by the MAC,
 * it is dropped, not sent under a number the restart may draw again). And
 * the restart leaves the entry taking frames again.
 */
static void case_group_restart_stale(void)
{
	struct sta_info *bcmc = rtw_get_bcmc_stainfo(ad);
	u8 gen, after;

	if (!group_bind(bcmc, &gen)) {
		FAIL("setup: the group entry refused a frame before its restart");
		return;
	}
	if (!group_restart(bcmc))
		return;
	if (!rtw_tx_key_frame_stale(bcmc->sta_xmitpriv.tx_key_gen, gen, 1, 0))
		FAIL("a frame bound before the restart is current after it");
	else if (!group_bind(bcmc, &after))
		FAIL("the group entry still refuses frames after its restart");
}

/*
 * From the restart's first step to its last, a data frame bound to the
 * group entry is refused: the entry's key copies, cipher and number are
 * being set again, and a frame bound meanwhile would take them half set.
 */
static void case_group_restart_bind(void)
{
	struct sta_info *bcmc = rtw_get_bcmc_stainfo(ad);
	int runs;

	hook_bound = 0;
	runs = group_restart_each_step(bcmc);
	if (runs > 0 && hook_bound)
		FAIL("%d frames were bound to the group entry during its restart, %d restarts", hook_bound, runs);
}

/*
 * An AP that becomes a station starts its group entry over twice in a row
 * (the AP's stop, then the change of mode): with a group frame buffered on
 * its sleep queue and one on a TX queue, the two leave the entry the only
 * one at its address, its number never lowered, its byte released, its
 * queues and counts empty, its session moved at each.
 */
static void case_group_restart_twice(void)
{
	struct sta_priv *pstapriv = &ad->stapriv;
	struct sta_info *bcmc = rtw_get_bcmc_stainfo(ad), *p;
	struct xmit_frame *fsleep = rtw_zmalloc(sizeof(*fsleep)), *fqueue = rtw_zmalloc(sizeof(*fqueue));
	_list *head = &pstapriv->sta_hash[wifi_mac_hash(bc_addr)], *l;
	u64 drawn, after;
	int at_addr = 0;

	bcmc->dot11txpn.val = 500;
	drawn = group_draw(bcmc);
	rtw_list_insert_tail(&fsleep->list, &bcmc->sleep_q.queue);
	bcmc->sleepq_len = 1;
	rtw_list_insert_tail(&fqueue->list, &bcmc->sta_xmitpriv.be_q.sta_pending.queue);
	bcmc->sta_xmitpriv.be_q.qcnt = 1;
	ad->xmitpriv.hwxmits[2].accnt = 1;
	if (!group_restart(bcmc) || !group_restart(bcmc))
		return;
	for (l = get_next(head); l != head; l = get_next(l)) {
		p = LIST_CONTAINOR(l, struct sta_info, hash_list);
		at_addr += !memcmp(p->cmn.mac_addr, bc_addr, ETH_ALEN);
	}
	after = group_draw(bcmc);
	if (at_addr != 1)
		FAIL("%d entries at the group address after two restarts", at_addr);
	else if (after <= drawn)
		FAIL("a draw after two restarts returned %llu, at or below %llu drawn before",
		     (unsigned long long)after, (unsigned long long)drawn);
	else if (rtw_tx_key_held(bcmc->sta_xmitpriv.tx_key_gen))
		FAIL("the group entry's byte is still held after two restarts");
	else if (bcmc->sleepq_len || bcmc->sta_xmitpriv.be_q.qcnt || ad->xmitpriv.hwxmits[2].accnt ||
		 !rtw_is_list_empty(&bcmc->sleep_q.queue) || !rtw_is_list_empty(&bcmc->sta_xmitpriv.be_q.sta_pending.queue))
		FAIL("a queue or count of the group entry is not empty after two restarts");
}

/*
 * The grace period of a free begins once the first half has ended: the
 * work and the command thread's requests, run while the first half still
 * drains (at the entry to one of its last rows' locks), give no slot back,
 * and the entry is back in the pool once both ran after it.
 */
static void hook_reap_now(void)
{
	sta_life_reap_pending(ad);
	if (walk_len(get_list_head(&ad->stapriv.free_sta_queue)) != baseline.pool - 1)
		hook_fired = -1;
}

static void case_reap_during_retire(void)
{
	u32 session;
	struct sta_info *psta = sta_assoc(1, &session);

	hook_fired = 0;
	enter_hook_at = &ad->stapriv.auth_list_lock;
	enter_hook = hook_reap_now;
	enter_hook_skip = 0;
	sta_life_retire(ad, psta, session);
	if (hook_fired < 0)
		FAIL("the slot went back to the pool while the first half of its free still drained");
	sta_life_reap_pending(ad);
}

/*
 * The command thread stops (its stop reaps what is retired) while a free's
 * first half still drains in another context: that entry, not yet retired
 * when the stop took the lists, is not lost. It is back in the pool by the
 * table's teardown, as an entry retired after the stop is.
 */
static void hook_thread_stop(void)
{
	rtw_stop_cmd_thread(ad);
}

static void case_thread_stop_during_retire(void)
{
	u32 s1, s2;
	struct sta_info *a = sta_assoc(1, &s1), *b = sta_assoc(2, &s2);

	sta_life_retire(ad, a, s1);
	enter_hook_at = &ad->stapriv.auth_list_lock;
	enter_hook = hook_thread_stop;
	enter_hook_skip = 0;
	sta_life_retire(ad, b, s2);
	sta_life_work_run(ad);
	rtw_stainfo_shutdown_all(&ad->stapriv);
}

struct sta_case {
	const char *name;
	void (*run)(void);
	/*
	 * what a red line must say on this source; NULL: green on this source.
	 * "sanitizer in f()": a late access (use-after-poison) reported in the
	 * driver's function f, so that a report on another access is not this
	 * case's reason.
	 */
	const char *red_because;
	/* a case not built yet: why */
	const char *skip;
};

static const struct sta_case cases[] = {
	{ "a sleeping station's bit set after the free", case_sleep_bit_after_free, NULL, NULL },
	{ "a queued power-save command run after the free", case_smps_command_after_free, NULL, NULL },
	{ "a queued rate-mask command run after the free", case_rate_mask_command_after_free, NULL, NULL },
	{ "a queued media-status command run after the free", case_media_status_command_after_free, NULL, NULL },
	{ "guard: the table torn down with entries retired", case_teardown_with_retired, NULL, NULL },
	{ "guard: the command thread stopped with entries retired", case_thread_stop_with_retired, NULL, NULL },
	{ "guard: an entry retired after the last stop of the command thread", case_retire_after_last_stop, NULL, NULL },
	{ "guard: the teardown's first step run twice", case_shutdown_twice, NULL, NULL },
	{ "guard: the init's error path before anything ran", case_init_error_path, NULL, NULL },
	{ "the HAL tables after the first half of an AP station's free", case_hal_slots_after_retire, NULL, NULL },
	{ "an authentication linked after the free", case_auth_linked_after_free, NULL, NULL },
	{ "an association linked after the free", case_assoc_linked_after_free, NULL, NULL },
	{ "a frame queued after the free", case_frame_queued_after_free, NULL, NULL },
	{ "the queue's work run after the free", case_queue_work_after_free, NULL, NULL },
	{ "the transmit queue enabled after the free", case_queue_set_after_free, NULL, NULL },
	{ "the transmit queue switched off after the free", case_queue_clear_after_free, NULL, NULL },
	{ "phydm's row set after the free", case_hal_row_set_after_free, NULL, NULL },
	{ "frees while the command thread is busy", case_frees_while_thread_busy, NULL, NULL },
	{ "the expiry's teardown by offset after the free", case_expiry_after_free, NULL, NULL },
	{ "the expiry's teardown by offset with stations drawn from the pool under it", case_expiry_after_reuse, NULL, NULL },
	{ "a queued session-tracker command run after the free", NULL, "sanitizer", "not built yet: session_tracker_cmd_hdl() cut out" },
	{ "a flush's teardown by offset after the free", NULL, "sanitizer", "not built yet: rtw_sta_flush_each() cut out" },
	{ "the add event's handler on an entry freed under it", NULL, "sanitizer", "not built yet: rtw_stassoc_event_callback() cut out" },
	{ "the group entry through an AP's stop and start with every slot taken", case_group_entry_full_table, NULL, NULL },
	{ "a group draw at any step of a restart, and after it", case_group_restart_draws, NULL, NULL },
	{ "a frame bound to the group entry before its restart", case_group_restart_stale, NULL, NULL },
	{ "a frame bound to the group entry during its restart", case_group_restart_bind, NULL, NULL },
	{ "the group entry started over twice in a row", case_group_restart_twice, NULL, NULL },
	{ "guard: the work and the requests run while a free's first half drains", case_reap_during_retire, NULL, NULL },
	{ "guard: the command thread stopped while a free's first half drains", case_thread_stop_during_retire, NULL, NULL },
	{ "a role change with entries of the old role", NULL, NULL,
	  "comes with the change to a role change" },
};

/* ------------------------------------------------------------------ the runner */

static void run_child(const struct sta_case *c)
{
	table_init();
	table_state(&baseline);
	allocs_before = 0;
	c->run();
	table_check_and_free();
	exit(failed ? 1 : 0);
}

/* a frame of shim.h's code, which stands in for a driver function the case does not cut out */
static int shim_stand_in(const char *fn)
{
	static const char *const names[] = {
		"shim_", "__", "dequeue_xmitframes_to_sleeping_queue", "rtw_tim_map_", "rtw_ssmps_enter", "rtw_ssmps_leave",
		"set_sta_rate", "rtw_sta_media_status_rpt", "rtw_free_xmitframe_queue", "rtw_st_ctl_",
		"rtw_is_list_empty", "rtw_list_", "get_next", "_rtw_init_listhead", "issue_auth",
	};
	size_t i;

	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (!strncmp(fn, names[i], strlen(names[i])) && strcmp(fn, "rtw_sta_media_status_rpt_cmd_hdl"))
			return 1;
	return 0;
}

/* a red line matches its row: a late access in the named function, or the row's prefix */
static int red_for_its_reason(const char *why, const char *want)
{
	const char *in = "sanitizer in ";
	size_t lw = strlen(why), lf;

	if (strncmp(want, in, strlen(in)))
		return !strncmp(why, want, strlen(want));
	want += strlen(in) - 1;	/* " f()" */
	lf = strlen(want);
	return !strncmp(why, "sanitizer: use-after-poison, ", 29) && lw > lf && !strcmp(why + lw - lf, want);
}

/* the reason of a red case, from what its process wrote: no addresses, no line numbers */
static void reason(const char *log, int status, char *out, size_t n)
{
	const char *p;
	char fn[96] = "";

	if ((p = strstr(log, "ERROR: AddressSanitizer: ")) != NULL) {
		char kind[48] = "", rw[8] = "";
		unsigned size = 0;
		const char *f, *a;

		sscanf(p, "ERROR: AddressSanitizer: %47s", kind);
		a = strstr(p, "\nREAD of size ");
		if (!a)
			a = strstr(p, "\nWRITE of size ");
		if (a)
			sscanf(a + 1, "%7s of size %u", rw, &size);
		/* the innermost frame of the driver's code: the shim's own helpers are skipped */
		for (f = strstr(p, "    #"); f; f = strstr(f + 1, "    #")) {
			const char *in = strstr(f, " in ");
			const char *nl = strchr(f, '\n');

			if (!in || (nl && in > nl))
				continue;
			sscanf(in + 4, "%95[^ +\n]", fn);
			if (!shim_stand_in(fn))
				break;
		}
		snprintf(out, n, "sanitizer: %s, %s of size %u in %s()", kind, rw, size, fn);
		return;
	}
	if (WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM) {
		snprintf(out, n, "timed out: a walk did not end");
		return;
	}
	if ((p = strstr(log, "case-fail: ")) != NULL) {
		snprintf(out, n, "%.*s", (int)strcspn(p + 11, "\n"), p + 11);
		return;
	}
	if ((p = strstr(log, "LeakSanitizer")) != NULL) {
		snprintf(out, n, "leak checker: an allocation was never freed");
		return;
	}
	snprintf(out, n, "exit status %d", WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status));
}

int main(void)
{
	size_t i;
	int red = 0, other = 0, green = 0, skipped = 0;

	setvbuf(stdout, NULL, _IONBF, 0);
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		const struct sta_case *c = &cases[i];
		int fd[2], status;
		pid_t pid;
		char log[65536], why[256];
		size_t len = 0;
		ssize_t r;

		if (c->skip) {
			printf("SKIP  %s: %s\n", c->name, c->skip);
			skipped++;
			continue;
		}
		if (pipe(fd))
			return 2;
		pid = fork();
		if (pid < 0)
			return 2;
		if (pid == 0) {
			close(fd[0]);
			dup2(fd[1], 2);
			alarm(10);
			run_child(c);
		}
		close(fd[1]);
		while ((r = read(fd[0], log + len, sizeof(log) - 1 - len)) > 0)
			len += (size_t)r;
		log[len] = 0;
		close(fd[0]);
		waitpid(pid, &status, 0);
		if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
			printf("%s %s\n", c->red_because ? "GREEN (expected red)" : "GREEN", c->name);
			green++;
			if (c->red_because)
				other++;
			continue;
		}
		reason(log, status, why, sizeof(why));
		if (c->red_because && red_for_its_reason(why, c->red_because)) {
			printf("RED   %s: %s\n", c->name, why);
			red++;
		} else {
			printf("RED (not for its reason) %s: %s\n", c->name, why);
			other++;
		}
		if (getenv("STA_LIFE_LOG"))
			fputs(log, stderr);
	}
	printf("sta-life: %d red for their reason, %d green, %d other, %d skipped\n", red, green, other, skipped);
	return red || other ? 1 : 0;
}
