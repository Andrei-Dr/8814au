/******************************************************************************
 *
 * Copyright(c) 2007 - 2019 Realtek Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of version 2 of the GNU General Public License as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 *****************************************************************************/
#define _RTW_STA_MGT_C_

#include <drv_types.h>
#include <rtw_zero_keep.h>
#include <rtw_tx_key.h>
#include <rtw_rx_body.h>

bool test_st_match_rule(_adapter *adapter, u8 *local_naddr, u8 *local_port, u8 *remote_naddr, u8 *remote_port)
{
	if (ntohs(*((u16 *)local_port)) == 5001 || ntohs(*((u16 *)remote_port)) == 5001)
		return _TRUE;
	return _FALSE;
}

struct st_register test_st_reg = {
	.s_proto = 0x06,
	.rule = test_st_match_rule,
};

inline void rtw_st_ctl_init(struct st_ctl_t *st_ctl)
{
	_rtw_memset(st_ctl->reg, 0 , sizeof(struct st_register) * SESSION_TRACKER_REG_ID_NUM);
	/* its lock is one of the station entry's, set up with the pool */
	_rtw_init_listhead(&st_ctl->tracker_q.queue);
}

inline void rtw_st_ctl_clear_tracker_q(struct st_ctl_t *st_ctl)
{
	_irqL irqL;
	_list *plist, *phead;
	struct session_tracker *st;

	_enter_critical_bh(&st_ctl->tracker_q.lock, &irqL);
	phead = &st_ctl->tracker_q.queue;
	plist = get_next(phead);
	while (rtw_end_of_queue_search(phead, plist) == _FALSE) {
		st = LIST_CONTAINOR(plist, struct session_tracker, list);
		plist = get_next(plist);
		rtw_list_delete(&st->list);
		rtw_mfree((u8 *)st, sizeof(struct session_tracker));
	}
	_exit_critical_bh(&st_ctl->tracker_q.lock, &irqL);
}

inline void rtw_st_ctl_deinit(struct st_ctl_t *st_ctl)
{
	rtw_st_ctl_clear_tracker_q(st_ctl);
	_rtw_deinit_queue(&st_ctl->tracker_q);
}

inline void rtw_st_ctl_register(struct st_ctl_t *st_ctl, u8 st_reg_id, struct st_register *reg)
{
	if (st_reg_id >= SESSION_TRACKER_REG_ID_NUM) {
		rtw_warn_on(1);
		return;
	}

	st_ctl->reg[st_reg_id].s_proto = reg->s_proto;
	st_ctl->reg[st_reg_id].rule = reg->rule;
}

inline void rtw_st_ctl_unregister(struct st_ctl_t *st_ctl, u8 st_reg_id)
{
	int i;

	if (st_reg_id >= SESSION_TRACKER_REG_ID_NUM) {
		rtw_warn_on(1);
		return;
	}

	st_ctl->reg[st_reg_id].s_proto = 0;
	st_ctl->reg[st_reg_id].rule = NULL;

	/* clear tracker queue if no session trecker registered */
	for (i = 0; i < SESSION_TRACKER_REG_ID_NUM; i++)
		if (st_ctl->reg[i].s_proto != 0)
			break;
	if (i >= SESSION_TRACKER_REG_ID_NUM)
		rtw_st_ctl_clear_tracker_q(st_ctl);
}

inline bool rtw_st_ctl_chk_reg_s_proto(struct st_ctl_t *st_ctl, u8 s_proto)
{
	bool ret = _FALSE;
	int i;

	for (i = 0; i < SESSION_TRACKER_REG_ID_NUM; i++) {
		if (st_ctl->reg[i].s_proto == s_proto) {
			ret = _TRUE;
			break;
		}
	}

	return ret;
}

inline bool rtw_st_ctl_chk_reg_rule(struct st_ctl_t *st_ctl, _adapter *adapter, u8 *local_naddr, u8 *local_port, u8 *remote_naddr, u8 *remote_port)
{
	bool ret = _FALSE;
	int i;
	st_match_rule rule;

	for (i = 0; i < SESSION_TRACKER_REG_ID_NUM; i++) {
		rule = st_ctl->reg[i].rule;
		if (rule && rule(adapter, local_naddr, local_port, remote_naddr, remote_port) == _TRUE) {
			ret = _TRUE;
			break;
		}
	}

	return ret;
}

/* ehdr_pos: pkt_len bytes of an Ethernet frame; the IP and TCP headers are read only if it holds them */
void rtw_st_ctl_rx(struct sta_info *sta, u8 *ehdr_pos, u32 pkt_len)
{
	_adapter *adapter = sta->padapter;
	u32 tcp_off = rtw_rx_ipv4_tcp_off(ehdr_pos, pkt_len);
	u8 *ip, *tcp;

	if (!tcp_off || rtw_st_ctl_chk_reg_s_proto(&sta->st_ctl, 0x06) != _TRUE)
		return;
	ip = ehdr_pos + ETH_HLEN;
	tcp = ehdr_pos + tcp_off;

	if (rtw_st_ctl_chk_reg_rule(&sta->st_ctl, adapter, IPV4_DST(ip), TCP_DST(tcp), IPV4_SRC(ip), TCP_SRC(tcp)) == _TRUE) {
		if (GET_TCP_SYN(tcp) && GET_TCP_ACK(tcp)) {
			session_tracker_add_cmd(adapter, sta
				, IPV4_DST(ip), TCP_DST(tcp)
				, IPV4_SRC(ip), TCP_SRC(tcp));
			if (DBG_SESSION_TRACKER)
				RTW_INFO(FUNC_ADPT_FMT" local:"IP_FMT":"PORT_FMT", remote:"IP_FMT":"PORT_FMT" SYN-ACK\n"
					, FUNC_ADPT_ARG(adapter)
					, IP_ARG(IPV4_DST(ip)), PORT_ARG(TCP_DST(tcp))
					, IP_ARG(IPV4_SRC(ip)), PORT_ARG(TCP_SRC(tcp)));
		}
		if (GET_TCP_FIN(tcp)) {
			session_tracker_del_cmd(adapter, sta
				, IPV4_DST(ip), TCP_DST(tcp)
				, IPV4_SRC(ip), TCP_SRC(tcp));
			if (DBG_SESSION_TRACKER)
				RTW_INFO(FUNC_ADPT_FMT" local:"IP_FMT":"PORT_FMT", remote:"IP_FMT":"PORT_FMT" FIN\n"
					, FUNC_ADPT_ARG(adapter)
					, IP_ARG(IPV4_DST(ip)), PORT_ARG(TCP_DST(tcp))
					, IP_ARG(IPV4_SRC(ip)), PORT_ARG(TCP_SRC(tcp)));
		}
	}
}

#define SESSION_TRACKER_FMT IP_FMT":"PORT_FMT" "IP_FMT":"PORT_FMT" %u %d"
#define SESSION_TRACKER_ARG(st) IP_ARG(&(st)->local_naddr), PORT_ARG(&(st)->local_port), IP_ARG(&(st)->remote_naddr), PORT_ARG(&(st)->remote_port), (st)->status, rtw_get_passing_time_ms((st)->set_time)

void dump_st_ctl(void *sel, struct st_ctl_t *st_ctl)
{
	int i;
	_irqL irqL;
	_list *plist, *phead;
	struct session_tracker *st;

	if (!DBG_SESSION_TRACKER)
		return;

	for (i = 0; i < SESSION_TRACKER_REG_ID_NUM; i++)
		RTW_PRINT_SEL(sel, "reg%d: %u %p\n", i, st_ctl->reg[i].s_proto, st_ctl->reg[i].rule);

	_enter_critical_bh(&st_ctl->tracker_q.lock, &irqL);
	phead = &st_ctl->tracker_q.queue;
	plist = get_next(phead);
	while (rtw_end_of_queue_search(phead, plist) == _FALSE) {
		st = LIST_CONTAINOR(plist, struct session_tracker, list);
		plist = get_next(plist);

		RTW_PRINT_SEL(sel, SESSION_TRACKER_FMT"\n", SESSION_TRACKER_ARG(st));
	}
	_exit_critical_bh(&st_ctl->tracker_q.lock, &irqL);

}

/*
 * A station's timers and TX queue work are set up once per pool entry
 * (rtw_stainfo_setup_deferred()) and never zeroed again, nor are the adapter
 * pointers their callbacks read. A timer armed after rtw_free_stainfo() by a
 * context that held the station (an RX walk, the command thread) can still be
 * pending when the entry is allocated again: zeroing it would leave the timer
 * wheel linked to memory that no longer says it is pending, which no cancel
 * finds and which fires after the pool is freed.
 */
/*
 * The entry's session number is kept too: it is what tells one use of the
 * entry from the next (rtw_sta_session.h).
 */
/*
 * The entry's spinlocks are kept as well, and set up once with the pool.
 * Whoever holds a station across its free (the command thread after a wait,
 * a timer, an RX walk) may take one of its locks afterwards: to see, under
 * the lock, that the session has moved on, and let go. If the next
 * allocation zeroed and initialized that lock again while it is held, the
 * new owner could take it too, and the late holder's unlock would release
 * the new owner's hold. Only the lists the locks guard start over at an
 * allocation; the free before it has emptied them.
 */
/* the adapter pointer, the session, ADDBA, SA Query and 7 TDLS timers, a reorder timer and its adapter per TID, the work */
#define STA_KEEP_TIMERS (4 + 7 + 2 * TID_NUM + 1)
/* lock, sleep_q, tracker_q, tx_queue; sta_xmitpriv: lock, tx_key_lock, 4 queues; sta_recvpriv: lock, defrag_q; a reorder queue per TID */
#define STA_KEEP_LOCKS (4 + 6 + 2 + TID_NUM)
#define STA_KEEP_MAX (STA_KEEP_TIMERS + STA_KEEP_LOCKS)

/* one member of the entry on a keep list of max: one past its end would be zeroed, so say so at the first pool setup instead */
static void rtw_stainfo_keep_one(struct rtw_zero_keep *keep, int *n, int max, struct sta_info *psta, const void *m, size_t len)
{
	if (*n < max) {
		keep[*n].off = (u32)((const u8 *)m - (const u8 *)psta);
		keep[*n].len = (u32)len;
		(*n)++;
	} else {
		rtw_warn_on(1);
	}
}

/* what every reset of an entry keeps, onto keep[] of max: returns how many */
static int rtw_stainfo_keep(struct sta_info *psta, struct rtw_zero_keep *keep, int max)
{
	int n = 0, i;

#define KEEP(m) rtw_stainfo_keep_one(keep, &n, max, psta, &(m), sizeof(m))
	KEEP(psta->padapter);
	KEEP(psta->session);
	KEEP(psta->addba_retry_timer);
#ifdef CONFIG_IEEE80211W
	KEEP(psta->dot11w_expire_timer);
#endif
#ifdef CONFIG_TDLS
	KEEP(psta->TPK_timer);
#ifdef CONFIG_TDLS_CH_SW
	KEEP(psta->ch_sw_timer);
	KEEP(psta->delay_timer);
	KEEP(psta->stay_on_base_chnl_timer);
	KEEP(psta->ch_sw_monitor_timer);
#endif
	KEEP(psta->handshake_timer);
	KEEP(psta->pti_timer);
#endif
	for (i = 0; i < TID_NUM; i++) {
		KEEP(psta->recvreorder_ctrl[i].padapter);
		KEEP(psta->recvreorder_ctrl[i].reordering_ctrl_timer);
		KEEP(psta->recvreorder_ctrl[i].pending_recvframe_queue.lock);
	}
	KEEP(psta->tx_q_work);
	KEEP(psta->lock);
	KEEP(psta->sleep_q.lock);
	KEEP(psta->st_ctl.tracker_q.lock);
	KEEP(psta->tx_queue.lock);
	KEEP(psta->sta_xmitpriv.lock);
	KEEP(psta->sta_xmitpriv.tx_key_lock);
	KEEP(psta->sta_xmitpriv.be_q.sta_pending.lock);
	KEEP(psta->sta_xmitpriv.bk_q.sta_pending.lock);
	KEEP(psta->sta_xmitpriv.vi_q.sta_pending.lock);
	KEEP(psta->sta_xmitpriv.vo_q.sta_pending.lock);
	KEEP(psta->sta_recvpriv.lock);
	KEEP(psta->sta_recvpriv.defrag_q.lock);
#undef KEEP
	return n;
}

static void rtw_stainfo_zero(struct sta_info *psta)
{
	/* 32 bits each: the table is on the stack of whoever allocates a station, the RX path included */
	struct rtw_zero_keep keep[STA_KEEP_MAX];

	/*
	 * A lock has no size on a kernel for one CPU, and then shares its
	 * offset with the member after it, a timer or the work among them:
	 * rtw_zero_keep() takes such a list.
	 */
	rtw_zero_keep(psta, sizeof(*psta), keep, rtw_stainfo_keep(psta, keep, STA_KEEP_MAX));
}

/*
 * What the group entry's restart in place keeps besides
 * (rtw_bcmc_sta_restart()): the entry stays hashed and named by bcmc_entry
 * through it, and its holders keep using it. So every list node and queue
 * head stays as the restart's drain left it, each emptied under its own
 * lock (a head pointed at itself under another lock is a write its own
 * lock's holders do not see), with the counts that go with them, whose
 * writers hold the same locks; the hash node and the address, by which it is
 * found; the TX packet number, one counter under tx_key_lock for the life
 * of the table and never lowered; and the transmit key's byte, held from the
 * restart's first step and moved on in its last, so that a frame bound
 * before it is stale after it.
 */
/* list, hash and the two AP lists; address; sleep queue, its count, frames held back; four TX queues with node and count; legacy_dz, apsd; defragment queue; a reorder queue per TID; trackers; number; byte */
#define STA_KEEP_IN_PLACE (4 + 1 + 3 + 3 * 4 + 2 + 1 + TID_NUM + 1 + 2)

static void rtw_stainfo_zero_in_place(struct sta_info *psta)
{
	struct rtw_zero_keep keep[STA_KEEP_MAX + STA_KEEP_IN_PLACE];
	int max = STA_KEEP_MAX + STA_KEEP_IN_PLACE;
	int n = rtw_stainfo_keep(psta, keep, STA_KEEP_MAX), i;

#define KEEP(m) rtw_stainfo_keep_one(keep, &n, max, psta, &(m), sizeof(m))
	KEEP(psta->list);
	KEEP(psta->hash_list);
#ifdef CONFIG_AP_MODE
	KEEP(psta->asoc_list);
	KEEP(psta->auth_list);
#endif
	KEEP(psta->cmn.mac_addr);
	KEEP(psta->sleep_q.queue);
	KEEP(psta->sleepq_len);
	KEEP(psta->tx_queue.queue);
	KEEP(psta->sta_xmitpriv.be_q.tx_pending);
	KEEP(psta->sta_xmitpriv.be_q.sta_pending.queue);
	KEEP(psta->sta_xmitpriv.be_q.qcnt);
	KEEP(psta->sta_xmitpriv.bk_q.tx_pending);
	KEEP(psta->sta_xmitpriv.bk_q.sta_pending.queue);
	KEEP(psta->sta_xmitpriv.bk_q.qcnt);
	KEEP(psta->sta_xmitpriv.vi_q.tx_pending);
	KEEP(psta->sta_xmitpriv.vi_q.sta_pending.queue);
	KEEP(psta->sta_xmitpriv.vi_q.qcnt);
	KEEP(psta->sta_xmitpriv.vo_q.tx_pending);
	KEEP(psta->sta_xmitpriv.vo_q.sta_pending.queue);
	KEEP(psta->sta_xmitpriv.vo_q.qcnt);
	KEEP(psta->sta_xmitpriv.legacy_dz);
	KEEP(psta->sta_xmitpriv.apsd);
	KEEP(psta->sta_recvpriv.defrag_q.queue);
	for (i = 0; i < TID_NUM; i++)
		KEEP(psta->recvreorder_ctrl[i].pending_recvframe_queue.queue);
	KEEP(psta->st_ctl.tracker_q.queue);
	KEEP(psta->dot11txpn);
	KEEP(psta->sta_xmitpriv.tx_key_gen);
#undef KEEP
	rtw_zero_keep(psta, sizeof(*psta), keep, n);
}

/* once per pool entry, after rtw_stainfo_zero() of the zeroed pool: see there */
static void rtw_stainfo_setup_deferred(_adapter *padapter, struct sta_info *psta)
{
	int i;

	psta->padapter = padapter;
	rtw_init_timer(&psta->addba_retry_timer, padapter, addba_timer_hdl, psta);
#ifdef CONFIG_IEEE80211W
	rtw_init_timer(&psta->dot11w_expire_timer, padapter, sa_query_timer_hdl, psta);
#endif
#ifdef CONFIG_TDLS
	rtw_init_tdls_timer(padapter, psta);
#endif
	for (i = 0; i < TID_NUM; i++) {
		struct recv_reorder_ctrl *preorder_ctrl = &psta->recvreorder_ctrl[i];

		preorder_ctrl->padapter = padapter;
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
		rtw_init_timer(&preorder_ctrl->reordering_ctrl_timer, padapter, rtw_reordering_ctrl_timeout_handler, preorder_ctrl);
#endif
		_rtw_spinlock_init(&psta->recvreorder_ctrl[i].pending_recvframe_queue.lock);
	}
	_init_workitem(&psta->tx_q_work, rtw_xmit_dequeue_callback, NULL);

	/* the entry's locks: rtw_stainfo_zero() keeps them, an allocation only starts their lists over */
	_rtw_spinlock_init(&psta->lock);
	_rtw_spinlock_init(&psta->sleep_q.lock);
	_rtw_spinlock_init(&psta->st_ctl.tracker_q.lock);
	_rtw_spinlock_init(&psta->tx_queue.lock);
	_rtw_spinlock_init(&psta->sta_xmitpriv.lock);
	_rtw_spinlock_init(&psta->sta_xmitpriv.tx_key_lock);
	_rtw_spinlock_init(&psta->sta_xmitpriv.be_q.sta_pending.lock);
	_rtw_spinlock_init(&psta->sta_xmitpriv.bk_q.sta_pending.lock);
	_rtw_spinlock_init(&psta->sta_xmitpriv.vi_q.sta_pending.lock);
	_rtw_spinlock_init(&psta->sta_xmitpriv.vo_q.sta_pending.lock);
	_rtw_spinlock_init(&psta->sta_recvpriv.lock);
	_rtw_spinlock_init(&psta->sta_recvpriv.defrag_q.lock);
}

void _rtw_init_stainfo(struct sta_info *psta);
void _rtw_init_stainfo(struct sta_info *psta)
{
	rtw_stainfo_zero(psta);

	/* the locks were set up with the pool (rtw_stainfo_setup_deferred()): only the lists start over */
	_rtw_init_listhead(&psta->list);
	_rtw_init_listhead(&psta->hash_list);
	/* _rtw_init_listhead(&psta->asoc_list); */
	/* _rtw_init_listhead(&psta->sleep_list); */
	/* _rtw_init_listhead(&psta->wakeup_list);	 */

	_rtw_init_listhead(&psta->sleep_q.queue);

	_rtw_init_sta_xmit_priv(&psta->sta_xmitpriv);
	_rtw_init_sta_recv_priv(&psta->sta_recvpriv);

#ifdef CONFIG_AP_MODE
	_rtw_init_listhead(&psta->asoc_list);
	_rtw_init_listhead(&psta->auth_list);
	psta->bpairwise_key_installed = _FALSE;

#ifdef CONFIG_RTW_80211R
	psta->ft_pairwise_key_installed = _FALSE;
#endif
#endif /* CONFIG_AP_MODE	 */

	rtw_st_ctl_init(&psta->st_ctl);
}

static void rtw_sta_reap_work(_workitem *work);

u32	_rtw_init_sta_priv(struct	sta_priv *pstapriv)
{
	_adapter *adapter = container_of(pstapriv, _adapter, stapriv);
	struct macid_ctl_t *macid_ctl = adapter_to_macidctl(adapter);
	struct sta_info *psta;
	s32 i;
	u32 ret = _FAIL;

	pstapriv->padapter = adapter;

	/* the frees' second halves, before anything can fail (a virtual interface's copy names the primary's) */
	_rtw_init_listhead(&pstapriv->sta_retired);
	_rtw_init_listhead(&pstapriv->sta_ripe);
	_init_workitem(&pstapriv->sta_reap_work, rtw_sta_reap_work, NULL);
	pstapriv->sta_reap_stopped = 0;

	/*
	 * The blocks this call allocates. On the adapter of a virtual interface
	 * they start as the primary's pointers (the adapter is a copy of it):
	 * from here on what is not NULL is this call's own to take back. The
	 * stainfo block's pointer is written by its allocation, before any
	 * failure can be taken.
	 */
	pstapriv->pstainfo_buf = NULL;
#ifdef CONFIG_AP_MODE
	pstapriv->sta_aid = NULL;
	pstapriv->sta_dz_bitmap = NULL;
	pstapriv->tim_bitmap = NULL;
#endif

	pstapriv->pallocated_stainfo_buf = rtw_zvmalloc(
		sizeof(struct sta_info) * NUM_STA + MEM_ALIGNMENT_OFFSET);
	if (!pstapriv->pallocated_stainfo_buf)
		goto exit;

	pstapriv->pstainfo_buf = pstapriv->pallocated_stainfo_buf;
	if ((SIZE_PTR)pstapriv->pstainfo_buf & MEM_ALIGNMENT_PADDING)
		pstapriv->pstainfo_buf += MEM_ALIGNMENT_OFFSET -
			((SIZE_PTR)pstapriv->pstainfo_buf & MEM_ALIGNMENT_PADDING);

	_rtw_init_queue(&pstapriv->free_sta_queue);

	_rtw_spinlock_init(&pstapriv->sta_hash_lock);

	/* _rtw_init_queue(&pstapriv->asoc_q); */
	pstapriv->asoc_sta_count = 0;
	/* on a virtual interface's copy, the primary's broadcast station: none of this table's yet */
	pstapriv->bcmc_entry = NULL;
	_rtw_init_queue(&pstapriv->sleep_q);
	_rtw_init_queue(&pstapriv->wakeup_q);

	psta = (struct sta_info *)(pstapriv->pstainfo_buf);


	for (i = 0; i < NUM_STA; i++) {
		_rtw_init_stainfo(psta);
		rtw_stainfo_setup_deferred(adapter, psta);

		_rtw_init_listhead(&(pstapriv->sta_hash[i]));

		rtw_list_insert_tail(&psta->list, get_list_head(&pstapriv->free_sta_queue));

		psta++;
	}

	pstapriv->adhoc_expire_to = 4; /* 4 * 2 = 8 sec */

#ifdef CONFIG_AP_MODE
	pstapriv->max_aid = macid_ctl->num;
	pstapriv->rr_aid = 0;
	pstapriv->started_aid = 1;
	pstapriv->sta_aid = rtw_zmalloc(pstapriv->max_aid * sizeof(struct sta_info *));
	if (!pstapriv->sta_aid)
		goto exit;
	pstapriv->aid_bmp_len = AID_BMP_LEN(pstapriv->max_aid);
	pstapriv->sta_dz_bitmap = rtw_zmalloc(pstapriv->aid_bmp_len);
	if (!pstapriv->sta_dz_bitmap)
		goto exit;
	pstapriv->tim_bitmap = rtw_zmalloc(pstapriv->aid_bmp_len);
	if (!pstapriv->tim_bitmap)
		goto exit;

	_rtw_init_listhead(&pstapriv->asoc_list);
	_rtw_init_listhead(&pstapriv->auth_list);
	_rtw_spinlock_init(&pstapriv->asoc_list_lock);
	_rtw_spinlock_init(&pstapriv->auth_list_lock);
	pstapriv->asoc_list_cnt = 0;
	pstapriv->auth_list_cnt = 0;

	pstapriv->auth_to = 3; /* 3*2 = 6 sec */
	pstapriv->assoc_to = 3;
	/* pstapriv->expire_to = 900; */ /* 900*2 = 1800 sec = 30 min, expire after no any traffic. */
	/* pstapriv->expire_to = 30; */ /* 30*2 = 60 sec = 1 min, expire after no any traffic. */
#ifdef CONFIG_ACTIVE_KEEP_ALIVE_CHECK
	pstapriv->expire_to = 3; /* 3*2 = 6 sec */
#else
	pstapriv->expire_to = 60;/* 60*2 = 120 sec = 2 min, expire after no any traffic. */
#endif
#ifdef CONFIG_ATMEL_RC_PATCH
	_rtw_memset(pstapriv->atmel_rc_pattern, 0, ETH_ALEN);
#endif
	pstapriv->max_num_sta = NUM_STA;

#endif

#if CONFIG_RTW_MACADDR_ACL
	for (i = 0; i < RTW_ACL_PERIOD_NUM; i++)
		rtw_macaddr_acl_init(adapter, i);
#endif

#if CONFIG_RTW_PRE_LINK_STA
	rtw_pre_link_sta_ctl_init(pstapriv);
#endif

#if defined(DBG_ROAMING_TEST) || defined(CONFIG_RTW_REPEATER_SON)
	rtw_set_rx_chk_limit(adapter,1);
#elif defined(CONFIG_ACTIVE_KEEP_ALIVE_CHECK) && !defined(CONFIG_LPS_LCLK_WD_TIMER)
	rtw_set_rx_chk_limit(adapter,4);
#else
	rtw_set_rx_chk_limit(adapter,8);
#endif

	adapter_to_dvobj(adapter)->sta_tables |= BIT(adapter->iface_id);
	ret = _SUCCESS;

exit:
	/*
	 * The step takes back what it allocated and nothing else: who gets
	 * _FAIL from here frees the adapter without _rtw_free_sta_priv()
	 * (rtw_init_drv_sw()). The free queue that listed the stainfo block is
	 * empty again. tim_bitmap is the last allocation: nothing fails once it
	 * is had, so it is never this block's to free.
	 */
	if (ret != _SUCCESS) {
		if (pstapriv->pallocated_stainfo_buf) {
			rtw_vmfree(pstapriv->pallocated_stainfo_buf,
				sizeof(struct sta_info) * NUM_STA + MEM_ALIGNMENT_OFFSET);
			pstapriv->pallocated_stainfo_buf = NULL;
			pstapriv->pstainfo_buf = NULL;
			_rtw_init_queue(&pstapriv->free_sta_queue);
		}
		#ifdef CONFIG_AP_MODE
		if (pstapriv->sta_aid) {
			rtw_mfree(pstapriv->sta_aid, pstapriv->max_aid * sizeof(struct sta_info *));
			pstapriv->sta_aid = NULL;
		}
		if (pstapriv->sta_dz_bitmap) {
			rtw_mfree(pstapriv->sta_dz_bitmap, pstapriv->aid_bmp_len);
			pstapriv->sta_dz_bitmap = NULL;
		}
		#endif
	}

	return ret;
}

inline int rtw_stainfo_offset(struct sta_priv *stapriv, struct sta_info *sta)
{
	int offset = (((u8 *)sta) - stapriv->pstainfo_buf) / sizeof(struct sta_info);

	if (!stainfo_offset_valid(offset))
		RTW_INFO("%s invalid offset(%d), out of range!!!", __func__, offset);

	return offset;
}

inline struct sta_info *rtw_get_stainfo_by_offset(struct sta_priv *stapriv, int offset)
{
	if (!stainfo_offset_valid(offset))
		RTW_INFO("%s invalid offset(%d), out of range!!!", __func__, offset);

	return (struct sta_info *)(stapriv->pstainfo_buf + offset * sizeof(struct sta_info));
}

void	_rtw_free_sta_xmit_priv_lock(struct sta_xmit_priv *psta_xmitpriv);
void	_rtw_free_sta_xmit_priv_lock(struct sta_xmit_priv *psta_xmitpriv)
{

	_rtw_spinlock_free(&psta_xmitpriv->lock);

	_rtw_spinlock_free(&(psta_xmitpriv->be_q.sta_pending.lock));
	_rtw_spinlock_free(&(psta_xmitpriv->bk_q.sta_pending.lock));
	_rtw_spinlock_free(&(psta_xmitpriv->vi_q.sta_pending.lock));
	_rtw_spinlock_free(&(psta_xmitpriv->vo_q.sta_pending.lock));
}

static void	_rtw_free_sta_recv_priv_lock(struct sta_recv_priv *psta_recvpriv)
{

	_rtw_spinlock_free(&psta_recvpriv->lock);

	_rtw_spinlock_free(&(psta_recvpriv->defrag_q.lock));


}

void rtw_mfree_stainfo(struct sta_info *psta);
void rtw_mfree_stainfo(struct sta_info *psta)
{

	if (&psta->lock != NULL)
		_rtw_spinlock_free(&psta->lock);

	_rtw_free_sta_xmit_priv_lock(&psta->sta_xmitpriv);
	_rtw_free_sta_recv_priv_lock(&psta->sta_recvpriv);

}


/* this function is used to free the memory of lock || sema for all stainfos */
void rtw_mfree_all_stainfo(struct sta_priv *pstapriv);
void rtw_mfree_all_stainfo(struct sta_priv *pstapriv)
{
	_irqL	 irqL;
	_list	*plist, *phead;
	struct sta_info *psta = NULL;


	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);

	phead = get_list_head(&pstapriv->free_sta_queue);
	plist = get_next(phead);

	while ((rtw_end_of_queue_search(phead, plist)) == _FALSE) {
		psta = LIST_CONTAINOR(plist, struct sta_info , list);
		plist = get_next(plist);

		rtw_mfree_stainfo(psta);
	}

	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);


}

void rtw_mfree_sta_priv_lock(struct	sta_priv *pstapriv);
void rtw_mfree_sta_priv_lock(struct	sta_priv *pstapriv)
{
	rtw_mfree_all_stainfo(pstapriv); /* be done before free sta_hash_lock */

	_rtw_spinlock_free(&pstapriv->free_sta_queue.lock);

	_rtw_spinlock_free(&pstapriv->sta_hash_lock);
	_rtw_spinlock_free(&pstapriv->wakeup_q.lock);
	_rtw_spinlock_free(&pstapriv->sleep_q.lock);

#ifdef CONFIG_AP_MODE
	_rtw_spinlock_free(&pstapriv->asoc_list_lock);
	_rtw_spinlock_free(&pstapriv->auth_list_lock);
#endif

}

/*
 * Final teardown of the station pool, before its memory goes: every station
 * ever allocated from it, still hashed or back on the free queue, has its TX
 * queue work canceled and its timers shut down. rtw_free_stainfo() cancels a
 * station's timers when it frees the station, but a frame the RX walk had
 * already matched to it can arm its reorder timer again after that, and
 * nothing looked at a free station's timers before the pool went; the
 * station's ADDBA and SA Query timers were not canceled here at all.
 *
 * Process context, after whatever arms a station timer is stopped (the RX
 * path, the command thread, the xmit tasklet). No lock is held: a reorder
 * timer callback can take sta_hash_lock (AP forwarding looks up the
 * destination station under the reorder queue lock). A station never
 * allocated is still zero and skipped: its timers and work were never set up.
 */
void rtw_stainfo_shutdown_all(struct sta_priv *pstapriv)
{
	struct sta_info *psta;
	int i, tid;

	if (!pstapriv->pstainfo_buf)
		return;

	/* the second halves still owed, then the table leaves the walks (rtw_sta_reap_all()) */
	rtw_sta_reap_all(pstapriv->padapter, true);
	adapter_to_dvobj(pstapriv->padapter)->sta_tables &= ~BIT(pstapriv->padapter->iface_id);

	for (i = 0; i < NUM_STA; i++) {
		psta = (struct sta_info *)pstapriv->pstainfo_buf + i;

		if (psta->tx_q_work.func)
			_cancel_workitem_sync(&psta->tx_q_work);

		_shutdown_timer(&psta->addba_retry_timer);
#ifdef CONFIG_IEEE80211W
		_shutdown_timer(&psta->dot11w_expire_timer);
#endif
#ifdef CONFIG_TDLS
		_shutdown_timer(&psta->TPK_timer);
#ifdef CONFIG_TDLS_CH_SW
		_shutdown_timer(&psta->ch_sw_timer);
		_shutdown_timer(&psta->delay_timer);
		_shutdown_timer(&psta->stay_on_base_chnl_timer);
		_shutdown_timer(&psta->ch_sw_monitor_timer);
#endif
		_shutdown_timer(&psta->handshake_timer);
		_shutdown_timer(&psta->pti_timer);
#endif
		for (tid = 0; tid < TID_NUM; tid++)
			_shutdown_timer(&psta->recvreorder_ctrl[tid].reordering_ctrl_timer);
	}
}

u32	_rtw_free_sta_priv(struct	sta_priv *pstapriv)
{
#if CONFIG_RTW_MACADDR_ACL
	int	index;
#endif

	if (pstapriv) {

		rtw_stainfo_shutdown_all(pstapriv);

		rtw_mfree_sta_priv_lock(pstapriv);

#if CONFIG_RTW_MACADDR_ACL
		for (index = 0; index < RTW_ACL_PERIOD_NUM; index++)
			rtw_macaddr_acl_deinit(pstapriv->padapter, index);
#endif

#if CONFIG_RTW_PRE_LINK_STA
		rtw_pre_link_sta_ctl_deinit(pstapriv);
#endif

		if (pstapriv->pallocated_stainfo_buf)
			rtw_vmfree(pstapriv->pallocated_stainfo_buf,
				sizeof(struct sta_info) * NUM_STA + MEM_ALIGNMENT_OFFSET);
		#ifdef CONFIG_AP_MODE
		if (pstapriv->sta_aid)
			rtw_mfree(pstapriv->sta_aid, pstapriv->max_aid * sizeof(struct sta_info *));
		if (pstapriv->sta_dz_bitmap)
			rtw_mfree(pstapriv->sta_dz_bitmap, pstapriv->aid_bmp_len);
		if (pstapriv->tim_bitmap)
			rtw_mfree(pstapriv->tim_bitmap, pstapriv->aid_bmp_len);
		#endif
	}

	return _SUCCESS;
}


/* the session of a station's entry moves on (rtw_sta_session_restart()); an entry that is free stays as it is */
static void rtw_sta_session_move(struct sta_priv *pstapriv, struct sta_info *psta)
{
	_irqL irqL;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	if (rtw_sta_session_live(psta->session))
		WRITE_ONCE(psta->session, rtw_sta_session_issue(&pstapriv->session_last));
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
}

/*
 * A station associates again without leaving its entry: what the entry held
 * for the association that is over is void for whoever recorded its session,
 * and what that association left behind in the entry goes, as it would have
 * gone with the entry in rtw_free_stainfo():
 *  - frames waiting in a reorder queue and fragments of an MSDU are dropped
 *    (both under their queue locks; they would be delivered into, or joined
 *    with frames of, the new association);
 *  - the TX rate the firmware last reported is forgotten until its first
 *    report for this association.
 * Not under sta_hash_lock: the reorder timer callback can take that lock
 * under a queue lock (AP forwarding looks the destination up). Nor under
 * asoc_list_lock: a frame the end of the reordering delivers can take it.
 *
 * @asoc, the station of an AP (update_sta_info_apmode()): the session moves
 * only while the entry is on the association list, in one hold of
 * asoc_list_lock, with sta_hash_lock inside it (the order of a teardown that
 * queues its delete event under the list's lock). Whoever ends the
 * association takes the entry off that list under the same lock, and its
 * delete event carries the session the entry holds then
 * (report_del_sta_event()), which the event's turn compares. An association
 * request races such an end from another context (the daemon's delete, the
 * inactivity check, an SA Query timeout): moved after the entry left the
 * list, the session made that event stale, the event was dropped, and the
 * entry stayed in the table on no list, which nothing walks, until its
 * address authenticated again or the AP stopped. So an entry that is off the
 * list keeps the session its pending event names, and the event frees it;
 * one that is on the list is either ended later, with the new session, or was
 * put back on the list by the request, and then the old event rightly leaves
 * the new association alone.
 * Without @asoc (a station's own AP entry at a join that keeps it, a
 * pre-linked peer): no list holds such an entry, the session moves as it is.
 */
void rtw_sta_session_restart(_adapter *padapter, struct sta_info *psta, bool asoc)
{
	struct sta_priv *pstapriv = &padapter->stapriv;
	_irqL irqL;
	unsigned long flags;
	int tid;

#ifdef CONFIG_AP_MODE
	if (asoc) {
		_enter_critical_bh(&pstapriv->asoc_list_lock, &irqL);
		if (!rtw_is_list_empty(&psta->asoc_list))
			rtw_sta_session_move(pstapriv, psta);
		/* an association accepted now: a full table counts its turn from here (rtw_sta_evict.h) */
		psta->asoc_seen = rtw_get_current_time();
		_exit_critical_bh(&pstapriv->asoc_list_lock, &irqL);
	} else
#endif
		rtw_sta_session_move(pstapriv, psta);

	/* the settings bound to the entry were those of the association that is over */
	spin_lock_irqsave(&psta->sta_xmitpriv.tx_key_lock, flags);
	psta->sec_bound = 0;
	spin_unlock_irqrestore(&psta->sta_xmitpriv.tx_key_lock, flags);

	for (tid = 0; tid < TID_NUM; tid++)
		rtw_rx_reorder_end_drop(padapter, &psta->recvreorder_ctrl[tid]);
	rtw_rx_defrag_flush(padapter, psta);
	psta->cmn.ra_info.curr_tx_rate_valid = 0;
#ifdef CONFIG_RTW_80211R
	/* nor is a key of the association that is over a fast transition's for the next */
	psta->ft_pairwise_key_installed = _FALSE;
#endif
}

/*
 * A join that keeps the station's entry starts it with no pairwise key and
 * its 802.1X port closed (rtw_joinbss_update_stainfo(),
 * rtw_ft_update_stainfo()), until the handshake hands the new key over and
 * opens the port again.
 *
 * TX: the port is closed, the key marked not installed, and the key and the
 * TX MIC key are zeroed in one hold of the station's tx_key_lock, the lock
 * under which a data frame's port is decided and its key copied
 * (update_attrib_sec_info()), and a protected management frame's key
 * (rtw_mgmt_xmitframe_coalesce()). A frame is bound with the port open, or
 * the key installed, and the whole key of before, or not at all. The lock
 * is taken inside sta_hash_lock, as rtw_sta_cipher_set() takes it.
 *
 * RX: the RX key state and the RX MIC key are zeroed outside both locks. The
 * RX walk is not kept out (the join runs under a spinlock, and the walk hold
 * sleeps), so a frame can be decrypted, or have its MIC computed, while
 * these bytes change. Its station's session ends, in the same hold of
 * sta_hash_lock as the TX step, before the first of them is zeroed, and
 * begins again after the last: a frame bound to the station before or
 * during the zeroing finds its session moved once its key is read
 * (rtw_rx_pairwise_verdict(), rtw_rx_tkip_mic_verdict()), and a frame bound
 * after it reads the zeroed state, no key in place. The writes pair with
 * the reads of decryption and of recvframe_chkmic(): key bytes, smp_rmb(),
 * session; and session at the bind, smp_rmb(), key bytes.
 *
 * The session begins again only if this call ended it and the entry is
 * still hashed with it ended: an entry given back in between stays free.
 */
void rtw_sta_pairwise_key_forget(_adapter *padapter, struct sta_info *psta)
{
	struct sta_priv *pstapriv = &padapter->stapriv;
	_irqL irqL;
	bool ended;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	ended = rtw_sta_session_live(psta->session);
	if (ended)
		WRITE_ONCE(psta->session, rtw_sta_session_end(psta->session));
	spin_lock(&psta->sta_xmitpriv.tx_key_lock);
	psta->ieee8021x_blocked = _TRUE;
	psta->bpairwise_key_installed = _FALSE;
	_rtw_memset(&psta->dot118021x_UncstKey, 0, sizeof(psta->dot118021x_UncstKey));
	_rtw_memset(&psta->dot11tkiptxmickey, 0, sizeof(psta->dot11tkiptxmickey));
	spin_unlock(&psta->sta_xmitpriv.tx_key_lock);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	/* the end before the first byte zeroed */
	smp_wmb();

	_rtw_memset(&psta->rx_key, 0, sizeof(psta->rx_key));
	_rtw_memset(&psta->dot11tkiprxmickey, 0, sizeof(psta->dot11tkiprxmickey));

	/* the last byte zeroed before the new session */
	smp_wmb();
	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	if (ended && !rtw_sta_session_live(psta->session)
	    && rtw_get_stainfo_locked(pstapriv, psta->cmn.mac_addr) == psta)
		WRITE_ONCE(psta->session, rtw_sta_session_issue(&pstapriv->session_last));
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);

	/*
	 * A session move: the fragments queued in the session that ended go,
	 * after it moved on, as recvframe_chk_defrag() relies on.
	 */
	rtw_rx_defrag_flush(padapter, psta);
}

/*
 * rtw_get_stainfo() for a caller that will sleep, or otherwise let go of the
 * moment, before it acts on the station: the session the station has at the
 * lookup comes with it, read under the same hold of sta_hash_lock. Later
 * the caller acts only if rtw_sta_session_same(READ_ONCE(sta->session),
 * session), under a lock the session's end also takes for what it acts on.
 */
struct sta_info *rtw_get_stainfo_session(struct sta_priv *pstapriv, const u8 *hwaddr, u32 *session)
{
	struct sta_info *psta;
	_irqL irqL;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	psta = rtw_get_stainfo_locked(pstapriv, hwaddr);
	if (psta)
		*session = psta->session;
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	return psta;
}

/*
 * Under sta_hash_lock: whether the pool entry is still hashed as the station
 * of the session a lookup returned (rtw_get_stainfo_session()). A session
 * begins and ends under that lock, so what the caller reads from or stores
 * into the entry before it lets the lock go is that association's.
 */
bool rtw_sta_session_is_locked(struct sta_priv *pstapriv, struct sta_info *psta, u32 session)
{
	return rtw_get_stainfo_locked(pstapriv, psta->cmn.mac_addr) == psta
	       && rtw_sta_session_same(psta->session, session);
}

/*
 * For a set-key request of the station side that looked the AP's entry up a
 * moment ago (rtw_get_stainfo_session()), with a key that is not a pairwise
 * key: give that association the cipher of its data frames (cipher, or
 * NULL). Under sta_hash_lock and only while the entry is still hashed in
 * that session: a session ends under that lock, so the store does not land
 * on an association that began since. And under the station's tx_key_lock,
 * inside it: that is the lock a frame's cipher and port are decided under
 * (update_attrib_sec_info()), so no frame is bound with the cipher of
 * before. The 802.1X port is not this function's: only a pairwise key opens
 * it, in its own hand-over, with the key in place. Returns whether the
 * entry was still that association.
 */
bool rtw_sta_cipher_set(struct sta_priv *pstapriv, struct sta_info *psta, u32 session, const u32 *cipher)
{
	_irqL irqL;
	u8 addr[ETH_ALEN];
	bool there;

	/* read from an entry that may have changed hands: then the session under this address is not the caller's */
	_rtw_memcpy(addr, psta->cmn.mac_addr, ETH_ALEN);

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	there = rtw_get_stainfo_locked(pstapriv, addr) == psta
		&& rtw_sta_session_same(psta->session, session);
	if (there) {
		spin_lock(&psta->sta_xmitpriv.tx_key_lock);
		if (cipher)
			psta->dot118021XPrivacy = *cipher;
		spin_unlock(&psta->sta_xmitpriv.tx_key_lock);
	}
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);

	return there;
}

/*
 * The station side's record that the association with its AP protects
 * management frames (WLAN_STA_MFP of the AP's entry), moved by an event of
 * that association as rtw_pmf_sta_mark() says: cleared when the association
 * begins, set when its management group key is handed over, or its pairwise
 * key where the connect request required protection and user space's own
 * side shows that protection was negotiated. What that request said and
 * what user space's side showed are kept beside the mark and moved by the
 * same events (rtw_pmf_sta_required(), rtw_pmf_sta_negotiated()), each read
 * for the mark as it stood before the event. The join and the set-key paths
 * are the only ones that write either, and they write them here, under
 * sta_hash_lock and only while the entry is still hashed in the session the
 * caller holds: a session ends under that lock, so a key handed over for an
 * association that is over does not mark the next one, and the mark a join
 * clears is not set again behind it by the set-key request it crossed.
 * Whether this association's pairwise key is in is read under the same
 * hold; the join marks it gone before it comes here. Returns whether the
 * entry was still that association.
 */
bool rtw_sta_mfp_event(struct sta_priv *pstapriv, struct sta_info *psta, u32 session,
		       enum rtw_pmf_sta_event event, bool own_mfp)
{
	_irqL irqL;
	u8 addr[ETH_ALEN];
	bool there;

	/* read from an entry that may have changed hands: then the session under this address is not the caller's */
	_rtw_memcpy(addr, psta->cmn.mac_addr, ETH_ALEN);

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	there = rtw_get_stainfo_locked(pstapriv, addr) == psta
		&& rtw_sta_session_same(psta->session, session);
	if (there) {
		if (rtw_pmf_sta_mark(psta->flags & WLAN_STA_MFP, event, own_mfp,
				     psta->bpairwise_key_installed == _TRUE, psta->mfp_by_connect,
				     psta->mfp_negotiated))
			psta->flags |= WLAN_STA_MFP;
		else
			psta->flags &= ~WLAN_STA_MFP;
		psta->mfp_by_connect = rtw_pmf_sta_required(psta->mfp_by_connect, event);
		psta->mfp_negotiated = rtw_pmf_sta_negotiated(psta->mfp_negotiated, event);
	}
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);

	return there;
}

/*
 * The answer to a set-key request that took a station's pairwise key away
 * ("none") for the association its lookup recorded (session), once its
 * set-key command was made or not (made): whether the removal is done
 * (rtw_sta_key_removal_done()). A command that was not made was either
 * refused by its own look at the session, for an association that ended
 * since the lookup, or could not be allocated: the look here, under the
 * lock a session ends under, tells the two apart. Only an association that
 * still stands keeps the key in the CAM, and its removal is asked again.
 */
bool rtw_sta_key_removed(struct sta_priv *pstapriv, struct sta_info *psta, u32 session, bool made)
{
	_irqL irqL;
	bool there;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	there = rtw_sta_session_is_locked(pstapriv, psta, session);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);

	return rtw_sta_key_removal_done(made, there);
}

/*
 * Arm one of a station's own timers (ADDBA, SA Query). Under sta_hash_lock,
 * and only while the entry is still hashed as the station of addr:
 * rtw_free_stainfo() unhashes under that lock before it cancels the
 * station's timers, so no timer is armed on an entry after that cancel, to
 * fire on whoever is handed the entry next. The caller looked the station up
 * a moment ago and may hold a pointer to an entry that has changed hands
 * since; then nothing is armed.
 *
 * The session the timer is armed for goes to *session. The handler asks
 * rtw_sta_timer_due() with it and does nothing for a session that is over:
 * a station that associates again in its entry cancels nothing by itself.
 */
bool rtw_sta_set_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr,
		       _timer *timer, u32 *session, u32 ms)
{
	struct sta_priv *pstapriv = &padapter->stapriv;
	_irqL irqL;
	bool there;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	there = rtw_get_stainfo_locked(pstapriv, addr) == psta;
	if (there) {
		*session = psta->session;
		_set_timer(timer, ms);
	}
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	return there;
}

/*
 * rtw_sta_set_timer() for a timer's own handler arming it again: only for
 * the association it was armed for (session), asked in the hold of
 * sta_hash_lock where a session begins and ends, and only while addr still
 * leads to this entry. An entry freed, or handed to another association
 * since (the same station's included), gets nothing armed, and the session
 * the timer was armed for is left as it is.
 */
bool rtw_sta_rearm_timer(_adapter *padapter, struct sta_info *psta, const u8 *addr,
			 _timer *timer, u32 session, u32 ms)
{
	struct sta_priv *pstapriv = &padapter->stapriv;
	_irqL irqL;
	bool there;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	there = rtw_get_stainfo_locked(pstapriv, addr) == psta && rtw_sta_session_same(psta->session, session);
	if (there)
		_set_timer(timer, ms);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	return there;
}

/*
 * A slot kept for the station that made room in a full AP table
 * (rtw_ap_sta_evict()). The entry that gave way carries the station's
 * address and until when, from the eviction to the allocation that hands
 * the entry out again, which zeroes both: one record for each eviction in
 * flight, on the entry it frees, and none allocated. All under
 * sta_hash_lock, as the pool.
 *
 * Whether psta is kept, for addr (any station when NULL), at now.
 */
static bool rtw_sta_owed_to(const struct sta_info *psta, const u8 *addr, systime now)
{
	if (!psta->owed || !rtw_time_after(psta->owed_until, now))
		return false;
	return !addr || _rtw_memcmp(psta->owed_to, addr, ETH_ALEN);
}

/*
 * Whether an entry kept for addr is on its way back (an association's,
 * still in the table until its delete event; on sta_retired or sta_ripe) or
 * back in the pool. drop: each such record ends (addr has an entry).
 */
static bool rtw_sta_owed_walk(struct sta_priv *pstapriv, const u8 *addr, systime now, bool drop)
{
	_list *phead, *plist;
	struct sta_info *psta;
	bool found = false;
	int i;

	for (i = 0; i <= NUM_STA + 2; i++) {
		if (i < NUM_STA)
			phead = &pstapriv->sta_hash[i];
		else if (i == NUM_STA)
			phead = &pstapriv->sta_retired;
		else if (i == NUM_STA + 1)
			phead = &pstapriv->sta_ripe;
		else
			phead = get_list_head(&pstapriv->free_sta_queue);
		for (plist = get_next(phead); plist != phead; plist = get_next(plist)) {
			if (i < NUM_STA)
				psta = LIST_CONTAINOR(plist, struct sta_info, hash_list);
			else if (i <= NUM_STA + 1)
				psta = LIST_CONTAINOR(plist, struct sta_info, retire_list);
			else
				psta = LIST_CONTAINOR(plist, struct sta_info, list);
			if (!rtw_sta_owed_to(psta, addr, now))
				continue;
			if (!drop)
				return true;
			found = true;
			psta->owed = 0;
		}
	}
	return found;
}

/*
 * The entry that gives way is kept for addr for ms from now. Only while it
 * is the entry its holder looked up (session) or is on its way back, its
 * session over: an entry handed out again since is another station's, and
 * nothing is kept. Returns whether it is kept.
 */
bool rtw_sta_owe(struct sta_priv *pstapriv, struct sta_info *psta, u32 session, const u8 *addr, u32 ms)
{
	u32 now_session;
	bool kept = false;
	_irqL irqL;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	now_session = READ_ONCE(psta->session);
	if (rtw_sta_session_same(now_session, session) || !rtw_sta_session_live(now_session)) {
		_rtw_memcpy(psta->owed_to, addr, ETH_ALEN);
		psta->owed_until = rtw_get_current_time() + rtw_ms_to_systime(ms);
		psta->owed = 1;
		kept = true;
	}
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	return kept;
}

/* whether a slot is on its way back for addr, or back and kept for it */
bool rtw_sta_owed_pending(struct sta_priv *pstapriv, const u8 *addr)
{
	bool pending;
	_irqL irqL;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	pending = rtw_sta_owed_walk(pstapriv, addr, rtw_get_current_time(), false);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	return pending;
}

/*
 * The broadcast station's entry is taken once, by the init
 * (rtw_init_drv_sw(), the first allocation of the table), and goes with the
 * table: while the adapter runs it is started over in place
 * (rtw_init_bcmc_stainfo()) and never freed (rtw_sta_retire() refuses it).
 * So it never asks the pool for an entry again, and the pool keeps none
 * for it. It is told by bcmc_entry, which only its allocation sets, not by
 * its address.
 *
 * Takes an entry out of the pool for hwaddr, or returns NULL: an entry
 * kept for hwaddr first, else one kept for no other station
 * (rtw_sta_owe()); an entry kept for another station is not hwaddr's while
 * its time runs. Under sta_hash_lock.
 */
static struct sta_info *rtw_sta_entry_get(struct sta_priv *pstapriv, const u8 *hwaddr, bool bcmc)
{
	_list *phead = get_list_head(&pstapriv->free_sta_queue), *plist;
	struct sta_info *psta, *free_one = NULL;
	systime now = rtw_get_current_time();

	for (plist = get_next(phead); plist != phead; plist = get_next(plist)) {
		psta = LIST_CONTAINOR(plist, struct sta_info, list);
		if (rtw_sta_owed_to(psta, hwaddr, now)) {
			free_one = psta;
			break;
		}
		if (!free_one && !rtw_sta_owed_to(psta, NULL, now))
			free_one = psta;
	}
	if (!free_one)
		return NULL;

	psta = free_one;
	rtw_list_delete(&psta->list);
	/* hwaddr has an entry now: a slot still on its way back for it is anyone's */
	rtw_sta_owed_walk(pstapriv, hwaddr, now, true);
	if (bcmc)
		pstapriv->bcmc_entry = psta;
	return psta;
}

/* An entry goes back into the pool. Never the broadcast station's (rtw_sta_entry_get()); were it, the next rtw_init_bcmc_stainfo() takes one again. */
static void rtw_sta_entry_put(struct sta_priv *pstapriv, struct sta_info *psta)
{
	_irqL irqL;

	_enter_critical_bh(&(pstapriv->sta_hash_lock), &irqL);
	rtw_list_insert_tail(&psta->list, get_list_head(&pstapriv->free_sta_queue));
	if (psta == pstapriv->bcmc_entry)
		pstapriv->bcmc_entry = NULL;
	_exit_critical_bh(&(pstapriv->sta_hash_lock), &irqL);
}

/*
 * The fields of an entry's new use that are not list heads: an allocation
 * sets them after it zeroed the entry and pointed its heads at themselves,
 * and the group entry's restart in place after it zeroed the rest
 * (rtw_bcmc_sta_restart()). Under sta_hash_lock.
 */
static void rtw_stainfo_start_use(struct sta_priv *pstapriv, struct sta_info *psta)
{
	struct recv_reorder_ctrl *preorder_ctrl;
	int i;

	/* no frame received yet: a first frame with sequence number 0 must not look like a duplicate */
	for (i = 0; i < 16; i++) {
		rtw_rx_dup_init(&psta->sta_recvpriv.rxcache.tid_rxseq[i]);
		rtw_rx_dup_init(&psta->sta_recvpriv.bmc_tid_rxseq[i]);
	}
	rtw_rx_dup_init(&psta->sta_recvpriv.nonqos_rxseq);
	rtw_rx_dup_init(&psta->sta_recvpriv.nonqos_bmc_rxseq);

	/* for A-MPDU Rx reordering buffer control */
	for (i = 0; i < 16 ; i++) {
		preorder_ctrl = &psta->recvreorder_ctrl[i];
		preorder_ctrl->padapter = pstapriv->padapter;
		preorder_ctrl->tid = i;
		preorder_ctrl->enable = _FALSE;
		preorder_ctrl->indicate_seq = 0xffff;
		preorder_ctrl->started = 0;
		preorder_ctrl->plain_seq = 0xffff;
		preorder_ctrl->trusted_seq = 0xffff;
		preorder_ctrl->bar_reach = 0xffff;
		#ifdef DBG_RX_SEQ
		RTW_INFO("DBG_RX_SEQ "FUNC_ADPT_FMT" tid:%u SN_CLEAR indicate_seq:%d\n"
			, FUNC_ADPT_ARG(pstapriv->padapter), i, preorder_ctrl->indicate_seq);
		#endif
		preorder_ctrl->wend_b = 0xffff;
		/* preorder_ctrl->wsize_b = (NR_RECVBUFF-2); */
		preorder_ctrl->wsize_b = 64;/* 64; */
		preorder_ctrl->ampdu_size = RX_AMPDU_SIZE_INVALID;
	}

	/* init for DM */
	psta->cmn.rssi_stat.rssi = (-1);
	psta->cmn.rssi_stat.rssi_cck = (-1);
	psta->cmn.rssi_stat.rssi_ofdm = (-1);
#ifdef CONFIG_ATMEL_RC_PATCH
	psta->flag_atmel_rc = 0;
#endif
	/* init for the sequence number of received management frame */
	psta->RxMgmtFrameSeqNum = 0xffff;
	rtw_sta_stats_reset(pstapriv->padapter, psta);

	rtw_alloc_macid(pstapriv->padapter, psta);

	psta->tx_q_enable = 0;
}

static struct sta_info *rtw_alloc_stainfo_entry(struct sta_priv *pstapriv, const u8 *hwaddr, bool bcmc)
{
	_irqL irqL2;
	s32	index;
	_list	*phash_list;
	struct sta_info	*psta;
	int i = 0;


	_enter_critical_bh(&(pstapriv->sta_hash_lock), &irqL2);
	psta = rtw_sta_entry_get(pstapriv, hwaddr, bcmc);
	if (!psta) {
		/* sta_hash_lock is let go once, at exit */
	} else {
		_rtw_init_stainfo(psta);
		/* under sta_hash_lock: the entry is this station's from here */
		WRITE_ONCE(psta->session, rtw_sta_session_issue(&pstapriv->session_last));
		/* handed out now: the one write of this time (rtw_sta_evict.h) */
		psta->first_seen = rtw_get_current_time();
		/* no association yet: none older than the entry */
		psta->asoc_seen = psta->first_seen;
		/* its first key numbers above every frame an earlier entry sent: rtw_tx_key_first_pn() */
		psta->dot11txpn.val = pstapriv->tx_pn_floor;

		psta->padapter = pstapriv->padapter;

		_rtw_memcpy(psta->cmn.mac_addr, hwaddr, ETH_ALEN);

		index = wifi_mac_hash(hwaddr);


		if (index >= NUM_STA) {
			psta = NULL;
			goto exit;
		}
		phash_list = &(pstapriv->sta_hash[index]);

		/* _enter_critical_bh(&(pstapriv->sta_hash_lock), &irqL2); */

		rtw_list_insert_tail(&psta->hash_list, phash_list);

		pstapriv->asoc_sta_count++;

		/* _exit_critical_bh(&(pstapriv->sta_hash_lock), &irqL2); */

		rtw_stainfo_start_use(pstapriv, psta);
		/* the station's timers and TX queue work were set up with the pool: rtw_stainfo_zero() */
		for (i = 0; i < TID_NUM; i++)
			_rtw_init_listhead(&psta->recvreorder_ctrl[i].pending_recvframe_queue.queue);
		_rtw_init_listhead(&psta->tx_queue.queue);
	}

exit:

	_exit_critical_bh(&(pstapriv->sta_hash_lock), &irqL2);


	if (psta)
		rtw_mi_update_iface_status(&(pstapriv->padapter->mlmepriv), 0);

	return psta;
}

/* struct	sta_info *rtw_alloc_stainfo(_queue *pfree_sta_queue, unsigned char *hwaddr) */
struct	sta_info *rtw_alloc_stainfo(struct	sta_priv *pstapriv, const u8 *hwaddr)
{
	return rtw_alloc_stainfo_entry(pstapriv, hwaddr, false);
}


/*
 * A free has two halves. The first, rtw_sta_retire(), claims the entry (see
 * there), ends its session and unhashes it, then takes it out of every
 * structure through which a pointer to it can be found or that holds
 * something of it. The second, rtw_sta_reap(), empties the same structures
 * again, releases the entry's association id and HAL id, resets its plain
 * fields and gives the slot back. Between the two the entry keeps its ids:
 * no other entry takes them while a late holder can still use them.
 *
 * Those structures are ONE table, rtw_sta_drains[], that both halves run in
 * the same order, each row under its own lock. A holder that looked the
 * entry up before the first half may link, queue or store something on it
 * afterwards; the second half's run undoes that. A structure added later is
 * a row here, in both halves at once. Every row is safe to run twice.
 *
 * The first half sleeps nowhere. A free is called from a timer (the
 * expiry of the authentication list), from the receive path, from the
 * command thread and from process context; some callers hold
 * pmlmepriv->lock around it, one with scanned_queue.lock inside it. No
 * caller holds a lock the rows take: one that held asoc_list_lock or
 * auth_list_lock would deadlock in their rows, and no row waits for a
 * timer or a work item. The second half runs later, in the command
 * thread, after one RCU grace period that began after the first half
 * ended (rtw_sta_reap_work()): a holder that looked the entry up in a
 * section the grace period waits for is done with it by then. Which
 * sections that is: rtw_sta_grace_period(), and the read-section markers
 * of the receive walk, the transmit call and the timers. A pre-link entry stays
 * in the table and is never given back: its second half runs at once,
 * with the waited cancels of its timers and queue work, in the caller's
 * context as before the split.
 */
struct rtw_sta_drain_arg {
	_adapter *padapter;
	struct sta_info *psta;
	/* a pre-link entry stays the peer's and keeps its id, so its id's slots too */
	u8 is_pre_link_sta;
	/*
	 * a free of a station that leaves the table (not a pre-link entry,
	 * not the group entry's restart): its rows close the entry to late
	 * holders (the marks), and its second half comes later
	 */
	u8 retiring;
};

struct rtw_sta_drain {
	const char *what;
	void (*drain)(const struct rtw_sta_drain_arg *arg);
};

/*
 * The frames the entry holds go with it, on every path that frees it:
 * the SAE Confirm held until the external authentication ends
 * (rtw_sae_preprocess()) and the association request kept for hostapd
 * until the add event (OnAssocReq()). Only ap_free_sta() freed the
 * first, nothing the second; the pool's next allocation zeroes both
 * pointers, so an entry freed by the expiry of the authentication list
 * or by a refusal lost them (an SAE exchange left unfinished, from any
 * address, cost the kernel its Confirm). A held Confirm is never sent
 * now: its TX status says so, after the lock (ap_free_sta()), or the
 * cookie hostapd waits on would never be answered.
 */
static void rtw_sta_drain_held_frames(const struct rtw_sta_drain_arg *arg)
{
#ifdef CONFIG_IOCTL_CFG80211
	struct sta_info *psta = arg->psta;
	_irqL irqL0;
	u8 *held_auth = NULL;
	u32 held_auth_len = 0;
	u64 held_auth_cookie = 0;

	_enter_critical_bh(&psta->lock, &irqL0);
	if (psta->pauth_frame) {
		held_auth = psta->pauth_frame;
		held_auth_len = psta->auth_len;
		held_auth_cookie = psta->auth_cookie;
		psta->pauth_frame = NULL;
		psta->auth_len = 0;
	}
	if (psta->passoc_req) {
		rtw_mfree(psta->passoc_req, psta->assoc_req_len);
		psta->passoc_req = NULL;
		psta->assoc_req_len = 0;
	}
	_exit_critical_bh(&psta->lock, &irqL0);
	if (held_auth) {
		rtw_cfg80211_mgmt_tx_verdict(arg->padapter->rtw_wdev, held_auth_cookie, held_auth, held_auth_len, false, GFP_ATOMIC);
		rtw_mfree(held_auth, held_auth_len);
	}
#endif /* CONFIG_IOCTL_CFG80211 */
}

/*
 * The frames held back for the station (xmit_enqueue()), under the queue's
 * own lock. A free that retires the entry marks it in its own hold of that
 * lock first: from there no frame is held back on it and its queue is
 * neither enabled nor switched off (rtw_xmit_queue_set(),
 * rtw_xmit_queue_clear()), so its queue work is not scheduled again.
 */
static void rtw_sta_drain_tx_queue(const struct rtw_sta_drain_arg *arg)
{
	_irqL irqL0;

	if (arg->retiring) {
		_enter_critical_bh(&arg->psta->tx_queue.lock, &irqL0);
		arg->psta->tx_queue_retired = 1;
		_exit_critical_bh(&arg->psta->tx_queue.lock, &irqL0);
	}
	rtw_free_xmitframe_queue(&arg->padapter->xmitpriv, &arg->psta->tx_queue);
}

/* one access category: its pending frames, its node on the HAL's list of stations with frames, its count */
static void rtw_sta_drain_ac(struct xmit_priv *pxmitpriv, struct tx_servq *ptxservq, int ac, int *pending_qcnt)
{
	struct hw_xmit *phwxmit = pxmitpriv->hwxmits + ac;

	rtw_free_xmitframe_queue(pxmitpriv, &ptxservq->sta_pending);
	rtw_list_delete(&ptxservq->tx_pending);
	phwxmit->accnt -= ptxservq->qcnt;
	pending_qcnt[ac] = ptxservq->qcnt;
	ptxservq->qcnt = 0;
}

/* under the transmit lock: the sleep queue, the entry's bits in an AP's power-save maps, the four access categories */
static void rtw_sta_drain_xmit(const struct rtw_sta_drain_arg *arg)
{
	_adapter *padapter = arg->padapter;
	struct sta_info *psta = arg->psta;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct sta_xmit_priv *pstaxmitpriv = &psta->sta_xmitpriv;
#if defined(CONFIG_AP_MODE) && defined(CONFIG_NATIVEAP_MLME)
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct mlme_ext_info *pmlmeinfo = &padapter->mlmeextpriv.mlmext_info;
#endif
	int pending_qcnt[4];
	_irqL irqL0;

	_enter_critical_bh(&pxmitpriv->lock, &irqL0);

	/* from here no frame goes onto its sleep queue or access categories (rtw_xmit_classifier(), xmitframe_enqueue_for_sleeping_sta()) */
	if (arg->retiring)
		psta->xmit_retired = 1;

	rtw_free_xmitframe_queue(pxmitpriv, &psta->sleep_q);
	psta->sleepq_len = 0;

#if defined(CONFIG_AP_MODE) && defined(CONFIG_NATIVEAP_MLME)
	/*
	 * What an AP's two power-save maps (stations asleep; frames buffered)
	 * say of the entry goes here, with its sleep queue, under the lock
	 * the writers of the maps hold. Bit 0 of both is the group's: frames
	 * to a group address are buffered, the bit announces them and their
	 * release at the DTIM asks for it. An entry that never associated has
	 * association id 0, and the bit numbered by the id used to be cleared
	 * for every entry, with no lock: an Authentication frame from anybody
	 * in range and nothing more (the entry is freed when the
	 * authentication list expires, or when a frame is refused) took the
	 * group's bits, and the buffered group frames stayed on the queue,
	 * unannounced, until the next one was buffered. So a station's bits
	 * go only for an id of its own, above 0 and inside the table
	 * (rtw_tim_map_clear() takes a u8: an id past the table would come
	 * round to a low bit), and the group's only with the group's own
	 * entry, whose queue the line above emptied: bcmc_entry names it for
	 * the table's life, and only its restart runs this row for it
	 * (rtw_bcmc_sta_restart()). A station's id is the entry's until the
	 * second half releases it after its own run of this row: a bit a late
	 * holder sets in between goes in that run. The id's bits are the
	 * entry's while the id table's slot names the entry, whatever the mode
	 * is by the second half: a start of the AP clears the table
	 * (start_ap_mode()) and may hand the id to another station before
	 * this entry's second half runs.
	 */
	if (pmlmeinfo->state == _HW_STATE_AP_ && psta == pstapriv->bcmc_entry) {
		rtw_tim_map_clear(padapter, pstapriv->sta_dz_bitmap, 0);
		rtw_tim_map_clear(padapter, pstapriv->tim_bitmap, 0);
	}
	if (psta->cmn.aid > 0 && psta->cmn.aid <= pstapriv->max_aid
	    && pstapriv->sta_aid[psta->cmn.aid - 1] == psta) {
		rtw_tim_map_clear(padapter, pstapriv->sta_dz_bitmap, psta->cmn.aid);
		rtw_tim_map_clear(padapter, pstapriv->tim_bitmap, psta->cmn.aid);
	}
#endif

	rtw_sta_drain_ac(pxmitpriv, &pstaxmitpriv->vo_q, 0, pending_qcnt);
	rtw_sta_drain_ac(pxmitpriv, &pstaxmitpriv->vi_q, 1, pending_qcnt);
	rtw_sta_drain_ac(pxmitpriv, &pstaxmitpriv->be_q, 2, pending_qcnt);
	rtw_sta_drain_ac(pxmitpriv, &pstaxmitpriv->bk_q, 3, pending_qcnt);

	rtw_os_wake_queue_at_free_stainfo(padapter, pending_qcnt);

	_exit_critical_bh(&pxmitpriv->lock, &irqL0);
}

/* frames that wait for this station's key hold pointers into it */
static void rtw_sta_drain_rx_park(const struct rtw_sta_drain_arg *arg)
{
	rtw_rx_park_drop_sta(arg->padapter, arg->psta);
}

/* return a partly reassembled MSDU to the pool, or its fragments leak with the station; counted as the other drops are */
static void rtw_sta_drain_defrag(const struct rtw_sta_drain_arg *arg)
{
	rtw_rx_defrag_flush(arg->padapter, arg->psta);
}

static void rtw_sta_drain_timers(const struct rtw_sta_drain_arg *arg)
{
#ifdef CONFIG_IEEE80211W
	/*
	 * Not waited for: callers hold pmlmepriv->lock here (a join that
	 * replaces the AP, the end of a scan, an AP start), and the SA Query
	 * timeout takes that lock when it reports a join result, which it
	 * does when a join is under way on a live link (CONFIG_RTW_80211R).
	 * Nothing needs the wait. The session ended with the unhash
	 * (rtw_sta_retire()), so a callback that starts now does nothing and
	 * nothing arms the timer again (rtw_sta_set_timer()); one that is
	 * past its check acts for the association that is ending, as it
	 * could a moment earlier, and reads the entry, which stays in the
	 * table until the second half has waited for it (rtw_sta_reap()).
	 */
	_cancel_timer_nowait(&arg->psta->dot11w_expire_timer);
#endif /* CONFIG_IEEE80211W */
	/* not waited for here either: a row never waits (rtw_sta_reap() does, for an entry that leaves) */
	_cancel_timer_nowait(&arg->psta->addba_retry_timer);
}

/*
 * A-MPDU RX reordering: end each TID's session and drop what waits,
 * under the queue lock. An RX walk that matched the station before it
 * was unhashed takes that lock and re-checks enable before it queues a
 * frame or arms the timer, so after the cancel nothing arms it again.
 */
static void rtw_sta_drain_reorder(const struct rtw_sta_drain_arg *arg)
{
	struct recv_reorder_ctrl *preorder_ctrl;
	int i;

	for (i = 0; i < 16 ; i++) {
		preorder_ctrl = &arg->psta->recvreorder_ctrl[i];
		rtw_rx_reorder_end_drop(arg->padapter, preorder_ctrl);
		/* not waited for: a row never waits (rtw_sta_reap() does, for an entry that leaves) */
		_cancel_timer_nowait(&preorder_ctrl->reordering_ctrl_timer);
	}
}

/*
 * The two tables indexed by the entry's HAL id: phydm's station table
 * (cleared where it still names this entry, SetHalODMVar()) and the id
 * table's pointer (rtw_macid_unlink()), whatever the entry's role. The
 * row of phydm used to be cleared only for an entry neither marked
 * WIFI_AP_STATE nor broadcast. The id is released by the second half,
 * after its own run of this row, so no other entry holds it here.
 */
static void rtw_sta_drain_hal_slots(const struct rtw_sta_drain_arg *arg)
{
	if (arg->is_pre_link_sta)
		return;
	rtw_hal_set_odm_var(arg->padapter, HAL_ODM_STA_INFO, arg->psta, _FALSE);
	rtw_macid_unlink(arg->padapter, arg->psta);
}

#ifdef CONFIG_AP_MODE
/*
 * Off the association list as well. The callers that end an
 * association take the entry off it first and count it out
 * (ap_free_sta()'s), and this finds it unlinked. An entry freed while
 * still on it stayed linked: counted in asoc_list_cnt, read as alive
 * by the expiry walk (expire_to is 0 after a free), and when the pool
 * handed it out again _rtw_init_stainfo() pointed its node at itself
 * while the list still led to it, so a walk of the list never got back
 * to its head (expire_timeout_chk(), under asoc_list_lock with bottom
 * halves off).
 */
static void rtw_sta_drain_asoc_list(const struct rtw_sta_drain_arg *arg)
{
	struct sta_priv *pstapriv = &arg->padapter->stapriv;
	_irqL irqL0;

	_enter_critical_bh(&pstapriv->asoc_list_lock, &irqL0);
	if (!rtw_is_list_empty(&arg->psta->asoc_list)) {
		rtw_list_delete(&arg->psta->asoc_list);
		pstapriv->asoc_list_cnt--;
	}
	_exit_critical_bh(&pstapriv->asoc_list_lock, &irqL0);
}

static void rtw_sta_drain_auth_list(const struct rtw_sta_drain_arg *arg)
{
	struct sta_priv *pstapriv = &arg->padapter->stapriv;
	_irqL irqL0;

	_enter_critical_bh(&pstapriv->auth_list_lock, &irqL0);
	if (!rtw_is_list_empty(&arg->psta->auth_list)) {
		rtw_list_delete(&arg->psta->auth_list);
		pstapriv->auth_list_cnt--;
	}
	_exit_critical_bh(&pstapriv->auth_list_lock, &irqL0);
}
#endif /* CONFIG_AP_MODE */

/* the session trackers, under the tracker queue's lock */
static void rtw_sta_drain_trackers(const struct rtw_sta_drain_arg *arg)
{
	rtw_st_ctl_clear_tracker_q(&arg->psta->st_ctl);
}

static const struct rtw_sta_drain rtw_sta_drains[] = {
	{ "held frames", rtw_sta_drain_held_frames },
	{ "frames held back", rtw_sta_drain_tx_queue },
	{ "sleep queue, power-save bits, access categories", rtw_sta_drain_xmit },
	{ "frames parked for the key", rtw_sta_drain_rx_park },
	{ "defragment queue", rtw_sta_drain_defrag },
	{ "timers", rtw_sta_drain_timers },
	{ "reorder queues and their timers", rtw_sta_drain_reorder },
	{ "HAL id's slots", rtw_sta_drain_hal_slots },
#ifdef CONFIG_AP_MODE
	{ "association list", rtw_sta_drain_asoc_list },
	{ "authentication list", rtw_sta_drain_auth_list },
#endif
	{ "session trackers", rtw_sta_drain_trackers },
};

static void rtw_sta_drain_all(const struct rtw_sta_drain_arg *arg)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(rtw_sta_drains); i++)
		rtw_sta_drains[i].drain(arg);
}

/*
 * An entry is given back once, by the holder whose entry it still is.
 *
 * More than one context can come to free one entry: a frame handler with the
 * pointer of its own lookup, the delete event queued for the entry's
 * association, a list's expiry, a walk of the whole table. The first hold of
 * sta_hash_lock below is the claim, taken in the hold that unhashes the entry
 * and ends its session, so of two callers one claims and the other finds the
 * entry no longer its own and does nothing at all: not the count, not the
 * lists, not the pool, not the id tables, not the keys. Without it the second
 * caller counted the entry out again and linked its node into the pool a
 * second time (a node linked twice points at itself: a walk of the pool never
 * comes back to the head, and every later allocation is handed that entry).
 *
 * @session NULL, a holder of the pointer alone: refused only when the entry
 * is given back already, which is unhashed AND its session ended. Neither
 * alone says so: rtw_free_all_stainfo() unhashes its entries itself before it
 * frees them, their sessions still live, and rtw_sta_pairwise_key_forget()
 * keeps a hashed entry with its session ended for a moment. Such a holder
 * cannot tell an entry the pool handed to another station since its lookup
 * (hashed again, a live session) from its own, so it is one whose pointer
 * cannot have changed hands.
 *
 * @session set, a holder that recorded the session of the association it
 * means (rtw_get_stainfo_session()): the entry is its own only while it holds
 * that session. An entry given back, or another station's by now, or the same
 * station's next association in place, is left alone.
 *
 * The group entry is no caller's to free: it is the table's for the
 * adapter's life, started over in place (rtw_init_bcmc_stainfo()). A
 * caller that holds it by a lookup that maps a group address to it, or by
 * bcmc_entry, is refused, and the entry stays hashed and named: a holder of
 * it dereferences the lookup with no test.
 *
 * Returns whether this call took the entry.
 */
static bool rtw_sta_retire(_adapter *padapter, struct sta_info *psta, const u32 *session, struct rtw_sta_drain_arg *arg)
{
	_irqL irqL0;
	struct	sta_priv *pstapriv = &padapter->stapriv;
	u8 is_pre_link_sta = _FALSE;

	if (psta == NULL)
		return false;

	is_pre_link_sta = rtw_is_pre_link_sta(pstapriv, psta->cmn.mac_addr);

	/* the claim, in the hold that unhashes: see above; never the group entry's */
	_enter_critical_bh(&(pstapriv->sta_hash_lock), &irqL0);
	if (psta == pstapriv->bcmc_entry
	    || (session ? !rtw_sta_session_same(psta->session, *session)
			: (!rtw_sta_session_live(psta->session) && rtw_is_list_empty(&psta->hash_list)))) {
		_exit_critical_bh(&(pstapriv->sta_hash_lock), &irqL0);
		return false;
	}

	if (is_pre_link_sta == _FALSE) {
		/* in the section that unhashes: see sta_hash_gen in struct sta_priv */
		pstapriv->sta_hash_gen++;
		rtw_list_delete(&psta->hash_list);
		pstapriv->asoc_sta_count--;
		/* with the unhash: whoever recorded the session finds it over */
		WRITE_ONCE(psta->session, rtw_sta_session_end(psta->session));
		/* the entry draws no more numbers; what it drew, no later entry draws again */
		pstapriv->tx_pn_floor = rtw_tx_key_pn_floor(pstapriv->tx_pn_floor, rtw_tx_key_sta_end(psta));
		_exit_critical_bh(&(pstapriv->sta_hash_lock), &irqL0);
		rtw_mi_update_iface_status(&(padapter->mlmepriv), 0);
	} else {
		_exit_critical_bh(&(pstapriv->sta_hash_lock), &irqL0);
		_enter_critical_bh(&psta->lock, &irqL0);
		psta->state = WIFI_FW_PRE_LINK;
		_exit_critical_bh(&psta->lock, &irqL0);
		/* the entry stays the peer's, the association it had is over */
		rtw_sta_session_restart(padapter, psta, false);
	}

#ifdef CONFIG_RTW_80211K
	rm_post_event(padapter, RM_ID_FOR_ALL(psta->cmn.aid), RM_EV_cancel);
#endif

	_enter_critical_bh(&psta->lock, &irqL0);
	psta->state &= ~_FW_LINKED;
	_exit_critical_bh(&psta->lock, &irqL0);

	arg->padapter = padapter;
	arg->psta = psta;
	arg->is_pre_link_sta = is_pre_link_sta;
	arg->retiring = !is_pre_link_sta;
	rtw_sta_drain_all(arg);

	/*
	 * Listed at the end, once its rows ran: the grace period the work
	 * waits for begins after this, so a holder that found the entry before
	 * the unhash, or a late one the rows undid, is done with it before the
	 * second half. Scheduled in the same hold, so the table's teardown
	 * either finds the entry listed or keeps the work from running
	 * (rtw_sta_reap_all()).
	 */
	if (arg->retiring) {
		_enter_critical_bh(&(pstapriv->sta_hash_lock), &irqL0);
		rtw_list_insert_tail(&psta->retire_list, &pstapriv->sta_retired);
		if (!pstapriv->sta_reap_stopped)
			_set_workitem(&pstapriv->sta_reap_work);
		_exit_critical_bh(&(pstapriv->sta_hash_lock), &irqL0);
	}
	return true;
}

/* the second half: the table again, then the ids, the plain fields, the queues' locks and the slot */
static void rtw_sta_reap(const struct rtw_sta_drain_arg *arg)
{
	_adapter *padapter = arg->padapter;
	struct sta_info *psta = arg->psta;
	struct	sta_priv *pstapriv = &padapter->stapriv;
#if defined(CONFIG_AP_MODE) && defined(CONFIG_NATIVEAP_MLME)
	struct mlme_ext_info *pmlmeinfo = &padapter->mlmeextpriv.mlmext_info;
#endif
	int i;

	/*
	 * An entry that leaves: its timers and its queue work, waited for,
	 * before the table's run that undoes what they did. Here only, in
	 * the command thread or the context that stopped it, which may sleep
	 * and hold no lock: the callbacks take pmlmepriv->lock (SA Query),
	 * the reorder queue's lock, and the queue work tx_queue.lock and the
	 * transmit path's locks. They are final, and the rows' unwaited
	 * cancels after them find dead timers: nothing arms a reorder timer
	 * after the first half ended the session (rtw_rx_reorder_end_drop()
	 * says why), and the marks keep the queue work from being armed.
	 */
	if (arg->retiring || arg->is_pre_link_sta) {
		_cancel_timer_ex(&psta->addba_retry_timer);
#ifdef CONFIG_IEEE80211W
		_cancel_timer_ex(&psta->dot11w_expire_timer);
#endif
		for (i = 0; i < TID_NUM; i++)
			_cancel_timer_ex(&psta->recvreorder_ctrl[i].reordering_ctrl_timer);
		if (psta->tx_q_work.func)
			_cancel_workitem_sync(&psta->tx_q_work);
	}

	rtw_sta_drain_all(arg);

	/* release mac id for non-bc/mc station, */
	if (arg->is_pre_link_sta == _FALSE)
		rtw_release_macid(pstapriv->padapter, psta);

#ifdef CONFIG_TDLS
	psta->tdls_sta_state = TDLS_STATE_NONE;
#endif /* CONFIG_TDLS */

#ifdef CONFIG_AP_MODE
	psta->expire_to = 0;
#ifdef CONFIG_ATMEL_RC_PATCH
	psta->flag_atmel_rc = 0;
#endif
	psta->sleepq_ac_len = 0;
	psta->qos_info = 0;

	psta->max_sp_len = 0;
	psta->uapsd_bk = 0;
	psta->uapsd_be = 0;
	psta->uapsd_vi = 0;
	psta->uapsd_vo = 0;

	psta->has_legacy_ac = 0;

#ifdef CONFIG_NATIVEAP_MLME

	/*
	 * The entry's slot in the id table, while it still names the entry
	 * (its bits in the power-save maps went with the table's run above),
	 * by the slot and not by the mode at this second half: the mode may
	 * have left AP since the free, and a start of the AP clears the table.
	 */
	if (psta->cmn.aid > 0 && psta->cmn.aid <= pstapriv->max_aid && pstapriv->sta_aid[psta->cmn.aid - 1] == psta) {
		pstapriv->sta_aid[psta->cmn.aid - 1] = NULL;
		psta->cmn.aid = 0;
	}

#endif /* CONFIG_NATIVEAP_MLME	 */

#ifdef CONFIG_TX_MCAST2UNI
	psta->under_exist_checking = 0;
#endif /* CONFIG_TX_MCAST2UNI */

#endif /* CONFIG_AP_MODE	 */

	_rtw_deinit_queue(&psta->tx_queue);
	rtw_st_ctl_deinit(&psta->st_ctl);

	if (arg->is_pre_link_sta == _FALSE) {
		_rtw_spinlock_free(&psta->lock);

		rtw_sta_entry_put(pstapriv, psta);
	}
}

/* the second halves of a batch of retired entries, in the order they were retired */
static void rtw_sta_reap_batch(_adapter *padapter, _list *batch)
{
	struct rtw_sta_drain_arg arg;

	while (!rtw_is_list_empty(batch)) {
		struct sta_info *psta = LIST_CONTAINOR(get_next(batch), struct sta_info, retire_list);

		rtw_list_delete(&psta->retire_list);
		arg.padapter = padapter;
		arg.psta = psta;
		arg.is_pre_link_sta = _FALSE;
		arg.retiring = 1;
		rtw_sta_reap(&arg);
	}
}

/*
 * The grace period a free's second half waits for: the one the transmit
 * key hand-over waits for (rtw_tx_key_sync()), picked the same way.
 * synchronize_sched() where the target's headers still declare it (the
 * split-flavor kernels: there synchronize_rcu() of a preemptible RCU waits
 * for marked sections only, and the sched flavor waits for every section
 * with bottom halves or preemption off, the marked ones of the receive
 * walk, the transmit call and the timers included); synchronize_rcu()
 * where the flavors are one. A reader that marks a section in a context
 * that can be preempted would need synchronize_rcu() on the split kernels
 * as well: none does.
 */
static void rtw_sta_grace_period(void)
{
#if RTW_RCUPDATE_HAS_SYNCHRONIZE_SCHED
	synchronize_sched();
#else
	synchronize_rcu();
#endif
}

/*
 * The work of a table: the entries retired so far wait one grace period,
 * which begins after each retire ended (it lists the entry last), then go
 * to the command thread (RTW_CMD_REQ_STA_REAP). Process context, no lock
 * held; the grace period (rtw_sta_grace_period()) sleeps here and in the
 * table's teardown, nowhere else. A request made
 * while the thread is stopped waits for it; until then the entries stay
 * ripe, and the context that stopped it, or the table's teardown, reaps
 * them (rtw_sta_reap_all()).
 */
static void rtw_sta_reap_work(_workitem *work)
{
	struct sta_priv *pstapriv = container_of(work, struct sta_priv, sta_reap_work);
	_list batch;
	_irqL irqL0;

	_rtw_init_listhead(&batch);
	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
	rtw_list_splice_init(&pstapriv->sta_retired, &batch);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
	if (rtw_is_list_empty(&batch))
		return;

	rtw_sta_grace_period();

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
	rtw_list_splice_tail(&batch, &pstapriv->sta_ripe);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
	rtw_cmd_request(pstapriv->padapter, RTW_CMD_REQ_STA_REAP);
}

/*
 * The tables the command thread serves: the primary's and every virtual
 * interface's whose table is live (dvobj->sta_tables, set by the table's
 * init and cleared by its teardown before its memory goes).
 */
static _adapter *rtw_sta_table_iface(_adapter *padapter, int i)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);

	if (i >= dvobj->iface_nums || !(dvobj->sta_tables & BIT(i)))
		return NULL;
	return dvobj->padapters[i];
}

/* RTW_CMD_REQ_STA_REAP, in the command thread between two commands, with no lock held */
void rtw_sta_reap_ripe(_adapter *padapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);
	_adapter *iface;
	_list batch;
	_irqL irqL0;
	int i;

	for (i = 0; i < dvobj->iface_nums; i++) {
		iface = rtw_sta_table_iface(padapter, i);
		if (!iface)
			continue;
		_rtw_init_listhead(&batch);
		_enter_critical_bh(&iface->stapriv.sta_hash_lock, &irqL0);
		rtw_list_splice_init(&iface->stapriv.sta_ripe, &batch);
		_exit_critical_bh(&iface->stapriv.sta_hash_lock, &irqL0);
		rtw_sta_reap_batch(iface, &batch);
	}
}

/* one table's inline reap: its work stopped, both lists taken, one grace period, the second halves */
static void rtw_sta_reap_table(_adapter *iface, bool table_goes)
{
	struct sta_priv *pstapriv = &iface->stapriv;
	_list batch;
	_irqL irqL0;

	if (table_goes) {
		_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
		pstapriv->sta_reap_stopped = 1;
		_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
	}
	_cancel_workitem_sync(&pstapriv->sta_reap_work);

	_rtw_init_listhead(&batch);
	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
	rtw_list_splice_init(&pstapriv->sta_ripe, &batch);
	rtw_list_splice_tail(&pstapriv->sta_retired, &batch);
	_rtw_init_listhead(&pstapriv->sta_retired);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
	if (rtw_is_list_empty(&batch))
		return;
	rtw_sta_grace_period();
	rtw_sta_reap_batch(iface, &batch);
}

/*
 * The reap run inline, where the command thread does not run: by the
 * context that stopped it (rtw_stop_cmd_thread(), table_goes false: every
 * table it served) and before a table's memory goes
 * (rtw_stainfo_shutdown_all(), table_goes true: no work is scheduled on
 * that table again). A teardown takes its own table on every run, live
 * or not, so an entry retired after its first run is reaped by the next;
 * the primary's takes every live table too, and stops their work: the
 * primary goes before the virtual interfaces, and their work asks the
 * primary's command thread. Process context, no lock held, may sleep.
 */
void rtw_sta_reap_all(_adapter *padapter, bool table_goes)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);
	_adapter *iface;
	int i;

	if (table_goes) {
		rtw_sta_reap_table(padapter, true);
		if (!is_primary_adapter(padapter))
			return;
	}
	for (i = 0; i < dvobj->iface_nums; i++) {
		iface = rtw_sta_table_iface(padapter, i);
		if (iface && !(table_goes && iface == padapter))
			rtw_sta_reap_table(iface, table_goes);
	}
}

/*
 * The group entry started over in place: at an AP's start and stop and at
 * a change of mode (rtw_init_bcmc_stainfo(), stop_ap_mode()). The entry is
 * taken once, at the adapter's init, and goes with the table: it asks the
 * pool for nothing, so a table full of stations, or of stations retired and
 * not yet reaped, cannot starve it. It stays hashed and named by bcmc_entry
 * throughout, for the holders that look it up with no test, and none of its
 * list nodes or queue heads is pointed at itself (rtw_stainfo_zero_in_place()).
 *
 * In order:
 * 1. One hold of sta_hash_lock: lookups cached before see the table moved;
 *    the transmit key's byte held (rtw_tx_key_sta_end(), under
 *    tx_key_lock), so from here every data frame bound to the entry is
 *    refused; the table's floor raised to the entry's last packet number;
 *    then a new session, so a holder of the old one finds it over, and
 *    whoever sees the new one sees the hold.
 * 2. Everything the entry holds, each structure under its own lock: the
 *    free's own table (rtw_sta_drains[]), which takes the group's bits in
 *    the power-save maps with its sleep queue; then the HAL id, given back
 *    as the free gave it back.
 * 3. The plain fields zeroed, as an allocation zeroes them, but for what
 *    the entry keeps in place (rtw_stainfo_zero_in_place()). A group frame
 *    reads the HAL id in tx_key_lock after the hold's test
 *    (update_attrib_sec_info()), and the management path takes the shared
 *    management id, not the entry's: neither sees the zero.
 * 4. Under sta_hash_lock, the fields of a new use (rtw_stainfo_start_use(),
 *    which takes the HAL id again as the allocation takes it); last, in one
 *    hold of tx_key_lock inside it, the packet number becomes the larger of
 *    itself and the floor (never lowered: the robust management path draws
 *    a group number without looking at the hold, so only one counter under
 *    one lock keeps a number from coming twice under one key), and the
 *    byte moves on and is released (rtw_tx_key_switch()): a frame bound
 *    before the restart is stale after it.
 *
 * Sleeps nowhere: spinlocks, and the free's table, whose rows wait for no
 * timer or work (and the group entry arms none). Called in process context or from
 * the command thread, with pmlmepriv->lock held or not; inside it, the
 * order is pmlmepriv->lock, sta_hash_lock, tx_key_lock, each drain's lock
 * alone: the locks the free of the group entry took in that hold at an
 * AP's start and at the end of an IBSS.
 */
void rtw_bcmc_sta_restart(_adapter *padapter, struct sta_info *psta)
{
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct sta_xmit_priv *sx = &psta->sta_xmitpriv;
	struct rtw_sta_drain_arg arg;
	unsigned long flags;
	_irqL irqL0;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
	pstapriv->sta_hash_gen++;
	pstapriv->tx_pn_floor = rtw_tx_key_pn_floor(pstapriv->tx_pn_floor, rtw_tx_key_sta_end(psta));
	WRITE_ONCE(psta->session, rtw_sta_session_issue(&pstapriv->session_last));
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL0);

#ifdef CONFIG_RTW_80211K
	rm_post_event(padapter, RM_ID_FOR_ALL(psta->cmn.aid), RM_EV_cancel);
#endif
	arg.padapter = padapter;
	arg.psta = psta;
	arg.is_pre_link_sta = _FALSE;
	arg.retiring = 0;
	rtw_sta_drain_all(&arg);
	rtw_release_macid(padapter, psta);

	rtw_stainfo_zero_in_place(psta);

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
	rtw_stainfo_start_use(pstapriv, psta);
	spin_lock_irqsave(&sx->tx_key_lock, flags);
	psta->dot11txpn.val = rtw_tx_key_pn_floor(psta->dot11txpn.val, pstapriv->tx_pn_floor);
	WRITE_ONCE(sx->tx_key_gen, rtw_tx_key_switch(sx->tx_key_gen));
	spin_unlock_irqrestore(&sx->tx_key_lock, flags);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL0);
}

/*
 * The free: the first half; the second comes later (rtw_sta_reap_work()),
 * at once only for a pre-link entry, which stays in the table. Returns
 * whether this call took the entry.
 */
static bool rtw_sta_entry_free(_adapter *padapter, struct sta_info *psta, const u32 *session)
{
	struct rtw_sta_drain_arg arg;

	if (!rtw_sta_retire(padapter, psta, session, &arg))
		return false;
	if (!arg.retiring)
		rtw_sta_reap(&arg);
	return true;
}

/*
 * The free for a holder of the pointer alone, whose pointer cannot have
 * changed hands since it was looked up (rtw_sta_entry_free()). On an entry
 * that is given back already it does nothing.
 */
u32	rtw_free_stainfo(_adapter *padapter , struct sta_info *psta)
{
	rtw_sta_entry_free(padapter, psta, NULL);
	return _SUCCESS;
}

/*
 * The free for a holder that let go of the moment since its lookup (a frame
 * handler, a queued event, a list's expiry): only the association whose
 * session the lookup recorded (rtw_get_stainfo_session()) is ended. Returns
 * whether it was.
 */
bool rtw_free_stainfo_session(_adapter *padapter, struct sta_info *psta, u32 session)
{
	return rtw_sta_entry_free(padapter, psta, &session);
}

/* free all stainfo which in sta_hash[all] */
void rtw_free_all_stainfo(_adapter *padapter)
{
	_irqL	 irqL;
	_list	*plist, *phead;
	s32	index;
	struct sta_info *psta = NULL;
	struct	sta_priv *pstapriv = &padapter->stapriv;
	struct sta_info *pbcmc_stainfo = rtw_get_bcmc_stainfo(padapter);
	u8 free_sta_num = 0;
	char free_sta_list[NUM_STA];
	int stainfo_offset;


	if (pstapriv->asoc_sta_count == 1)
		goto exit;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	/* in the section that unhashes: see sta_hash_gen in struct sta_priv */
	pstapriv->sta_hash_gen++;

	for (index = 0; index < NUM_STA; index++) {
		phead = &(pstapriv->sta_hash[index]);
		plist = get_next(phead);

		while ((rtw_end_of_queue_search(phead, plist)) == _FALSE) {
			psta = LIST_CONTAINOR(plist, struct sta_info , hash_list);

			plist = get_next(plist);

			if (pbcmc_stainfo != psta) {
				if (rtw_is_pre_link_sta(pstapriv, psta->cmn.mac_addr) == _FALSE)
					rtw_list_delete(&psta->hash_list);

				stainfo_offset = rtw_stainfo_offset(pstapriv, psta);
				if (stainfo_offset_valid(stainfo_offset))
					free_sta_list[free_sta_num++] = stainfo_offset;
			}

		}
	}

	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);


	for (index = 0; index < free_sta_num; index++) {
		psta = rtw_get_stainfo_by_offset(pstapriv, free_sta_list[index]);
		rtw_free_stainfo(padapter , psta);
	}

exit:
	return;
}

/* any station allocated can be searched by hash list */
/* rtw_get_stainfo() for a caller that holds sta_hash_lock */
struct sta_info *rtw_get_stainfo_locked(struct sta_priv *pstapriv, const u8 *hwaddr)
{

	_list	*plist, *phead;

	struct sta_info *psta = NULL;

	u32	index;

	const u8 *addr;

	u8 bc_addr[ETH_ALEN] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};


	if (hwaddr == NULL)
		return NULL;

	if (IS_MCAST(hwaddr))
		addr = bc_addr;
	else
		addr = hwaddr;

	index = wifi_mac_hash(addr);

	phead = &(pstapriv->sta_hash[index]);
	plist = get_next(phead);


	while ((rtw_end_of_queue_search(phead, plist)) == _FALSE) {

		psta = LIST_CONTAINOR(plist, struct sta_info, hash_list);

		if ((_rtw_memcmp(psta->cmn.mac_addr, addr, ETH_ALEN)) == _TRUE) {
			/* if found the matched address */
			break;
		}
		psta = NULL;
		plist = get_next(plist);
	}

	return psta;
}

struct sta_info *rtw_get_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr)
{
	_irqL irqL;
	struct sta_info *psta;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	psta = rtw_get_stainfo_locked(pstapriv, hwaddr);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	return psta;
}

u32 rtw_init_bcmc_stainfo(_adapter *padapter)
{

	struct sta_info	*psta;
	struct tx_servq	*ptxservq;
	u32 res = _SUCCESS;
	NDIS_802_11_MAC_ADDRESS	bcast_addr = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

	struct	sta_priv *pstapriv = &padapter->stapriv;
	/* _queue	*pstapending = &padapter->xmitpriv.bm_pending; */


	/* taken once, at the adapter's init; from then on started over in place (rtw_bcmc_sta_restart()) */
	psta = pstapriv->bcmc_entry;
	if (psta) {
		rtw_bcmc_sta_restart(padapter, psta);
	} else {
		psta = rtw_alloc_stainfo_entry(pstapriv, bcast_addr, true);
		if (psta == NULL) {
			res = _FAIL;
			goto exit;
		}
	}
#ifdef CONFIG_BEAMFORMING
	psta->cmn.bf_info.g_id = 63;
	psta->cmn.bf_info.p_aid = 0;
#endif

	ptxservq = &(psta->sta_xmitpriv.be_q);

	/*
		_enter_critical(&pstapending->lock, &irqL0);

		if (rtw_is_list_empty(&ptxservq->tx_pending))
			rtw_list_insert_tail(&ptxservq->tx_pending, get_list_head(pstapending));

		_exit_critical(&pstapending->lock, &irqL0);
	*/

exit:
	return res;

}


struct sta_info *rtw_get_bcmc_stainfo(_adapter *padapter)
{
	struct sta_info	*psta;
	struct sta_priv	*pstapriv = &padapter->stapriv;
	u8 bc_addr[ETH_ALEN] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
	psta = rtw_get_stainfo(pstapriv, bc_addr);
	return psta;

}

#ifdef CONFIG_AP_MODE
u16 rtw_aid_alloc(_adapter *adapter, struct sta_info *sta)
{
	struct sta_priv *stapriv = &adapter->stapriv;
	u16 aid, i, used_cnt = 0;

	for (i = 0; i < stapriv->max_aid; i++) {
		aid = ((i + stapriv->started_aid - 1) % stapriv->max_aid) + 1;
		if (stapriv->sta_aid[aid - 1] == NULL)
			break;
		if (++used_cnt >= stapriv->max_num_sta)
			break;
	}

	/* check for aid limit and assoc limit  */
	if (i >= stapriv->max_aid || used_cnt >= stapriv->max_num_sta)
		aid = 0;

	sta->cmn.aid = aid;
	if (aid) {
		stapriv->sta_aid[aid - 1] = sta;
		if (stapriv->rr_aid)
			stapriv->started_aid = (aid % stapriv->max_aid) + 1;
	}

	return aid;
}

void dump_aid_status(void *sel, _adapter *adapter)
{
	struct sta_priv *stapriv = &adapter->stapriv;
	u8 *aid_bmp;
	u16 i, used_cnt = 0;

	aid_bmp = rtw_zmalloc(stapriv->aid_bmp_len);
	if (!aid_bmp)
		return;

	for (i = 1; i <= stapriv->max_aid; i++) {
		if (stapriv->sta_aid[i - 1]) {
			aid_bmp[i / 8] |= BIT(i % 8);
			++used_cnt;
		}
	}

	RTW_PRINT_SEL(sel, "used_cnt:%u/%u\n", used_cnt, stapriv->max_aid);
	RTW_MAP_DUMP_SEL(sel, "aid_map:", aid_bmp, stapriv->aid_bmp_len);
	RTW_PRINT_SEL(sel, "\n");

	RTW_PRINT_SEL(sel, "%-2s %-11s\n", "rr", "started_aid");
	RTW_PRINT_SEL(sel, "%2d %11d\n", stapriv->rr_aid, stapriv->started_aid);

	rtw_mfree(aid_bmp, stapriv->aid_bmp_len);
}
#endif /* CONFIG_AP_MODE */

#if CONFIG_RTW_MACADDR_ACL
const char *const _acl_period_str[RTW_ACL_PERIOD_NUM] = {
	"DEV",
	"BSS",
};

const char *const _acl_mode_str[RTW_ACL_MODE_MAX] = {
	"DISABLED",
	"ACCEPT_UNLESS_LISTED",
	"DENY_UNLESS_LISTED",
};

u8 _rtw_access_ctrl(_adapter *adapter, u8 period, const u8 *mac_addr)
{
	u8 res = _TRUE;
	_irqL irqL;
	_list *list, *head;
	struct rtw_wlan_acl_node *acl_node;
	u8 match = _FALSE;
	struct sta_priv *stapriv = &adapter->stapriv;
	struct wlan_acl_pool *acl;
	_queue	*acl_node_q;

	if (period >= RTW_ACL_PERIOD_NUM) {
		rtw_warn_on(1);
		goto exit;
	}

	acl = &stapriv->acl_list[period];
	acl_node_q = &acl->acl_node_q;

	if (acl->mode != RTW_ACL_MODE_ACCEPT_UNLESS_LISTED
		&& acl->mode != RTW_ACL_MODE_DENY_UNLESS_LISTED)
		goto exit;

	_enter_critical_bh(&(acl_node_q->lock), &irqL);
	head = get_list_head(acl_node_q);
	list = get_next(head);
	while (rtw_end_of_queue_search(head, list) == _FALSE) {
		acl_node = LIST_CONTAINOR(list, struct rtw_wlan_acl_node, list);
		list = get_next(list);

		if (_rtw_memcmp(acl_node->addr, mac_addr, ETH_ALEN)) {
			if (acl_node->valid == _TRUE) {
				match = _TRUE;
				break;
			}
		}
	}
	_exit_critical_bh(&(acl_node_q->lock), &irqL);

	if (acl->mode == RTW_ACL_MODE_ACCEPT_UNLESS_LISTED)
		res = (match == _TRUE) ?  _FALSE : _TRUE;
	else /* RTW_ACL_MODE_DENY_UNLESS_LISTED */
		res = (match == _TRUE) ?  _TRUE : _FALSE;

exit:
	return res;
}

u8 rtw_access_ctrl(_adapter *adapter, const u8 *mac_addr)
{
	int i;

	for (i = 0; i < RTW_ACL_PERIOD_NUM; i++)
		if (_rtw_access_ctrl(adapter, i, mac_addr) == _FALSE)
			return _FALSE;

	return _TRUE;
}

void dump_macaddr_acl(void *sel, _adapter *adapter)
{
	struct sta_priv *stapriv = &adapter->stapriv;
	struct wlan_acl_pool *acl;
	int i, j;

	for (j = 0; j < RTW_ACL_PERIOD_NUM; j++) {
		RTW_PRINT_SEL(sel, "period:%s(%d)\n", acl_period_str(j), j);

		acl = &stapriv->acl_list[j];
		RTW_PRINT_SEL(sel, "mode:%s(%d)\n", acl_mode_str(acl->mode), acl->mode);
		RTW_PRINT_SEL(sel, "num:%d/%d\n", acl->num, NUM_ACL);
		for (i = 0; i < NUM_ACL; i++) {
			if (acl->aclnode[i].valid == _FALSE)
				continue;
			RTW_PRINT_SEL(sel, MAC_FMT"\n", MAC_ARG(acl->aclnode[i].addr));
		}
		RTW_PRINT_SEL(sel, "\n");
	}
}
#endif /* CONFIG_RTW_MACADDR_ACL */

bool rtw_is_pre_link_sta(struct sta_priv *stapriv, u8 *addr)
{
#if CONFIG_RTW_PRE_LINK_STA
	struct pre_link_sta_ctl_t *pre_link_sta_ctl = &stapriv->pre_link_sta_ctl;
	struct sta_info *sta = NULL;
	u8 exist = _FALSE;
	int i;
	_irqL irqL;

	_enter_critical_bh(&(pre_link_sta_ctl->lock), &irqL);
	for (i = 0; i < RTW_PRE_LINK_STA_NUM; i++) {
		if (pre_link_sta_ctl->node[i].valid == _TRUE
			&& _rtw_memcmp(pre_link_sta_ctl->node[i].addr, addr, ETH_ALEN) == _TRUE
		) {
			exist = _TRUE;
			break;
		}
	}
	_exit_critical_bh(&(pre_link_sta_ctl->lock), &irqL);

	return exist;
#else
	return _FALSE;
#endif
}

#if CONFIG_RTW_PRE_LINK_STA
struct sta_info *rtw_pre_link_sta_add(struct sta_priv *stapriv, u8 *hwaddr)
{
	struct pre_link_sta_ctl_t *pre_link_sta_ctl = &stapriv->pre_link_sta_ctl;
	struct pre_link_sta_node_t *node = NULL;
	struct sta_info *sta = NULL;
	u8 exist = _FALSE;
	int i;
	_irqL irqL;

	if (rtw_check_invalid_mac_address(hwaddr, _FALSE) == _TRUE)
		goto exit;

	_enter_critical_bh(&(pre_link_sta_ctl->lock), &irqL);
	for (i = 0; i < RTW_PRE_LINK_STA_NUM; i++) {
		if (pre_link_sta_ctl->node[i].valid == _TRUE
			&& _rtw_memcmp(pre_link_sta_ctl->node[i].addr, hwaddr, ETH_ALEN) == _TRUE
		) {
			node = &pre_link_sta_ctl->node[i];
			exist = _TRUE;
			break;
		}

		if (node == NULL && pre_link_sta_ctl->node[i].valid == _FALSE)
			node = &pre_link_sta_ctl->node[i];
	}

	if (exist == _FALSE && node) {
		_rtw_memcpy(node->addr, hwaddr, ETH_ALEN);
		node->valid = _TRUE;
		pre_link_sta_ctl->num++;
	}
	_exit_critical_bh(&(pre_link_sta_ctl->lock), &irqL);

	if (node == NULL)
		goto exit;

	sta = rtw_get_stainfo(stapriv, hwaddr);
	if (sta)
		goto odm_hook;

	sta = rtw_alloc_stainfo(stapriv, hwaddr);
	if (!sta)
		goto exit;

	sta->state = WIFI_FW_PRE_LINK;

odm_hook:
	rtw_hal_set_odm_var(stapriv->padapter, HAL_ODM_STA_INFO, sta, _TRUE);

exit:
	return sta;
}

void rtw_pre_link_sta_del(struct sta_priv *stapriv, u8 *hwaddr)
{
	struct pre_link_sta_ctl_t *pre_link_sta_ctl = &stapriv->pre_link_sta_ctl;
	struct pre_link_sta_node_t *node = NULL;
	struct sta_info *sta = NULL;
	u8 exist = _FALSE;
	int i;
	_irqL irqL;

	if (rtw_check_invalid_mac_address(hwaddr, _FALSE) == _TRUE)
		goto exit;

	_enter_critical_bh(&(pre_link_sta_ctl->lock), &irqL);
	for (i = 0; i < RTW_PRE_LINK_STA_NUM; i++) {
		if (pre_link_sta_ctl->node[i].valid == _TRUE
			&& _rtw_memcmp(pre_link_sta_ctl->node[i].addr, hwaddr, ETH_ALEN) == _TRUE
		) {
			node = &pre_link_sta_ctl->node[i];
			exist = _TRUE;
			break;
		}
	}

	if (exist == _TRUE && node) {
		node->valid = _FALSE;
		pre_link_sta_ctl->num--;
	}
	_exit_critical_bh(&(pre_link_sta_ctl->lock), &irqL);

	if (exist == _FALSE)
		goto exit;

	sta = rtw_get_stainfo(stapriv, hwaddr);
	if (!sta)
		goto exit;

	if (sta->state == WIFI_FW_PRE_LINK)
		rtw_free_stainfo(stapriv->padapter, sta);

exit:
	return;
}

void rtw_pre_link_sta_ctl_reset(struct sta_priv *stapriv)
{
	struct pre_link_sta_ctl_t *pre_link_sta_ctl = &stapriv->pre_link_sta_ctl;
	struct pre_link_sta_node_t *node = NULL;
	struct sta_info *sta = NULL;
	int i, j = 0;
	_irqL irqL;

	u8 addrs[RTW_PRE_LINK_STA_NUM][ETH_ALEN];

	_rtw_memset(addrs, 0, RTW_PRE_LINK_STA_NUM * ETH_ALEN);

	_enter_critical_bh(&(pre_link_sta_ctl->lock), &irqL);
	for (i = 0; i < RTW_PRE_LINK_STA_NUM; i++) {
		if (pre_link_sta_ctl->node[i].valid == _FALSE)
			continue;
		_rtw_memcpy(&(addrs[j][0]), pre_link_sta_ctl->node[i].addr, ETH_ALEN);
		pre_link_sta_ctl->node[i].valid = _FALSE;
		pre_link_sta_ctl->num--;
		j++;
	}
	_exit_critical_bh(&(pre_link_sta_ctl->lock), &irqL);

	for (i = 0; i < j; i++) {
		sta = rtw_get_stainfo(stapriv, &(addrs[i][0]));
		if (!sta)
			continue;

		if (sta->state == WIFI_FW_PRE_LINK)
			rtw_free_stainfo(stapriv->padapter, sta);
	}
}

void rtw_pre_link_sta_ctl_init(struct sta_priv *stapriv)
{
	struct pre_link_sta_ctl_t *pre_link_sta_ctl = &stapriv->pre_link_sta_ctl;
	int i;

	_rtw_spinlock_init(&pre_link_sta_ctl->lock);
	pre_link_sta_ctl->num = 0;
	for (i = 0; i < RTW_PRE_LINK_STA_NUM; i++)
		pre_link_sta_ctl->node[i].valid = _FALSE;
}

void rtw_pre_link_sta_ctl_deinit(struct sta_priv *stapriv)
{
	struct pre_link_sta_ctl_t *pre_link_sta_ctl = &stapriv->pre_link_sta_ctl;
	int i;

	rtw_pre_link_sta_ctl_reset(stapriv);

	_rtw_spinlock_free(&pre_link_sta_ctl->lock);
}

void dump_pre_link_sta_ctl(void *sel, struct sta_priv *stapriv)
{
	struct pre_link_sta_ctl_t *pre_link_sta_ctl = &stapriv->pre_link_sta_ctl;
	int i;

	RTW_PRINT_SEL(sel, "num:%d/%d\n", pre_link_sta_ctl->num, RTW_PRE_LINK_STA_NUM);

	for (i = 0; i < RTW_PRE_LINK_STA_NUM; i++) {
		if (pre_link_sta_ctl->node[i].valid == _FALSE)
			continue;
		RTW_PRINT_SEL(sel, MAC_FMT"\n", MAC_ARG(pre_link_sta_ctl->node[i].addr));
	}
}
#endif /* CONFIG_RTW_PRE_LINK_STA */

