/******************************************************************************
 *
 * Copyright(c) 2007 - 2017 Realtek Corporation.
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
#define _RTW_RECV_C_

#include <drv_types.h>
#include <hal_data.h>
#include <rtw_rx_body.h>
#include <rtw_rx_defrag.h>
#include <rtw_rx_mon_walk.h>
#include <rtw_tx_rate_info.h>

#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
static void rtw_signal_stat_timer_hdl(void *ctx);

enum {
	SIGNAL_STAT_CALC_PROFILE_0 = 0,
	SIGNAL_STAT_CALC_PROFILE_1,
	SIGNAL_STAT_CALC_PROFILE_MAX
};

u8 signal_stat_calc_profile[SIGNAL_STAT_CALC_PROFILE_MAX][2] = {
	{4, 1},	/* Profile 0 => pre_stat : curr_stat = 4 : 1 */
	{3, 7}	/* Profile 1 => pre_stat : curr_stat = 3 : 7 */
};

#ifndef RTW_SIGNAL_STATE_CALC_PROFILE
	#define RTW_SIGNAL_STATE_CALC_PROFILE SIGNAL_STAT_CALC_PROFILE_1
#endif

#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */

u8 rtw_bridge_tunnel_header[] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0xf8 };
u8 rtw_rfc1042_header[] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00 };
#ifdef CONFIG_TDLS
static u8 SNAP_ETH_TYPE_TDLS[2] = {0x89, 0x0d};
#endif

#ifdef CONFIG_CUSTOMER_ALIBABA_GENERAL
int recv_frame_monitor(_adapter *padapter, union recv_frame *rframe);
#endif
void _rtw_init_sta_recv_priv(struct sta_recv_priv *psta_recvpriv)
{
	/*
	 * Zeroed by the caller, except its locks, which are set up once with
	 * the pool and must not be zeroed or set up again here: a late holder
	 * may hold one (rtw_stainfo_zero()).
	 */

	/* for(i=0; i<MAX_RX_NUMBLKS; i++) */
	/*	_rtw_init_queue(&psta_recvpriv->blk_strms[i]); */

	_rtw_init_listhead(&psta_recvpriv->defrag_q.queue);


}

sint _rtw_init_recv_priv(struct recv_priv *precvpriv, _adapter *padapter)
{
	sint i;

	union recv_frame *precvframe;
	sint	res = _SUCCESS;


	/* We don't need to memset padapter->XXX to zero, because adapter is allocated by rtw_zvmalloc(). */
	/* _rtw_memset((unsigned char *)precvpriv, 0, sizeof (struct  recv_priv)); */

	_rtw_spinlock_init(&precvpriv->lock);
#ifdef CONFIG_RTW_RX_URB_RECOVERY
	spin_lock_init(&precvpriv->rx_stamp_lock);
#endif

#ifdef CONFIG_RECV_THREAD_MODE
	_rtw_init_sema(&precvpriv->recv_sema, 0);

#endif

	_rtw_init_queue(&precvpriv->free_recv_queue);
	_rtw_init_queue(&precvpriv->recv_pending_queue);
	_rtw_init_queue(&precvpriv->uc_swdec_pending_queue);

	precvpriv->adapter = padapter;

	precvpriv->free_recvframe_cnt = NR_RECVFRAME;

	precvpriv->sink_udpport = 0;
	precvpriv->pre_rtp_rxseq = 0;
	precvpriv->cur_rtp_rxseq = 0;

#ifdef DBG_RX_SIGNAL_DISPLAY_RAW_DATA
	precvpriv->store_law_data_flag = 1;
#else
	precvpriv->store_law_data_flag = 0;
#endif

	rtw_os_recv_resource_init(precvpriv, padapter);

	precvpriv->pallocated_frame_buf = rtw_zvmalloc(NR_RECVFRAME * sizeof(union recv_frame) + RXFRAME_ALIGN_SZ);

	if (precvpriv->pallocated_frame_buf == NULL) {
		res = _FAIL;
		goto exit;
	}
	/* _rtw_memset(precvpriv->pallocated_frame_buf, 0, NR_RECVFRAME * sizeof(union recv_frame) + RXFRAME_ALIGN_SZ); */

	precvpriv->precv_frame_buf = (u8 *)N_BYTE_ALIGMENT((SIZE_PTR)(precvpriv->pallocated_frame_buf), RXFRAME_ALIGN_SZ);
	/* precvpriv->precv_frame_buf = precvpriv->pallocated_frame_buf + RXFRAME_ALIGN_SZ - */
	/*						((SIZE_PTR) (precvpriv->pallocated_frame_buf) &(RXFRAME_ALIGN_SZ-1)); */

	precvframe = (union recv_frame *) precvpriv->precv_frame_buf;


	for (i = 0; i < NR_RECVFRAME ; i++) {
		_rtw_init_listhead(&(precvframe->u.list));

		rtw_list_insert_tail(&(precvframe->u.list), &(precvpriv->free_recv_queue.queue));

		rtw_os_recv_resource_alloc(padapter, precvframe);

		precvframe->u.hdr.len = 0;

		precvframe->u.hdr.adapter = padapter;
		precvframe++;

	}

#ifdef CONFIG_USB_HCI

	ATOMIC_SET(&(precvpriv->rx_pending_cnt), 1);

	_rtw_init_sema(&precvpriv->allrxreturnevt, 0);

#endif

	res = rtw_hal_init_recv_priv(padapter);

	/*
	 * The step takes back the frame block it allocated (the frames hold
	 * nothing yet), as the bus side has taken back its own
	 * (usb_init_recv_priv()): who gets _FAIL from here frees the adapter
	 * and nothing of this step (rtw_init_drv_sw()).
	 */
	if (res == _FAIL) {
		rtw_vmfree(precvpriv->pallocated_frame_buf, NR_RECVFRAME * sizeof(union recv_frame) + RXFRAME_ALIGN_SZ);
		precvpriv->pallocated_frame_buf = NULL;
		precvpriv->precv_frame_buf = NULL;
		_rtw_init_listhead(&precvpriv->free_recv_queue.queue);
	}

#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
	rtw_init_timer(&precvpriv->signal_stat_timer, padapter, rtw_signal_stat_timer_hdl, padapter);

	precvpriv->signal_stat_sampling_interval = 2000; /* ms */
	/* precvpriv->signal_stat_converging_constant = 5000; */ /* ms */

	/*
	 * Armed only when the init succeeded: who gets _FAIL from here frees
	 * the adapter and has no armed timer of it to stop first
	 * (rtw_init_drv_sw()).
	 */
	if (res != _FAIL)
		rtw_set_signal_stat_timer(precvpriv);
#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */

exit:


	return res;

}

void rtw_mfree_recv_priv_lock(struct recv_priv *precvpriv);
void rtw_mfree_recv_priv_lock(struct recv_priv *precvpriv)
{
	_rtw_spinlock_free(&precvpriv->lock);
#ifdef CONFIG_RECV_THREAD_MODE
	_rtw_free_sema(&precvpriv->recv_sema);
#endif

	_rtw_spinlock_free(&precvpriv->free_recv_queue.lock);
	_rtw_spinlock_free(&precvpriv->recv_pending_queue.lock);

	_rtw_spinlock_free(&precvpriv->free_recv_buf_queue.lock);

#ifdef CONFIG_USE_USB_BUFFER_ALLOC_RX
	_rtw_spinlock_free(&precvpriv->recv_buf_pending_queue.lock);
#endif /* CONFIG_USE_USB_BUFFER_ALLOC_RX */
}

void _rtw_free_recv_priv(struct recv_priv *precvpriv)
{
	_adapter	*padapter = precvpriv->adapter;


	rtw_free_uc_swdec_pending_queue(padapter);

	rtw_mfree_recv_priv_lock(precvpriv);

	rtw_os_recv_resource_free(precvpriv);

	if (precvpriv->pallocated_frame_buf)
		rtw_vmfree(precvpriv->pallocated_frame_buf, NR_RECVFRAME * sizeof(union recv_frame) + RXFRAME_ALIGN_SZ);

	rtw_hal_free_recv_priv(padapter);


}

bool rtw_rframe_del_wfd_ie(union recv_frame *rframe, u8 ies_offset)
{
#define DBG_RFRAME_DEL_WFD_IE 0
	u8 *ies = rframe->u.hdr.rx_data + sizeof(struct rtw_ieee80211_hdr_3addr) + ies_offset;
	uint ies_len_ori = rframe->u.hdr.len - (ies - rframe->u.hdr.rx_data);
	uint ies_len;

	ies_len = rtw_del_wfd_ie(ies, ies_len_ori, DBG_RFRAME_DEL_WFD_IE ? __func__ : NULL);
	rframe->u.hdr.len -= ies_len_ori - ies_len;

	return ies_len_ori != ies_len;
}

union recv_frame *_rtw_alloc_recvframe(_queue *pfree_recv_queue)
{

	union recv_frame  *precvframe;
	_list	*plist, *phead;
	_adapter *padapter;
	struct recv_priv *precvpriv;

	if (_rtw_queue_empty(pfree_recv_queue) == _TRUE)
		precvframe = NULL;
	else {
		phead = get_list_head(pfree_recv_queue);

		plist = get_next(phead);

		precvframe = LIST_CONTAINOR(plist, union recv_frame, u);

		rtw_list_delete(&precvframe->u.hdr.list);
		padapter = precvframe->u.hdr.adapter;
		if (padapter != NULL) {
			precvpriv = &padapter->recvpriv;
			if (pfree_recv_queue == &precvpriv->free_recv_queue)
				precvpriv->free_recvframe_cnt--;
		}
	}


	return precvframe;

}

union recv_frame *rtw_alloc_recvframe(_queue *pfree_recv_queue)
{
	_irqL irqL;
	union recv_frame  *precvframe;

	_enter_critical_bh(&pfree_recv_queue->lock, &irqL);

	precvframe = _rtw_alloc_recvframe(pfree_recv_queue);

	_exit_critical_bh(&pfree_recv_queue->lock, &irqL);

	return precvframe;
}

/*
 * A recv_frame for the RX walk. Inside the NAPI poll the walk reuses the
 * frame rtw_free_recvframe() left for it: one frame is parsed and released
 * before the next, so the same recv_frame serves a whole poll without a
 * round trip through the free queue and its lock.
 */
union recv_frame *rtw_alloc_recvframe_rx(struct recv_priv *precvpriv)
{
#ifdef CONFIG_RTW_NAPI
	union recv_frame *precvframe = precvpriv->rx_poll_frame;

	if (precvframe != NULL && rtw_recv_in_napi_poll(precvpriv)) {
		precvpriv->rx_poll_frame = NULL;
		return precvframe;
	}
#endif
	return rtw_alloc_recvframe(&precvpriv->free_recv_queue);
}

#ifdef CONFIG_RTW_NAPI
/* the end of a walk: the kept recv_frame goes back to the free queue */
void rtw_recv_poll_frame_flush(struct recv_priv *precvpriv)
{
	union recv_frame *precvframe = precvpriv->rx_poll_frame;

	if (precvframe != NULL) {
		precvpriv->rx_poll_frame = NULL;
		rtw_free_recvframe(precvframe, &precvpriv->free_recv_queue);
	}
}
#endif

void rtw_init_recvframe(union recv_frame *precvframe, struct recv_priv *precvpriv)
{
	/* Perry: This can be removed */
	_rtw_init_listhead(&precvframe->u.hdr.list);

	precvframe->u.hdr.len = 0;
}

int rtw_free_recvframe(union recv_frame *precvframe, _queue *pfree_recv_queue)
{
	_irqL irqL;
	_adapter *padapter = precvframe->u.hdr.adapter;
	struct recv_priv *precvpriv = &padapter->recvpriv;


#ifdef CONFIG_CONCURRENT_MODE
	padapter = GET_PRIMARY_ADAPTER(padapter);
	precvpriv = &padapter->recvpriv;
	pfree_recv_queue = &precvpriv->free_recv_queue;
	precvframe->u.hdr.adapter = padapter;
#endif


	rtw_os_free_recvframe(precvframe);

#ifdef CONFIG_RTW_NAPI
	/*
	 * Released inside the NAPI poll's walk: kept for the walk's next frame
	 * (rtw_alloc_recvframe_rx()). It counts as in use until the walk ends.
	 */
	if (pfree_recv_queue == &precvpriv->free_recv_queue
	    && rtw_recv_in_napi_poll(precvpriv) && precvpriv->rx_poll_frame == NULL) {
		rtw_list_delete(&(precvframe->u.hdr.list));
		precvframe->u.hdr.len = 0;
		precvpriv->rx_poll_frame = precvframe;
		return _SUCCESS;
	}
#endif

	_enter_critical_bh(&pfree_recv_queue->lock, &irqL);

	rtw_list_delete(&(precvframe->u.hdr.list));

	precvframe->u.hdr.len = 0;

	/*
	 * To the head: the next frame reuses this recv_frame while it is still
	 * in the data cache, instead of cycling through all NR_RECVFRAME.
	 */
	rtw_list_insert_head(&(precvframe->u.hdr.list), get_list_head(pfree_recv_queue));

	if (padapter != NULL) {
		if (pfree_recv_queue == &precvpriv->free_recv_queue)
			precvpriv->free_recvframe_cnt++;
	}

	_exit_critical_bh(&pfree_recv_queue->lock, &irqL);


	return _SUCCESS;

}




sint _rtw_enqueue_recvframe(union recv_frame *precvframe, _queue *queue)
{

	_adapter *padapter = precvframe->u.hdr.adapter;
	struct recv_priv *precvpriv = &padapter->recvpriv;


	/* _rtw_init_listhead(&(precvframe->u.hdr.list)); */
	rtw_list_delete(&(precvframe->u.hdr.list));


	rtw_list_insert_tail(&(precvframe->u.hdr.list), get_list_head(queue));

	if (padapter != NULL) {
		if (queue == &precvpriv->free_recv_queue)
			precvpriv->free_recvframe_cnt++;
	}


	return _SUCCESS;
}

sint rtw_enqueue_recvframe(union recv_frame *precvframe, _queue *queue)
{
	sint ret;
	_irqL irqL;

	/* _spinlock(&pfree_recv_queue->lock); */
	_enter_critical_bh(&queue->lock, &irqL);
	ret = _rtw_enqueue_recvframe(precvframe, queue);
	/* _rtw_spinunlock(&pfree_recv_queue->lock); */
	_exit_critical_bh(&queue->lock, &irqL);

	return ret;
}

/*
sint	rtw_enqueue_recvframe(union recv_frame *precvframe, _queue *queue)
{
	return rtw_free_recvframe(precvframe, queue);
}
*/




/*
caller : defrag ; recvframe_chk_defrag in recv_thread  (passive)
pframequeue: defrag_queue : will be accessed in recv_thread  (passive)

using spinlock to protect

*/

void rtw_free_recvframe_queue(_queue *pframequeue,  _queue *pfree_recv_queue)
{
	union	recv_frame	*precvframe;
	_list	*plist, *phead;

	_rtw_spinlock(&pframequeue->lock);

	phead = get_list_head(pframequeue);
	plist = get_next(phead);

	while (rtw_end_of_queue_search(phead, plist) == _FALSE) {
		precvframe = LIST_CONTAINOR(plist, union recv_frame, u);

		plist = get_next(plist);

		/* rtw_list_delete(&precvframe->u.hdr.list); */ /* will do this in rtw_free_recvframe() */

		rtw_free_recvframe(precvframe, pfree_recv_queue);
	}

	_rtw_spinunlock(&pframequeue->lock);


}

/*
 * The frames that wait for their key (see rtw_rx_park_wanted()) belong to
 * the association they arrived in: when it ends, or the station they were
 * validated against is freed, the key they wait for will not come. They are
 * dropped and counted here, all of them or those of one station.
 */
static u32 rtw_rx_park_drop(_adapter *adapter, const struct sta_info *psta)
{
	_queue *pending = &adapter->recvpriv.uc_swdec_pending_queue;
	_list *phead, *plist, gone;
	union recv_frame *prframe;
	_irqL irqL;
	u32 cnt = 0;

	_rtw_init_listhead(&gone);

	_enter_critical_bh(&pending->lock, &irqL);
	phead = get_list_head(pending);
	plist = get_next(phead);
	while (plist != phead) {
		prframe = LIST_CONTAINOR(plist, union recv_frame, u);
		plist = get_next(plist);
		if (psta && prframe->u.hdr.psta != psta)
			continue;
		rtw_list_delete(&prframe->u.hdr.list);
		rtw_list_insert_tail(&prframe->u.hdr.list, &gone);
	}
	_exit_critical_bh(&pending->lock, &irqL);

	while (!rtw_is_list_empty(&gone)) {
		prframe = LIST_CONTAINOR(get_next(&gone), union recv_frame, u);
		rtw_list_delete(&prframe->u.hdr.list);
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_NO_KEY);
		rtw_free_recvframe(prframe, &adapter->recvpriv.free_recv_queue);
		cnt++;
	}

	return cnt;
}

/* a station is freed: nothing may wait with a pointer to it */
void rtw_rx_park_drop_sta(_adapter *adapter, const struct sta_info *psta)
{
	if (psta)
		rtw_rx_park_drop(adapter, psta);
}

u32 rtw_free_uc_swdec_pending_queue(_adapter *adapter)
{
	u32 cnt = rtw_rx_park_drop(adapter, NULL);

	if (cnt)
		RTW_INFO(FUNC_ADPT_FMT" dequeue %d\n", FUNC_ADPT_ARG(adapter), cnt);

	return cnt;
}


sint rtw_enqueue_recvbuf_to_head(struct recv_buf *precvbuf, _queue *queue)
{
	_irqL irqL;

	_enter_critical_bh(&queue->lock, &irqL);

	rtw_list_delete(&precvbuf->list);
	rtw_list_insert_head(&precvbuf->list, get_list_head(queue));

	_exit_critical_bh(&queue->lock, &irqL);

	return _SUCCESS;
}

sint rtw_enqueue_recvbuf(struct recv_buf *precvbuf, _queue *queue)
{
	_irqL irqL;
#ifdef CONFIG_SDIO_HCI
	_enter_critical_bh(&queue->lock, &irqL);
#else
	_enter_critical_ex(&queue->lock, &irqL);
#endif/*#ifdef CONFIG_SDIO_HCI*/

	rtw_list_delete(&precvbuf->list);

	rtw_list_insert_tail(&precvbuf->list, get_list_head(queue));
#ifdef CONFIG_SDIO_HCI
	_exit_critical_bh(&queue->lock, &irqL);
#else
	_exit_critical_ex(&queue->lock, &irqL);
#endif/*#ifdef CONFIG_SDIO_HCI*/
	return _SUCCESS;

}

struct recv_buf *rtw_dequeue_recvbuf(_queue *queue)
{
	_irqL irqL;
	struct recv_buf *precvbuf;
	_list	*plist, *phead;

#ifdef CONFIG_SDIO_HCI
	_enter_critical_bh(&queue->lock, &irqL);
#else
	_enter_critical_ex(&queue->lock, &irqL);
#endif/*#ifdef CONFIG_SDIO_HCI*/

	if (_rtw_queue_empty(queue) == _TRUE)
		precvbuf = NULL;
	else {
		phead = get_list_head(queue);

		plist = get_next(phead);

		precvbuf = LIST_CONTAINOR(plist, struct recv_buf, list);

		rtw_list_delete(&precvbuf->list);

	}

#ifdef CONFIG_SDIO_HCI
	_exit_critical_bh(&queue->lock, &irqL);
#else
	_exit_critical_ex(&queue->lock, &irqL);
#endif/*#ifdef CONFIG_SDIO_HCI*/

	return precvbuf;

}

/*
 * The Michael MIC of a TKIP frame, decrypted and reassembled. Every frame
 * it refuses is counted here, under its reason; the caller frees it.
 */
sint recvframe_chkmic(_adapter *adapter,  union recv_frame *precvframe);
sint recvframe_chkmic(_adapter *adapter,  union recv_frame *precvframe)
{

	sint	res = _SUCCESS;
	u32	datalen;
	u8	miccode[8];
	u8	bmic_err = _FALSE;
	u8	*pframe, *payload, *pframemic;
	u8	*mickey;
	u8	keyed = 1;	/* a group frame without its group key is refused before its MIC */
	u8	replacing = 0;	/* a replacement of the frame's key waits for its set-key command */
	enum rtw_rx_mic_verdict verdict;
	struct	sta_info		*stainfo;
	struct	rx_pkt_attrib	*prxattrib = &precvframe->u.hdr.attrib;
	struct	security_priv	*psecuritypriv = &adapter->securitypriv;

	struct mlme_ext_priv	*pmlmeext = &adapter->mlmeextpriv;
	struct mlme_ext_info	*pmlmeinfo = &(pmlmeext->mlmext_info);

	if (prxattrib->encrypt == _TKIP_) {
		/*
		 * A packet number its key already took (rtw_rx_frame_trust(), the
		 * test rtw_rx_replay_check() makes again when the frame is
		 * delivered): a replay, dropped before its MIC is computed or a
		 * wrong one reported toward TKIP countermeasures. The counters are
		 * per traffic class: under one still behind, a wrong MIC is reported.
		 */
		if (precvframe->u.hdr.trust == RTW_RX_STALE) {
			rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_REPLAY);
			res = _FAIL;
			goto exit;
		}

		/*
		 * The station the frame was validated with, not one looked up
		 * again: the session recorded with it says whether its entry is
		 * still that association (rtw_rx_tkip_mic_verdict()). Every data
		 * frame has one by here; none, and the frame is not taken.
		 */
		stainfo = precvframe->u.hdr.psta;
		if (stainfo == NULL) {
			rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_ASSOC_END);
			res = _FAIL;
			goto exit;
		}
		/* the key read after the session recorded at the bind: rtw_sta_pairwise_key_forget() */
		smp_rmb();

		if (IS_MCAST(prxattrib->ra)) {
			mickey = &psecuritypriv->dot118021XGrprxmickey[prxattrib->key_index].skey[0];

			/* the MIC key of a key ID that holds no group key is zeroes */
			if (!rtw_group_key_slot_ready(psecuritypriv, prxattrib->key_index)) {
				rtw_rx_drop(&adapter->recvpriv, RTW_RX_SKIP_DECRYPT);
				res = _FAIL;
				RTW_INFO("\n recvframe_chkmic:didn't install group key!!!!!!!!!!\n");
				goto exit;
			}
			/*
			 * Whether a group key that replaces the key ID's waits for
			 * its set-key command (struct rtw_rx_key pending): its MIC
			 * key is in place from its hand-over on, while the MAC goes
			 * on decrypting with the key before until the command. Read
			 * in the same walk as the MIC key: both change with the
			 * walk held (rtw_rx_group_key_install()).
			 */
			replacing = READ_ONCE(psecuritypriv->grp_rx_key[prxattrib->key_index].pending);
		} else {
			/*
			 * The MIC key of the pairwise key software decrypted this
			 * frame with, if one is in place, and whether a replacement
			 * of it waits for its set-key command: one read of each,
			 * from the state the hand-over and the switch write with
			 * the RX walk (this frame's) held (struct rtw_rx_key).
			 */
			keyed = READ_ONCE(stainfo->rx_key.installed);
			replacing = READ_ONCE(stainfo->rx_key.pending);
			mickey = &stainfo->rx_key.sw_mic[0];
		}

		/* the MIC is 8 bytes of the body: without them datalen wraps */
		if (!rtw_rx_tkip_mic_body(precvframe->u.hdr.len, prxattrib->hdrlen, prxattrib->iv_len,
					  prxattrib->icv_len, &datalen)) {
			rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_DATA_SHORT);
			res = _FAIL;
			goto exit;
		}
		pframe = precvframe->u.hdr.rx_data;
		payload = pframe + prxattrib->hdrlen + prxattrib->iv_len;

		rtw_seccalctkipmic(mickey, pframe, payload, datalen, &miccode[0], (unsigned char)prxattrib->priority);

		pframemic = payload + datalen;

		if (rtw_memneq(miccode, pframemic, 8))
			bmic_err = _TRUE;

		/* after the last read of the MIC key: see rtw_rx_tkip_mic_verdict() */
		smp_rmb();
		/*
		 * A group key index other than the one in use: a timing issue of
		 * the group key handshake, not reported (and not compared with
		 * psecuritypriv->dot118021XGrpKeyid, which has one too).
		 */
		verdict = rtw_rx_tkip_mic_verdict(bmic_err == _FALSE, READ_ONCE(stainfo->session),
						  precvframe->u.hdr.sta_session, keyed, replacing, prxattrib->bdecrypted == _TRUE,
						  !IS_MCAST(prxattrib->ra) || prxattrib->key_index == pmlmeinfo->key_index);
		if (verdict == RTW_RX_MIC_GONE) {
			rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_ASSOC_END);
			res = _FAIL;
			goto exit;
		}
		/* its key is being replaced: which key the MAC decrypted it with is not known */
		if (verdict == RTW_RX_MIC_REKEY) {
			rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_REKEY);
			res = _FAIL;
			goto exit;
		}
		if (verdict != RTW_RX_MIC_TAKE) {
			if (verdict == RTW_RX_MIC_REPORT)
				rtw_handle_tkip_mic_err(adapter, prxattrib->ta, (u8)IS_MCAST(prxattrib->ra));
			RTW_INFO(" mic error :prxattrib->bdecrypted=%d\n", prxattrib->bdecrypted);
			rtw_rx_drop(&adapter->recvpriv, RTW_RX_SKIP_DECRYPT);
			res = _FAIL;
			goto exit;
		}

		/* mic checked ok */
		if ((psecuritypriv->bcheck_grpkey == _FALSE) && (IS_MCAST(prxattrib->ra) == _TRUE))
			psecuritypriv->bcheck_grpkey = _TRUE;

		recvframe_pull_tail(precvframe, 8);
	}

exit:
	return res;
}

/*#define DBG_RX_SW_DECRYPTOR*/

/* decrypt and set the ivlen,icvlen of the recv_frame */
union recv_frame *decryptor(_adapter *padapter, union recv_frame *precv_frame);
union recv_frame *decryptor(_adapter *padapter, union recv_frame *precv_frame)
{

	struct rx_pkt_attrib *prxattrib = &precv_frame->u.hdr.attrib;
	struct security_priv *psecuritypriv = &padapter->securitypriv;
	union recv_frame *return_packet = precv_frame;
	struct sta_info *psta = precv_frame->u.hdr.psta;
	enum rtw_rx_pairwise_verdict verdict;
	u32	 res = _SUCCESS;
	int	pairwise = !IS_MCAST(prxattrib->ra) && (prxattrib->encrypt == _AES_ || prxattrib->encrypt == _TKIP_);
	int	sw = prxattrib->encrypt && !prxattrib->bdecrypted;
	u8	keyed = 1;	/* a group frame's key is checked where it is decrypted */


	DBG_COUNTER(padapter->rx_logs.core_rx_post_decrypt);

	/*
	 * A unicast frame is decrypted with its station's pairwise key, and
	 * taken, only while one is in place (rtw_rx_pairwise_verdict()): read
	 * after the session recorded at the bind, before the key's bytes.
	 */
	if (pairwise) {
		smp_rmb();
		keyed = psta ? READ_ONCE(psta->rx_key.installed) : 0;
	}


	if (prxattrib->encrypt > 0) {
		u8 *iv = precv_frame->u.hdr.rx_data + prxattrib->hdrlen;
		prxattrib->key_index = (((iv[3]) >> 6) & 0x3) ;

		if (prxattrib->key_index > WEP_KEYS) {
			RTW_INFO("prxattrib->key_index(%d) > WEP_KEYS\n", prxattrib->key_index);

			switch (prxattrib->encrypt) {
			case _WEP40_:
			case _WEP104_:
				prxattrib->key_index = psecuritypriv->dot11PrivacyKeyIndex;
				break;
			case _TKIP_:
			case _AES_:
			default:
				prxattrib->key_index = psecuritypriv->dot118021XGrpKeyid;
				break;
			}
		}
	}

	/*
	 * A unicast CCMP or TKIP frame is protected with its station's
	 * pairwise key, installed under key ID 0 alone: one whose header names
	 * another ID (key_index above) is refused here, ahead of software
	 * decryption and of a frame the MAC decrypted (rtw_rx_keyid_refused()).
	 */
	if (rtw_rx_keyid_refused(pairwise, prxattrib->key_index)) {
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_KEYID);
		rtw_free_recvframe(return_packet, &padapter->recvpriv.free_recv_queue);
		return NULL;
	}

	if (sw) {
#ifdef DBG_RX_SW_DECRYPTOR
		RTW_INFO(ADPT_FMT" - sec_type:%s DO SW decryption\n",
			ADPT_ARG(padapter), security_type_str(prxattrib->encrypt));
#endif

#ifdef DBG_RX_DECRYPTOR
		RTW_INFO("[%s] %d:prxstat->bdecrypted:%d,  prxattrib->encrypt:%d\n",
			 __FUNCTION__,
			 __LINE__,
			 prxattrib->bdecrypted,
			 prxattrib->encrypt);
#endif

		/* with no pairwise key in place there is nothing to decrypt with: the verdict drops the frame */
		switch (keyed ? prxattrib->encrypt : _NO_PRIVACY_) {
		case _WEP40_:
		case _WEP104_:
			DBG_COUNTER(padapter->rx_logs.core_rx_post_decrypt_wep);
			res = rtw_wep_decrypt(padapter, (u8 *)precv_frame);
			break;
		case _TKIP_:
			DBG_COUNTER(padapter->rx_logs.core_rx_post_decrypt_tkip);
			res = rtw_tkip_decrypt(padapter, (u8 *)precv_frame);
			break;
		case _AES_:
			DBG_COUNTER(padapter->rx_logs.core_rx_post_decrypt_aes);
			res = rtw_aes_decrypt(padapter, (u8 *)precv_frame);
			break;
#ifdef CONFIG_WAPI_SUPPORT
		case _SMS4_:
			DBG_COUNTER(padapter->rx_logs.core_rx_post_decrypt_wapi);
			rtw_sms4_decrypt(padapter, (u8 *)precv_frame);
			break;
#endif
		default:
			break;
		}
	} else if (prxattrib->bdecrypted == 1
		   && prxattrib->encrypt > 0
		&& (psecuritypriv->busetkipkey == 1 || prxattrib->encrypt != _TKIP_)
		  ) {
		DBG_COUNTER(padapter->rx_logs.core_rx_post_decrypt_hw);
#ifdef DBG_RX_DECRYPTOR
		RTW_INFO("[%s] %d:prxstat->bdecrypted:%d,  prxattrib->encrypt:%d\n",
			 __FUNCTION__,
			 __LINE__,
			 prxattrib->bdecrypted,
			 prxattrib->encrypt);
#endif
	} else {
		DBG_COUNTER(padapter->rx_logs.core_rx_post_decrypt_unknown);
#ifdef DBG_RX_DECRYPTOR
		RTW_INFO("[%s] %d:prxstat->bdecrypted:%d,  prxattrib->encrypt:%d\n",
			 __FUNCTION__,
			 __LINE__,
			 prxattrib->bdecrypted,
			 prxattrib->encrypt);
#endif
	}

	#ifdef CONFIG_RTW_MESH
	if (res != _FAIL
		&& !prxattrib->amsdu
		&& prxattrib->mesh_ctrl_present)
		res = rtw_mesh_rx_validate_mctrl_non_amsdu(padapter, precv_frame);
	#endif

	if (res != _FAIL && pairwise) {
		/* after the last read of the key: rtw_sta_pairwise_key_forget() */
		smp_rmb();
		verdict = rtw_rx_pairwise_verdict(keyed, sw && keyed, keyed ? READ_ONCE(psta->session) : 0,
						  precv_frame->u.hdr.sta_session);
		if (verdict != RTW_RX_PAIRWISE_TAKE) {
			rtw_rx_drop(&padapter->recvpriv,
				    verdict == RTW_RX_PAIRWISE_GONE ? RTW_RX_DROP_ASSOC_END : RTW_RX_DROP_NO_KEY);
			rtw_free_recvframe(return_packet, &padapter->recvpriv.free_recv_queue);
			return NULL;
		}
	}

	if (res == _FAIL) {
		/* what the MAC finds wrong with a frame it decrypts is rx_skip_icv_err; this is the driver's own verdict */
		if (prxattrib->encrypt && !prxattrib->bdecrypted)
			rtw_rx_drop(&padapter->recvpriv, RTW_RX_SKIP_DECRYPT);
		rtw_free_recvframe(return_packet, &padapter->recvpriv.free_recv_queue);
		return_packet = NULL;
	} else
		prxattrib->bdecrypted = _TRUE;
	/* recvframe_chkmic(adapter, precv_frame);   */ /* move to recvframme_defrag function */


	return return_packet;

}
/*
 * The replay state a protected data frame is checked against: the pairwise
 * key of its transmitter, or, in station mode, the group key its header
 * names. NULL for a cipher without packet numbers and where no replay state
 * is kept (group-addressed frames outside station mode).
 */
static struct rtw_rx_key *rtw_rx_frame_key(_adapter *adapter, struct sta_info *psta,
					   const struct rx_pkt_attrib *pattrib, const u8 *iv)
{
	if (pattrib->encrypt != _AES_ && pattrib->encrypt != _TKIP_)
		return NULL;
	if (!IS_MCAST(pattrib->ra))
		return &psta->rx_key;
	if (check_fwstate(&adapter->mlmepriv, WIFI_STATION_STATE) == _TRUE)
		return &adapter->securitypriv.grp_rx_key[iv[3] >> 6];
	return NULL;
}

/*
 * Note the packet number of a protected data frame and the key state it will
 * be checked against. The check itself is rtw_rx_replay_check(), when the
 * frame is delivered: this runs in arrival order and before decryption, and
 * frames of a block ack session arrive out of order.
 */
static sint rtw_rx_pn_note(_adapter *adapter, union recv_frame *precv_frame, struct sta_info *psta)
{
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	const u8 *iv = precv_frame->u.hdr.rx_data + pattrib->hdrlen;
	struct rtw_rx_key *key = rtw_rx_frame_key(adapter, psta, pattrib, iv);

	if (!key)
		return _SUCCESS;

	/* its key is being replaced: which of the two keys decrypted this frame is not known */
	if (unlikely(rtw_rx_key_blocked(key))) {
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_REKEY);
		return _FAIL;
	}

	pattrib->pn = pattrib->encrypt == _AES_ ? rtw_rx_pn_ccmp(iv) : rtw_rx_pn_tkip(iv);

	/*
	 * Its key replaced one a moment ago, and the MAC decrypted it with a
	 * key whose packet numbers are not where the new key's can be yet:
	 * the old one. Dropped here, before it is reordered, reassembled or
	 * its Michael MIC is checked with a key that is not its own.
	 */
	if (unlikely(rtw_rx_key_guarded(key))
	    && rtw_rx_key_leftover(key, pattrib->bdecrypted, pattrib->pn, get_jiffies_64())) {
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_REKEY);
		return _FAIL;
	}

	precv_frame->u.hdr.rx_key = key;
	return _SUCCESS;
}

/*
 * Replay check of a data frame that is about to be delivered: decrypted,
 * its integrity verified, reassembled, and in the order the reorder buffer
 * releases frames. Only here may a packet number move the key's state.
 */
static sint rtw_rx_replay_check(_adapter *adapter, union recv_frame *prframe)
{
	struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
	struct rtw_rx_key *key = prframe->u.hdr.rx_key;
	unsigned int slot;

	if (!key)
		return _SUCCESS;

	slot = rtw_rx_pn_slot(pattrib->qos, pattrib->priority);
	if (unlikely(!rtw_rx_pn_fresh(&key->pn, slot, pattrib->pn))) {
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_REPLAY);
		return _FAIL;
	}
	rtw_rx_pn_commit(&key->pn, slot, pattrib->pn + pattrib->pn_span);
	return _SUCCESS;
}

/*
 * An adapter does not hear itself: a frame whose transmitter address is the
 * adapter's own did not come from a peer. The station table can hold an
 * entry at that address that is no station (an AP's own entry: no station
 * id, no association), so each receive path asks this ahead of looking the
 * sender up. ta: six bytes; of a control frame, the address with the
 * bandwidth-signaling bit taken out (rtw_rx_ctrl_frame_peer()).
 */
bool rtw_rx_from_own_addr(_adapter *adapter, const u8 *ta)
{
	return _rtw_memcmp(ta, adapter_mac_addr(adapter), ETH_ALEN) == _TRUE;
}

void process_pwrbit_data(_adapter *padapter, union recv_frame *precv_frame, struct sta_info *psta)
{
#ifdef CONFIG_AP_MODE
	unsigned char pwrbit;
	u8 *ptr = precv_frame->u.hdr.rx_data;

	pwrbit = GetPwrMgt(ptr);

	if (pwrbit) {
		if (!(psta->state & WIFI_SLEEP_STATE)) {
			/* psta->state |= WIFI_SLEEP_STATE; */
			/* rtw_tim_map_set(padapter, pstapriv->sta_dz_bitmap, BIT(psta->cmn.aid)); */

			stop_sta_xmit(padapter, psta);
			/* RTW_INFO_DUMP("to sleep, sta_dz_bitmap=", pstapriv->sta_dz_bitmap, pstapriv->aid_bmp_len); */
		}
	} else {
		if (psta->state & WIFI_SLEEP_STATE) {
			/* psta->state ^= WIFI_SLEEP_STATE; */
			/* rtw_tim_map_clear(padapter, pstapriv->sta_dz_bitmap, BIT(psta->cmn.aid)); */

			wakeup_sta_to_xmit(padapter, psta);
			/* an SA Query request owed to it goes out now that it is awake */
			rtw_sa_query_release(padapter, psta);
			/* RTW_INFO_DUMP("to wakeup, sta_dz_bitmap=", pstapriv->sta_dz_bitmap, pstapriv->aid_bmp_len); */
		}
	}
#endif
}

void process_wmmps_data(_adapter *padapter, union recv_frame *precv_frame, struct sta_info *psta)
{
#ifdef CONFIG_AP_MODE
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;

#ifdef CONFIG_TDLS
	if (!(psta->tdls_sta_state & TDLS_LINKED_STATE)) {
#endif /* CONFIG_TDLS */

		if (!psta->qos_option)
			return;

		if (!(psta->qos_info & 0xf))
			return;

#ifdef CONFIG_TDLS
	}
#endif /* CONFIG_TDLS		 */

	if (psta->state & WIFI_SLEEP_STATE) {
		u8 wmmps_ac = 0;
		/*
		 * The TID of the frame's own QoS control field (the caller
		 * passes QoS data subtypes only). attrib.priority is not it
		 * yet: until validate_recv_data_frame() has parsed that field
		 * it holds what the RX descriptor says.
		 */
		u8 *pframe = precv_frame->u.hdr.rx_data;
		u8 tid = GetPriority(pframe + WLAN_HDR_A3_LEN + (pattrib->to_fr_ds == 3 ? ETH_ALEN : 0));

		switch (tid) {
		case 1:
		case 2:
			wmmps_ac = psta->uapsd_bk & BIT(1);
			break;
		case 4:
		case 5:
			wmmps_ac = psta->uapsd_vi & BIT(1);
			break;
		case 6:
		case 7:
			wmmps_ac = psta->uapsd_vo & BIT(1);
			break;
		case 0:
		case 3:
		default:
			wmmps_ac = psta->uapsd_be & BIT(1);
			break;
		}

		if (wmmps_ac) {
			/* an SA Query request owed to it goes first */
			rtw_sa_query_release(padapter, psta);
			if (psta->sleepq_ac_len > 0) {
				/* process received triggered frame */
				xmit_delivery_enabled_frames(padapter, psta);
			} else {
				struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
				struct sta_priv *pstapriv = &padapter->stapriv;
				_irqL irqL;
				bool cleared;

				/*
				 * issue one qos null frame with More data bit = 0 and the EOSP bit set (=1),
				 * only on the operating channel (rtw_radio_on_oper_ch()): a trigger taken
				 * where a scan dwells gets none
				 */
				if (rtw_radio_on_oper_ch(padapter) == _TRUE)
					issue_qos_nulldata(padapter, psta->cmn.mac_addr, (u16)tid, 0, 0, 0);

				/*
				 * Nothing parked: the TIM bit told it of an SA Query request owed
				 * (rtw_sa_query_owed()), or asked it for a frame to show it is
				 * still there (expire_timeout_chk()). It is cleared once no
				 * request is owed, as a PS-Poll that finds nothing parked clears
				 * it: a station whose categories all deliver on a trigger never
				 * polls, and would be told of traffic at every beacon until it
				 * woke.
				 */
				_enter_critical_bh(&pxmitpriv->lock, &irqL);
				cleared = psta->sleepq_len == 0 && rtw_tim_map_is_set(padapter, pstapriv->tim_bitmap, psta->cmn.aid)
					&& !rtw_sa_query_owes(psta);
				if (cleared)
					rtw_tim_map_clear(padapter, pstapriv->tim_bitmap, psta->cmn.aid);
				_exit_critical_bh(&pxmitpriv->lock, &irqL);
				if (cleared)
					update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0);
			}
		}

	}


#endif

}

#ifdef CONFIG_TDLS
sint OnTDLS(_adapter *adapter, union recv_frame *precv_frame)
{
	struct rx_pkt_attrib	*pattrib = &precv_frame->u.hdr.attrib;
	sint ret = _SUCCESS;
	u8 *paction = get_recvframe_data(precv_frame);
	u8 category_field = 1;
#ifdef CONFIG_WFD
	u8 WFA_OUI[3] = { 0x50, 0x6f, 0x9a };
#endif /* CONFIG_WFD */
	struct tdls_info *ptdlsinfo = &(adapter->tdlsinfo);
	u8 *ptr = precv_frame->u.hdr.rx_data;
	struct sta_priv *pstapriv = &(adapter->stapriv);
	struct sta_info *ptdls_sta = NULL;
	sint body_len;	/* Frame body length, without icv_len */

	/* point to action field */
	paction += pattrib->hdrlen
		   + pattrib->iv_len
		   + SNAP_SIZE
		   + ETH_TYPE_LEN
		   + PAYLOAD_TYPE_LEN
		   + category_field;

	body_len = precv_frame->u.hdr.len
		   - pattrib->hdrlen
		   - pattrib->iv_len
		   - pattrib->icv_len
		   - SNAP_SIZE
		   - ETH_TYPE_LEN
		   - PAYLOAD_TYPE_LEN;

	/* the category is there; the action code behind it must be too, before it is read */
	if (body_len < 2) {
		ret = _FAIL;
		goto exit;
	}

	RTW_INFO("[TDLS] Recv %s from "MAC_FMT" with SeqNum = %d\n", rtw_tdls_action_txt(*paction), MAC_ARG(pattrib->src), GetSequence(get_recvframe_data(precv_frame)));

	if (hal_chk_wl_func(adapter, WL_FUNC_TDLS) == _FALSE) {
		RTW_INFO("Ignore tdls frame since hal doesn't support tdls\n");
		ret = _FAIL;
		return ret;
	}

	if (rtw_is_tdls_enabled(adapter) == _FALSE) {
		RTW_INFO("recv tdls frame, "
			 "but tdls haven't enabled\n");
		ret = _FAIL;
		return ret;
	}

	ptdls_sta = rtw_get_stainfo(pstapriv, get_sa(ptr));
	if (ptdls_sta == NULL) {
		switch (*paction) {
		case TDLS_SETUP_REQUEST:
			/* a group address is no peer: no entry is made for it */
			if (IS_MCAST(get_sa(ptr))) {
				ret = _FAIL;
				goto exit;
			}
			break;
		case TDLS_DISCOVERY_REQUEST:
			break;
		default:
			RTW_INFO("[TDLS] %s - Direct Link Peer = "MAC_FMT" not found for action = %d\n", __func__, MAC_ARG(get_sa(ptr)), *paction);
			ret = _FAIL;
			goto exit;
		}
	}

	/* a frame that does not belong to the entry its source names is dropped, the entry left as it is */
	if (ptdls_sta != NULL && rtw_tdls_frame_for_entry(adapter, ptdls_sta, *paction) == _FALSE) {
		ret = _FAIL;
		goto exit;
	}

	switch (*paction) {
	case TDLS_SETUP_REQUEST:
		ret = On_TDLS_Setup_Req(adapter, precv_frame, ptdls_sta);
		break;
	case TDLS_SETUP_RESPONSE:
		ret = On_TDLS_Setup_Rsp(adapter, precv_frame, ptdls_sta);
		break;
	case TDLS_SETUP_CONFIRM:
		ret = On_TDLS_Setup_Cfm(adapter, precv_frame, ptdls_sta);
		break;
	case TDLS_TEARDOWN:
		ret = On_TDLS_Teardown(adapter, precv_frame, ptdls_sta);
		break;
	case TDLS_DISCOVERY_REQUEST:
		ret = On_TDLS_Dis_Req(adapter, precv_frame);
		break;
	case TDLS_PEER_TRAFFIC_INDICATION:
		ret = On_TDLS_Peer_Traffic_Indication(adapter, precv_frame, ptdls_sta);
		break;
	case TDLS_PEER_TRAFFIC_RESPONSE:
		ret = On_TDLS_Peer_Traffic_Rsp(adapter, precv_frame, ptdls_sta);
		break;
#ifdef CONFIG_TDLS_CH_SW
	case TDLS_CHANNEL_SWITCH_REQUEST:
		ret = On_TDLS_Ch_Switch_Req(adapter, precv_frame, ptdls_sta);
		break;
	case TDLS_CHANNEL_SWITCH_RESPONSE:
		ret = On_TDLS_Ch_Switch_Rsp(adapter, precv_frame, ptdls_sta);
		break;
#endif
#ifdef CONFIG_WFD
	/* First byte of WFA OUI */
	case 0x50:
		/* the OUI and the type behind the category must be there too */
		if (body_len < 5) {
			ret = _FAIL;
			break;
		}
		if (_rtw_memcmp(WFA_OUI, paction, 3)) {
			/* Probe request frame */
			if (*(paction + 3) == 0x04) {
				/* WFDTDLS: for sigma test, do not setup direct link automatically */
				ptdlsinfo->dev_discovered = _TRUE;
				RTW_INFO("recv tunneled probe request frame\n");
				issue_tunneled_probe_rsp(adapter, precv_frame);
			}
			/* Probe response frame */
			if (*(paction + 3) == 0x05) {
				/* WFDTDLS: for sigma test, do not setup direct link automatically */
				ptdlsinfo->dev_discovered = _TRUE;
				RTW_INFO("recv tunneled probe response frame\n");
			}
		}
		break;
#endif /* CONFIG_WFD */
	default:
		RTW_INFO("receive TDLS frame %d but not support\n", *paction);
		ret = _FAIL;
		break;
	}

exit:
	return ret;

}
#endif /* CONFIG_TDLS */

void count_rx_stats(_adapter *padapter, union recv_frame *prframe, struct sta_info *sta)
{
	int	sz;
	struct sta_info		*psta = NULL;
	struct stainfo_stats	*pstats = NULL;
	struct rx_pkt_attrib	*pattrib = &prframe->u.hdr.attrib;
	struct recv_priv		*precvpriv = &padapter->recvpriv;

	sz = get_recvframe_len(prframe);
	precvpriv->rx_bytes += sz;

	padapter->mlmepriv.LinkDetectInfo.NumRxOkInPeriod++;

	if ((!MacAddr_isBcst(pattrib->dst)) && (!IS_MCAST(pattrib->dst)))
		padapter->mlmepriv.LinkDetectInfo.NumRxUnicastOkInPeriod++;

	if (sta)
		psta = sta;
	else
		psta = prframe->u.hdr.psta;

	if (psta) {
		u8 is_ra_bmc = IS_MCAST(pattrib->ra);

		pstats = &psta->sta_stats;

		pstats->last_rx_time = rtw_get_current_time();
		pstats->rx_data_pkts++;
		pstats->rx_bytes += sz;
		if (is_broadcast_mac_addr(pattrib->ra)) {
			pstats->rx_data_bc_pkts++;
			pstats->rx_bc_bytes += sz;
		} else if (is_ra_bmc) {
			pstats->rx_data_mc_pkts++;
			pstats->rx_mc_bytes += sz;
		}

		if (!is_ra_bmc) {
			pstats->rxratecnt[pattrib->data_rate]++;
			/*record rx packets for every tid*/
			pstats->rx_data_qos_pkts[pattrib->priority]++;
		}
#ifdef CONFIG_DYNAMIC_SOML
		rtw_dyn_soml_byte_update(padapter, pattrib->data_rate, sz);
#endif
#if defined(CONFIG_CHECK_LEAVE_LPS) && defined(CONFIG_LPS_CHK_BY_TP)
		if (adapter_to_pwrctl(padapter)->lps_chk_by_tp)
			traffic_check_for_leave_lps_by_tp(padapter, _FALSE, psta);
#endif /* CONFIG_LPS */

	}

#ifdef CONFIG_CHECK_LEAVE_LPS
#ifdef CONFIG_LPS_CHK_BY_TP
	if (!adapter_to_pwrctl(padapter)->lps_chk_by_tp)
#endif
		traffic_check_for_leave_lps(padapter, _FALSE, 0);
#endif /* CONFIG_CHECK_LEAVE_LPS */

}

sint sta2sta_data_frame(
	_adapter *adapter,
	union recv_frame *precv_frame,
	struct sta_info **psta
)
{
	u8 *ptr = precv_frame->u.hdr.rx_data;
	sint ret = _SUCCESS;
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	struct	sta_priv		*pstapriv = &adapter->stapriv;
	struct	mlme_priv	*pmlmepriv = &adapter->mlmepriv;
	u8 *mybssid  = get_bssid(pmlmepriv);
	u8 *myhwaddr = adapter_mac_addr(adapter);
	u8 *sta_addr = pattrib->ta;
	sint bmcast = IS_MCAST(pattrib->dst);

#ifdef CONFIG_TDLS
	struct tdls_info *ptdlsinfo = &adapter->tdlsinfo;
#ifdef CONFIG_TDLS_CH_SW
	struct tdls_ch_switch *pchsw_info = &ptdlsinfo->chsw_info;
#endif
	struct sta_info *ptdls_sta = NULL;
#endif


	/* RTW_INFO("[%s] %d, seqnum:%d\n", __FUNCTION__, __LINE__, pattrib->seq_num); */

	if ((check_fwstate(pmlmepriv, WIFI_ADHOC_STATE) == _TRUE) ||
	    (check_fwstate(pmlmepriv, WIFI_ADHOC_MASTER_STATE) == _TRUE)) {

		/* filter packets that SA is myself or multicast or broadcast */
		if (_rtw_memcmp(myhwaddr, pattrib->src, ETH_ALEN)) {
			ret = _FAIL;
			goto exit;
		}

		if ((!_rtw_memcmp(myhwaddr, pattrib->dst, ETH_ALEN))	&& (!bmcast)) {
			ret = _FAIL;
			goto exit;
		}

		if (_rtw_memcmp(pattrib->bssid, "\x0\x0\x0\x0\x0\x0", ETH_ALEN) ||
		    _rtw_memcmp(mybssid, "\x0\x0\x0\x0\x0\x0", ETH_ALEN) ||
		    (!_rtw_memcmp(pattrib->bssid, mybssid, ETH_ALEN))) {
			ret = _FAIL;
			goto exit;
		}

	} else if (check_fwstate(pmlmepriv, WIFI_STATION_STATE) == _TRUE) {
#ifdef CONFIG_TDLS

		/* direct link data transfer */
		if (ptdlsinfo->link_established == _TRUE) {
			*psta = ptdls_sta = rtw_get_stainfo_session(pstapriv, pattrib->ta, &precv_frame->u.hdr.sta_session);
			if (ptdls_sta == NULL) {
				ret = _FAIL;
				goto exit;
			} else if (ptdls_sta->tdls_sta_state & TDLS_LINKED_STATE) {
				/* filter packets that SA is myself or multicast or broadcast */
				if (_rtw_memcmp(myhwaddr, pattrib->src, ETH_ALEN)) {
					ret = _FAIL;
					goto exit;
				}
				/* da should be for me */
				if ((!_rtw_memcmp(myhwaddr, pattrib->dst, ETH_ALEN)) && (!bmcast)) {
					ret = _FAIL;
					goto exit;
				}
				/* check BSSID */
				if (_rtw_memcmp(pattrib->bssid, "\x0\x0\x0\x0\x0\x0", ETH_ALEN) ||
				    _rtw_memcmp(mybssid, "\x0\x0\x0\x0\x0\x0", ETH_ALEN) ||
				    (!_rtw_memcmp(pattrib->bssid, mybssid, ETH_ALEN))) {
					ret = _FAIL;
					goto exit;
				}

#ifdef CONFIG_TDLS_CH_SW
				if (ATOMIC_READ(&pchsw_info->chsw_on) == _TRUE) {
					if (adapter->mlmeextpriv.cur_channel != rtw_get_oper_ch(adapter)) {
						pchsw_info->ch_sw_state |= TDLS_PEER_AT_OFF_STATE;
						if (!(pchsw_info->ch_sw_state & TDLS_CH_SW_INITIATOR_STATE))
							_cancel_timer_ex(&ptdls_sta->ch_sw_timer);
						/* On_TDLS_Peer_Traffic_Rsp(adapter, precv_frame); */
					}
				}
#endif

				/* process UAPSD tdls sta */
				process_pwrbit_data(adapter, precv_frame, ptdls_sta);

				/* if NULL-frame, check pwrbit */
				if ((get_frame_sub_type(ptr) & WIFI_DATA_NULL) == WIFI_DATA_NULL) {
					/* NULL-frame with pwrbit=1, buffer_STA should buffer frames for sleep_STA */
					if (GetPwrMgt(ptr)) {
						/* it would be triggered when we are off channel and receiving NULL DATA */
						/* we can confirm that peer STA is at off channel */
						RTW_INFO("TDLS: recv peer null frame with pwr bit 1\n");
						/* ptdls_sta->tdls_sta_state|=TDLS_PEER_SLEEP_STATE; */
					}

					/* TODO: Updated BSSID's seq. */
					/* RTW_INFO("drop Null Data\n"); */
					ptdls_sta->tdls_sta_state &= ~(TDLS_WAIT_PTR_STATE);
					ret = _FAIL;
					goto exit;
				}

				/*
				 * TDLS management frames are handed to OnTDLS() by
				 * recv_func_posthandle(), after decryption, and only
				 * there: a test for them here would hand an
				 * unprotected one over twice.
				 */

				if ((get_frame_sub_type(ptr) & WIFI_QOS_DATA_TYPE) == WIFI_QOS_DATA_TYPE)
					process_wmmps_data(adapter, precv_frame, ptdls_sta);

				ptdls_sta->tdls_sta_state &= ~(TDLS_WAIT_PTR_STATE);

			}
		} else
#endif /* CONFIG_TDLS */
		{
			/* For Station mode, sa and bssid should always be BSSID, and DA is my mac-address */
			if (!_rtw_memcmp(pattrib->bssid, pattrib->src, ETH_ALEN)) {
				ret = _FAIL;
				goto exit;
			}
		}

	} else if (check_fwstate(pmlmepriv, WIFI_AP_STATE) == _TRUE) {
		/*
		 * A station of an AP sends to the DS, its group-addressed
		 * frames too: they arrive with the BSSID as the receiver, under
		 * the sender's pairwise key. A frame without DS bits to a group
		 * address is nothing an AP takes. It would be decrypted with
		 * the AP's own group key, which every station of the BSS holds
		 * (and one that left, until the key changes) and for which the
		 * AP keeps no replay state: the key names no sender, so the
		 * frame would count as whose address it carries.
		 */
		if (bmcast) {
			ret = _FAIL;
			goto exit;
		}
		/*
		 * What is left is a frame to the AP itself in its own BSS: the
		 * third address is the destination, and it is the AP's BSSID.
		 * It is under the sender's pairwise key, as a frame to the DS.
		 */
		if (!_rtw_memcmp(pattrib->bssid, pattrib->dst, ETH_ALEN) || !_rtw_memcmp(pattrib->bssid, mybssid, ETH_ALEN)) {
			ret = _FAIL;
			goto exit;
		}

	} else if (check_fwstate(pmlmepriv, WIFI_MP_STATE) == _TRUE) {
		_rtw_memcpy(pattrib->dst, GetAddr1Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->src, get_addr2_ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->bssid, GetAddr3Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->ra, pattrib->dst, ETH_ALEN);
		_rtw_memcpy(pattrib->ta, pattrib->src, ETH_ALEN);

		sta_addr = mybssid;
	} else
		ret  = _FAIL;

#ifdef CONFIG_TDLS
	if (ptdls_sta == NULL)
#endif
		*psta = rtw_get_stainfo_session(pstapriv, sta_addr, &precv_frame->u.hdr.sta_session);

	if (*psta == NULL) {
#ifdef CONFIG_MP_INCLUDED
		if (adapter->registrypriv.mp_mode == 1) {
			if (check_fwstate(pmlmepriv, WIFI_MP_STATE) == _TRUE)
				adapter->mppriv.rx_pktloss++;
		}
#endif
		ret = _FAIL;
		goto exit;
	}

	/*
	 * An AP takes data only from a station that is associated with it, on
	 * this path as in sta2ap_data_frame(). A frame without DS bits is no
	 * class 3 frame: it is dropped without an answer.
	 */
	if (check_fwstate(pmlmepriv, WIFI_AP_STATE) == _TRUE && !rtw_ap_sta_associated(*psta)) {
		ret = _FAIL;
		goto exit;
	}

	/*
	 * A frame without a body (null, QoS null): nothing to hand up, as in
	 * the AP and station paths below. An IBSS peer sends them for power
	 * save; they are not drops.
	 */
	if (ret == _SUCCESS && (get_frame_sub_type(ptr) & BIT(6))) {
		count_rx_stats(adapter, precv_frame, *psta);
		ret = RTW_RX_HANDLED;
	}

exit:
	return ret;

}

#if defined(CONFIG_RTW_NAPI) && defined(CONFIG_PROC_DEBUG)
/*
 * Debug builds test the rule of sta_hash_gen on every remembered lookup that
 * is used: under the hash lock, a station trusted under the generation that
 * still stands must be in the hash.
 */
static void recv_sta_cache_check(struct sta_priv *pstapriv, struct sta_info *psta, u32 gen)
{
	static bool warned;
	bool stale;
	_irqL irqL;

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	stale = gen == pstapriv->sta_hash_gen && rtw_is_list_empty(&psta->hash_list);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	if (stale && !warned) {
		warned = true;
		RTW_ERR("RX walk trusts an unhashed station "MAC_FMT" under generation %u\n",
			MAC_ARG(psta->cmn.mac_addr), gen);
		rtw_warn_on(1);
	}
}
#else
#define recv_sta_cache_check(pstapriv, psta, gen) do {} while (0)
#endif

/*
 * The station a data frame came from. Nearly every frame of a NAPI poll's
 * walk has the same transmitter, so inside the walk the last lookup is
 * reused while it names that address and no station has left the hash since
 * (sta_hash_gen); the hash and its lock are left alone. Anywhere else this
 * is rtw_get_stainfo_session().
 *
 * The station comes with its session (*session), as from
 * rtw_get_stainfo_session(). On a reuse it is read from the entry, and
 * taken only if sta_hash_gen, read behind it, has not moved: an entry left
 * the hash, before it could be handed to another station, in a section of
 * sta_hash_lock that moved the generation, so a session that new station
 * began is read only with the generation moved. A session read as ended
 * (that section's own store) is never taken for a live one.
 */
static struct sta_info *recv_get_stainfo(_adapter *adapter, const u8 *ta, u32 *session)
{
	struct sta_priv *pstapriv = &adapter->stapriv;
#ifdef CONFIG_RTW_NAPI
	struct recv_priv *precvpriv = &adapter->recvpriv;

	if (rtw_recv_in_napi_poll(precvpriv)) {
		struct sta_info *psta = precvpriv->rx_poll_sta;
		/* before the lookup: the order sta_hash_gen's comment relies on */
		u32 gen = READ_ONCE(pstapriv->sta_hash_gen);

		if (psta != NULL && precvpriv->rx_poll_sta_gen == gen
		    && _rtw_memcmp(psta->cmn.mac_addr, ta, ETH_ALEN)) {
			*session = READ_ONCE(psta->session);
			/* the session before the generation it is checked against */
			smp_rmb();
			if (READ_ONCE(pstapriv->sta_hash_gen) == gen) {
				recv_sta_cache_check(pstapriv, psta, gen);
				return psta;
			}
			gen = READ_ONCE(pstapriv->sta_hash_gen);
		}

		psta = rtw_get_stainfo_session(pstapriv, ta, session);
		precvpriv->rx_poll_sta = psta;
		precvpriv->rx_poll_sta_gen = gen;
		return psta;
	}
#endif
	return rtw_get_stainfo_session(pstapriv, ta, session);
}

/*
 * The deauthentication that answers a frame of a class its sender may not
 * send this interface: a data frame from a peer it has no association with
 * (class 3, reason 7, recv_answer_class3()), and an AP's refusal of an
 * association request from a station that has not authenticated (class 2,
 * OnAssocReq()), with the reason the caller gives. Anyone can send such a
 * frame, at any moment and as often as it likes, so the answer is sent only
 * where an answer may go out (rtw_rx_may_answer(): not while a scan has the
 * radio, not from an interface that is not in the linked state, which an AP
 * that was stopped keeps until it is cleared), and at most once per
 * interval per interface, both classes together. A station's interval is
 * the 10 s the one limited place had; an AP's is 100 ms, so that the
 * stations a restart left behind are each told. The stamp is the
 * interface's own and is taken with cmpxchg(): of two contexts that see the
 * same stamp one answers. A frame refused for where the radio is does not
 * take it. A sender that is refused asks again: a station that has not
 * authenticated authenticates, or times out its association and does.
 */
void rtw_rx_answer_deauth(_adapter *adapter, u8 *da, u16 reason)
{
	struct recv_priv *precvpriv = &adapter->recvpriv;
	u32 interval_ms = MLME_IS_AP(adapter) ? 100 : 10000;
	unsigned long last, now;

	if (rtw_rx_may_answer(adapter) != _TRUE)
		return;

	last = READ_ONCE(precvpriv->class3_answer_time);
	if (last != 0 && rtw_get_passing_time_ms(last) <= interval_ms)
		return;
	now = rtw_get_current_time();
	if (now == 0)
		now = 1;
	if (cmpxchg(&precvpriv->class3_answer_time, last, now) != last)
		return;

	RTW_INFO(ADPT_FMT" issue_deauth to " MAC_FMT " for the reason(%u)\n", ADPT_ARG(adapter), MAC_ARG(da), reason);
	issue_deauth(adapter, da, reason);
}

/* the answer to a data frame from a peer this interface has no association with */
static void recv_answer_class3(_adapter *adapter, u8 *da)
{
	rtw_rx_answer_deauth(adapter, da, WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA);
}

sint ap2sta_data_frame(
	_adapter *adapter,
	union recv_frame *precv_frame,
	struct sta_info **psta)
{
	u8 *ptr = precv_frame->u.hdr.rx_data;
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	sint ret = _SUCCESS;
	struct	sta_priv		*pstapriv = &adapter->stapriv;
	struct	mlme_priv	*pmlmepriv = &adapter->mlmepriv;
	u8 *mybssid  = get_bssid(pmlmepriv);
	u8 *myhwaddr = adapter_mac_addr(adapter);
	sint bmcast = IS_MCAST(pattrib->dst);


	if ((check_fwstate(pmlmepriv, WIFI_STATION_STATE) == _TRUE)
	    && (check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE
		|| check_fwstate(pmlmepriv, _FW_UNDER_LINKING) == _TRUE)
	   ) {

		/* filter packets that SA is myself or multicast or broadcast */
		if (_rtw_memcmp(myhwaddr, pattrib->src, ETH_ALEN)) {
			#ifdef DBG_RX_DROP_FRAME
			RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" SA="MAC_FMT", myhwaddr="MAC_FMT"\n"
				, FUNC_ADPT_ARG(adapter), MAC_ARG(pattrib->src), MAC_ARG(myhwaddr));
			#endif
			ret = _FAIL;
			goto exit;
		}

		/* da should be for me */
		if ((!_rtw_memcmp(myhwaddr, pattrib->dst, ETH_ALEN)) && (!bmcast)) {
			#ifdef DBG_RX_DROP_FRAME
			RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" DA="MAC_FMT"\n"
				, FUNC_ADPT_ARG(adapter), MAC_ARG(pattrib->dst));
			#endif
			ret = _FAIL;
			goto exit;
		}


		/* check BSSID */
		if (_rtw_memcmp(pattrib->bssid, "\x0\x0\x0\x0\x0\x0", ETH_ALEN) ||
		    _rtw_memcmp(mybssid, "\x0\x0\x0\x0\x0\x0", ETH_ALEN) ||
		    (!_rtw_memcmp(pattrib->bssid, mybssid, ETH_ALEN))) {
			#ifdef DBG_RX_DROP_FRAME
			RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" BSSID="MAC_FMT", mybssid="MAC_FMT"\n"
				, FUNC_ADPT_ARG(adapter), MAC_ARG(pattrib->bssid), MAC_ARG(mybssid));
			#endif
#ifndef CONFIG_CUSTOMER_ALIBABA_GENERAL
			if (!bmcast)
				recv_answer_class3(adapter, pattrib->bssid);
#endif
			ret = _FAIL;
			goto exit;
		}

		*psta = recv_get_stainfo(adapter, pattrib->ta, &precv_frame->u.hdr.sta_session);
		if (*psta == NULL) {
			#ifdef DBG_RX_DROP_FRAME
			RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" can't get psta under STATION_MODE ; drop pkt\n"
				, FUNC_ADPT_ARG(adapter));
			#endif
			ret = _FAIL;
			goto exit;
		}

		/*if ((get_frame_sub_type(ptr) & WIFI_QOS_DATA_TYPE) == WIFI_QOS_DATA_TYPE) {
		}
		*/

		if (get_frame_sub_type(ptr) & BIT(6)) {
			/* No data, will not indicate to upper layer, temporily count it here */
			count_rx_stats(adapter, precv_frame, *psta);
			ret = RTW_RX_HANDLED;
			goto exit;
		}

	} else if ((check_fwstate(pmlmepriv, WIFI_MP_STATE) == _TRUE) &&
		   (check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE)) {
		_rtw_memcpy(pattrib->dst, GetAddr1Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->src, get_addr2_ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->bssid, GetAddr3Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->ra, pattrib->dst, ETH_ALEN);
		_rtw_memcpy(pattrib->ta, pattrib->src, ETH_ALEN);


		*psta = rtw_get_stainfo_session(pstapriv, pattrib->bssid, &precv_frame->u.hdr.sta_session);
		if (*psta == NULL) {
			#ifdef DBG_RX_DROP_FRAME
			RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" can't get psta under WIFI_MP_STATE ; drop pkt\n"
				, FUNC_ADPT_ARG(adapter));
			#endif
			ret = _FAIL;
			goto exit;
		}


	} else if (check_fwstate(pmlmepriv, WIFI_AP_STATE) == _TRUE) {
		/* Special case */
		ret = RTW_RX_HANDLED;
		goto exit;
	} else {
		if (_rtw_memcmp(myhwaddr, pattrib->dst, ETH_ALEN) && (!bmcast)) {
			*psta = rtw_get_stainfo_session(pstapriv, pattrib->ta, &precv_frame->u.hdr.sta_session);
			if (*psta == NULL)
				recv_answer_class3(adapter, pattrib->bssid);
		}

		ret = _FAIL;
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" fw_state:0x%x\n"
			, FUNC_ADPT_ARG(adapter), get_fwstate(pmlmepriv));
		#endif
	}

exit:


	return ret;

}

sint sta2ap_data_frame(
	_adapter *adapter,
	union recv_frame *precv_frame,
	struct sta_info **psta)
{
	u8 *ptr = precv_frame->u.hdr.rx_data;
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	struct	sta_priv		*pstapriv = &adapter->stapriv;
	struct	mlme_priv	*pmlmepriv = &adapter->mlmepriv;
	unsigned char *mybssid  = get_bssid(pmlmepriv);
	sint ret = _SUCCESS;


	if (check_fwstate(pmlmepriv, WIFI_AP_STATE) == _TRUE) {
		/* For AP mode, RA=BSSID, TX=STA(SRC_ADDR), A3=DST_ADDR */
		if (!_rtw_memcmp(pattrib->bssid, mybssid, ETH_ALEN)) {
			ret = _FAIL;
			goto exit;
		}

		*psta = rtw_get_stainfo_session(pstapriv, pattrib->ta, &precv_frame->u.hdr.sta_session);
		/*
		 * A class 3 frame from a station that is not associated: there
		 * is no entry, or the entry is not associated
		 * (rtw_ap_sta_associated(): made by an authentication alone, or
		 * its association ended). Answered and dropped here, ahead of
		 * everything a frame does to its sender's entry: such an entry
		 * takes no power-save state, and nothing of it is delivered.
		 */
		if (*psta == NULL || !rtw_ap_sta_associated(*psta)) {
#ifndef CONFIG_CUSTOMER_ALIBABA_GENERAL
			recv_answer_class3(adapter, pattrib->src);
#endif

			ret = RTW_RX_HANDLED;
			goto exit;
		}

		process_pwrbit_data(adapter, precv_frame, *psta);

		if ((get_frame_sub_type(ptr) & WIFI_QOS_DATA_TYPE) == WIFI_QOS_DATA_TYPE)
			process_wmmps_data(adapter, precv_frame, *psta);

		if (get_frame_sub_type(ptr) & BIT(6)) {
			/* No data, will not indicate to upper layer, temporily count it here */
			count_rx_stats(adapter, precv_frame, *psta);
			ret = RTW_RX_HANDLED;
			goto exit;
		}
	} else if ((check_fwstate(pmlmepriv, WIFI_MP_STATE) == _TRUE) &&
		   (check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE)) {
		/* RTW_INFO("%s ,in WIFI_MP_STATE\n",__func__); */
		_rtw_memcpy(pattrib->dst, GetAddr1Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->src, get_addr2_ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->bssid, GetAddr3Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->ra, pattrib->dst, ETH_ALEN);
		_rtw_memcpy(pattrib->ta, pattrib->src, ETH_ALEN);


		*psta = rtw_get_stainfo_session(pstapriv, pattrib->bssid, &precv_frame->u.hdr.sta_session);
		if (*psta == NULL) {
			#ifdef DBG_RX_DROP_FRAME
			RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" can't get psta under WIFI_MP_STATE ; drop pkt\n"
				, FUNC_ADPT_ARG(adapter));
			#endif
			ret = _FAIL;
			goto exit;
		}

	} else {
		u8 *myhwaddr = adapter_mac_addr(adapter);
		if (!_rtw_memcmp(pattrib->ra, myhwaddr, ETH_ALEN)) {
			ret = RTW_RX_HANDLED;
			goto exit;
		}
#ifndef CONFIG_CUSTOMER_ALIBABA_GENERAL
		recv_answer_class3(adapter, pattrib->src);
#endif
		ret = RTW_RX_HANDLED;
		goto exit;
	}

exit:


	return ret;

}

sint validate_recv_ctrl_frame(_adapter *padapter, union recv_frame *precv_frame);
sint validate_recv_ctrl_frame(_adapter *padapter, union recv_frame *precv_frame)
{
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	struct sta_priv *pstapriv = &padapter->stapriv;
	u8 *pframe = precv_frame->u.hdr.rx_data;
	struct sta_info *psta = NULL;
	u8 peer[ETH_ALEN];
	/* uint len = precv_frame->u.hdr.len; */

	/* RTW_INFO("+validate_recv_ctrl_frame\n"); */

	if (GetFrameType(pframe) != WIFI_CTRL_TYPE)
		return _FAIL;

	/* receive the frames that ra(a1) is my address */
	if (!_rtw_memcmp(GetAddr1Ptr(pframe), adapter_mac_addr(padapter), ETH_ALEN))
		return _FAIL;

	/* without the bandwidth signaling bit, or the station is not found */
	rtw_rx_ctrl_frame_peer(pframe, peer);
	if (rtw_rx_from_own_addr(padapter, peer))
		return _FAIL;
	psta = rtw_get_stainfo(pstapriv, peer);
	if (psta == NULL)
		return _FAIL;

	/*
	 * An AP serves a control frame (a PS-Poll, a block ack request, the
	 * announcement of a sounding) only for a station that is associated
	 * with it. An entry made by an authentication alone has the
	 * association id 0, which is the group's bit in the maps of sleeping
	 * stations and of buffered traffic.
	 */
	if (MLME_IS_AP(padapter) && !rtw_ap_sta_associated(psta))
		return _FAIL;

	/* for rx pkt statistics */
	psta->sta_stats.last_rx_time = rtw_get_current_time();
	psta->sta_stats.rx_ctrl_pkts++;

	/* only handle ps-poll */
	if (get_frame_sub_type(pframe) == WIFI_PSPOLL) {
#ifdef CONFIG_AP_MODE
		u16 aid;
		u8 wmmps_ac = 0;

		aid = GetAid(pframe);
		if (psta->cmn.aid != aid)
			return _FAIL;

		/*
		 * A PS-Poll carries no TID: it is the legacy power-save poll.
		 * The access category looked at here used to come from the RX
		 * descriptor's TID field, which says nothing for a control
		 * frame. Best effort, the category of TID 0, is what that
		 * field held when it was zero: a station whose best-effort
		 * category is delivery-enabled is served by trigger frames,
		 * not by PS-Poll.
		 */
		wmmps_ac = psta->uapsd_be & BIT(0);

		if (wmmps_ac)
			return _FAIL;

		if (psta->state & WIFI_STA_ALIVE_CHK_STATE) {
			RTW_INFO("%s alive check-rx ps-poll\n", __func__);
			psta->expire_to = pstapriv->expire_to;
			psta->state ^= WIFI_STA_ALIVE_CHK_STATE;
		}

		if ((psta->state & WIFI_SLEEP_STATE) && (rtw_tim_map_is_set(padapter, pstapriv->sta_dz_bitmap, psta->cmn.aid))) {
			_irqL irqL;
			_list	*xmitframe_plist, *xmitframe_phead;
			struct xmit_frame *pxmitframe = NULL;
			struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
			int owed;

			/* _enter_critical_bh(&psta->sleep_q.lock, &irqL); */
			_enter_critical_bh(&pxmitpriv->lock, &irqL);

			xmitframe_phead = get_list_head(&psta->sleep_q);
			xmitframe_plist = get_next(xmitframe_phead);

			if ((rtw_end_of_queue_search(xmitframe_phead, xmitframe_plist)) == _FALSE) {
				pxmitframe = LIST_CONTAINOR(xmitframe_plist, struct xmit_frame, list);

				xmitframe_plist = get_next(xmitframe_plist);

				rtw_list_delete(&pxmitframe->list);

				psta->sleepq_len--;

				/*
				 * an SA Query request owed to it (rtw_sa_query_owed()) is the
				 * next frame it gets: the last parked one says there is more,
				 * and the TIM bit stays, so the station polls again for it
				 */
				owed = psta->sleepq_len == 0 && rtw_sa_query_owes(psta);

				if (psta->sleepq_len > 0 || owed)
					pxmitframe->attrib.mdata = 1;
				else
					pxmitframe->attrib.mdata = 0;

				pxmitframe->attrib.triggered = 1;

				/* RTW_INFO("handling ps-poll, q_len=%d\n", psta->sleepq_len); */
				/* RTW_INFO_DUMP("handling, tim=", pstapriv->tim_bitmap, pstapriv->aid_bmp_len); */

#if 0
				_exit_critical_bh(&psta->sleep_q.lock, &irqL);
				if (rtw_hal_xmit(padapter, pxmitframe) == _TRUE)
					rtw_os_xmit_complete(padapter, pxmitframe);
				_enter_critical_bh(&psta->sleep_q.lock, &irqL);
#endif
				rtw_hal_xmitframe_enqueue(padapter, pxmitframe);

				if (psta->sleepq_len == 0 && !owed) {
					rtw_tim_map_clear(padapter, pstapriv->tim_bitmap, psta->cmn.aid);

					/* RTW_INFO("after handling ps-poll\n"); */
					/* RTW_INFO_DUMP("after handling, tim=", pstapriv->tim_bitmap, pstapriv->aid_bmp_len); */

					/* upate BCN for TIM IE */
					/* update_BCNTIM(padapter);		 */
					update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0);
				}

				/* _exit_critical_bh(&psta->sleep_q.lock, &irqL); */
				_exit_critical_bh(&pxmitpriv->lock, &irqL);

			} else {
				/* _exit_critical_bh(&psta->sleep_q.lock, &irqL); */
				_exit_critical_bh(&pxmitpriv->lock, &irqL);

				/* RTW_INFO("no buffered packets to xmit\n"); */
				if (rtw_tim_map_is_set(padapter, pstapriv->tim_bitmap, psta->cmn.aid)) {
					if (psta->sleepq_len == 0) {
						RTW_INFO("no buffered packets to xmit\n");

						/* an SA Query request owed to it goes first */
						rtw_sa_query_release(padapter, psta);

						/*
						 * issue nulldata with More data bit = 0 to indicate we have no buffered packets,
						 * only on the operating channel (rtw_radio_on_oper_ch()): a PS-Poll taken
						 * where a scan dwells gets none
						 */
						if (rtw_radio_on_oper_ch(padapter) == _TRUE)
							issue_nulldata(padapter, psta->cmn.mac_addr, 0, 0, 0);
					} else {
						RTW_INFO("error!psta->sleepq_len=%d\n", psta->sleepq_len);
						psta->sleepq_len = 0;
					}

					/* a request owed that could not go out stays owed (rtw_sa_query_release()): the station stays told */
					if (!rtw_sa_query_owes(psta)) {
						rtw_tim_map_clear(padapter, pstapriv->tim_bitmap, psta->cmn.aid);

						/* upate BCN for TIM IE */
						/* update_BCNTIM(padapter); */
						update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0);
					}
				}
			}
		}
#endif /* CONFIG_AP_MODE */
	} else if (get_frame_sub_type(pframe) == WIFI_NDPA) {
		/*
		 * A station we are linked to announces a sounding to us: it
		 * uses us as a beamformee. The MAC answers on its own.
		 */
		padapter->mlmeextpriv.ndpa_rx_cnt++;
#ifdef CONFIG_BEAMFORMING
		rtw_beamforming_get_ndpa_frame(padapter, precv_frame);
#endif/*CONFIG_BEAMFORMING*/
	} else if (get_frame_sub_type(pframe) == WIFI_BAR) {
		rtw_process_bar_frame(padapter, precv_frame);
	}

	return _FAIL;

}

#if defined(CONFIG_IEEE80211W) || defined(CONFIG_RTW_MESH)
static sint validate_mgmt_protect(_adapter *adapter, union recv_frame *precv_frame)
{
#define DBG_VALIDATE_MGMT_PROTECT 0
#define DBG_VALIDATE_MGMT_DEC 0

	struct security_priv *sec = &adapter->securitypriv;
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	struct sta_info	*psta = precv_frame->u.hdr.psta;
	u8 *ptr;
	u8 type;
	u8 subtype;
	u8 is_bmc;
	u8 category = 0xFF;
	u8 keyed;
	enum rtw_rx_pairwise_verdict verdict;
	struct sta_info *ap_sta;
	int from_ap;
	int tdls_peer;

#ifdef CONFIG_IEEE80211W
	const u8 *igtk;
	u16 igtk_id;
	u64* ipn;
#endif

	u32 data_len = 0;

	sint ret;

	ptr = precv_frame->u.hdr.rx_data;
	type = GetFrameType(ptr);
	subtype = get_frame_sub_type(ptr); /* bit(7)~bit(2) */
	is_bmc = IS_MCAST(GetAddr1Ptr(ptr));

	/*
	 * The tests below judge a frame by its transmitter's entry. On a
	 * station only the AP's entry has protection and a pairwise key: an
	 * unprotected robust action frame naming another transmitter (an
	 * entry without protection of its own, or none) passed them on a link
	 * that protects its management frames. It is judged by the link, the
	 * AP's entry, and refused as the AP's own would be
	 * (rtw_pmf_rx_stranger_refused()). The AP's entry is looked up only
	 * for an action frame of another transmitter on a station.
	 */
	from_ap = _rtw_memcmp(get_addr2_ptr(ptr), get_my_bssid(&adapter->mlmeextpriv.mlmext_info.network), ETH_ALEN);
	tdls_peer = 0;
#ifdef CONFIG_TDLS
	tdls_peer = psta && (psta->tdls_sta_state & TDLS_LINKED_STATE);
#endif
	ap_sta = NULL;
	if (subtype == WIFI_ACTION && !from_ap && check_fwstate(&adapter->mlmepriv, WIFI_STATION_STATE) == _TRUE)
		ap_sta = rtw_get_stainfo(&adapter->stapriv, get_my_bssid(&adapter->mlmeextpriv.mlmext_info.network));
	if (rtw_pmf_rx_stranger_refused(check_fwstate(&adapter->mlmepriv, WIFI_STATION_STATE) == _TRUE, !is_bmc,
			!pattrib->privacy,
			subtype == WIFI_ACTION && CATEGORY_IS_ROBUST(ptr[sizeof(struct rtw_ieee80211_hdr_3addr)]),
			from_ap, tdls_peer,
			ap_sta && rtw_pmf_rx_checked(SEC_IS_BIP_KEY_INSTALLED(sec) != _FALSE,
						     ap_sta->flags & WLAN_STA_MFP,
						     ap_sta->bpairwise_key_installed == _TRUE)))
		goto fail;

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(adapter)) {
		if (!adapter->mesh_info.mesh_auth_id)
			return pattrib->privacy ? _FAIL : _SUCCESS;
	} else
#endif
	if (!rtw_pmf_rx_checked(SEC_IS_BIP_KEY_INSTALLED(sec) != _FALSE,
			psta && (psta->flags & WLAN_STA_MFP),
			psta && psta->bpairwise_key_installed == _TRUE))
		return _SUCCESS;

#if DBG_VALIDATE_MGMT_PROTECT
	if (subtype == WIFI_DEAUTH) {
		RTW_INFO(FUNC_ADPT_FMT" bmc:%u, deauth, privacy:%u, encrypt:%u, bdecrypted:%u\n"
			, FUNC_ADPT_ARG(adapter)
			, is_bmc, pattrib->privacy, pattrib->encrypt, pattrib->bdecrypted);
	} else if (subtype == WIFI_DISASSOC) {
		RTW_INFO(FUNC_ADPT_FMT" bmc:%u, disassoc, privacy:%u, encrypt:%u, bdecrypted:%u\n"
			, FUNC_ADPT_ARG(adapter)
			, is_bmc, pattrib->privacy, pattrib->encrypt, pattrib->bdecrypted);
	} if (subtype == WIFI_ACTION) {
		if (pattrib->privacy) {
			RTW_INFO(FUNC_ADPT_FMT" bmc:%u, action(?), privacy:%u, encrypt:%u, bdecrypted:%u\n"
				, FUNC_ADPT_ARG(adapter)
				, is_bmc, pattrib->privacy, pattrib->encrypt, pattrib->bdecrypted);
		} else {
			RTW_INFO(FUNC_ADPT_FMT" bmc:%u, action(%u), privacy:%u, encrypt:%u, bdecrypted:%u\n"
				, FUNC_ADPT_ARG(adapter), is_bmc
				, *(ptr + sizeof(struct rtw_ieee80211_hdr_3addr))
				, pattrib->privacy, pattrib->encrypt, pattrib->bdecrypted);
		}
	}
#endif

	if (!pattrib->privacy) {
		if (!psta || !(psta->flags & WLAN_STA_MFP)) {
			/* peer is not MFP capable, no need to check */
			goto exit;
		}

		if (subtype == WIFI_ACTION)
			category = *(ptr + sizeof(struct rtw_ieee80211_hdr_3addr));

		if (is_bmc) {
			/* broadcast cases */
			if (subtype == WIFI_ACTION) {
				if (CATEGORY_IS_GROUP_PRIVACY(category)) {
					/* drop broadcast group privacy action frame without encryption */
					#if DBG_VALIDATE_MGMT_PROTECT
					RTW_INFO(FUNC_ADPT_FMT" broadcast gp action(%u) w/o encrypt\n"
						, FUNC_ADPT_ARG(adapter), category);
					#endif
					goto fail;
				}
				if (CATEGORY_IS_ROBUST(category)) {
					/* broadcast robust action frame need BIP check */
					goto bip_verify;
				}
			}
			if (subtype == WIFI_DEAUTH || subtype == WIFI_DISASSOC) {
				/* broadcast deauth or disassoc frame need BIP check */
				goto bip_verify;
			}
			goto exit;

		} else {
			/* unicast cases */
			#ifdef CONFIG_IEEE80211W
			if (subtype == WIFI_DEAUTH || subtype == WIFI_DISASSOC) {
				if (!MLME_IS_MESH(adapter)) {
					unsigned short reason = le16_to_cpu(*(unsigned short *)(ptr + WLAN_HDR_A3_LEN));

					#if DBG_VALIDATE_MGMT_PROTECT
					RTW_INFO(FUNC_ADPT_FMT" unicast %s, reason=%d w/o encrypt\n"
						, FUNC_ADPT_ARG(adapter), subtype == WIFI_DEAUTH ? "deauth" : "disassoc", reason);
					#endif
					/*
					 * A station asks the AP of its link whether the link
					 * still stands; no other vif and no other sender
					 * starts a query (rtw_sa_query_on_unprot_leave()).
					 */
					if (rtw_sa_query_on_unprot_leave(check_fwstate(&adapter->mlmepriv, WIFI_STATION_STATE) == _TRUE,
							check_fwstate(&adapter->mlmepriv, _FW_LINKED) == _TRUE,
							_rtw_memcmp(get_addr2_ptr(ptr), get_my_bssid(&adapter->mlmeextpriv.mlmext_info.network), ETH_ALEN),
							reason)) {
						/* issue sa query request */
						rtw_sa_query_start(adapter, psta);
					}
				}
				goto fail;
			}
			#endif

			if (subtype == WIFI_ACTION && CATEGORY_IS_ROBUST(category)) {
				if (psta->bpairwise_key_installed == _TRUE) {
					#if DBG_VALIDATE_MGMT_PROTECT
					RTW_INFO(FUNC_ADPT_FMT" unicast robust action(%d) w/o encrypt\n"
						, FUNC_ADPT_ARG(adapter), category);
					#endif
					goto fail;
				}
			}
			goto exit;
		}

bip_verify:
#ifdef CONFIG_IEEE80211W
		#ifdef CONFIG_RTW_MESH
		if (MLME_IS_MESH(adapter)) {
			if (psta->igtk_bmp) {
				igtk = psta->igtk.skey;
				igtk_id = psta->igtk_id;
				ipn = &psta->igtk_pn.val;
			} else {
				/* mesh MFP without IGTK */
				goto exit;
			}
		} else
		#endif
		{
			/* no key to verify it with: it cannot be told from a forged one */
			if (!rtw_pmf_bip_verifiable(SEC_IS_BIP_KEY_INSTALLED(sec) != _FALSE))
				goto fail;
			igtk = sec->dot11wBIPKey[sec->dot11wBIPKeyid].skey;
			igtk_id = sec->dot11wBIPKeyid;
			ipn = &sec->dot11wBIPrxpn.val;
		}

		/* verify BIP MME IE */
		ret = rtw_BIP_verify(adapter
			, get_recvframe_data(precv_frame)
			, get_recvframe_len(precv_frame)
			, igtk, igtk_id, ipn);
		if (ret == _FAIL) {
			/* RTW_INFO("802.11w BIP verify fail\n"); */
			goto fail;

		} else if (ret == RTW_RX_HANDLED) {
			#if DBG_VALIDATE_MGMT_PROTECT
			RTW_INFO(FUNC_ADPT_FMT" none protected packet\n", FUNC_ADPT_ARG(adapter));
			#endif
			goto fail;
		}
#endif /* CONFIG_IEEE80211W */
		goto exit;
	}

	/*
	 * A group-addressed management frame is protected by an integrity
	 * element (BIP, above), never encrypted. Encrypted, it could only be
	 * under the group data key, which every station of the network holds:
	 * accepting it would let any of them speak for the AP. (Mesh encrypts
	 * group-addressed action frames with a key of its own.)
	 */
	if (is_bmc && !MLME_IS_MESH(adapter))
		goto fail;

	/* cases to decrypt mgmt frame */
	pattrib->bdecrypted = 0;
	pattrib->encrypt = _AES_;
	pattrib->hdrlen = sizeof(struct rtw_ieee80211_hdr_3addr);

	/* set iv and icv length */
	SET_ICE_IV_LEN(pattrib->iv_len, pattrib->icv_len, pattrib->encrypt);
	_rtw_memcpy(pattrib->ra, GetAddr1Ptr(ptr), ETH_ALEN);
	_rtw_memcpy(pattrib->ta, get_addr2_ptr(ptr), ETH_ALEN);

	/*
	 * The frame must hold the CCMP header and MIC, and behind them the
	 * fixed fields of its subtype: validate_recv_frame() checked those on
	 * the encrypted length, the handlers read them from the decrypted one.
	 */
	if (!rtw_rx_mgmt_prot_body(precv_frame->u.hdr.len, pattrib->hdrlen, pattrib->iv_len, pattrib->icv_len,
				   subtype, &data_len)) {
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_MGMT_SHORT);
		goto fail;
	}

#if DBG_VALIDATE_MGMT_DEC
	/* dump the packet content before decrypt */
	{
		int pp;

		printk("pattrib->pktlen = %d =>", pattrib->pkt_len);
		for (pp = 0; pp < pattrib->pkt_len; pp++)
		printk(" %02x ", ptr[pp]);
		printk("\n");
	}
#endif

	/*
	 * Not decryptor(): it frees the frame when decryption fails, and the
	 * caller of this function frees every management frame itself.
	 */
	pattrib->key_index = (ptr[pattrib->hdrlen + 3] >> 6) & 0x3;
	/*
	 * Sent to this station alone, the frame is decrypted with its
	 * transmitter's pairwise key, installed under key ID 0 alone: one whose
	 * CCMP header names another ID is refused here, before the key's state
	 * and bytes are read or the replay counter is (rtw_rx_keyid_refused()). A
	 * group-addressed one (a mesh's) is named by its group key's ID.
	 */
	if (rtw_rx_keyid_refused(!is_bmc, pattrib->key_index)) {
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_KEYID);
		goto fail;
	}
	/*
	 * Decrypted with its transmitter's pairwise key, and taken, only while
	 * one is in place (rtw_rx_pairwise_verdict()): read after the session
	 * recorded at the lookup, before the key's bytes.
	 */
	smp_rmb();
	keyed = psta ? READ_ONCE(psta->rx_key.installed) : 0;
	if (keyed && rtw_aes_decrypt(adapter, (u8 *)precv_frame) == _FAIL) {
		#if DBG_VALIDATE_MGMT_PROTECT
		RTW_INFO(FUNC_ADPT_FMT" mgmt descrypt fail  !!!!!!!!!\n", FUNC_ADPT_ARG(adapter));
		#endif
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_SKIP_DECRYPT);
		goto fail;
	}
	/* after the last read of the key: rtw_sta_pairwise_key_forget() */
	smp_rmb();
	verdict = rtw_rx_pairwise_verdict(keyed, keyed, keyed ? READ_ONCE(psta->session) : 0,
					  precv_frame->u.hdr.sta_session);
	if (verdict != RTW_RX_PAIRWISE_TAKE) {
		rtw_rx_drop(&adapter->recvpriv,
			    verdict == RTW_RX_PAIRWISE_GONE ? RTW_RX_DROP_ASSOC_END : RTW_RX_DROP_NO_KEY);
		goto fail;
	}
	pattrib->bdecrypted = _TRUE;

	/*
	 * Replay: the frame is verified now, and management frames are not
	 * reordered. They have a slot of their own in the state of the
	 * transmitter's pairwise key (rtw_aes_decrypt() found that station).
	 */
	if (!psta || !rtw_rx_pn_fresh(&psta->rx_key.pn, RTW_RX_PN_SLOT_MGMT, rtw_rx_pn_ccmp(ptr + pattrib->hdrlen))) {
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_REPLAY);
		goto fail;
	}
	rtw_rx_pn_commit(&psta->rx_key.pn, RTW_RX_PN_SLOT_MGMT, rtw_rx_pn_ccmp(ptr + pattrib->hdrlen));

	/* move the body over the CCMP header and drop that and the MIC from the frame */
	_rtw_memmove(ptr + pattrib->hdrlen, ptr + pattrib->hdrlen + pattrib->iv_len, data_len);
	recvframe_pull_tail(precv_frame, pattrib->iv_len + pattrib->icv_len);
	pattrib->pkt_len = precv_frame->u.hdr.len;

#if DBG_VALIDATE_MGMT_DEC
	/* print packet content after decryption */
	{
		int pp;

		printk("after decryption pattrib->pktlen = %d @@=>", pattrib->pkt_len);
		for (pp = 0; pp < pattrib->pkt_len; pp++)
		printk(" %02x ", ptr[pp]);
		printk("\n");
	}
#endif

exit:
	return _SUCCESS;

fail:
	return _FAIL;

}
#endif /* defined(CONFIG_IEEE80211W) || defined(CONFIG_RTW_MESH) */

union recv_frame *recvframe_chk_defrag(PADAPTER padapter, union recv_frame *precv_frame);

sint validate_recv_mgnt_frame(PADAPTER padapter, union recv_frame *precv_frame)
{
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	struct sta_info *psta;

	/*
	 * No station sent a frame whose transmitter address is this adapter's
	 * own (rtw_rx_from_own_addr()). It is refused ahead of the lookup, so
	 * that nothing is counted on the entry the station table may hold at
	 * that address (an AP's own), and nothing is decided by that entry's
	 * protection state. mgt_dispatcher() keeps the same test for itself.
	 */
	if (rtw_rx_from_own_addr(padapter, get_addr2_ptr(precv_frame->u.hdr.rx_data)))
		return _FAIL;

	/*
	 * +HTC: validate_recv_frame() made sure the 4 bytes of HT Control and
	 * the fixed fields behind them are there. Take the field out before
	 * anything reads the body (rtw_rx_mgmt_strip_htc()).
	 */
	if (pattrib->order) {
		rtw_rx_mgmt_strip_htc(precv_frame->u.hdr.rx_data);
		recvframe_pull(precv_frame, RTW_RX_HTC_LEN);
		DBG_COUNTER(padapter->rx_logs.core_rx_pre_mgmt_htc);
	}

	/* with the session a protected frame is decrypted in (validate_mgmt_protect()) */
	psta = precv_frame->u.hdr.psta
		= rtw_get_stainfo_session(&padapter->stapriv, get_addr2_ptr(precv_frame->u.hdr.rx_data),
					  &precv_frame->u.hdr.sta_session);

	/*
	 * The caller (recv_func_prehandle) frees every management frame after
	 * this returns, so nothing here may queue or free it. Management frames
	 * are therefore not reassembled (neither does mac80211 outside mesh):
	 * a fragment is dropped.
	 */
	if (precv_frame->u.hdr.attrib.mfrag || precv_frame->u.hdr.attrib.frag_num) {
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_MGMT_FRAG);
		return _FAIL;
	}

	/*
	 * validate_recv_frame() made sure the fixed fields of the subtype are
	 * there (rtw_rx_mgmt_fixed_len()). That is all it knows: of an action
	 * frame only the category byte, and nothing about the elements behind
	 * the fixed fields. The handlers check, or have to, what they read
	 * beyond that.
	 */

#if defined(CONFIG_IEEE80211W) || defined(CONFIG_RTW_MESH)
	if (validate_mgmt_protect(padapter, precv_frame) == _FAIL) {
		DBG_COUNTER(padapter->rx_logs.core_rx_pre_mgmt_err_80211w);
		goto exit;
	}
#endif

	/* verified, or never protected: the HT Control field is gone, and so is its bit */
	if (pattrib->order)
		rtw_rx_mgmt_clear_order(precv_frame->u.hdr.rx_data);

	/* for rx pkt statistics */
	if (psta) {
		psta->sta_stats.last_rx_time = rtw_get_current_time();
		psta->sta_stats.rx_mgnt_pkts++;
		if (get_frame_sub_type(precv_frame->u.hdr.rx_data) == WIFI_BEACON)
			psta->sta_stats.rx_beacon_pkts++;
		else if (get_frame_sub_type(precv_frame->u.hdr.rx_data) == WIFI_PROBEREQ)
			psta->sta_stats.rx_probereq_pkts++;
		else if (get_frame_sub_type(precv_frame->u.hdr.rx_data) == WIFI_PROBERSP) {
			if (_rtw_memcmp(adapter_mac_addr(padapter), GetAddr1Ptr(precv_frame->u.hdr.rx_data), ETH_ALEN) == _TRUE)
				psta->sta_stats.rx_probersp_pkts++;
			else if (is_broadcast_mac_addr(GetAddr1Ptr(precv_frame->u.hdr.rx_data))
				|| is_multicast_mac_addr(GetAddr1Ptr(precv_frame->u.hdr.rx_data)))
				psta->sta_stats.rx_probersp_bm_pkts++;
			else
				psta->sta_stats.rx_probersp_uo_pkts++;
		}
	}

	mgt_dispatcher(padapter, precv_frame);

#if defined(CONFIG_IEEE80211W) || defined(CONFIG_RTW_MESH)
exit:
#endif
	return _SUCCESS;

}

sint validate_recv_data_frame(_adapter *adapter, union recv_frame *precv_frame)
{
	u8 a4_shift;
	struct sta_info *psta = NULL;
	u8 *ptr = precv_frame->u.hdr.rx_data;
	struct rx_pkt_attrib	*pattrib = &precv_frame->u.hdr.attrib;
	struct security_priv	*psecuritypriv = &adapter->securitypriv;
	sint ret = _SUCCESS;

	a4_shift = (pattrib->to_fr_ds == 3) ? ETH_ALEN : 0;

	/*
	 * No station is looked up for a data frame sent with the adapter's
	 * own address (rtw_rx_from_own_addr()): in AP state the lookups below
	 * would find the AP's own entry and give it a station's power-save
	 * state. Ahead of everything else here, the mesh branch too: it looks
	 * the sender up by the same address. The MP state is left as it was:
	 * its lookups go by the BSSID.
	 */
	if (rtw_rx_from_own_addr(adapter, get_addr2_ptr(ptr))
	    && check_fwstate(&adapter->mlmepriv, WIFI_MP_STATE) != _TRUE) {
		ret = _FAIL;
		goto exit;
	}

	/*
	 * validate_recv_frame() set pattrib->hdrlen and made sure the frame
	 * holds that header, plus the smallest IV + ICV of any cipher if it is
	 * protected.
	 */

	/* some address fields are different when using AMSDU */
	if (pattrib->qos)
		pattrib->amsdu = GetAMsdu(ptr + WLAN_HDR_A3_LEN + a4_shift);
	else
		pattrib->amsdu = 0;

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(adapter)) {
		ret = rtw_mesh_rx_data_validate_hdr(adapter, precv_frame, &psta);
		goto pre_validate_status_chk;
	}
#endif

	switch (pattrib->to_fr_ds) {
	case 0:
		_rtw_memcpy(pattrib->ra, GetAddr1Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->ta, get_addr2_ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->dst, GetAddr1Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->src, get_addr2_ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->bssid, GetAddr3Ptr(ptr), ETH_ALEN);
		ret = sta2sta_data_frame(adapter, precv_frame, &psta);
		break;

	case 1:
		_rtw_memcpy(pattrib->ra, GetAddr1Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->ta, get_addr2_ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->dst, GetAddr1Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->src, GetAddr3Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->bssid, get_addr2_ptr(ptr), ETH_ALEN);
		ret = ap2sta_data_frame(adapter, precv_frame, &psta);
		break;

	case 2:
		_rtw_memcpy(pattrib->ra, GetAddr1Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->ta, get_addr2_ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->dst, GetAddr3Ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->src, get_addr2_ptr(ptr), ETH_ALEN);
		_rtw_memcpy(pattrib->bssid, GetAddr1Ptr(ptr), ETH_ALEN);
		ret = sta2ap_data_frame(adapter, precv_frame, &psta);
		break;

	case 3:
	default:
		/* WDS is not supported */
		ret = _FAIL;
		break;
	}

#ifdef CONFIG_RTW_MESH
pre_validate_status_chk:
#endif
	if (ret == _FAIL) {
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" case:%d, res:%d, ra="MAC_FMT", ta="MAC_FMT"\n"
			, FUNC_ADPT_ARG(adapter), pattrib->to_fr_ds, ret, MAC_ARG(GetAddr1Ptr(ptr)), MAC_ARG(get_addr2_ptr(ptr)));
		#endif
		goto exit;
	} else if (ret == RTW_RX_HANDLED)
		goto exit;


	if (psta == NULL) {
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" psta == NULL, ra="MAC_FMT", ta="MAC_FMT"\n"
			, FUNC_ADPT_ARG(adapter), MAC_ARG(GetAddr1Ptr(ptr)), MAC_ARG(get_addr2_ptr(ptr)));
		#endif
		ret = _FAIL;
		goto exit;
	}

	/*
	 * The association the frame is taken for (see recvframe_chkmic()):
	 * recv_frame_hdr.sta_session, recorded by the lookup that found psta,
	 * under its lock (rtw_get_stainfo_session(), recv_get_stainfo()), so it
	 * is the session of the station the address named, not of whoever
	 * the entry was handed to since.
	 */
	precv_frame->u.hdr.psta = psta;
	precv_frame->u.hdr.preorder_ctrl = NULL;
	precv_frame->u.hdr.rx_key = NULL;
	pattrib->ack_policy = 0;

	/* parsing QC field */
	if (pattrib->qos == 1) {
		pattrib->priority = GetPriority((ptr + WLAN_HDR_A3_LEN + a4_shift)); /* point to Qos field*/
		pattrib->ack_policy = GetAckpolicy((ptr + WLAN_HDR_A3_LEN + a4_shift));
		if (pattrib->priority != 0 && pattrib->priority != 3)
			adapter->recvpriv.is_any_non_be_pkts = _TRUE;
		else
			adapter->recvpriv.is_any_non_be_pkts = _FALSE;
	} else {
		pattrib->priority = 0;
	}

	if (!IS_MCAST(pattrib->ra) && pattrib->qos)
		precv_frame->u.hdr.preorder_ctrl = &psta->recvreorder_ctrl[pattrib->priority];

	if (pattrib->privacy) {
		/*
		 * pattrib->encrypt is still the RX descriptor's: the cipher the
		 * MAC decrypted with. "Decrypted" without a cipher means the MAC
		 * left the frame alone and it is still ciphertext; taking the
		 * flag alone would deliver it as it is, unverified. (rtw88 reads
		 * the two fields the same way.)
		 */
		if (pattrib->bdecrypted && pattrib->encrypt == _NO_PRIVACY_)
			pattrib->bdecrypted = 0;

#ifdef CONFIG_TDLS
		if ((psta->tdls_sta_state & TDLS_LINKED_STATE) && (psta->dot118021XPrivacy == _AES_))
			pattrib->encrypt = psta->dot118021XPrivacy;
		else
#endif /* CONFIG_TDLS */
		{
			/* the macro leaves its target alone for an authentication mode it does not know */
			pattrib->encrypt = _NO_PRIVACY_;
			GET_ENCRY_ALGO(psecuritypriv, psta, pattrib->encrypt, IS_MCAST(pattrib->ra));
		}

		/*
		 * Protected, and no cipher is set that it could be decrypted
		 * with: it must not go on as if it were plaintext (the IV would
		 * be delivered as data).
		 */
		if (pattrib->encrypt == _NO_PRIVACY_) {
			rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_NO_KEY);
			ret = _FAIL;
			goto exit;
		}

		SET_ICE_IV_LEN(pattrib->iv_len, pattrib->icv_len, pattrib->encrypt);

		/* decryption and the ICV trim assume both are present */
		if (unlikely(precv_frame->u.hdr.len
			< pattrib->hdrlen + pattrib->iv_len + pattrib->icv_len)) {
			rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_DATA_SHORT);
			ret = _FAIL;
			goto exit;
		}

		ret = rtw_rx_pn_note(adapter, precv_frame, psta);
		if (ret == _FAIL)
			goto exit;
	} else {
		pattrib->encrypt = 0;
		pattrib->iv_len = pattrib->icv_len = 0;
	}

#ifdef CONFIG_RTW_MESH
	if (!pattrib->amsdu
		&& pattrib->mesh_ctrl_present
		&& (!pattrib->encrypt || pattrib->bdecrypted))
		ret = rtw_mesh_rx_validate_mctrl_non_amsdu(adapter, precv_frame);
#endif

exit:
	return ret;
}

static inline void dump_rx_packet(u8 *ptr)
{
	int i;

	RTW_INFO("#############################\n");
	for (i = 0; i < 64; i = i + 8)
		RTW_INFO("%02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X:\n", *(ptr + i),
			*(ptr + i + 1), *(ptr + i + 2) , *(ptr + i + 3) , *(ptr + i + 4), *(ptr + i + 5), *(ptr + i + 6), *(ptr + i + 7));
	RTW_INFO("#############################\n");
}

sint validate_recv_frame(_adapter *adapter, union recv_frame *precv_frame);
sint validate_recv_frame(_adapter *adapter, union recv_frame *precv_frame)
{
	/* shall check frame subtype, to / from ds, da, bssid */

	/* then call check if rx seq/frag. duplicated. */

	u8 type;
	u8 subtype;
	sint retval = _SUCCESS;
	struct rtw_rx_hdr hdr;

	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	struct recv_priv  *precvpriv = &adapter->recvpriv;

	u8 *ptr = precv_frame->u.hdr.rx_data;
#ifdef CONFIG_FIND_BEST_CHANNEL
	struct mlme_ext_priv *pmlmeext = &adapter->mlmeextpriv;
#endif

#ifdef CONFIG_TDLS
	struct tdls_info *ptdlsinfo = &adapter->tdlsinfo;
#endif /* CONFIG_TDLS */
#ifdef CONFIG_WAPI_SUPPORT
	PRT_WAPI_T	pWapiInfo = &adapter->wapiInfo;
	struct recv_frame_hdr *phdr = &precv_frame->u.hdr;
	u8 wai_pkt = 0;
	u16 sc;
	u8	external_len = 0;
#endif


#ifdef CONFIG_FIND_BEST_CHANNEL
	/*
	 * A frame of a scan step: counted here without a lock or a walk of the
	 * channel set; the command thread adds the count to the step's channel
	 * once per step (sitesurvey_rx_count_flush()).
	 */
	if (pmlmeext->sitesurvey_res.state == SCAN_PROCESS)
		ATOMIC_INC(&pmlmeext->sitesurvey_res.rx_count);
#endif

#ifdef CONFIG_TDLS
	if (ptdlsinfo->ch_sensing == 1 && ptdlsinfo->cur_channel != 0)
		ptdlsinfo->collect_pkt_num[ptdlsinfo->cur_channel - 1]++;
#endif /* CONFIG_TDLS */

#ifdef RTK_DMP_PLATFORM
	if (0) {
		RTW_INFO("++\n");
		{
			int i;
			for (i = 0; i < 64; i = i + 8)
				RTW_INFO("%02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X:", *(ptr + i),
					*(ptr + i + 1), *(ptr + i + 2) , *(ptr + i + 3) , *(ptr + i + 4), *(ptr + i + 5), *(ptr + i + 6), *(ptr + i + 7));

		}
		RTW_INFO("--\n");
	}
#endif /* RTK_DMP_PLATFORM */

	/*
	 * The one place this path decides how much of the frame is there:
	 * the header its frame control announces, a management subtype's
	 * fixed fields (of an action frame only its category), a BAR's
	 * starting sequence. Everything below reads those without a length
	 * check of its own; what lies behind them is the reader's to check.
	 */
	switch (rtw_rx_hdr_parse(ptr, precv_frame->u.hdr.len, &hdr)) {
	case RTW_RX_HDR_OK:
		break;
	case RTW_RX_HDR_SHORT:
		rtw_rx_drop(precvpriv, RTW_RX_DROP_HDR_SHORT);
		retval = _FAIL;
		goto exit;
	case RTW_RX_HDR_MGMT_SHORT:
		rtw_rx_drop(precvpriv, RTW_RX_DROP_MGMT_SHORT);
		retval = _FAIL;
		goto exit;
	case RTW_RX_HDR_DATA_SHORT:
		rtw_rx_drop(precvpriv, RTW_RX_DROP_DATA_SHORT);
		retval = _FAIL;
		goto exit;
	case RTW_RX_HDR_GROUP_TA:
		rtw_rx_drop(precvpriv, RTW_RX_DROP_GROUP_TA);
		retval = _FAIL;
		goto exit;
	case RTW_RX_HDR_VERSION:
		retval = _FAIL;
		DBG_COUNTER(adapter->rx_logs.core_rx_pre_ver_err);
		goto exit;
	case RTW_RX_HDR_TYPE:
	default:
		DBG_COUNTER(adapter->rx_logs.core_rx_pre_unknown);
		retval = _FAIL;
		goto exit;
	}

	/*
	 * ACK, CTS and control wrapper carry no transmitter address and
	 * nothing on this path uses them: not a drop, just of no use here.
	 */
	if (hdr.hdrlen < RTW_RX_HDR_A2) {
		retval = _FAIL;
		goto exit;
	}

	type =  GetFrameType(ptr);
	subtype = get_frame_sub_type(ptr); /* bit(7)~bit(2) */

	pattrib->to_fr_ds = get_tofr_ds(ptr);

	/* a control frame has no sequence control field */
	if (type != WIFI_CTRL_TYPE) {
		pattrib->frag_num = GetFragNum(ptr);
		pattrib->seq_num = GetSequence(ptr);
	} else {
		pattrib->frag_num = 0;
		pattrib->seq_num = 0;
	}

	pattrib->pw_save = GetPwrMgt(ptr);
	pattrib->mfrag = GetMFrag(ptr);
	pattrib->mdata = GetMData(ptr);
	pattrib->privacy = GetPrivacy(ptr);
	pattrib->order = GetOrder(ptr);
#ifdef CONFIG_WAPI_SUPPORT
	sc = (pattrib->seq_num << 4) | pattrib->frag_num;
#endif

#if 1 /* Dump rx packets */
	{
		/* Read the flag directly: this runs once per received frame */
		u8 bDumpRxPkt = GET_HAL_DATA(adapter)->bDumpRxPkt;

		if (bDumpRxPkt == 1) /* dump all rx packets */
			dump_rx_packet(ptr);
		else if ((bDumpRxPkt == 2) && (type == WIFI_MGT_TYPE))
			dump_rx_packet(ptr);
		else if ((bDumpRxPkt == 3) && (type == WIFI_DATA_TYPE))
			dump_rx_packet(ptr);
	}
#endif
	switch (type) {
	case WIFI_MGT_TYPE: /* mgnt */
		DBG_COUNTER(adapter->rx_logs.core_rx_pre_mgmt);
		retval = validate_recv_mgnt_frame(adapter, precv_frame);
		if (retval == _FAIL) {
			DBG_COUNTER(adapter->rx_logs.core_rx_pre_mgmt_err);
		}
		retval = _FAIL; /* only data frame return _SUCCESS */
		break;
	case WIFI_CTRL_TYPE: /* ctrl */
		DBG_COUNTER(adapter->rx_logs.core_rx_pre_ctrl);
		retval = validate_recv_ctrl_frame(adapter, precv_frame);
		if (retval == _FAIL) {
			DBG_COUNTER(adapter->rx_logs.core_rx_pre_ctrl_err);
		}
		retval = _FAIL; /* only data frame return _SUCCESS */
		break;
	case WIFI_DATA_TYPE: /* data */
		DBG_COUNTER(adapter->rx_logs.core_rx_pre_data);
#ifdef CONFIG_WAPI_SUPPORT
		if (pattrib->qos)
			external_len = 2;
		else
			external_len = 0;

		wai_pkt = rtw_wapi_is_wai_packet(adapter, ptr);

		phdr->bIsWaiPacket = wai_pkt;

		if (wai_pkt != 0) {
			if (sc != adapter->wapiInfo.wapiSeqnumAndFragNum)
				adapter->wapiInfo.wapiSeqnumAndFragNum = sc;
			else {
				retval = _FAIL;
				DBG_COUNTER(adapter->rx_logs.core_rx_pre_data_wapi_seq_err);
				break;
			}
		} else {

			if (rtw_wapi_drop_for_key_absent(adapter, get_addr2_ptr(ptr))) {
				retval = _FAIL;
				WAPI_TRACE(WAPI_RX, "drop for key absent for rx\n");
				DBG_COUNTER(adapter->rx_logs.core_rx_pre_data_wapi_key_err);
				break;
			}
		}

#endif

		pattrib->qos = (subtype & BIT(7)) ? 1 : 0;
		pattrib->hdrlen = hdr.hdrlen;
		retval = validate_recv_data_frame(adapter, precv_frame);
		if (retval == _FAIL) {
			precvpriv->dbg_rx_drop_count++;
			DBG_COUNTER(adapter->rx_logs.core_rx_pre_data_err);
		} else if (retval == _SUCCESS) {
			#ifdef DBG_RX_DUMP_EAP
			if (!pattrib->encrypt || pattrib->bdecrypted) {
				u8 bDumpRxPkt;
				u16 eth_type;

				/* dump eapol */
				rtw_hal_get_def_var(adapter, HAL_DEF_DBG_DUMP_RXPKT, &(bDumpRxPkt));
				/* get ether_type */
				_rtw_memcpy(&eth_type, ptr + pattrib->hdrlen + pattrib->iv_len + RATTRIB_GET_MCTRL_LEN(pattrib) + LLC_HEADER_SIZE, 2);
				eth_type = ntohs((unsigned short) eth_type);
				if ((bDumpRxPkt == 4) && (eth_type == 0x888e))
					dump_rx_packet(ptr);
			}
			#endif
		} else
			DBG_COUNTER(adapter->rx_logs.core_rx_pre_data_handled);
		break;
	default:
		DBG_COUNTER(adapter->rx_logs.core_rx_pre_unknown);
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" fail! type=0x%x\n"
			, FUNC_ADPT_ARG(adapter), type);
		#endif
		retval = _FAIL;
		break;
	}

exit:


	return retval;
}


/* remove the wlanhdr and add the eth_hdr */
sint wlanhdr_to_ethhdr(union recv_frame *precvframe)
{
	sint	rmv_len;
	u16	eth_type, len;
	u8	bsnaphdr;
	enum rtw_rx_llc llc;

	sint ret = _SUCCESS;
	_adapter			*adapter = precvframe->u.hdr.adapter;
	struct mlme_priv	*pmlmepriv = &adapter->mlmepriv;

	u8	*ptr = get_recvframe_data(precvframe) ; /* point to frame_ctrl field */
	struct rx_pkt_attrib *pattrib = &precvframe->u.hdr.attrib;


	if (pattrib->encrypt)
		recvframe_pull_tail(precvframe, pattrib->icv_len);

	/* rtw_rx_llc_kind() reads the LLC/SNAP header by these */
	BUILD_BUG_ON(SNAP_SIZE != RTW_BODY_SNAP_LEN);
	BUILD_BUG_ON(ETH_P_IPX != RTW_BODY_ETH_P_IPX || ETH_P_AARP != RTW_BODY_ETH_P_AARP);

	/*
	 * The body must hold an LLC/SNAP header and an EtherType (8 bytes,
	 * the minimum mac80211 asks for too): they are read below, and less
	 * would become an Ethernet frame without a payload.
	 */
	llc = rtw_rx_llc_kind(ptr, precvframe->u.hdr.len,
			      pattrib->hdrlen + pattrib->iv_len + RATTRIB_GET_MCTRL_LEN(pattrib));
	if (llc == RTW_RX_LLC_SHORT) {
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_DATA_SHORT);
		return _FAIL;
	}

	/*
	 * Convert the header and an RFC 1042 or bridge tunnel LLC/SNAP header
	 * into an Ethernet header that keeps the EtherType; any other body is
	 * kept whole behind an Ethernet header with its length.
	 */
	bsnaphdr = llc == RTW_RX_LLC_STRIP;

	rmv_len = pattrib->hdrlen + pattrib->iv_len + RATTRIB_GET_MCTRL_LEN(pattrib) + (bsnaphdr ? SNAP_SIZE : 0);
	len = precvframe->u.hdr.len - rmv_len;


	_rtw_memcpy(&eth_type, ptr + rmv_len, 2);
	eth_type = ntohs((unsigned short)eth_type); /* pattrib->ether_type */
	pattrib->eth_type = eth_type;


	if ((check_fwstate(pmlmepriv, WIFI_MP_STATE) == _TRUE)) {
		ptr += rmv_len ;
		*ptr = 0x87;
		*(ptr + 1) = 0x12;

		eth_type = 0x8712;
		/* append rx status for mp test packets */
		ptr = recvframe_pull(precvframe, (rmv_len - sizeof(struct ethhdr) + 2) - 24);
		if (!ptr) {
			ret = _FAIL;
			goto exiting;
		}
		_rtw_memcpy(ptr, get_rxmem(precvframe), 24);
		ptr += 24;
	} else {
		ptr = recvframe_pull(precvframe, (rmv_len - sizeof(struct ethhdr) + (bsnaphdr ? 2 : 0)));
		if (!ptr) {
			ret = _FAIL;
			goto exiting;
		}
	}

	if (ptr) {
		_rtw_memcpy(ptr, pattrib->dst, ETH_ALEN);
		_rtw_memcpy(ptr + ETH_ALEN, pattrib->src, ETH_ALEN);

		if (!bsnaphdr) {
			len = htons(len);
			_rtw_memcpy(ptr + 12, &len, 2);
		}

		rtw_rframe_set_os_pkt(precvframe);
	}

exiting:
	return ret;

}

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
#ifndef CONFIG_SDIO_RX_COPY
#ifdef PLATFORM_LINUX
static void recvframe_expand_pkt(
	PADAPTER padapter,
	union recv_frame *prframe)
{
	struct recv_frame_hdr *pfhdr;
	_pkt *ppkt;
	u8 shift_sz;
	u32 alloc_sz;
	u8 *ptr;


	pfhdr = &prframe->u.hdr;

	/*	6 is for IP header 8 bytes alignment in QoS packet case. */
	if (pfhdr->attrib.qos)
		shift_sz = 6;
	else
		shift_sz = 0;

	/* for first fragment packet, need to allocate */
	/* (1536 + RXDESC_SIZE + drvinfo_sz) to reassemble packet */
	/*	8 is for skb->data 8 bytes alignment.
	*	alloc_sz = _RND(1536 + RXDESC_SIZE + pfhdr->attrib.drvinfosize + shift_sz + 8, 128); */
	alloc_sz = 1664; /* round (1536 + 24 + 32 + shift_sz + 8) to 128 bytes alignment */

	/* 3 1. alloc new skb */
	/* prepare extra space for 4 bytes alignment */
	ppkt = rtw_skb_alloc(alloc_sz);

	if (!ppkt)
		return; /* no way to expand */

	/* 3 2. Prepare new skb to replace & release old skb */
	/* force ppkt->data at 8-byte alignment address */
	skb_reserve(ppkt, 8 - ((SIZE_PTR)ppkt->data & 7));
	/* force ip_hdr at 8-byte alignment address according to shift_sz */
	skb_reserve(ppkt, shift_sz);

	/* copy data to new pkt */
	ptr = skb_put(ppkt, pfhdr->len);
	if (ptr)
		_rtw_memcpy(ptr, pfhdr->rx_data, pfhdr->len);

	rtw_skb_free(pfhdr->pkt);

	/* attach new pkt to recvframe */
	pfhdr->pkt = ppkt;
	pfhdr->rx_head = ppkt->head;
	pfhdr->rx_data = ppkt->data;
	pfhdr->rx_tail = skb_tail_pointer(ppkt);
	pfhdr->rx_end = skb_end_pointer(ppkt);
}
#else /*!= PLATFORM_LINUX*/
#warning "recvframe_expand_pkt not implement, defrag may crash system"
#endif
#endif /*#ifndef CONFIG_SDIO_RX_COPY*/
#endif

/*
 * Fragments are reassembled in place in the first fragment's buffer, which
 * bounds every copy, so a fragmented MSDU larger than that is dropped, not
 * reassembled. Which fragments join, and what joining them may write:
 * include/rtw_rx_defrag.h.
 */

/* perform defrag */
union recv_frame *recvframe_defrag(_adapter *adapter, _queue *defrag_q);
/*
 * A station's defrag queue is used by the RX path and emptied when the
 * station is freed (rtw_free_stainfo), which can run on another CPU: every
 * access is under the queue's lock. recvframe_chk_defrag() takes it; the
 * helpers below are called with it held.
 *
 * What the queues of all stations hold is counted, on the adapter whose
 * pool the frames come from (rtw_free_recvframe() gives them back there),
 * and kept under a share of that pool (rtw_rx_defrag_full()): a frame
 * joins a queue only through defrag_q_park() and leaves it only through
 * defrag_q_unpark(). Each queue has its own lock, so the count is atomic.
 * Only the RX walk queues fragments, one walk at a time (usb_rx_walk_*()),
 * so the room it finds is still there when it queues; the others only
 * take frames off.
 */
static ATOMIC_T *rtw_rx_defrag_parked(_adapter *adapter)
{
	return &GET_PRIMARY_ADAPTER(adapter)->recvpriv.defrag_parked;
}

/* whether the defrag queues hold the share of the pool already */
static int defrag_parked_full(_adapter *adapter)
{
	return rtw_rx_defrag_full(ATOMIC_READ(rtw_rx_defrag_parked(adapter)), RTW_RX_DEFRAG_SHARE(NR_RECVFRAME));
}

static void defrag_q_park(_adapter *adapter, _queue *defrag_q, union recv_frame *prframe)
{
	rtw_list_insert_tail(&prframe->u.hdr.list, get_list_head(defrag_q));
	ATOMIC_INC(rtw_rx_defrag_parked(adapter));
}

static void defrag_q_unpark(_adapter *adapter, union recv_frame *prframe)
{
	rtw_list_delete(&prframe->u.hdr.list);
	ATOMIC_DEC(rtw_rx_defrag_parked(adapter));
}

static void defrag_q_free(_adapter *adapter, _queue *defrag_q, _queue *pfree_recv_queue)
{
	_list *phead = get_list_head(defrag_q);
	_list *plist = get_next(phead);
	union recv_frame *precvframe;

	while (rtw_end_of_queue_search(phead, plist) == _FALSE) {
		precvframe = LIST_CONTAINOR(plist, union recv_frame, u);
		plist = get_next(plist);
		defrag_q_unpark(adapter, precvframe);
		rtw_free_recvframe(precvframe, pfree_recv_queue);
	}
}

/* the caller holds defrag_q->lock */
union recv_frame *recvframe_defrag(_adapter *adapter, _queue *defrag_q)
{
	_list	*plist, *phead;
	u8	*data, wlanhdr_offset;
	u8	curfragnum;
	struct recv_frame_hdr *pfhdr, *pnfhdr;
	union recv_frame *prframe, *pnextrframe;
	_queue	*pfree_recv_queue;
	uint	max_len;
	u64	last_pn;


	curfragnum = 0;
	pfree_recv_queue = &adapter->recvpriv.free_recv_queue;

	phead = get_list_head(defrag_q);
	plist = get_next(phead);
	prframe = LIST_CONTAINOR(plist, union recv_frame, u);
	pfhdr = &prframe->u.hdr;
	defrag_q_unpark(adapter, prframe);

	/* the first fragment number must be 0 */
	if (!rtw_rx_defrag_in_order(curfragnum, pfhdr->attrib.seq_num, pfhdr->attrib.frag_num, pfhdr->attrib.seq_num))
		goto drop;

	max_len = rtw_rx_defrag_max_len(pfhdr->attrib.hdrlen, pfhdr->attrib.iv_len);
	last_pn = pfhdr->attrib.pn;

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
#ifndef CONFIG_SDIO_RX_COPY
	recvframe_expand_pkt(adapter, prframe);
#endif
#endif

	curfragnum++;

	plist = get_list_head(defrag_q);

	plist = get_next(plist);

	data = get_recvframe_data(prframe);

	while (rtw_end_of_queue_search(phead, plist) == _FALSE) {
		pnextrframe = LIST_CONTAINOR(plist, union recv_frame , u);
		pnfhdr = &pnextrframe->u.hdr;


		/* fragments of one MSDU: one sequence number, increasing fragment numbers */
		if (!rtw_rx_defrag_in_order(curfragnum, pfhdr->attrib.seq_num, pnfhdr->attrib.frag_num, pnfhdr->attrib.seq_num))
			goto drop;

		curfragnum++;

		/* copy the 2nd~n fragment frame's payload to the first fragment */
		/* get the 2nd~last fragment frame's payload */

		wlanhdr_offset = pnfhdr->attrib.hdrlen + pnfhdr->attrib.iv_len;

		if (recvframe_pull(pnextrframe, wlanhdr_offset) == NULL)
			goto drop;

		/* append  to first fragment frame's tail (if privacy frame, pull the ICV) */
		if (recvframe_pull_tail(prframe, pfhdr->attrib.icv_len) == NULL)
			goto drop;

		/* the payload must fit the first fragment's buffer before it is copied */
		if (!rtw_rx_defrag_append(pfhdr->rx_tail, (u32)(pfhdr->rx_end - pfhdr->rx_tail), pfhdr->len, max_len,
					  pnfhdr->rx_data, pnfhdr->len))
			goto drop;

		recvframe_put(prframe, pnfhdr->len);

		pfhdr->attrib.icv_len = pnfhdr->attrib.icv_len;
		last_pn = pnfhdr->attrib.pn;
		plist = get_next(plist);

	};

	/*
	 * The MSDU is checked for replay with its first fragment's packet
	 * number and commits its last one (recvframe_defrag_continues() made
	 * sure they follow each other).
	 */
	if (pfhdr->rx_key && !rtw_rx_defrag_pn_span(pfhdr->attrib.pn, last_pn, &pfhdr->attrib.pn_span))
		goto drop;

	/* free the defrag_q queue and return the prframe */
	defrag_q_free(adapter, defrag_q, pfree_recv_queue);

	return prframe;

drop:
	/* the MSDU is lost: free every fragment and count it once */
	rtw_free_recvframe(prframe, pfree_recv_queue);
	defrag_q_free(adapter, defrag_q, pfree_recv_queue);
	rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_DEFRAG);
	return NULL;
}

/* free an unfinished MSDU's fragments; its loss counts once (defrag_q->lock held) */
static void recvframe_defrag_q_drop(_adapter *adapter, _queue *defrag_q)
{
	if (_rtw_queue_empty(defrag_q) == _TRUE)
		return;

	defrag_q_free(adapter, defrag_q, &adapter->recvpriv.free_recv_queue);
	rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_DEFRAG);
}

/*
 * An unfinished MSDU whose time limit has passed since its first fragment
 * (start) can no longer be completed: no fragment continues it
 * (rtw_rx_frag_follows()). It is dropped like any other unfinished MSDU,
 * and the fragment that arrives is then judged with nothing waiting. There
 * is no timer: this runs when the station's next fragment arrives
 * (defrag_q->lock held).
 */
static void recvframe_defrag_q_expire(_adapter *adapter, _queue *defrag_q, systime start)
{
	if (_rtw_queue_empty(defrag_q) == _TRUE)
		return;

	if (rtw_rx_defrag_expired(rtw_get_passing_time_ms(start)))
		recvframe_defrag_q_drop(adapter, defrag_q);
}

/* whether the MSDU being reassembled in defrag_q, if any, began with a trusted fragment (defrag_q->lock held) */
static int recvframe_defrag_q_trusted(_queue *defrag_q)
{
	if (_rtw_queue_empty(defrag_q) == _TRUE)
		return 0;

	return LIST_CONTAINOR(get_next(get_list_head(defrag_q)), union recv_frame, u)->u.hdr.trust == RTW_RX_TRUSTED;
}

/*
 * Whether a non-first fragment is the next one of the MSDU queued in
 * defrag_q: same transmitter, frame type, sequence number and protection,
 * the next fragment number, and within the timeout. Checking this before
 * queueing bounds a queue to one MSDU's 16 fragments. Fragments protected
 * with CCMP or TKIP also use one key, with the packet number following the
 * last fragment's: a fragment taken from another MSDU, which would decrypt
 * just as well, does not fit. The caller holds defrag_q->lock.
 */
static void recvframe_frag_of(const struct recv_frame_hdr *h, struct rtw_rx_frag *f)
{
	f->ta = h->attrib.ta;
	f->key = h->rx_key;
	f->pn = h->attrib.pn;
	f->seq = h->attrib.seq_num;
	f->frag = h->attrib.frag_num;
	f->ftype = GetFrameType(h->rx_data);
	f->privacy = h->attrib.privacy;
	f->encrypt = h->attrib.encrypt;
	f->ccmp = h->attrib.encrypt == _AES_;
}

static u8 recvframe_defrag_continues(_queue *defrag_q, struct recv_frame_hdr *pfhdr, systime start)
{
	struct recv_frame_hdr *ptail;
	struct rtw_rx_frag tail, f;

	if (_rtw_queue_empty(defrag_q) == _TRUE)
		return _FALSE;

	ptail = &LIST_CONTAINOR(get_list_head(defrag_q)->prev, union recv_frame, u)->u.hdr;
	recvframe_frag_of(ptail, &tail);
	recvframe_frag_of(pfhdr, &f);

	return rtw_rx_frag_follows(&tail, &f, rtw_get_passing_time_ms(start));
}

/*
 * Whether a protected fragment is a copy of one of the peer's MSDU queued in
 * defrag_q (rtw_rx_frag_copy()): asked only where what waits is trusted and
 * the fragment has the queued fragments' key and packet number slot. The
 * caller holds defrag_q->lock.
 */
static int recvframe_defrag_copy(_queue *defrag_q, struct recv_frame_hdr *pfhdr, u8 fragnum, systime start)
{
	struct recv_frame_hdr *ptail;

	if (!pfhdr->rx_key || !recvframe_defrag_q_trusted(defrag_q))
		return 0;

	ptail = &LIST_CONTAINOR(get_list_head(defrag_q)->prev, union recv_frame, u)->u.hdr;
	if (ptail->rx_key != pfhdr->rx_key
	    || rtw_rx_pn_slot(ptail->attrib.qos, ptail->attrib.priority) != rtw_rx_pn_slot(pfhdr->attrib.qos, pfhdr->attrib.priority))
		return 0;

	return rtw_rx_frag_copy(ptail->attrib.encrypt == _AES_, ptail->attrib.pn, pfhdr->attrib.pn, fragnum == 0,
				fragnum != 0 && recvframe_defrag_continues(defrag_q, pfhdr, start));
}

/*
 * The defrag queues hold their share of the pool (defrag_parked_full()), and
 * a fragment is to wait: every queue past the time limit is dropped, as one
 * whose next fragment came too late would be, and if there is still no room
 * and trusted (the link's key vouches for the fragment), the oldest queue
 * that began with a fragment the key does not vouch for goes too
 * (rtw_rx_defrag_room()). Each drop counts as an MSDU lost in reassembly.
 *
 * The RX walk, holding no defrag queue's lock: each interface's station
 * table is walked under its sta_hash_lock, which the set-up of an entry at
 * its allocation holds too (rtw_alloc_stainfo_entry()), and one queue's
 * lock is taken at a time inside it. Nothing takes sta_hash_lock under a
 * queue's lock. The queue given up is looked at again under its lock: the
 * RX walk is the only one that queues fragments, so it is the MSDU the walk
 * found, or emptied meanwhile.
 */
static void rtw_rx_defrag_reclaim(_adapter *adapter, int trusted)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct sta_priv *pstapriv;
	struct sta_priv *victim_stapriv = NULL;
	struct sta_info *psta, *victim = NULL;
	_adapter *iface, *victim_iface = NULL;
	_queue *pdefrag_q;
	_irqL irqL, irqL2;
	u32 ms, victim_ms = 0;
	int i, n;

	for (i = 0; i < dvobj->iface_nums; i++) {
		iface = dvobj->padapters[i];
		pstapriv = &iface->stapriv;
		_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
		for (n = 0; n < NUM_STA; n++) {
			psta = rtw_get_stainfo_by_offset(pstapriv, n);
			pdefrag_q = &psta->sta_recvpriv.defrag_q;
			_enter_critical_bh(&pdefrag_q->lock, &irqL2);
			if (_rtw_queue_empty(pdefrag_q) == _FALSE) {
				ms = rtw_get_passing_time_ms(psta->sta_recvpriv.defrag_start);
				if (rtw_rx_defrag_expired(ms))
					recvframe_defrag_q_drop(iface, pdefrag_q);
				else if (rtw_rx_defrag_victim(recvframe_defrag_q_trusted(pdefrag_q), ms, victim != NULL, victim_ms)) {
					victim = psta;
					victim_ms = ms;
					victim_iface = iface;
					victim_stapriv = pstapriv;
				}
			}
			_exit_critical_bh(&pdefrag_q->lock, &irqL2);
		}
		_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	}

	if (rtw_rx_defrag_room(ATOMIC_READ(rtw_rx_defrag_parked(adapter)), RTW_RX_DEFRAG_SHARE(NR_RECVFRAME), trusted, victim != NULL) != RTW_RX_DEFRAG_EVICT)
		return;

	pstapriv = victim_stapriv;
	pdefrag_q = &victim->sta_recvpriv.defrag_q;
	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	_enter_critical_bh(&pdefrag_q->lock, &irqL2);
	if (!recvframe_defrag_q_trusted(pdefrag_q))
		recvframe_defrag_q_drop(victim_iface, pdefrag_q);
	_exit_critical_bh(&pdefrag_q->lock, &irqL2);
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
}

/*
 * Data path only. Consumes precv_frame: returns it, or the reassembled
 * MSDU, for the caller to deliver; or NULL once the frame is queued on the
 * station's defrag queue or freed. The caller must not free it after NULL.
 */
union recv_frame *recvframe_chk_defrag(PADAPTER padapter, union recv_frame *precv_frame)
{
	u8	ismfrag;
	u8	fragnum;
	u8	*psta_addr;
	struct recv_frame_hdr *pfhdr;
	struct sta_info *psta;
	struct sta_priv *pstapriv;
	_irqL irqL;
	union recv_frame *prtnframe = NULL;
	_queue *pfree_recv_queue, *pdefrag_q = NULL;
	u32 session = 0;


	pstapriv = &padapter->stapriv;

	pfhdr = &precv_frame->u.hdr;

	pfree_recv_queue = &padapter->recvpriv.free_recv_queue;

	/* need to define struct of wlan header frame ctrl */
	ismfrag = pfhdr->attrib.mfrag;
	fragnum = pfhdr->attrib.frag_num;

	/* not a fragment: no defrag queue to look up */
	if ((ismfrag == 0) && (fragnum == 0)) {
		prtnframe = precv_frame;
		goto chk_mic;
	}

	/*
	 * A frame to a group address is never fragmented. One that claims to
	 * be a fragment would otherwise wait here to be joined with whatever
	 * comes next from the same transmitter.
	 */
	if (IS_MCAST(pfhdr->attrib.ra)) {
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_DEFRAG);
		rtw_free_recvframe(precv_frame, pfree_recv_queue);
		return NULL;
	}

	psta_addr = pfhdr->attrib.ta;
	psta = rtw_get_stainfo_session(pstapriv, psta_addr, &session);
	if (psta == NULL) {
		/* no station, no defrag queue: the station left after the fragment was validated */
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_ASSOC_END);
		rtw_free_recvframe(precv_frame, pfree_recv_queue);
		return NULL;
	}
	pdefrag_q = &psta->sta_recvpriv.defrag_q;

	/*
	 * A fragment that is to wait for the rest of its MSDU needs room on the
	 * defrag queues. At their share room is made first, ahead of this
	 * queue's lock (rtw_rx_defrag_reclaim()), and the share looked at again
	 * under it, below. The last fragment of an MSDU is joined in the same
	 * hold of the lock and needs none.
	 */
	if (ismfrag == 1 && defrag_parked_full(padapter))
		rtw_rx_defrag_reclaim(padapter, pfhdr->trust == RTW_RX_TRUSTED);

	_enter_critical_bh(&pdefrag_q->lock, &irqL);

	/*
	 * The association the fragment was looked up in may be over by now:
	 * the station left (rtw_free_stainfo()), its entry was handed out
	 * again, it associated again in place (rtw_sta_session_restart()), or
	 * a join zeroed its pairwise key (rtw_sta_pairwise_key_forget()). Each
	 * moves the session number first and empties this queue under its
	 * lock after that, so a fragment queued once the number has moved
	 * would stay behind on a free entry, or be joined with fragments of
	 * another association. Under the lock, "same session" means the
	 * emptying has not been here yet.
	 */
	if (!rtw_sta_session_same(READ_ONCE(psta->session), session)) {
		_exit_critical_bh(&pdefrag_q->lock, &irqL);
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_ASSOC_END);
		rtw_free_recvframe(precv_frame, pfree_recv_queue);
		return NULL;
	}

	/*
	 * What waits here past its time limit goes first, counted once as lost
	 * in reassembly: the two refusals below keep an MSDU that can still be
	 * completed, and this one cannot.
	 */
	recvframe_defrag_q_expire(padapter, pdefrag_q, psta->sta_recvpriv.defrag_start);

	/*
	 * Not a fragment of the peer (rtw_rx_frag_joins()), and an MSDU of the
	 * peer is being reassembled: refused for what it is, and the MSDU's
	 * fragments wait on. Below it would end that MSDU, as a first fragment
	 * or as one that does not continue it.
	 */
	if (!rtw_rx_frag_joins(pfhdr->trust, recvframe_defrag_q_trusted(pdefrag_q))) {
		_exit_critical_bh(&pdefrag_q->lock, &irqL);
		rtw_rx_drop(&padapter->recvpriv, pfhdr->trust == RTW_RX_STALE ? RTW_RX_DROP_REPLAY : RTW_RX_DROP_PLAINTEXT);
		rtw_free_recvframe(precv_frame, pfree_recv_queue);
		return NULL;
	}

	/*
	 * A copy of a fragment of the peer's MSDU (recvframe_defrag_copy()):
	 * a replay, and the MSDU's fragments wait on. Below it would end that
	 * MSDU like a fragment that is not the peer's.
	 */
	if (recvframe_defrag_copy(pdefrag_q, pfhdr, fragnum, psta->sta_recvpriv.defrag_start)) {
		_exit_critical_bh(&pdefrag_q->lock, &irqL);
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_REPLAY);
		rtw_free_recvframe(precv_frame, pfree_recv_queue);
		return NULL;
	}

	if (fragnum == 0) {
		/* a first fragment abandons any unfinished MSDU */
		recvframe_defrag_q_drop(padapter, pdefrag_q);
		psta->sta_recvpriv.defrag_start = rtw_get_current_time();
		psta->sta_recvpriv.defrag_session = session;
	} else if (psta->sta_recvpriv.defrag_session != session) {
		/*
		 * The fragment is in the station's present session and the MSDU
		 * that waits here began in another: between the session's move
		 * and the emptying of this queue the fragments of the association
		 * that ended still wait. They go now, counted once as the emptying
		 * would have, and the fragment, which continues nothing of its
		 * own session, is freed uncounted.
		 */
		recvframe_defrag_q_drop(padapter, pdefrag_q);
		_exit_critical_bh(&pdefrag_q->lock, &irqL);
		rtw_free_recvframe(precv_frame, pfree_recv_queue);
		return NULL;
	} else if (!recvframe_defrag_continues(pdefrag_q, pfhdr, psta->sta_recvpriv.defrag_start)) {
		/*
		 * Not the next fragment of the queued MSDU: drop both. A fragment
		 * with nothing queued is freed uncounted; its MSDU was either never
		 * started here or already counted when its queue was dropped.
		 */
		recvframe_defrag_q_drop(padapter, pdefrag_q);
		_exit_critical_bh(&pdefrag_q->lock, &irqL);
		rtw_free_recvframe(precv_frame, pfree_recv_queue);
		return NULL;
	}

	/*
	 * No room for a fragment that is to wait: it is refused, and with it its
	 * MSDU, counted once, together with what of it waits here.
	 */
	if (ismfrag == 1 && defrag_parked_full(padapter)) {
		if (_rtw_queue_empty(pdefrag_q) == _TRUE)
			rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_DEFRAG);
		else
			recvframe_defrag_q_drop(padapter, pdefrag_q);
		_exit_critical_bh(&pdefrag_q->lock, &irqL);
		rtw_free_recvframe(precv_frame, pfree_recv_queue);
		return NULL;
	}

	defrag_q_park(padapter, pdefrag_q, precv_frame);

	/* not the last fragment: it stays queued */
	if (ismfrag == 1) {
		_exit_critical_bh(&pdefrag_q->lock, &irqL);
		return NULL;
	}

	/* the last fragment: reassemble the MSDU */
	prtnframe = recvframe_defrag(padapter, pdefrag_q);
	_exit_critical_bh(&pdefrag_q->lock, &irqL);

chk_mic:
	if ((prtnframe != NULL) && (prtnframe->u.hdr.attrib.privacy)) {
		/* after defrag we must check tkip mic code: what it refuses, it has counted */
		if (recvframe_chkmic(padapter,  prtnframe) == _FAIL) {
			rtw_free_recvframe(prtnframe, pfree_recv_queue);
			prtnframe = NULL;
		}
	}


	return prtnframe;

}

/*
 * Whether a key should have protected a data frame that came unprotected
 * (rtw_rx_key_expected()), asked by the frame's trust (rtw_rx_frame_trust())
 * and by the delivery gate (rtw_rx_gate()) alike: the link has a cipher for
 * the frame's kind (pairwise or group, by its receiver address), or this is
 * an AP's BSS with key management, or, on a protected BSS, a station's TDLS
 * peer sent it by the direct path, where an honest one sends only under the
 * key of a link that is set up: a peer still in setup holds no key yet, and
 * its frames come through the AP.
 */
static int rtw_rx_frame_key_expected(_adapter *adapter, union recv_frame *prframe)
{
	struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
	u8 cipher = _NO_PRIVACY_;
	int tdls_direct = 0;

	GET_ENCRY_ALGO((&adapter->securitypriv), prframe->u.hdr.psta, cipher, IS_MCAST(pattrib->ra));
#ifdef CONFIG_TDLS
	tdls_direct = rtw_tdls_rx_key_expected(adapter, prframe);
#endif
	return rtw_rx_key_expected(cipher != _NO_PRIVACY_ || tdls_direct, rtw_ap_bss_keyed(adapter));
}

/*
 * The gate every MSDU passes on its way to the stack, alone in a data frame
 * or as a subframe of an A-MSDU (rtw_rx_msdu_gate(): 802.1X port, protection
 * on a link with a key, EAPOL only for this station). ehdr is the MSDU's
 * Ethernet header; rframe the frame it came in, decrypted and reassembled.
 */
static int rtw_rx_gate(_adapter *adapter, union recv_frame *rframe, const u8 *ehdr)
{
	struct rx_pkt_attrib *pattrib = &rframe->u.hdr.attrib;
	struct security_priv *psecuritypriv = &adapter->securitypriv;
	struct sta_info *psta = rframe->u.hdr.psta;
	int port_open, key_set = 0;

	/* mesh has rules of its own for both (peering, group-addressed forwarding) */
	if (MLME_IS_MESH(adapter) || !psta)
		return _SUCCESS;

	port_open = !(RTW_STA_AUTH_ALGO(psecuritypriv, psta) == dot11AuthAlgrthm_8021X && psta->ieee8021x_blocked);

	/* not protected: is there a key that should have protected it? */
	if (!pattrib->encrypt) {
		key_set = rtw_rx_frame_key_expected(adapter, rframe);
	}

	/*
	 * An AP that stops has closed every port, and the settings read above
	 * no longer say so once the stop has cleared them. Read behind them:
	 * the stop sets its mark first, so a frame that found the settings
	 * cleared finds the mark.
	 */
	if (rtw_ap_stopping(adapter))
		port_open = 0;

	switch (rtw_rx_msdu_gate(ehdr, adapter_mac_addr(adapter), port_open, pattrib->encrypt != _NO_PRIVACY_, key_set)) {
	case RTW_RX_GATE_PASS:
		return _SUCCESS;
	case RTW_RX_GATE_EAPOL_DA:
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_EAPOL_DA);
		break;
	case RTW_RX_GATE_PORT:
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_PORT);
		break;
	case RTW_RX_GATE_PLAIN:
		rtw_rx_drop(&adapter->recvpriv, RTW_RX_DROP_PLAINTEXT);
		break;
	}
	return _FAIL;
}

static int rtw_recv_indicatepkt_check(union recv_frame *rframe, u8 *ehdr_pos, u32 pkt_len)
{
	_adapter *adapter = rframe->u.hdr.adapter;
	struct recv_priv *recvpriv = &adapter->recvpriv;
	struct ethhdr *ehdr = (struct ethhdr *)ehdr_pos;
#ifdef DBG_IP_R_MONITOR
	int i;
	struct rx_pkt_attrib *pattrib = &rframe->u.hdr.attrib;
	struct mlme_ext_priv *pmlmeext = &adapter->mlmeextpriv;
	struct mlme_priv	*pmlmepriv = &adapter->mlmepriv;
	struct wlan_network *cur_network = &(pmlmepriv->cur_network);
#endif/*DBG_IP_R_MONITOR*/
	int ret = _FAIL;

	if (rtw_rx_gate(adapter, rframe, ehdr_pos) != _SUCCESS) {
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" not allowed in\n", FUNC_ADPT_ARG(adapter));
		#endif
		goto exit;
	}

#ifdef CONFIG_WAPI_SUPPORT
	if (rtw_wapi_check_for_drop(adapter, rframe, ehdr_pos)) {
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" rtw_wapi_check_for_drop\n"
			, FUNC_ADPT_ARG(adapter));
		#endif
		goto exit;
	}
#endif

	if (rframe->u.hdr.psta)
		rtw_st_ctl_rx(rframe->u.hdr.psta, ehdr_pos, pkt_len);

	if (ntohs(ehdr->h_proto) == 0x888e && pkt_len >= ETH_HLEN)
		parsing_eapol_packet(adapter, ehdr_pos + ETH_HLEN, pkt_len - ETH_HLEN, rframe->u.hdr.psta, 0);
#ifdef DBG_ARP_DUMP
	else if (ntohs(ehdr->h_proto) == ETH_P_ARP)
		dump_arp_pkt(RTW_DBGDUMP, ehdr->h_dest, ehdr->h_source, ehdr_pos + ETH_HLEN, 0);
#endif

	if (recvpriv->sink_udpport > 0)
		rtw_sink_rtp_seq_dbg(adapter, ehdr_pos);

#ifdef DBG_UDP_PKT_LOSE_11AC
	#define PAYLOAD_LEN_LOC_OF_IP_HDR 0x10 /*ethernet payload length location of ip header (DA + SA+eth_type+(version&hdr_len)) */

	if (ntohs(ehdr->h_proto) == ETH_P_ARP) {
		/* ARP Payload length will be 42bytes or 42+18(tailer)=60bytes*/
		if (pkt_len != 42 && pkt_len != 60)
			RTW_INFO("Error !!%s,ARP Payload length %u not correct\n" , __func__ , pkt_len);
	} else if (ntohs(ehdr->h_proto) == ETH_P_IP) {
		if (be16_to_cpu(*((u16 *)(ehdr_pos + PAYLOAD_LEN_LOC_OF_IP_HDR))) != (pkt_len) - ETH_HLEN) {
			RTW_INFO("Error !!%s,Payload length not correct\n" , __func__);
			RTW_INFO("%s, IP header describe Total length=%u\n" , __func__ , be16_to_cpu(*((u16 *)(ehdr_pos + PAYLOAD_LEN_LOC_OF_IP_HDR))));
			RTW_INFO("%s, Pkt real length=%u\n" , __func__ , (pkt_len) - ETH_HLEN);
		}
	}
#endif

#ifdef DBG_IP_R_MONITOR
	#define LEN_ARP_OP_HDR 7 /*ARP OERATION */
	if (ntohs(ehdr->h_proto) == ETH_P_ARP) {

		if(check_fwstate(pmlmepriv, WIFI_ASOC_STATE) == _TRUE){
			if(ehdr_pos[ETHERNET_HEADER_SIZE+LEN_ARP_OP_HDR] == 2) {

				RTW_INFO("%s,[DBG_ARP] Rx ARP RSP Packet;SeqNum = %d !\n",
					__FUNCTION__, pattrib->seq_num);

				dump_arp_pkt(RTW_DBGDUMP, ehdr->h_dest, ehdr->h_source, ehdr_pos + ETH_HLEN, 0);

			}
		}
	}
#endif/*DBG_IP_R_MONITOR*/

#ifdef CONFIG_AUTO_AP_MODE
	if (ntohs(ehdr->h_proto) == 0x8899)
		rtw_auto_ap_rx_msg_dump(adapter, rframe, ehdr_pos);
#endif

	ret = _SUCCESS;

exit:
	return ret;
}

#ifdef CONFIG_RTW_MESH
static void recv_free_fwd_resource(_adapter *adapter, struct xmit_frame *fwd_frame, _list *b2u_list)
{
	struct xmit_priv *xmitpriv = &adapter->xmitpriv;

	if (fwd_frame)
		rtw_free_xmitframe(xmitpriv, fwd_frame);

#if CONFIG_RTW_MESH_DATA_BMC_TO_UC
	if (!rtw_is_list_empty(b2u_list)) {
		struct xmit_frame *b2uframe;
		_list *list;

		list = get_next(b2u_list);
		while (rtw_end_of_queue_search(b2u_list, list) == _FALSE) {
			b2uframe = LIST_CONTAINOR(list, struct xmit_frame, list);
			list = get_next(list);
			rtw_list_delete(&b2uframe->list);
			rtw_free_xmitframe(xmitpriv, b2uframe);
		}
	}
#endif
}

static void recv_fwd_pkt_hdl(_adapter *adapter, _pkt *pkt
	, u8 act, struct xmit_frame *fwd_frame, _list *b2u_list)
{
	struct xmit_priv *xmitpriv = &adapter->xmitpriv;
	_pkt *fwd_pkt = pkt;

	if (act & RTW_RX_MSDU_ACT_INDICATE) {
		fwd_pkt = rtw_os_pkt_copy(pkt);
		if (!fwd_pkt) {
			#ifdef DBG_TX_DROP_FRAME
			RTW_INFO("DBG_TX_DROP_FRAME %s rtw_os_pkt_copy fail\n", __func__);
			#endif
			recv_free_fwd_resource(adapter, fwd_frame, b2u_list);
			goto exit;
		}
	}

#if CONFIG_RTW_MESH_DATA_BMC_TO_UC
	if (!rtw_is_list_empty(b2u_list)) {
		_list *list = get_next(b2u_list);
		struct xmit_frame *b2uframe;

		while (rtw_end_of_queue_search(b2u_list, list) == _FALSE) {
			b2uframe = LIST_CONTAINOR(list, struct xmit_frame, list);
			list = get_next(list);
			rtw_list_delete(&b2uframe->list);

			if (!fwd_frame && rtw_is_list_empty(b2u_list)) /* the last fwd_pkt */
				b2uframe->pkt = fwd_pkt;
			else
				b2uframe->pkt = rtw_os_pkt_copy(fwd_pkt);
			if (!b2uframe->pkt) {
				rtw_free_xmitframe(xmitpriv, b2uframe);
				continue;
			}

			rtw_xmit_posthandle(adapter, b2uframe, b2uframe->pkt);
		}
	}
#endif

	if (fwd_frame) {
		fwd_frame->pkt = fwd_pkt;
		if (rtw_xmit_posthandle(adapter, fwd_frame, fwd_pkt) < 0) {
			#ifdef DBG_TX_DROP_FRAME
			RTW_INFO("DBG_TX_DROP_FRAME %s rtw_xmit_posthandle fail\n", __func__);
			#endif
			xmitpriv->tx_drop++;
		}
	}

exit:
	return;
}
#endif /* CONFIG_RTW_MESH */

/*
 * Split an A-MSDU into its MSDUs and hand them to the stack. Consumes the
 * frame and returns _SUCCESS, or returns _FAIL for an A-MSDU that is
 * refused as a whole (counted; the caller frees the frame).
 *
 * That a frame is an A-MSDU is one bit of its QoS field, and that bit is
 * not covered by the integrity check (this driver does not negotiate the
 * protection that would cover it). Whoever can replay a frame can set it.
 * So, as in mac80211:
 *  - no A-MSDU to a group address, and none under WEP or TKIP, which
 *    cannot be used on the HT links A-MSDUs exist on;
 *  - the subframes are walked by rtw_rx_amsdu_next() alone, and all of
 *    them before any is delivered: a chain that does not add up, or a
 *    subframe addressed to an LLC/SNAP header (an ordinary frame read as
 *    an A-MSDU), drops the whole A-MSDU;
 *  - a subframe is taken only if it is addressed as the A-MSDU allows
 *    (rtw_rx_subframe_addr_ok()), and every one passes the same gate as an
 *    MSDU that came alone (rtw_recv_indicatepkt_check()).
 */
int amsdu_to_msdu(_adapter *padapter, union recv_frame *prframe)
{
	struct rx_pkt_attrib *rattrib = &prframe->u.hdr.attrib;
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct rtw_rx_amsdu walk;
	struct rtw_rx_subframe sf;
	enum rtw_rx_amsdu_res res;
	const u8 *check_da = rattrib->dst, *check_sa = rattrib->src;
	u8	nr_subframes, i;
	_pkt *sub_pkt, *subframes[MAX_SUBFRAME_COUNT];
	struct recv_priv *precvpriv = &padapter->recvpriv;
	_queue *pfree_recv_queue = &(precvpriv->free_recv_queue);
	const u8 *da, *sa;
	int act;
#ifdef CONFIG_RTW_MESH /* TODO: move AP mode forward & b2u logic here */
	struct xmit_frame *fwd_frame;
	_list b2u_list;
#endif
	u8 mctrl_len = 0;

	if (IS_MCAST(rattrib->ra) || rattrib->encrypt == _WEP40_ || rattrib->encrypt == _WEP104_
		|| rattrib->encrypt == _TKIP_)
		goto refuse;

	recvframe_pull(prframe, rattrib->hdrlen);

	if (rattrib->iv_len > 0)
		recvframe_pull(prframe, rattrib->iv_len);

	/* the ICV or MIC behind the last subframe is not part of the A-MSDU */
	if (rattrib->encrypt)
		recvframe_pull_tail(prframe, rattrib->icv_len);

	/* all of it first: nothing of an A-MSDU that is not one is looked at any closer */
	rtw_rx_amsdu_start(&walk, prframe->u.hdr.rx_data, prframe->u.hdr.len);
	while ((res = rtw_rx_amsdu_next(&walk, &sf)) == RTW_RX_AMSDU_OK)
		;
	if (res != RTW_RX_AMSDU_END)
		goto refuse;

	/* whom its subframes may be for, and from */
	if (MLME_IS_MESH(padapter)) {
		check_da = NULL;	/* the mesh control field decides, below */
		check_sa = NULL;
	} else if (check_fwstate(pmlmepriv, WIFI_AP_STATE) == _TRUE) {
		check_da = NULL;	/* an AP forwards */
	} else if (check_fwstate(pmlmepriv, WIFI_STATION_STATE) == _TRUE) {
#ifdef CONFIG_TDLS
		if (!prframe->u.hdr.psta || !(prframe->u.hdr.psta->tdls_sta_state & TDLS_LINKED_STATE))
#endif
			check_sa = NULL;	/* the AP relays for everyone behind it */
	}

	rtw_rx_amsdu_start(&walk, prframe->u.hdr.rx_data, prframe->u.hdr.len);
	nr_subframes = 0;
	while (rtw_rx_amsdu_next(&walk, &sf) == RTW_RX_AMSDU_OK) {
		/* as for an MSDU that comes alone: room for an LLC/SNAP header and an EtherType */
		if (sf.len < SNAP_SIZE + 2) {
			rtw_rx_drop(precvpriv, RTW_RX_DROP_DATA_SHORT);
			continue;
		}

		/* not for this station, as far as its A-MSDU is concerned */
		if (!rtw_rx_subframe_addr_ok(&sf, check_da, check_sa))
			continue;

		act = RTW_RX_MSDU_ACT_INDICATE;

		#ifdef CONFIG_RTW_MESH
		fwd_frame = NULL;

		if (MLME_IS_MESH(padapter)) {
			u8 *mda = (u8 *)sf.da, *msa = (u8 *)sf.sa;
			struct rtw_ieee80211s_hdr *mctrl = (struct rtw_ieee80211s_hdr *)sf.data;
			int v_ret;

			v_ret = rtw_mesh_rx_data_validate_mctrl(padapter, prframe
				, mctrl, mda, msa, &mctrl_len, &da, &sa);
			if (v_ret != _SUCCESS || mctrl_len > sf.len)
				continue;

			act = rtw_mesh_rx_msdu_act_check(prframe
				, mda, msa, da, sa, mctrl, &fwd_frame, &b2u_list);
		} else
		#endif
		{
			da = sf.da;
			sa = sf.sa;
		}

		#ifdef CONFIG_RTW_MESH
		if (!act)
			continue;
		#endif

		rtw_led_rx_control(padapter, da);

		sub_pkt = rtw_os_alloc_msdu_pkt(prframe, da, sa
			, (u8 *)sf.data + mctrl_len, sf.len - mctrl_len);
		if (sub_pkt == NULL) {
			if (act & RTW_RX_MSDU_ACT_INDICATE) {
				#ifdef DBG_RX_DROP_FRAME
				RTW_INFO("DBG_RX_DROP_FRAME %s rtw_os_alloc_msdu_pkt fail\n", __func__);
				#endif
			}
			#ifdef CONFIG_RTW_MESH
			if (act & RTW_RX_MSDU_ACT_FORWARD) {
				#ifdef DBG_TX_DROP_FRAME
				RTW_INFO("DBG_TX_DROP_FRAME %s rtw_os_alloc_msdu_pkt fail\n", __func__);
				#endif
				recv_free_fwd_resource(padapter, fwd_frame, &b2u_list);
			}
			#endif
			/* no skb for this subframe: it is lost and counted, the ones behind it go on */
			rtw_rx_drop(precvpriv, RTW_RX_DROP_NO_SKB);
			continue;
		}

		#ifdef CONFIG_RTW_MESH
		if (act & RTW_RX_MSDU_ACT_FORWARD) {
			recv_fwd_pkt_hdl(padapter, sub_pkt, act, fwd_frame, &b2u_list);
			if (!(act & RTW_RX_MSDU_ACT_INDICATE))
				continue;
		}
		#endif

		if (rtw_recv_indicatepkt_check(prframe, rtw_os_pkt_data(sub_pkt), rtw_os_pkt_len(sub_pkt)) != _SUCCESS) {
			rtw_os_pkt_free(sub_pkt);
			continue;
		}

		subframes[nr_subframes++] = sub_pkt;
		if (nr_subframes == MAX_SUBFRAME_COUNT) {
			/* an A-MSDU may hold more subframes than this array: hand these on and go on */
			for (i = 0; i < nr_subframes; i++)
				rtw_os_recv_indicate_pkt(padapter, subframes[i], prframe);
			nr_subframes = 0;
		}
	}

	/* Indicat the packets to upper layer */
	for (i = 0; i < nr_subframes; i++)
		rtw_os_recv_indicate_pkt(padapter, subframes[i], prframe);

	prframe->u.hdr.len = 0;
	rtw_free_recvframe(prframe, pfree_recv_queue);/* free this recv_frame */

	return _SUCCESS;

refuse:
	rtw_rx_drop(precvpriv, RTW_RX_DROP_AMSDU);
	return _FAIL;
}

/*
 * Every data frame that reaches the stack goes through here, straight from
 * the RX path or when the reorder buffer releases it: frames of one TID pass
 * in the order their transmitter numbered them.
 */
static int recv_process_mpdu(_adapter *padapter, union recv_frame *prframe)
{
	_queue *pfree_recv_queue = &padapter->recvpriv.free_recv_queue;
	struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
	int ret;

	if (rtw_rx_replay_check(padapter, prframe) != _SUCCESS) {
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" replay from "MAC_FMT"\n"
			, FUNC_ADPT_ARG(padapter), MAC_ARG(pattrib->ta));
		#endif
		rtw_free_recvframe(prframe, pfree_recv_queue);
		return _FAIL;
	}

	if (pattrib->amsdu) {
		ret = amsdu_to_msdu(padapter, prframe);
		if (ret != _SUCCESS) {
			#ifdef DBG_RX_DROP_FRAME
			RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" amsdu_to_msdu fail\n"
				, FUNC_ADPT_ARG(padapter));
			#endif
			rtw_free_recvframe(prframe, pfree_recv_queue);
			goto exit;
		}
	} else {
		int act = RTW_RX_MSDU_ACT_INDICATE;

		#ifdef CONFIG_RTW_MESH /* TODO: move AP mode forward & b2u logic here */
		struct xmit_frame *fwd_frame = NULL;
		_list b2u_list;

		if (MLME_IS_MESH(padapter) && pattrib->mesh_ctrl_present) {
			act = rtw_mesh_rx_msdu_act_check(prframe
				, pattrib->mda, pattrib->msa
				, pattrib->dst, pattrib->src
				, (struct rtw_ieee80211s_hdr *)(get_recvframe_data(prframe) + pattrib->hdrlen + pattrib->iv_len)
				, &fwd_frame, &b2u_list);
		}
		#endif

		#ifdef CONFIG_RTW_MESH
		if (!act) {
			rtw_free_recvframe(prframe, pfree_recv_queue);
			ret = _FAIL;
			goto exit;
		}
		#endif

		rtw_led_rx_control(padapter, pattrib->dst);

		ret = wlanhdr_to_ethhdr(prframe);
		if (ret != _SUCCESS) {
			if (act & RTW_RX_MSDU_ACT_INDICATE) {
				#ifdef DBG_RX_DROP_FRAME
				RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" wlanhdr_to_ethhdr: drop pkt\n"
					, FUNC_ADPT_ARG(padapter));
				#endif
			}
			#ifdef CONFIG_RTW_MESH
			if (act & RTW_RX_MSDU_ACT_FORWARD) {
				#ifdef DBG_TX_DROP_FRAME
				RTW_INFO("DBG_TX_DROP_FRAME %s wlanhdr_to_ethhdr fail\n", __func__);
				#endif
				recv_free_fwd_resource(padapter, fwd_frame, &b2u_list);
			}
			#endif
			rtw_free_recvframe(prframe, pfree_recv_queue);
			goto exit;
		}

		#ifdef CONFIG_RTW_MESH
		if (act & RTW_RX_MSDU_ACT_FORWARD) {
			recv_fwd_pkt_hdl(padapter, prframe->u.hdr.pkt, act, fwd_frame, &b2u_list);
			if (!(act & RTW_RX_MSDU_ACT_INDICATE)) {
				prframe->u.hdr.pkt = NULL;
				rtw_free_recvframe(prframe, pfree_recv_queue);
				goto exit;
			}
		}
		#endif

		if (!RTW_CANNOT_RUN(padapter)) {
			ret = rtw_recv_indicatepkt_check(prframe
				, get_recvframe_data(prframe), get_recvframe_len(prframe));
			if (ret != _SUCCESS) {
				rtw_free_recvframe(prframe, pfree_recv_queue);
				goto exit;
			}

			/* indicate this recv_frame */
			ret = rtw_recv_indicatepkt(padapter, prframe);
			if (ret != _SUCCESS) {
				#ifdef DBG_RX_DROP_FRAME
				RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" rtw_recv_indicatepkt fail!\n"
					, FUNC_ADPT_ARG(padapter));
				#endif
				goto exit;
			}
		} else {
			#ifdef DBG_RX_DROP_FRAME
			RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" DS:%u SR:%u\n"
				, FUNC_ADPT_ARG(padapter)
				, rtw_is_drv_stopped(padapter)
				, rtw_is_surprise_removed(padapter));
			#endif
			ret = _SUCCESS; /* don't count as packet drop */
			rtw_free_recvframe(prframe, pfree_recv_queue);
		}
	}

exit:
	return ret;
}

/*
 * Whether the packet number of a frame is already behind on its TID: the
 * test rtw_rx_replay_check() makes when the frame is delivered, made when it
 * arrives at the reorder window (rtw_rx_win_frame() says why). Under the
 * TID's queue lock, as every delivery of a session's frames is.
 */
static int rtw_rx_frame_stale(const union recv_frame *prframe)
{
	const struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
	const struct rtw_rx_key *key = prframe->u.hdr.rx_key;

	return key && !rtw_rx_pn_fresh(&key->pn, rtw_rx_pn_slot(pattrib->qos, pattrib->priority), pattrib->pn);
}

#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
/*
 * What the packet number of a frame says at its TID's window
 * (rtw_rx_pn_judge() says how): no key, stale, a copy of a frame that waits
 * in the queue (rtw_rx_copy_verdict() says how that is told), or neither,
 * and then whether its numbers come before those of every frame of its key
 * that waits, or whether it is the number the key expects next. When the frame that waits is the copy, it is dropped from the
 * queue here, counted as a replay, and the frame goes on. Under the queue
 * lock, before the window is asked.
 */
static enum rtw_rx_pn_verdict rtw_rx_frame_pn(_adapter *padapter, struct recv_reorder_ctrl *preorder_ctrl, const union recv_frame *prframe)
{
	const struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
	const struct rtw_rx_key *key = prframe->u.hdr.rx_key;
	_list *phead = get_list_head(&preorder_ctrl->pending_recvframe_queue), *plist;
	union recv_frame *twin = NULL;
	struct rtw_rx_copy_walk w;
	enum rtw_rx_copy copy = RTW_RX_COPY_NONE;

	if (!key)
		return RTW_RX_PN_NONE;
	if (rtw_rx_frame_stale(prframe))
		return RTW_RX_PN_BAD;

	rtw_rx_copy_begin(&w, pattrib->seq_num, pattrib->pn, pattrib->pn + pattrib->pn_span);
	for (plist = get_next(phead); plist != phead; plist = get_next(plist)) {
		union recv_frame *q = LIST_CONTAINOR(plist, union recv_frame, u);
		const struct rx_pkt_attrib *qa = &q->u.hdr.attrib;

		if (rtw_rx_copy_scan(&w, qa->seq_num, q->u.hdr.rx_key == key, qa->pn, qa->pn + qa->pn_span))
			twin = q;
	}
	if (twin) {
		for (plist = get_next(phead); plist != phead; plist = get_next(plist)) {
			const union recv_frame *q = LIST_CONTAINOR(plist, union recv_frame, u);
			const struct rx_pkt_attrib *qa = &q->u.hdr.attrib;

			rtw_rx_copy_place(&w, qa->seq_num, q->u.hdr.rx_key == key, qa->pn, qa->pn + qa->pn_span);
		}
		copy = rtw_rx_copy_verdict(&w);
	}
	if (copy == RTW_RX_COPY_EVICT) {
		/* the twin is the copy: out of the queue and freed, under the lock that guards the queue */
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_REPLAY);
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" copy evicted from the reorder queue, seq_num:%d\n"
			, FUNC_ADPT_ARG(padapter), twin->u.hdr.attrib.seq_num);
		#endif
		rtw_free_recvframe(twin, &padapter->recvpriv.free_recv_queue);
	}
	return rtw_rx_pn_judge(&w, copy, key->pn.next[rtw_rx_pn_slot(pattrib->qos, pattrib->priority)]);
}

/* the frame at its TID's window: the rule is rtw_rx_win_frame(), the window's start moves nowhere else on arrival */
static enum rtw_rx_win_act check_indicate_seq(struct recv_reorder_ctrl *preorder_ctrl, enum rtw_rx_pn_verdict pnv, u16 seq_num)
{
	PADAPTER padapter = preorder_ctrl->padapter;
	struct recv_priv  *precvpriv = &padapter->recvpriv;
	enum rtw_rx_win_act act;

	act = rtw_rx_win_frame(&preorder_ctrl->indicate_seq, &preorder_ctrl->started, preorder_ctrl->wsize_b, pnv, seq_num);
	if (act == RTW_RX_WIN_IN || act == RTW_RX_WIN_SHIFT)
		preorder_ctrl->bar_reach = rtw_rx_bar_reach(preorder_ctrl->indicate_seq, preorder_ctrl->bar_reach, seq_num);
	if (act == RTW_RX_WIN_SHIFT)
		precvpriv->dbg_rx_ampdu_window_shift_cnt++;
	#ifdef DBG_RX_SEQ
	RTW_INFO("DBG_RX_SEQ "FUNC_ADPT_FMT" tid:%u act:%d indicate_seq:%d, seq_num:%d\n"
		, FUNC_ADPT_ARG(padapter), preorder_ctrl->tid, act, preorder_ctrl->indicate_seq, seq_num);
	#endif

	return act;
}

static int enqueue_reorder_recvframe(struct recv_reorder_ctrl *preorder_ctrl, union recv_frame *prframe)
{
	struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
	_queue *ppending_recvframe_queue = &preorder_ctrl->pending_recvframe_queue;
	_list	*phead, *plist;
	union recv_frame *pnextrframe;
	struct rx_pkt_attrib *pnextattrib;

	/* DbgPrint("+enqueue_reorder_recvframe()\n"); */

	/* _enter_critical_ex(&ppending_recvframe_queue->lock, &irql); */
	/* _rtw_spinlock_ex(&ppending_recvframe_queue->lock); */


	phead = get_list_head(ppending_recvframe_queue);
	plist = get_next(phead);

	while (rtw_end_of_queue_search(phead, plist) == _FALSE) {
		pnextrframe = LIST_CONTAINOR(plist, union recv_frame, u);
		pnextattrib = &pnextrframe->u.hdr.attrib;

		if (SN_LESS(pnextattrib->seq_num, pattrib->seq_num))
			plist = get_next(plist);
		else if (SN_EQUAL(pnextattrib->seq_num, pattrib->seq_num)) {
			/* Duplicate entry is found!! Do not insert current entry. */

			/* _exit_critical_ex(&ppending_recvframe_queue->lock, &irql); */

			return _FALSE;
		} else
			break;

		/* DbgPrint("enqueue_reorder_recvframe():while\n"); */

	}


	/* _enter_critical_ex(&ppending_recvframe_queue->lock, &irql); */
	/* _rtw_spinlock_ex(&ppending_recvframe_queue->lock); */

	rtw_list_delete(&(prframe->u.hdr.list));

	rtw_list_insert_tail(&(prframe->u.hdr.list), plist);
	prframe->u.hdr.reorder_since = rtw_get_current_time();

	/* _rtw_spinunlock_ex(&ppending_recvframe_queue->lock); */
	/* _exit_critical_ex(&ppending_recvframe_queue->lock, &irql); */


	return _TRUE;

}

/*
 * How long the frames of a TID's reorder queue (not empty) still wait for
 * the hole in front of them: the rule is rtw_rx_hole_wait_left(), the clock
 * runs from the arrival of the frame that has waited longest. Under the
 * queue lock.
 */
static systime rtw_rx_reorder_wait_left(struct recv_reorder_ctrl *preorder_ctrl)
{
	_list *phead = get_list_head(&preorder_ctrl->pending_recvframe_queue), *plist;
	systime now = rtw_get_current_time(), oldest = now;

	for (plist = get_next(phead); plist != phead; plist = get_next(plist)) {
		union recv_frame *prframe = LIST_CONTAINOR(plist, union recv_frame, u);

		if (now - prframe->u.hdr.reorder_since > now - oldest)
			oldest = prframe->u.hdr.reorder_since;
	}

	return rtw_rx_hole_wait_left(now, oldest, rtw_ms_to_systime(REORDER_WAIT_TIME));
}

/* have the timer ask again after that span; under the queue lock */
static void rtw_rx_reorder_arm(struct recv_reorder_ctrl *preorder_ctrl, systime left)
{
	preorder_ctrl->bReorderWaiting = _TRUE;
	_set_timer(&preorder_ctrl->reordering_ctrl_timer, rtw_systime_to_ms(left));
}

static void recv_indicatepkts_pkt_loss_cnt(_adapter *padapter, u64 prev_seq, u64 current_seq)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;

	/*
	 * The sequence numbers between the start of the window and the frame
	 * the window is moved to: frames that never arrived, or that were
	 * dropped on arrival and counted by their own reason. A frame behind
	 * the window (its start was moved past it, by a block ack request)
	 * skips nothing; without that test it would count as almost 4096.
	 */
	u32 gap = (u32)(current_seq - prev_seq) & 0xfff;

	if (gap >= 2048)
		gap = 0;

	precvpriv->dbg_rx_ampdu_loss_count += gap;
	rtw_rx_drop_n(precvpriv, RTW_RX_SKIP_SEQ_GAP, gap);
}

static int recv_indicatepkts_in_order(_adapter *padapter, struct recv_reorder_ctrl *preorder_ctrl, int bforced)
{
	/* _irqL irql; */
	_list	*phead, *plist;
	union recv_frame *prframe;
	struct rx_pkt_attrib *pattrib;
	/* u8 index = 0; */
	int bPktInBuf = _FALSE;
	struct recv_priv *precvpriv = &padapter->recvpriv;
	_queue *ppending_recvframe_queue = &preorder_ctrl->pending_recvframe_queue;

	DBG_COUNTER(padapter->rx_logs.core_rx_post_indicate_in_oder);

	/* DbgPrint("+recv_indicatepkts_in_order\n"); */

	/* _enter_critical_ex(&ppending_recvframe_queue->lock, &irql); */
	/* _rtw_spinlock_ex(&ppending_recvframe_queue->lock); */

	phead =	get_list_head(ppending_recvframe_queue);
	plist = get_next(phead);

#if 0
	/* Check if there is any other indication thread running. */
	if (pTS->RxIndicateState == RXTS_INDICATE_PROCESSING)
		return;
#endif

	/* Handling some condition for forced indicate case. */
	if (bforced == _TRUE) {
		precvpriv->dbg_rx_ampdu_forced_indicate_count++;
		if (rtw_is_list_empty(phead)) {
			/* _exit_critical_ex(&ppending_recvframe_queue->lock, &irql); */
			/* _rtw_spinunlock_ex(&ppending_recvframe_queue->lock); */
			return _TRUE;
		}

		prframe = LIST_CONTAINOR(plist, union recv_frame, u);
		pattrib = &prframe->u.hdr.attrib;

		#ifdef DBG_RX_SEQ
		RTW_INFO("DBG_RX_SEQ "FUNC_ADPT_FMT" tid:%u FORCE indicate_seq:%d, seq_num:%d\n"
			, FUNC_ADPT_ARG(padapter), preorder_ctrl->tid, preorder_ctrl->indicate_seq, pattrib->seq_num);
		#endif
		recv_indicatepkts_pkt_loss_cnt(padapter, preorder_ctrl->indicate_seq, pattrib->seq_num);
		preorder_ctrl->indicate_seq = pattrib->seq_num;
	}

	/* Prepare indication list and indication. */
	/* Check if there is any packet need indicate. */
	while (!rtw_is_list_empty(phead)) {

		prframe = LIST_CONTAINOR(plist, union recv_frame, u);
		pattrib = &prframe->u.hdr.attrib;

		if (!SN_LESS(preorder_ctrl->indicate_seq, pattrib->seq_num)) {

#if 0
			/* This protect buffer from overflow. */
			if (index >= REORDER_WIN_SIZE) {
				RT_ASSERT(FALSE, ("IndicateRxReorderList(): Buffer overflow!!\n"));
				bPktInBuf = TRUE;
				break;
			}
#endif

			plist = get_next(plist);
			rtw_list_delete(&(prframe->u.hdr.list));

			if (SN_EQUAL(preorder_ctrl->indicate_seq, pattrib->seq_num)) {
				preorder_ctrl->indicate_seq = (preorder_ctrl->indicate_seq + 1) & 0xFFF;
				#ifdef DBG_RX_SEQ
				RTW_INFO("DBG_RX_SEQ "FUNC_ADPT_FMT" tid:%u SN_EQUAL indicate_seq:%d, seq_num:%d\n"
					, FUNC_ADPT_ARG(padapter), preorder_ctrl->tid, preorder_ctrl->indicate_seq, pattrib->seq_num);
				#endif
			}

#if 0
			index++;
			if (index == 1) {
				/* Cancel previous pending timer. */
				/* PlatformCancelTimer(Adapter, &pTS->RxPktPendingTimer); */
				if (bforced != _TRUE) {
					/* RTW_INFO("_cancel_timer_ex(&preorder_ctrl->reordering_ctrl_timer);\n"); */
					_cancel_timer_ex(&preorder_ctrl->reordering_ctrl_timer);
				}
			}
#endif

			/* Set this as a lock to make sure that only one thread is indicating packet. */
			/* pTS->RxIndicateState = RXTS_INDICATE_PROCESSING; */

			/* Indicate packets */
			/* RT_ASSERT((index<=REORDER_WIN_SIZE), ("RxReorderIndicatePacket(): Rx Reorder buffer full!!\n")); */


			/* indicate this recv_frame */
			/* DbgPrint("recv_indicatepkts_in_order, indicate_seq=%d, seq_num=%d\n", precvpriv->indicate_seq, pattrib->seq_num); */
			if (recv_process_mpdu(padapter, prframe) != _SUCCESS)
				precvpriv->dbg_rx_drop_count++;

			/* Update local variables. */
			bPktInBuf = _FALSE;

		} else {
			bPktInBuf = _TRUE;
			break;
		}

		/* DbgPrint("recv_indicatepkts_in_order():while\n"); */

	}

	/* _rtw_spinunlock_ex(&ppending_recvframe_queue->lock); */
	/* _exit_critical_ex(&ppending_recvframe_queue->lock, &irql); */

#if 0
	/* Release the indication lock and set to new indication step. */
	if (bPktInBuf) {
		/*  Set new pending timer. */
		/* pTS->RxIndicateState = RXTS_INDICATE_REORDER; */
		/* PlatformSetTimer(Adapter, &pTS->RxPktPendingTimer, pHTInfo->RxReorderPendingTime); */

		_set_timer(&preorder_ctrl->reordering_ctrl_timer, REORDER_WAIT_TIME);
	} else {
		/* pTS->RxIndicateState = RXTS_INDICATE_IDLE; */
	}
#endif
	/* _exit_critical_ex(&ppending_recvframe_queue->lock, &irql); */

	/* return _TRUE; */
	return bPktInBuf;

}

static int recv_indicatepkt_reorder(_adapter *padapter, union recv_frame *prframe)
{
	_irqL irql;
	struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
	struct recv_reorder_ctrl *preorder_ctrl = prframe->u.hdr.preorder_ctrl;
	_queue *ppending_recvframe_queue = preorder_ctrl ? &preorder_ctrl->pending_recvframe_queue : NULL;
	struct recv_priv  *precvpriv = &padapter->recvpriv;
	enum rtw_rx_win_act act;

	/* acquire: a session that rtw_rx_reorder_stop() ended has delivered its queue */
	if (!pattrib->qos || !preorder_ctrl || smp_load_acquire(&preorder_ctrl->enable) == _FALSE)
		goto _success_exit;

	/*
	 * Not a frame of the session, whatever its address says: the link has
	 * a key and this frame was not protected with it. It gets no say in
	 * where the window stands and no place in the queue; it goes on as a
	 * frame of a TID without a session does, to the gate, which takes it
	 * only if it is the key handshake.
	 */
	if (!rtw_rx_in_session(prframe->u.hdr.trust))
		goto _success_exit;

	DBG_COUNTER(padapter->rx_logs.core_rx_post_indicate_reoder);

	/* the RX walk runs with bottom halves off: the lock needs no toggle of them */
	_enter_critical_bh_lazy(&ppending_recvframe_queue->lock, &irql);

	/* ended since the check above, outside the RX walk: the queue is delivered, go straight on */
	if (preorder_ctrl->enable == _FALSE) {
		_exit_critical_bh_lazy(&ppending_recvframe_queue->lock, &irql);
		goto _success_exit;
	}


	/* s2. check if winstart_b(indicate_seq) needs to been updated */
	act = check_indicate_seq(preorder_ctrl, rtw_rx_frame_pn(padapter, preorder_ctrl, prframe), pattrib->seq_num);
	if (act == RTW_RX_WIN_STALE) {
		/* a replay, or a copy of a frame that waits: it has not moved the window and takes no place in the queue */
		rtw_rx_drop(precvpriv, RTW_RX_DROP_REPLAY);
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" replay at the reorder window from "MAC_FMT"\n"
			, FUNC_ADPT_ARG(padapter), MAC_ARG(pattrib->ta));
		#endif
		goto _err_exit;
	}
	if (act == RTW_RX_WIN_BEFORE) {
		/* sent before the session: delivered as without one, and the window is left alone */
		_exit_critical_bh_lazy(&ppending_recvframe_queue->lock, &irql);
		goto _success_exit;
	}
	if (act == RTW_RX_WIN_LATE) {
		/*
		 * Behind the window, and its packet numbers come before those of
		 * every frame of its key that waits (enum rtw_rx_pn_verdict says why
		 * that loses nothing): delivered now, under the lock, as the
		 * in-order release delivers.
		 */
		if (recv_process_mpdu(padapter, prframe) != _SUCCESS)
			precvpriv->dbg_rx_drop_count++;
		_exit_critical_bh_lazy(&ppending_recvframe_queue->lock, &irql);
		return RTW_RX_HANDLED;
	}
	if (act == RTW_RX_WIN_OLD) {
		precvpriv->dbg_rx_ampdu_drop_count++;
		/* pHTInfo->RxReorderDropCounter++; */
		/* ReturnRFDList(Adapter, pRfd); */
		/* _exit_critical_ex(&ppending_recvframe_queue->lock, &irql); */
		/* return _FAIL; */

		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" check_indicate_seq fail\n"
			, FUNC_ADPT_ARG(padapter));
		#endif
#if 0
		rtw_recv_indicatepkt(padapter, prframe);

		_exit_critical_bh_lazy(&ppending_recvframe_queue->lock, &irql);

		goto _success_exit;
#else
		goto _err_exit;
#endif
	}


	/* s3. Insert all packet into Reorder Queue to maintain its ordering. */
	if (!enqueue_reorder_recvframe(preorder_ctrl, prframe)) {
		/* DbgPrint("recv_indicatepkt_reorder, enqueue_reorder_recvframe fail!\n"); */
		/* _exit_critical_ex(&ppending_recvframe_queue->lock, &irql); */
		/* return _FAIL; */
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" enqueue_reorder_recvframe fail\n"
			, FUNC_ADPT_ARG(padapter));
		#endif
		goto _err_exit;
	}


	/* s4. */
	/* Indication process. */
	/* After Packet dropping and Sliding Window shifting as above, we can now just indicate the packets */
	/* with the SeqNum smaller than latest WinStart and buffer other packets. */
	/*  */
	/* For Rx Reorder condition: */
	/* 1. All packets with SeqNum smaller than WinStart => Indicate */
	/* 2. All packets with SeqNum larger than or equal to WinStart => Buffer it. */
	/*  */

	/* recv_indicatepkts_in_order(padapter, preorder_ctrl, _TRUE); */
	if (recv_indicatepkts_in_order(padapter, preorder_ctrl, _FALSE) == _TRUE) {
		if (!preorder_ctrl->bReorderWaiting)
			rtw_rx_reorder_arm(preorder_ctrl, rtw_rx_reorder_wait_left(preorder_ctrl));
		_exit_critical_bh_lazy(&ppending_recvframe_queue->lock, &irql);
	} else {
		preorder_ctrl->bReorderWaiting = _FALSE;
		_exit_critical_bh_lazy(&ppending_recvframe_queue->lock, &irql);
		_cancel_timer_ex(&preorder_ctrl->reordering_ctrl_timer);
	}

	return RTW_RX_HANDLED;

_success_exit:

	return _SUCCESS;

_err_exit:

	_exit_critical_bh_lazy(&ppending_recvframe_queue->lock, &irql);

	return _FAIL;
}


void rtw_reordering_ctrl_timeout_handler(void *pcontext)
{
	_irqL irql;
	struct recv_reorder_ctrl *preorder_ctrl = (struct recv_reorder_ctrl *)pcontext;
	_adapter *padapter = NULL;
	_queue *ppending_recvframe_queue = NULL;
	systime left;


	if (preorder_ctrl == NULL)
		return;

	padapter = preorder_ctrl->padapter;
	if (RTW_CANNOT_RUN(padapter))
		return;

	ppending_recvframe_queue = &preorder_ctrl->pending_recvframe_queue;

	/* RTW_INFO("+rtw_reordering_ctrl_timeout_handler()=>\n"); */

	_enter_critical_bh(&ppending_recvframe_queue->lock, &irql);

	/*
	 * The session ended after this timer was armed: its queue has been
	 * delivered or dropped under this lock, and a forced indication of
	 * an empty queue would arm the timer again, for nothing or for the
	 * next session's frames.
	 */
	if (preorder_ctrl->enable == _FALSE) {
		_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);
		return;
	}

	preorder_ctrl->bReorderWaiting = _FALSE;

	/*
	 * Nothing waits: there is no hole to give up on. The timer can still
	 * fire here: armed by the session before this one and not canceled
	 * at the join (reordering was accepted again before it expired), or
	 * passed by a cancel that came while it was already running. A
	 * forced indication of an empty queue reports "frames wait", and the
	 * timer would arm itself again every REORDER_WAIT_TIME until this
	 * TID's next frame.
	 */
	if (rtw_is_list_empty(get_list_head(ppending_recvframe_queue))) {
		_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);
		return;
	}

	/*
	 * A hole is given up only when a frame has waited the whole time
	 * behind it; until then the timer asks again. One expiry can give up
	 * several: the frames behind the first may have waited as long.
	 */
	do {
		left = rtw_rx_reorder_wait_left(preorder_ctrl);
		if (left) {
			rtw_rx_reorder_arm(preorder_ctrl, left);
			break;
		}
	} while (recv_indicatepkts_in_order(padapter, preorder_ctrl, _TRUE) == _TRUE);

	_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);

}
#endif /* defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL) */

/*
 * Keep the RX walk out: when this returns no frame is halfway through the
 * RX path, and none is walked until rtw_rx_walker_release(). Every frame
 * walked so far is delivered, dropped or waiting in a reorder or defrag
 * queue. Transfers that have completed and not been walked yet, and what is
 * still on the bus or in the chip, are not waited for: no wait can be sure
 * of them. Process context; the caller runs with bottom halves off in
 * between.
 */
static void rtw_rx_walker_hold(_adapter *adapter)
{
#if defined(CONFIG_USB_HCI) && !defined(CONFIG_USE_USB_BUFFER_ALLOC_RX)
	/* waits for a walk in progress */
	usb_rx_walk_hold(GET_PRIMARY_ADAPTER(adapter));
#else
#error "this configuration has no RX walk hold: the RX key state needs one (struct rtw_rx_key)"
#endif
}

static void rtw_rx_walker_release(_adapter *adapter)
{
#if defined(CONFIG_USB_HCI) && !defined(CONFIG_USE_USB_BUFFER_ALLOC_RX)
	usb_rx_walk_release(GET_PRIMARY_ADAPTER(adapter));
#endif
}

/*
 * Deliver what one reorder queue holds, in order, without waiting for the
 * holes, and stop its timer: with nothing left to wait for, the timer would
 * find the queue empty and arm itself again, every REORDER_WAIT_TIME, until
 * the next frame of that TID.
 */
void rtw_rx_reorder_release(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl)
{
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	_queue *ppending_recvframe_queue = &preorder_ctrl->pending_recvframe_queue;
	_irqL irql;

	_enter_critical_bh(&ppending_recvframe_queue->lock, &irql);
	while (!rtw_is_list_empty(get_list_head(ppending_recvframe_queue)))
		recv_indicatepkts_in_order(adapter, preorder_ctrl, _TRUE);
	preorder_ctrl->bReorderWaiting = _FALSE;
	_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);
	_cancel_timer_ex(&preorder_ctrl->reordering_ctrl_timer);
#endif
}

/*
 * End reordering on one TID, from any context: what waits is delivered
 * first, in order, and only then does the TID bypass the queue. Both happen
 * under the queue lock, which recv_indicatepkt_reorder() takes again before
 * it queues a frame, so no frame of the TID is delivered ahead of one that
 * waited (its packet number would make the waiting ones replays).
 */
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
/* rtw_rx_reorder_stop() with the queue lock held: the caller cancels the timer after it gives the lock back */
static void rtw_rx_reorder_stop_locked(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl)
{
	_queue *ppending_recvframe_queue = &preorder_ctrl->pending_recvframe_queue;

	while (!rtw_is_list_empty(get_list_head(ppending_recvframe_queue)))
		recv_indicatepkts_in_order(adapter, preorder_ctrl, _TRUE);
	preorder_ctrl->bReorderWaiting = _FALSE;
	/*
	 * A frame that went up past the session as it began may have noted its
	 * number after rtw_rx_reorder_begin() cleared it: no note of the time
	 * before this session places the next one.
	 */
	WRITE_ONCE(preorder_ctrl->trusted_seq, 0xffff);
	/* after the deliveries: pairs with the acquire in recv_indicatepkt_reorder() */
	smp_store_release(&preorder_ctrl->enable, _FALSE);
}
#endif

void rtw_rx_reorder_stop(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl)
{
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	_queue *ppending_recvframe_queue = &preorder_ctrl->pending_recvframe_queue;
	_irqL irql;

	_enter_critical_bh(&ppending_recvframe_queue->lock, &irql);
	rtw_rx_reorder_stop_locked(adapter, preorder_ctrl);
	_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);
	_cancel_timer_ex(&preorder_ctrl->reordering_ctrl_timer);
#else
	preorder_ctrl->enable = _FALSE;
#endif
}

/*
 * The block ack agreement on one TID of a station: its association
 * (session) and which agreement of it (gen: add_ba_rsp_hdl() moves it for
 * every request it accepts). Taken before a DELBA the station sends itself,
 * which sleeps while it waits for the ACK; rtw_rx_reorder_stop_ba() then
 * ends only that agreement.
 */
void rtw_rx_reorder_ba_of(struct sta_info *sta, u8 tid, u32 *session, u32 *gen)
{
	struct recv_reorder_ctrl *preorder_ctrl = &sta->recvreorder_ctrl[tid];
	_irqL irql;

	_enter_critical_bh(&preorder_ctrl->pending_recvframe_queue.lock, &irql);
	*session = READ_ONCE(sta->session);
	*gen = preorder_ctrl->ba_gen;
	_exit_critical_bh(&preorder_ctrl->pending_recvframe_queue.lock, &irql);
}

/*
 * End the reordering of a block ack agreement the station ends itself, after
 * the DELBA for it, as rtw_rx_reorder_stop() does; and with forget_size,
 * forget the size it was agreed with. Only while it is still the agreement
 * rtw_rx_reorder_ba_of() took: while the DELBA waited for its ACK, the
 * station may have left and its entry gone to another association, or the
 * peer may have asked again and had a new agreement accepted, which this
 * DELBA did not end. Both are checked under the queue lock, where the
 * session's end and add_ba_rsp_hdl() write them. Returns whether it ended.
 */
int rtw_rx_reorder_stop_ba(_adapter *adapter, struct sta_info *sta, u8 tid, u32 session, u32 gen, int forget_size)
{
	struct recv_reorder_ctrl *preorder_ctrl = &sta->recvreorder_ctrl[tid];
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	_queue *ppending_recvframe_queue = &preorder_ctrl->pending_recvframe_queue;
	_irqL irql;

	_enter_critical_bh(&ppending_recvframe_queue->lock, &irql);
	if (!rtw_sta_session_same(READ_ONCE(sta->session), session) || preorder_ctrl->ba_gen != gen) {
		_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);
		return 0;
	}
	rtw_rx_reorder_stop_locked(adapter, preorder_ctrl);
	if (forget_size)
		preorder_ctrl->ampdu_size = RX_AMPDU_SIZE_INVALID;
	_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);
	_cancel_timer_ex(&preorder_ctrl->reordering_ctrl_timer);
#else
	if (!rtw_sta_session_same(READ_ONCE(sta->session), session) || preorder_ctrl->ba_gen != gen)
		return 0;
	preorder_ctrl->enable = _FALSE;
	if (forget_size)
		preorder_ctrl->ampdu_size = RX_AMPDU_SIZE_INVALID;
#endif
	return 1;
}

/*
 * End reordering on one TID and drop what waits: the frames are of an
 * association that is over (its station leaves, or associates again), so
 * they are not delivered into the next one, where they would also be judged
 * by replay state that starts over. The window starts over too.
 *
 * All of it under the queue lock. recv_indicatepkt_reorder() takes that lock
 * again and re-reads enable before it queues a frame or arms the timer, and
 * the timer callback does nothing for a session that is off, so nothing is
 * queued, delivered or armed for the ended session afterwards. No cancel
 * here: callers run under spinlocks the delivery path may want. A caller
 * that gives the entry back cancels synchronously itself: a free's second
 * half (rtw_sta_reap()) does, after the first half ended the session, and
 * nothing arms the timer again after that: enable is set only by
 * rtw_rx_reorder_begin(), whose one caller tests the session under this
 * queue's lock first, and every arm site re-reads enable under the lock.
 */
void rtw_rx_reorder_end_drop(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl)
{
	_queue *ppending_recvframe_queue = &preorder_ctrl->pending_recvframe_queue;
	_queue *pfree_recv_queue = &adapter->recvpriv.free_recv_queue;
	_list *phead, *plist;
	union recv_frame *prframe;
	u32 dropped = 0;
	_irqL irql;

	_enter_critical_bh(&ppending_recvframe_queue->lock, &irql);

#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	/* pairs with the acquire in recv_indicatepkt_reorder() */
	smp_store_release(&preorder_ctrl->enable, _FALSE);
#else
	preorder_ctrl->enable = _FALSE;
#endif
	preorder_ctrl->bReorderWaiting = _FALSE;

	phead = get_list_head(ppending_recvframe_queue);
	plist = get_next(phead);
	while (!rtw_is_list_empty(phead)) {
		prframe = LIST_CONTAINOR(plist, union recv_frame, u);
		plist = get_next(plist);
		rtw_list_delete(&(prframe->u.hdr.list));
		rtw_free_recvframe(prframe, pfree_recv_queue);
		dropped++;
	}

	preorder_ctrl->indicate_seq = 0xffff;
	preorder_ctrl->started = 0;
	preorder_ctrl->plain_seq = 0xffff;
	WRITE_ONCE(preorder_ctrl->trusted_seq, 0xffff);
	preorder_ctrl->bar_reach = 0xffff;
	preorder_ctrl->wend_b = 0xffff;
	preorder_ctrl->wsize_b = 64;
	preorder_ctrl->ampdu_size = RX_AMPDU_SIZE_INVALID;
	/*
	 * The answer to an ADDBA request of the association that ends is not
	 * sent into the next one: its command, when its turn comes, finds
	 * nothing pending, and the next association's first request queues
	 * a command of its own.
	 */
	rtw_addba_answer_forget(&preorder_ctrl->addba_rsp);

	_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);

	if (dropped)
		rtw_rx_drop_n(&adapter->recvpriv, RTW_RX_DROP_ASSOC_END, dropped);
}

/*
 * A block ack session begins on a TID that has none: its window is placed
 * at the number the peer's request names, or after the peer's frames that
 * went up past that number while the request waited (rtw_rx_win_place()),
 * and reordering is on, both before the request is answered
 * (rtw_rx_win_frame() says why). The note of those frames is used once and
 * cleared. The queue is empty: whatever ended the session before this one
 * emptied it. Under the queue lock.
 */
void rtw_rx_reorder_begin(struct recv_reorder_ctrl *preorder_ctrl, u16 ssn)
{
	rtw_rx_win_begin(&preorder_ctrl->indicate_seq, &preorder_ctrl->started, rtw_rx_win_place(ssn, READ_ONCE(preorder_ctrl->trusted_seq)));
	WRITE_ONCE(preorder_ctrl->trusted_seq, 0xffff);
	preorder_ctrl->bar_reach = 0xffff;
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	/* pairs with the acquire in recv_indicatepkt_reorder() */
	smp_store_release(&preorder_ctrl->enable, _TRUE);
#else
	preorder_ctrl->enable = _TRUE;
#endif
}

/*
 * A Block Ack Request for one TID, from the RX walk. It names a number no
 * further than the window's reach (rtw_rx_bar_ssn(): a forged request is not
 * protected), and whether it moves the window to it is
 * rtw_rx_bar_moves_window()'s rule, decided and applied under the queue lock
 * like every other change of the window. When it moves, the
 * frames that waited behind the new start go up in order, and the numbers
 * in between that no frame waited with are counted as skipped: the
 * originator has given them up.
 */
void rtw_rx_reorder_bar(_adapter *adapter, struct recv_reorder_ctrl *preorder_ctrl, u16 start_seq)
{
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	_queue *ppending_recvframe_queue = &preorder_ctrl->pending_recvframe_queue;
	_list *phead, *plist;
	u32 gap, waiting = 0;
	_irqL irql;

	start_seq &= 0xfff;

	_enter_critical_bh(&ppending_recvframe_queue->lock, &irql);

	start_seq = rtw_rx_bar_ssn(preorder_ctrl->indicate_seq, preorder_ctrl->bar_reach, start_seq);
	if (!rtw_rx_bar_moves_window(preorder_ctrl->enable != _FALSE, preorder_ctrl->indicate_seq, start_seq)) {
		_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);
		return;
	}

	phead = get_list_head(ppending_recvframe_queue);
	for (plist = get_next(phead); plist != phead; plist = get_next(plist)) {
		union recv_frame *prframe = LIST_CONTAINOR(plist, union recv_frame, u);

		if (SN_LESS(prframe->u.hdr.attrib.seq_num, start_seq))
			waiting++;
	}
	gap = (u32)(start_seq - preorder_ctrl->indicate_seq) & 0xfff;
	if (gap > waiting)
		rtw_rx_drop_n(&adapter->recvpriv, RTW_RX_SKIP_SEQ_GAP, gap - waiting);

	preorder_ctrl->indicate_seq = start_seq;

	if (recv_indicatepkts_in_order(adapter, preorder_ctrl, _FALSE) == _TRUE) {
		if (!preorder_ctrl->bReorderWaiting)
			rtw_rx_reorder_arm(preorder_ctrl, rtw_rx_reorder_wait_left(preorder_ctrl));
		_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);
	} else {
		preorder_ctrl->bReorderWaiting = _FALSE;
		_exit_critical_bh(&ppending_recvframe_queue->lock, &irql);
		_cancel_timer_ex(&preorder_ctrl->reordering_ctrl_timer);
	}
#endif
}

/* the same for every TID of a station */
static void rtw_rx_reorder_release_all(_adapter *adapter, struct sta_info *psta)
{
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	int tid;

	for (tid = 0; tid < TID_NUM; tid++)
		rtw_rx_reorder_release(adapter, &psta->recvreorder_ctrl[tid]);
#endif
}

/*
 * A station (re)associates: fragments it sent before belong to an
 * association that is over. Left on the queue, they would be joined with
 * fragments of the new one, which are protected with another key.
 */
void rtw_rx_defrag_flush(_adapter *adapter, struct sta_info *psta)
{
	_queue *pdefrag_q = &psta->sta_recvpriv.defrag_q;
	_irqL irqL;

	_enter_critical_bh(&pdefrag_q->lock, &irqL);
	recvframe_defrag_q_drop(adapter, pdefrag_q);
	_exit_critical_bh(&pdefrag_q->lock, &irqL);
}

/* serializes key installations (callers of the set-key ioctls) with the command thread */
static DEFINE_MUTEX(rtw_rx_key_mutex);

/*
 * A key for RX was handed to the driver, with the receive sequence counter
 * it came with (0 if none): see struct rtw_rx_key. Called before the
 * set-key command is built, and only for a key that is not the one in
 * place already (rtw_key_handover_kind()). Process context.
 *
 * A first pairwise key gets a guard time as a replacement does. A first
 * group key does not: its window would start at the sequence counter the
 * access point gave, and one that gives a counter far below its real one
 * would lose a second of group-addressed frames after every association.
 *
 * A pairwise key that replaces one also drops the fragments its station
 * has queued. Reassembly tells keys apart by the station's replay state,
 * which is the same object before and after the hand-over, so only a flush
 * keeps fragments of two keys from being joined. The one at the end of the
 * switch (rtw_rx_key_switch_end()) comes with the set-key command, later.
 * Where the driver decrypts in software, the new key decrypts from the
 * hand-over on: a first fragment of the old key still queued then could be
 * completed by a fragment of the new key that carries the next packet
 * number. So the hand-over is also where software decryption changes keys,
 * in the same step as the flush and with the RX walk held
 * (rtw_rx_key_sw_take()): the caller has written the station's key before
 * this call, where TX takes it from, and RX goes on with the old one until
 * here. A pairwise key is always the rx_key of its station entry.
 */
static void rtw_rx_key_sw_take(struct rtw_rx_key *key, const struct sta_info *sta)
{
	_rtw_memcpy(key->sw_key, sta->dot118021x_UncstKey.skey, sizeof(key->sw_key));
	_rtw_memcpy(key->sw_mic, sta->dot11tkiprxmickey.skey, sizeof(key->sw_mic));
}

void rtw_rx_key_install(_adapter *adapter, struct rtw_rx_key *key, u8 cipher, u64 rsc, bool pairwise)
{
	mutex_lock(&rtw_rx_key_mutex);
	rtw_rx_walker_hold(adapter);
	if (pairwise && key->installed)
		rtw_rx_defrag_flush(adapter, container_of(key, struct sta_info, rx_key));
	rtw_rx_key_set(key, cipher == _AES_ || cipher == _TKIP_, cipher == _TKIP_, rsc & 0xffffffffffffULL);
	if (pairwise)
		rtw_rx_key_sw_take(key, container_of(key, struct sta_info, rx_key));
	if (pairwise)
		rtw_rx_key_guard_arm(key, get_jiffies_64() + HZ);
	rtw_rx_walker_release(adapter);
	mutex_unlock(&rtw_rx_key_mutex);
}

/*
 * A group key, a management group key or a WEP default key is taken away
 * (user space deleted key ID idx). RX reads these keys where it decrypts
 * and verifies, in its walk: the walk is held while the key goes, so no
 * frame is halfway through RX with bytes that turn to zeroes under it, and
 * every frame walked afterwards finds no key (rtw_group_key_slot_ready(),
 * the flag of the management group key, a WEP key's length). Process
 * context.
 *
 * The replay state of a group key ID (grp_rx_key[]) stays as it is. The key
 * leaves the hardware only when the removal command runs, and a key given
 * again for the key ID is written there after that, by its own set-key
 * command. Until then the MAC still decrypts with the deleted key, and the
 * frames it decrypts are checked against this state. So the key given
 * again finds a key in place and is a replacement: its state takes over at
 * its set-key command, with a guard time (rtw_rx_key_set(),
 * rtw_rx_key_switch_finish()). Left without a key, the state would take
 * the key given again as a first key, at once: a frame of the deleted key
 * that the MAC decrypts meanwhile, replayed with a packet number the deleted
 * key had already passed, would be delivered, and one late genuine frame of
 * it would move the window past the new key's own numbers. The next
 * association starts the state over (rtw_joinbss_update_stainfo()).
 *
 * The table is written under security_key_mutex too, nested in the RX key
 * mutex and held for no more than the writes: transmit signs with the
 * management group key under that lock (rtw_mgmt_xmitframe_coalesce()).
 */
void rtw_rx_shared_key_remove(_adapter *adapter, u32 idx)
{
	struct security_priv *sec = &adapter->securitypriv;
	_irqL irqL;

	mutex_lock(&rtw_rx_key_mutex);
	rtw_rx_walker_hold(adapter);
	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	rtw_shared_key_remove(sec, idx);
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
	rtw_rx_walker_release(adapter);
	mutex_unlock(&rtw_rx_key_mutex);
}

/*
 * A group key put in place at key ID idx (0-3; another is refused): its
 * bytes (key, key_len; the first 16 are kept), its TKIP RX MIC key (mic: its
 * 8 bytes, NULL for a key without one), and the mark that the key ID holds
 * a key (grp_key_in_place), in that order and in one step with the RX walk
 * held. RX reads all three for a group-addressed frame while it walks a
 * transfer: a key ID it finds marked holds a key (rtw_group_key_slot_ready()),
 * and software decrypts and checks the frame with these bytes. A key ID
 * marked before its bytes are in place holds zeroes, or the bytes of the key
 * before, and a frame anyone made under zeroes would decrypt and pass.
 * Changed with the walk held, a frame is checked against the old key and
 * MIC key or the new ones, never against bytes half written, as the
 * pairwise key's (rtw_rx_key_sw_take()). Without that, an AP that rekeys its
 * TKIP group key into the key ID in use could have a frame of the old key
 * reported as a MIC failure.
 *
 * rx_state: also put the key ID's RX key state in place (rtw_rx_key_install()
 * of a group key), in the same held step. The AP side keeps no RX state for
 * its group key and says false. Process context.
 */
void rtw_rx_group_key_install(_adapter *adapter, u8 idx, u8 cipher, u64 rsc, const u8 *key, u32 key_len,
			      const u8 *mic, bool rx_state)
{
	struct security_priv *sec = &adapter->securitypriv;

	/* the group key IDs: dot118021XGrpKey[], grp_rx_key[] and their bits of grp_key_in_place */
	if (idx >= 4)
		return;

	mutex_lock(&rtw_rx_key_mutex);
	rtw_rx_walker_hold(adapter);
	_rtw_memcpy(sec->dot118021XGrpKey[idx].skey, key, key_len > 16 ? 16 : key_len);
	if (mic)
		_rtw_memcpy(sec->dot118021XGrprxmickey[idx].skey, mic, 8);
	sec->grp_key_in_place |= BIT(idx);
	if (rx_state)
		rtw_rx_key_set(&sec->grp_rx_key[idx], cipher == _AES_ || cipher == _TKIP_, cipher == _TKIP_, rsc & 0xffffffffffffULL);
	rtw_rx_walker_release(adapter);
	mutex_unlock(&rtw_rx_key_mutex);
}

/*
 * The replay state of every group key ID starts over without a key: a BSS
 * of our own or a mesh point stops (stop_ap_mode()). It is written as a key
 * install writes it (rtw_rx_key_install()), under the key mutex with the RX
 * walk held, so neither an install nor a walk finds half of it zeroed. The
 * clear of the rest of the security state runs inside a spinlock, where
 * the mutex cannot be taken: it keeps this state, and this runs before it.
 * Process context.
 */
void rtw_rx_group_keys_reset(_adapter *adapter)
{
	struct security_priv *sec = &adapter->securitypriv;
	u32 i;

	mutex_lock(&rtw_rx_key_mutex);
	rtw_rx_walker_hold(adapter);
	for (i = 0; i < ARRAY_SIZE(sec->grp_rx_key); i++)
		rtw_rx_key_set(&sec->grp_rx_key[i], 0, 0, 0);
	rtw_rx_walker_release(adapter);
	mutex_unlock(&rtw_rx_key_mutex);
}

/*
 * rtw_rx_key_install() of a station's pairwise key, for a set-key request
 * that looked the station up with its session (rtw_get_stainfo_session())
 * and has slept since (the transmit hand-over): the station's pool entry
 * may be another association's by now. The replay state is written under
 * sta_hash_lock, where a session ends, and only while the entry is still
 * that association; the cipher is read there too. Returns whether it was:
 * the caller makes its set-key command only then. Process context.
 *
 * keyed says whether the call brings a key. The station side stores the
 * BSS's cipher in its entry whatever the call names, and "none" copies no
 * key in: with keyed false no key is in place afterwards (installed 0),
 * whatever bytes are, and no unicast frame is decrypted or taken
 * (rtw_rx_pairwise_verdict()).
 *
 * It is also the step where software decryption changes keys, as in
 * rtw_rx_key_install(): the station's key and TKIP MIC key are taken over
 * into the RX key state behind the flush, with the RX walk held
 * (rtw_rx_key_sw_take()), and here under the same lock and look as the
 * replay state, so they are that association's key.
 *
 * The fragments are dropped between two looks, because that takes locks of
 * its own: a station that left in between has none of this key queued.
 */
bool rtw_rx_key_install_sta(_adapter *adapter, struct sta_info *sta, u32 session, bool keyed, u64 rsc)
{
	struct sta_priv *pstapriv = &adapter->stapriv;
	struct rtw_rx_key *key = &sta->rx_key;
	bool there, replaced;
	_irqL irqL;
	u8 cipher;

	mutex_lock(&rtw_rx_key_mutex);
	rtw_rx_walker_hold(adapter);

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	replaced = rtw_sta_session_is_locked(pstapriv, sta, session) && key->installed;
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	if (replaced)
		rtw_rx_defrag_flush(adapter, sta);

	_enter_critical_bh(&pstapriv->sta_hash_lock, &irqL);
	there = rtw_sta_session_is_locked(pstapriv, sta, session);
	if (there) {
		cipher = sta->dot118021XPrivacy;
		if (!keyed)
			cipher = _NO_PRIVACY_;
		rtw_rx_key_set(key, cipher == _AES_ || cipher == _TKIP_, cipher == _TKIP_, rsc & 0xffffffffffffULL);
		rtw_rx_key_sw_take(key, sta);
		rtw_rx_key_guard_arm(key, get_jiffies_64() + HZ);
	}
	_exit_critical_bh(&pstapriv->sta_hash_lock, &irqL);

	rtw_rx_walker_release(adapter);
	mutex_unlock(&rtw_rx_key_mutex);

	return there;
}

/*
 * The set-key command that carries replacement gen is about to write the
 * key to the hardware: from here to rtw_rx_key_switch_end() the RX path
 * drops what arrives protected with this key (rtw_rx_pn_note()).
 */
void rtw_rx_key_switch_begin(_adapter *adapter, struct rtw_rx_key *key, u8 gen)
{
	if (!gen)
		return;

	mutex_lock(&rtw_rx_key_mutex);
	rtw_rx_walker_hold(adapter);
	rtw_rx_key_switch_start(key, gen);
	rtw_rx_walker_release(adapter);
	mutex_unlock(&rtw_rx_key_mutex);
}

/* how long the RX path goes on dropping the frames of a key after its replacement is in the hardware */
#define RTW_RX_KEY_SETTLE_MS	20

/*
 * The replacement key is in the hardware (or the command that should have
 * put it there failed: the software paths use it all the same). Put its
 * replay state in place:
 *  - first the drop of rtw_rx_key_switch_begin() stays on for a moment
 *    longer: what the MAC decrypted with the old key just before the
 *    hardware key changed is on its way through the chip and the bus, and
 *    normally arrives now, while everything of this key is dropped anyway;
 *  - then the RX walk is held, so no frame is halfway through the RX path
 *    and every frame walked before this point has been checked against
 *    the old key's state or dropped;
 *  - the frames of the old key that wait in the station's reorder queues
 *    are delivered now, against the old state;
 *  - the fragments in its defrag queue are dropped: the rest of their MSDU
 *    can only arrive under the new key, and fragments protected with
 *    different keys must not be joined;
 *  - the new state takes over, with a guard time in which a frame of the
 *    old key that arrives all the same is told by its packet number (struct
 *    rtw_rx_key says what that leaves open).
 * psta is NULL for a group key, whose frames are neither reordered nor
 * reassembled. Process context (the command thread, or the caller of a
 * set-key ioctl); a no-op for a command that carries no replacement.
 *
 * The wait is not under the mutex, so that other keys are handed over and
 * switched meanwhile. The station can leave during it, and its entry can
 * serve another station by then: after the wait it has to be the one its
 * address still finds, in the session it had before the wait, and the
 * replacement still the one that waits. That is checked inside the walker
 * hold, with bottom halves off: a free's second half waits for that
 * section (rtw_sta_reap_work()), so the entry stays this station's until
 * the release. Checked before the hold, the hold's own wait could let the
 * entry be given back and taken by another station in between.
 */
void rtw_rx_key_switch_end(_adapter *adapter, struct sta_info *psta, struct rtw_rx_key *key, u8 gen)
{
	u8 addr[ETH_ALEN];
	u32 session = 0;
	int due;

	if (!gen)
		return;

	mutex_lock(&rtw_rx_key_mutex);
	due = rtw_rx_key_switch_due(key, gen);
	if (due && psta) {
		_rtw_memcpy(addr, psta->cmn.mac_addr, ETH_ALEN);
		session = READ_ONCE(psta->session);
	}
	mutex_unlock(&rtw_rx_key_mutex);
	if (!due)
		return;

	rtw_msleep_os(RTW_RX_KEY_SETTLE_MS);

	mutex_lock(&rtw_rx_key_mutex);
	if (rtw_rx_key_switch_due(key, gen)) {
		rtw_rx_walker_hold(adapter);
		if (!psta || (rtw_get_stainfo(&adapter->stapriv, addr) == psta
			      && rtw_sta_session_same(READ_ONCE(psta->session), session))) {
			if (psta) {
				rtw_rx_reorder_release_all(adapter, psta);
				rtw_rx_defrag_flush(adapter, psta);
			}
			rtw_rx_key_switch_finish(key, get_jiffies_64() + HZ);
		}
		rtw_rx_walker_release(adapter);
	}
	mutex_unlock(&rtw_rx_key_mutex);
}

/*
 * The sequence number of a frame of a QoS TID that is delivered without
 * going through a reorder window, noted for the debug dump (ap_info and the
 * station dumps): before the delivery its own number, after it the next.
 * Written from the RX walk without the queue lock, so in a field of its own:
 * the window's start belongs to the session and its lock. The TID and the
 * number are the frame's, taken before the delivery: the delivery frees the
 * frame.
 */
static void recv_set_iseq_before_mpdu_process(struct recv_reorder_ctrl *reorder_ctrl, u16 seq_num, const char *caller)
{
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	if (reorder_ctrl) {
		reorder_ctrl->plain_seq = seq_num;
		#ifdef DBG_RX_SEQ
		RTW_INFO("DBG_RX_SEQ %s("ADPT_FMT")-B tid:%u plain_seq:%d, seq_num:%d\n"
			, caller, ADPT_ARG(reorder_ctrl->padapter)
			, reorder_ctrl->tid, reorder_ctrl->plain_seq, seq_num);
		#endif
	}
#endif
}

/*
 * A frame of the peer (rtw_rx_trust()) went up on a TID without a session:
 * the number after it is where a session that begins now starts at the
 * earliest (rtw_rx_win_place()). An unvouched frame notes nothing: its
 * number is anyone's choice. Nor does a frame that goes past a session that
 * runs. From the RX walk without the queue lock; rtw_rx_reorder_begin()
 * reads the note once under that lock and clears it, and the end of a
 * session or of the association clears it too.
 */
static void rtw_rx_reorder_note_trusted(struct recv_reorder_ctrl *preorder_ctrl, u8 trust, u16 seq_num)
{
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	if (preorder_ctrl && trust == RTW_RX_TRUSTED && READ_ONCE(preorder_ctrl->enable) == _FALSE)
		WRITE_ONCE(preorder_ctrl->trusted_seq, (seq_num + 1) & 0xfff);
#endif
}

static void recv_set_iseq_after_mpdu_process(struct recv_reorder_ctrl *reorder_ctrl, u16 seq_num, const char *caller)
{
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	if (reorder_ctrl) {
		reorder_ctrl->plain_seq = (reorder_ctrl->plain_seq + 1) % 4096;
		#ifdef DBG_RX_SEQ
		RTW_INFO("DBG_RX_SEQ %s("ADPT_FMT")-A tid:%u plain_seq:%d, seq_num:%d\n"
			, caller, ADPT_ARG(reorder_ctrl->padapter)
			, reorder_ctrl->tid, reorder_ctrl->plain_seq, seq_num);
		#endif
	}
#endif
}

#ifdef CONFIG_MP_INCLUDED
int validate_mp_recv_frame(_adapter *adapter, union recv_frame *precv_frame)
{
	int ret = _SUCCESS;
	u8 *ptr = precv_frame->u.hdr.rx_data;
	u8 type, subtype;
	struct mp_priv *pmppriv = &adapter->mppriv;
	struct mp_tx		*pmptx;
	unsigned char	*sa , *da, *bs;
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	u32 i = 0;
	u8 rtk_prefix[]={0x52, 0x65, 0x61, 0x6C, 0x4C, 0x6F, 0x76, 0x65, 0x54, 0x65, 0x6B};
	u8 *prx_data;
	pmptx = &pmppriv->tx;


	if (pmppriv->mplink_brx == _FALSE) {

		u8 bDumpRxPkt = 0;
		type =  GetFrameType(ptr);
		subtype = get_frame_sub_type(ptr); /* bit(7)~bit(2)	 */

		RTW_INFO("hdr len = %d iv_len=%d \n", pattrib->hdrlen , pattrib->iv_len);
		prx_data = ptr + pattrib->hdrlen + pattrib->iv_len;

		for (i = 0; i < precv_frame->u.hdr.len; i++) {
			if (precv_frame->u.hdr.len < (11 + i))
				break;

			if (_rtw_memcmp(prx_data + i, (void *)&rtk_prefix, 11) == _FALSE) {
				bDumpRxPkt = 0;
				RTW_DBG("prx_data = %02X != rtk_prefix[%d] = %02X \n", *(prx_data + i), i , rtk_prefix[i]);
				} else {
				bDumpRxPkt = 1;
				RTW_DBG("prx_data = %02X = rtk_prefix[%d] = %02X \n", *(prx_data + i), i , rtk_prefix[i]);
				break;
				}
		}

		if (bDumpRxPkt == 1) { /* dump all rx packets */
			int i;
			RTW_INFO("############ type:0x%02x subtype:0x%02x #################\n", type, subtype);

			for (i = 0; i < precv_frame->u.hdr.len; i = i + 8)
				RTW_INFO("%02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X:\n", *(ptr + i),
					*(ptr + i + 1), *(ptr + i + 2) , *(ptr + i + 3) , *(ptr + i + 4), *(ptr + i + 5), *(ptr + i + 6), *(ptr + i + 7));
				RTW_INFO("#############################\n");
				_rtw_memset(pmppriv->mplink_buf, '\0' , sizeof(pmppriv->mplink_buf));
				_rtw_memcpy(pmppriv->mplink_buf, ptr, precv_frame->u.hdr.len);
				pmppriv->mplink_rx_len = precv_frame->u.hdr.len;
				pmppriv->mplink_brx =_TRUE;
		}
	}
	if (pmppriv->bloopback) {
		if (_rtw_memcmp(ptr + 24, pmptx->buf + 24, precv_frame->u.hdr.len - 24) == _FALSE) {
			RTW_INFO("Compare payload content Fail !!!\n");
			ret = _FAIL;
		}
	}
 	if (pmppriv->bSetRxBssid == _TRUE) {

		sa = get_addr2_ptr(ptr);
		da = GetAddr1Ptr(ptr);
		bs = GetAddr3Ptr(ptr);
		type =	GetFrameType(ptr);
		subtype = get_frame_sub_type(ptr); /* bit(7)~bit(2)  */

		if (_rtw_memcmp(bs, adapter->mppriv.network_macaddr, ETH_ALEN) == _FALSE)
			ret = _FAIL;

		RTW_DBG("############ type:0x%02x subtype:0x%02x #################\n", type, subtype);
		RTW_DBG("A2 sa %02X:%02X:%02X:%02X:%02X:%02X \n", *(sa) , *(sa + 1), *(sa+ 2), *(sa + 3), *(sa + 4), *(sa + 5));
		RTW_DBG("A1 da %02X:%02X:%02X:%02X:%02X:%02X \n", *(da) , *(da + 1), *(da+ 2), *(da + 3), *(da + 4), *(da + 5));
		RTW_DBG("A3 bs %02X:%02X:%02X:%02X:%02X:%02X \n --------------------------\n", *(bs) , *(bs + 1), *(bs+ 2), *(bs + 3), *(bs + 4), *(bs + 5));
	}

	if (!adapter->mppriv.bmac_filter)
		return ret;

	if (_rtw_memcmp(get_addr2_ptr(ptr), adapter->mppriv.mac_filter, ETH_ALEN) == _FALSE)
		ret = _FAIL;

	return ret;
}

static sint MPwlanhdr_to_ethhdr(union recv_frame *precvframe)
{
	sint	rmv_len;
	u16 eth_type, len;
	u8	bsnaphdr;
	u8	*psnap_type;
	u8 mcastheadermac[] = {0x01, 0x00, 0x5e};

	struct ieee80211_snap_hdr	*psnap;

	sint ret = _SUCCESS;
	_adapter			*adapter = precvframe->u.hdr.adapter;

	u8	*ptr = get_recvframe_data(precvframe) ; /* point to frame_ctrl field */
	struct rx_pkt_attrib *pattrib = &precvframe->u.hdr.attrib;


	if (pattrib->encrypt)
		recvframe_pull_tail(precvframe, pattrib->icv_len);

	psnap = (struct ieee80211_snap_hdr *)(ptr + pattrib->hdrlen + pattrib->iv_len);
	psnap_type = ptr + pattrib->hdrlen + pattrib->iv_len + SNAP_SIZE;
	/* convert hdr + possible LLC headers into Ethernet header */
	/* eth_type = (psnap_type[0] << 8) | psnap_type[1]; */
	if ((_rtw_memcmp(psnap, rtw_rfc1042_header, SNAP_SIZE) &&
	     RTW_GET_BE16(psnap_type) != ETH_P_IPX &&
	     RTW_GET_BE16(psnap_type) != ETH_P_AARP) ||
	    /* eth_type != ETH_P_AARP && eth_type != ETH_P_IPX) || */
	    _rtw_memcmp(psnap, rtw_bridge_tunnel_header, SNAP_SIZE)) {
		/* remove RFC1042 or Bridge-Tunnel encapsulation and replace EtherType */
		bsnaphdr = _TRUE;
	} else {
		/* Leave Ethernet header part of hdr and full payload */
		bsnaphdr = _FALSE;
	}

	rmv_len = pattrib->hdrlen + pattrib->iv_len + (bsnaphdr ? SNAP_SIZE : 0);
	len = precvframe->u.hdr.len - rmv_len;


	_rtw_memcpy(&eth_type, ptr + rmv_len, 2);
	eth_type = ntohs((unsigned short)eth_type); /* pattrib->ether_type */
	pattrib->eth_type = eth_type;

	{
		ptr = recvframe_pull(precvframe, (rmv_len - sizeof(struct ethhdr) + (bsnaphdr ? 2 : 0)));
	}

	_rtw_memcpy(ptr, pattrib->dst, ETH_ALEN);
	_rtw_memcpy(ptr + ETH_ALEN, pattrib->src, ETH_ALEN);

	if (!bsnaphdr) {
		len = htons(len);
		_rtw_memcpy(ptr + 12, &len, 2);
	}


	len = htons(pattrib->seq_num);
	/* RTW_INFO("wlan seq = %d ,seq_num =%x\n",len,pattrib->seq_num); */
	_rtw_memcpy(ptr + 12, &len, 2);
	if (adapter->mppriv.bRTWSmbCfg == _TRUE) {
		/* if(_rtw_memcmp(mcastheadermac, pattrib->dst, 3) == _TRUE) */ /* SimpleConfig Dest. */
		/*			_rtw_memcpy(ptr+ETH_ALEN, pattrib->bssid, ETH_ALEN); */

		if (_rtw_memcmp(mcastheadermac, pattrib->bssid, 3) == _TRUE) /* SimpleConfig Dest. */
			_rtw_memcpy(ptr, pattrib->bssid, ETH_ALEN);

	}


	return ret;

}


int mp_recv_frame(_adapter *padapter, union recv_frame *rframe)
{
	int ret = _SUCCESS;
	struct rx_pkt_attrib *pattrib = &rframe->u.hdr.attrib;
	_queue *pfree_recv_queue = &padapter->recvpriv.free_recv_queue;
#ifdef CONFIG_MP_INCLUDED
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct mp_priv *pmppriv = &padapter->mppriv;
#endif /* CONFIG_MP_INCLUDED */
	u8 type;
	u8 *ptr = rframe->u.hdr.rx_data;
	u8 *psa, *pda, *pbssid;
	struct sta_info *psta = NULL;
	DBG_COUNTER(padapter->rx_logs.core_rx_pre);

	if ((check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE)) { /* &&(padapter->mppriv.check_mp_pkt == 0)) */
		if (pattrib->crc_err == 1)
			padapter->mppriv.rx_crcerrpktcount++;
		else {
			if (_SUCCESS == validate_mp_recv_frame(padapter, rframe))
				padapter->mppriv.rx_pktcount++;
			else
				padapter->mppriv.rx_pktcount_filter_out++;
		}

		if (pmppriv->rx_bindicatePkt == _FALSE) {
			ret = _FAIL;
			rtw_free_recvframe(rframe, pfree_recv_queue);/* free this recv_frame */
			goto exit;
		} else {
			type =	GetFrameType(ptr);
			pattrib->to_fr_ds = get_tofr_ds(ptr);
			pattrib->frag_num = GetFragNum(ptr);
			pattrib->seq_num = GetSequence(ptr);
			pattrib->pw_save = GetPwrMgt(ptr);
			pattrib->mfrag = GetMFrag(ptr);
			pattrib->mdata = GetMData(ptr);
			pattrib->privacy = GetPrivacy(ptr);
			pattrib->order = GetOrder(ptr);

			if (type == WIFI_DATA_TYPE) {
				pda = get_da(ptr);
				psa = get_sa(ptr);
				pbssid = get_hdr_bssid(ptr);

				_rtw_memcpy(pattrib->dst, pda, ETH_ALEN);
				_rtw_memcpy(pattrib->src, psa, ETH_ALEN);
				_rtw_memcpy(pattrib->bssid, pbssid, ETH_ALEN);

				switch (pattrib->to_fr_ds) {
				case 0:
					_rtw_memcpy(pattrib->ra, pda, ETH_ALEN);
					_rtw_memcpy(pattrib->ta, psa, ETH_ALEN);
					ret = sta2sta_data_frame(padapter, rframe, &psta);
					break;

				case 1:

					_rtw_memcpy(pattrib->ra, pda, ETH_ALEN);
					_rtw_memcpy(pattrib->ta, pbssid, ETH_ALEN);
					ret = ap2sta_data_frame(padapter, rframe, &psta);

					break;

				case 2:
					_rtw_memcpy(pattrib->ra, pbssid, ETH_ALEN);
					_rtw_memcpy(pattrib->ta, psa, ETH_ALEN);
					ret = sta2ap_data_frame(padapter, rframe, &psta);
					break;

				case 3:
					_rtw_memcpy(pattrib->ra, GetAddr1Ptr(ptr), ETH_ALEN);
					_rtw_memcpy(pattrib->ta, get_addr2_ptr(ptr), ETH_ALEN);
					ret = _FAIL;
					break;

				default:
					ret = _FAIL;
					break;
				}

				ret = MPwlanhdr_to_ethhdr(rframe);

				if (ret != _SUCCESS) {
					#ifdef DBG_RX_DROP_FRAME
					RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" wlanhdr_to_ethhdr: drop pkt\n"
						, FUNC_ADPT_ARG(padapter));
					#endif
					rtw_free_recvframe(rframe, pfree_recv_queue);/* free this recv_frame */
					ret = _FAIL;
					goto exit;
				}
				if (!RTW_CANNOT_RUN(padapter)) {
					/* indicate this recv_frame */
					ret = rtw_recv_indicatepkt(padapter, rframe);
					if (ret != _SUCCESS) {
						#ifdef DBG_RX_DROP_FRAME
						RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" rtw_recv_indicatepkt fail!\n"
							, FUNC_ADPT_ARG(padapter));
						#endif
						rtw_free_recvframe(rframe, pfree_recv_queue);/* free this recv_frame */
						ret = _FAIL;

						goto exit;
					}
				} else {
					#ifdef DBG_RX_DROP_FRAME
					RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" bDriverStopped(%s) OR bSurpriseRemoved(%s)\n"
						, FUNC_ADPT_ARG(padapter)
						, rtw_is_drv_stopped(padapter) ? "True" : "False"
						, rtw_is_surprise_removed(padapter) ? "True" : "False");
					#endif
					ret = _FAIL;
					rtw_free_recvframe(rframe, pfree_recv_queue);/* free this recv_frame */
					goto exit;
				}

			}
		}

	}

	rtw_free_recvframe(rframe, pfree_recv_queue);/* free this recv_frame */
	ret = _FAIL;

exit:
	return ret;

}
#endif

/*
 * The radiotap fields an interface's A-MPDU rule decides (rtw_mon_ampdu.h):
 * bandwidth, signal, the per-chain signals, the A-MPDU mark and reference,
 * and the channel with its band. From @mo and from nowhere else.
 */
static void rtw_mon_rtap_rule(struct rtw_rx_rtap *rtap, const struct rtw_mon_ampdu_out *mo)
{
	rtap->have_bw = mo->have_phy;
	rtap->in_ampdu = mo->in_ampdu;
	rtap->bw = mo->phy.bw;
	rtap->signal = mo->phy.signal;
	rtap->chain_mask = mo->phy.chain_mask;
	_rtw_memcpy(rtap->chain_signal, mo->phy.chain_signal, RTW_RX_RTAP_CHAINS);

	/*
	 * 0 dBm and up is not a received power: the CCK decode yields 0 for a
	 * gain code it does not know. No value is better than that one.
	 */
	rtap->have_signal = rtap->have_bw && rtap->signal < 0;
	rtap->ampdu_ref = mo->ref;

	/*
	 * channel: the rule's, which is the frame's own or, for a match it gave
	 * the first MPDU's fields, that one's; the band is the channel's
	 */
	rtap->chan_freq = rtw_ch2freq(mo->ch);
	rtap->chan_band = rtap->chan_freq >= 5000 ? RTW_RTAP_CHAN_5GHZ : RTW_RTAP_CHAN_2GHZ;
}

/*
 * Push the radiotap header in front of a monitor frame for the interfaces
 * @to names (rtw_mon_rx_to()). The header itself is built by
 * rtw_rx_rtap_build() from the values gathered here. Each interface's A-MPDU
 * rule gives what its own capture holds, so where both take the frame the
 * vif gets a frame of its own in *@vif_skb: a clone of the skb when the two
 * headers are one, or a copy with the vif's header when they differ (NULL
 * when there was no memory for it). Where one interface takes the frame no
 * skb is allocated: the skb carries that interface's header. On _FAIL,
 * *@vif_skb is NULL.
 */
static sint fill_radiotap_hdr(_adapter *padapter, union recv_frame *precvframe, u8 *buf, u8 to,
			      struct sk_buff **vif_skb)
{
#ifndef IEEE80211_RADIOTAP_F_BADFCS
#define IEEE80211_RADIOTAP_F_BADFCS 0x40 /* bad FCS */
#endif

	struct rx_pkt_attrib *pattrib = &precvframe->u.hdr.attrib;
	struct recv_priv *precvpriv = &padapter->recvpriv;
	HAL_DATA_TYPE *pHalData = GET_HAL_DATA(padapter);
	_pkt *skb = (_pkt *)buf;
	/* transmitter address: frames of one PPDU share it (absent in ACK/CTS) */
	const u8 *ta = rtw_rx_frame_ta(skb->data, skb->len);
	u8 cur_ch = rtw_get_oper_ch(padapter);
	/* the time its transfer completed, where the user asked for it (rtw_rx_stamp.h); the bulk-in pipe is the primary adapter's */
	ktime_t stamp = GET_PRIMARY_ADAPTER(padapter)->recvpriv.rx_walk_stamp;
	struct rtw_rx_rtap rtap;
	struct rtw_mon_ampdu_frame mf;
	struct rtw_mon_ampdu_out mo[RTW_MON_AMPDU_IFS];
	enum rtw_mon_ampdu_class mc[RTW_MON_AMPDU_IFS];
	const u8 both = RTW_MON_FCSFAIL_IF | RTW_MON_FCSFAIL_VIF;
	enum rtw_mon_ampdu_if hdr_if;
	/* the channel its USB transfer completed on (rtw_mon_rx_ch()); the bulk-in pipe is the primary adapter's */
	u8 xfer_ch = GET_PRIMARY_ADAPTER(padapter)->recvpriv.rx_walk_ch;
	bool vif_hdr;
	struct sk_buff *copy = NULL;
	u8 hdr_buf[RTW_RX_RTAP_QUAL_MAX_LEN];
	unsigned int rt_len, i;
	u8 *ptr;
	/* the walk of its transfer, which keeps the frame's quality values where the user asked for them (rtw_rx_quality.h) */
	const struct recv_priv *walk = &GET_PRIMARY_ADAPTER(padapter)->recvpriv;

	*vif_skb = NULL;

	/*
	 * Dated here, the stack keeps the time and reads no clock for the
	 * frame; without one it dates the frame at the hand-over, as before.
	 * Ahead of the vif's copy and clone, which take the time with them.
	 */
	if (stamp)
		skb->tstamp = stamp;

	_rtw_memset(&rtap, 0, sizeof(rtap));
	_rtw_memset(&mf, 0, sizeof(mf));

	/*
	 * Bandwidth and signal come from the PHY status, which only the first
	 * MPDU of a PPDU carries. A frame gets its own; whether an MPDU without
	 * one gets those of the first MPDU it matches is the rule of
	 * rtw_mon_ampdu.h and the user's choice (rtw_mon_ampdu_reuse, off by
	 * default: a match is a guess a sender can arrange). A frame the rule
	 * gives none goes out without the fields.
	 */
	mf.physt = pattrib->physt ? 1 : 0;
	mf.bw_known = pattrib->bw < CHANNEL_WIDTH_MAX;
	mf.paggr = pattrib->paggr ? 1 : 0;
	mf.crc_err = pattrib->crc_err ? 1 : 0;
	mf.ta = ta;
	mf.ch = rtw_mon_rx_ch(xfer_ch, cur_ch);
	mf.rate = pattrib->data_rate;
	mf.scrambler = pattrib->scrambler;
	if (mf.physt && mf.bw_known) {
		mf.phy.bw = pattrib->bw;
		mf.phy.signal = pattrib->phy_info.recv_signal_power;
		/* per chain: only what a path measured (rtw_chain_signal.h) */
		BUILD_BUG_ON(RTW_RX_RTAP_CHAINS != RTW_CHAIN_SIGNAL_NUM);
		BUILD_BUG_ON(RTW_RX_RTAP_CHAINS != RTW_MON_AMPDU_CHAINS);
		BUILD_BUG_ON(ETH_ALEN != RTW_MON_AMPDU_ALEN);
		mf.phy.chain_mask = rtw_chain_signal_pick(pattrib->data_rate,
			pHalData->odmpriv.rx_ant_status,
			pattrib->phy_info.rx_pwr, mf.phy.chain_signal);
	}
	/*
	 * SNR, EVM and frequency offset, where the user asked: of a frame that
	 * has its own bandwidth and signal, from the same PHY status, and only
	 * where that holds a measurement (a CCK frame's holds none). They are
	 * the frame's own: no part of what the rule hands on to the MPDUs
	 * behind a first one.
	 */
	if (unlikely(walk->rx_walk_qual_on) && pattrib->physt && pattrib->bw < CHANNEL_WIDTH_MAX && walk->rx_walk_qual.valid)
		rtap.qual = &walk->rx_walk_qual;
	/*
	 * A frame of a new monitor session finds no A-MPDU of the one before.
	 * The read barrier pairs with rtw_mon_ampdu_new_session(): the number
	 * is read after the monitor mode this frame was taken for.
	 */
	smp_rmb();
	/*
	 * Every interface's state steps every frame; one that does not take it
	 * is told so (rtw_mon_ampdu_step_all()). The frame is counted by what
	 * became of it on the adapter's interface (ethtool -S rx_mon_ampdu_*)
	 * once it is delivered there, below.
	 */
	BUILD_BUG_ON((1u << RTW_MON_AMPDU_IF) != RTW_MON_FCSFAIL_IF);
	BUILD_BUG_ON((1u << RTW_MON_AMPDU_VIF) != RTW_MON_FCSFAIL_VIF);
	rtw_mon_ampdu_step_all(precvpriv->mon_ampdu, (u32)atomic_read(&precvpriv->mon_ampdu_session), &mf, to,
			       rtw_mon_ampdu_reuse != 0, mo, mc);
	rtap.rate = pattrib->data_rate;

	/* flags */
	if ((pattrib->encrypt == 1) || (pattrib->encrypt == 5))
		rtap.flags |= IEEE80211_RADIOTAP_F_WEP;
	if (pattrib->mfrag)
		rtap.flags |= IEEE80211_RADIOTAP_F_FRAG;
	/*
	 * the FCS the MAC appends (RCR_APPFCS) is on the frame when the walk of
	 * its transfer was one for a monitor interface, whatever the mode of
	 * the interface that delivers it (rtw_rx_mon_walk.h)
	 */
	if (pattrib->for_monitor && rtw_hal_rcr_check(padapter, RCR_APPFCS))
		rtap.flags |= IEEE80211_RADIOTAP_F_FCS;
	if (pattrib->crc_err)
		rtap.flags |= IEEE80211_RADIOTAP_F_BADFCS;

	/*
	 * Where both interfaces take the frame and their rules gave it two
	 * headers (their states hold different first MPDUs: one interface did
	 * not take a frame the other took, as an FCS error only one asked for),
	 * the vif's copy is taken before the adapter's interface's header goes
	 * in front, and gets its own.
	 */
	vif_hdr = (to & both) == both && !rtw_mon_ampdu_out_eq(&mo[RTW_MON_AMPDU_IF], &mo[RTW_MON_AMPDU_VIF]);
	if (vif_hdr) {
		rtw_mon_rtap_rule(&rtap, &mo[RTW_MON_AMPDU_VIF]);
		rt_len = rtw_rx_rtap_build(&rtap, hdr_buf);
		copy = skb_copy_expand(skb, rt_len, 0, GFP_ATOMIC);
		if (copy)
			memcpy(skb_push(copy, rt_len), hdr_buf, rt_len);
		else
			rtw_mon_ampdu_undelivered(&precvpriv->mon_ampdu[RTW_MON_AMPDU_VIF], mc[RTW_MON_AMPDU_VIF]);
	}

	/* the skb carries the adapter's interface's header, or the vif's where the vif alone takes the frame */
	hdr_if = (to & RTW_MON_FCSFAIL_IF) || !(to & RTW_MON_FCSFAIL_VIF) ? RTW_MON_AMPDU_IF : RTW_MON_AMPDU_VIF;
	rtw_mon_rtap_rule(&rtap, &mo[hdr_if]);
	rt_len = rtw_rx_rtap_build(&rtap, hdr_buf);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 26))
	if (skb_cow_head(skb, rt_len)) {
#else
	if (skb_headroom(skb) < rt_len) {
#endif
		RTW_INFO("%s:%d %s headroom is too small.\n", __FILE__, __LINE__, __func__);
		goto undelivered;
	}

	ptr = skb_push(skb, rt_len);
	if (!ptr)
		goto undelivered;
	memcpy(ptr, hdr_buf, rt_len);

	/* the vif's frame: its copy, or where one header serves both, a clone that shares the frame */
	if (vif_hdr) {
		*vif_skb = copy;
	} else if ((to & both) == both) {
		*vif_skb = skb_clone(skb, GFP_ATOMIC);
		if (!*vif_skb)
			rtw_mon_ampdu_undelivered(&precvpriv->mon_ampdu[RTW_MON_AMPDU_VIF], mc[RTW_MON_AMPDU_VIF]);
	}

	/* received before a channel change and delivered after it: labeled with the channel of its transfer, and counted */
	if (rtw_mon_rx_ch_moved(xfer_ch, cur_ch))
		atomic64_inc(&precvpriv->mon_ch_changed);

	/* the frame goes on to the interfaces (recv_frame_monitor() tested the adapter before) */
	if (to & RTW_MON_FCSFAIL_IF)
		rtw_mon_ampdu_count(precvpriv, mc[RTW_MON_AMPDU_IF]);
	return _SUCCESS;

undelivered:
	/* counted nowhere, and its A-MPDU has no first MPDU in any capture */
	if (copy)
		dev_kfree_skb_any(copy);
	for (i = 0; i < RTW_MON_AMPDU_IFS; i++) {
		if (to & (1u << i))
			rtw_mon_ampdu_undelivered(&precvpriv->mon_ampdu[i], mc[i]);
	}
	return _FAIL;
}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 24))
int recv_frame_monitor(_adapter *padapter, union recv_frame *rframe)
{
	int ret = _SUCCESS;
	_queue *pfree_recv_queue = &padapter->recvpriv.free_recv_queue;
	_pkt *pskb = NULL;
	struct sk_buff *vif_skb = NULL;
	u8 to;

	/* read skb information from recv frame */
	pskb = rframe->u.hdr.pkt;
	pskb->len = rframe->u.hdr.len;
	pskb->data = rframe->u.hdr.rx_data;
	skb_set_tail_pointer(pskb, rframe->u.hdr.len);

	/*
	 * An adapter that is stopping delivers nothing. Tested before the
	 * radiotap header is made: the rule there counts a frame only when
	 * nothing but the stack stands between it and the interfaces.
	 */
	if (RTW_CANNOT_RUN(padapter)) {
		ret = _FAIL;
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_MON_STOPPED);
		rtw_free_recvframe(rframe, pfree_recv_queue); /* free this recv_frame */
		goto exit;
	}

	/* the interfaces that take the frame, asked once: each one's A-MPDU rule and the delivery go by it */
	to = rtw_mon_rx_to(padapter, rframe->u.hdr.attrib.crc_err);

#ifndef CONFIG_CUSTOMER_ALIBABA_GENERAL
	/* fill radiotap header, and the vif's frame where both interfaces take it */
	if (fill_radiotap_hdr(padapter, rframe, (u8 *)pskb, to, &vif_skb) == _FAIL) {
		ret = _FAIL;
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_MON_RADIOTAP);
		rtw_free_recvframe(rframe, pfree_recv_queue); /* free this recv_frame */
		goto exit;
	}
#else
	if ((to & (RTW_MON_FCSFAIL_IF | RTW_MON_FCSFAIL_VIF)) == (RTW_MON_FCSFAIL_IF | RTW_MON_FCSFAIL_VIF))
		vif_skb = skb_clone(pskb, GFP_ATOMIC);
#endif
	/* write skb information to recv frame */
	skb_reset_mac_header(pskb);
	rframe->u.hdr.len = pskb->len;
	rframe->u.hdr.rx_data = pskb->data;
	rframe->u.hdr.rx_head = pskb->head;
	rframe->u.hdr.rx_tail = skb_tail_pointer(pskb);
	rframe->u.hdr.rx_end = skb_end_pointer(pskb);

	/* consumes rframe and counts its own drops; freeing it again here was a double free */
	ret = rtw_recv_monitor(padapter, rframe, to, vif_skb);

exit:
	return ret;
}
#endif
int recv_func_prehandle(_adapter *padapter, union recv_frame *rframe)
{
	int ret = _SUCCESS;
#ifdef DBG_RX_COUNTER_DUMP
	struct rx_pkt_attrib *pattrib = &rframe->u.hdr.attrib;
#endif
	_queue *pfree_recv_queue = &padapter->recvpriv.free_recv_queue;

#ifdef DBG_RX_COUNTER_DUMP
	if (padapter->dump_rx_cnt_mode & DUMP_DRV_RX_COUNTER) {
		if (pattrib->crc_err == 1)
			padapter->drv_rx_cnt_crcerror++;
		else
			padapter->drv_rx_cnt_ok++;
	}
#endif

#ifdef CONFIG_MP_INCLUDED
	if (padapter->registrypriv.mp_mode == 1 || padapter->mppriv.bRTWSmbCfg == _TRUE) {
		mp_recv_frame(padapter, rframe);
		ret = _FAIL;
		goto exit;
	} else
#endif
	{
		/* check the frame crtl field and decache */
		ret = validate_recv_frame(padapter, rframe);
		if (ret != _SUCCESS) {
			rtw_free_recvframe(rframe, pfree_recv_queue);/* free this recv_frame */
			goto exit;
		}
	}
exit:
	return ret;
}

/*
 * What the link's key says about a data frame (rtw_rx_trust()), asked once
 * the frame has passed decryption: before that nothing tells a frame of the
 * peer from one that only carries its address.
 */
static enum rtw_rx_trust rtw_rx_frame_trust(_adapter *adapter, union recv_frame *prframe)
{
	struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
	int stale;
#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	struct recv_reorder_ctrl *preorder_ctrl = prframe->u.hdr.preorder_ctrl;
	_irqL irql;
#endif

	/* mesh has rules of its own, as at the gate */
	if (MLME_IS_MESH(adapter))
		return RTW_RX_TRUSTED;

	/* not protected: is there a key that should have protected it? */
	if (pattrib->encrypt == _NO_PRIVACY_) {
		return rtw_rx_trust(0, rtw_rx_frame_key_expected(adapter, prframe), 0);
	}

#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	/*
	 * The frames a block ack session delivers move their key's packet
	 * numbers under the TID's queue lock, from the reorder timer too.
	 * Without a session the RX walk itself is the only one that does.
	 */
	if (prframe->u.hdr.rx_key && preorder_ctrl && smp_load_acquire(&preorder_ctrl->enable) != _FALSE) {
		_enter_critical_bh_lazy(&preorder_ctrl->pending_recvframe_queue.lock, &irql);
		stale = rtw_rx_frame_stale(prframe);
		_exit_critical_bh_lazy(&preorder_ctrl->pending_recvframe_queue.lock, &irql);
	} else
#endif
		stale = rtw_rx_frame_stale(prframe);

	return rtw_rx_trust(1, 1, stale);
}

/*
 * Duplicate detection (rtw_rx_dup()): _FAIL for the retransmission of the
 * frame that was received last in its class from its transmitter. After
 * decryption, because what a frame may be remembered for depends on its
 * trust; before reassembly and reordering, which must not see a frame twice.
 * A duplicate is not a lost frame: it has no drop reason.
 */
static sint recv_decache(union recv_frame *precv_frame)
{
	struct sta_info *psta = precv_frame->u.hdr.psta;
	struct rx_pkt_attrib *pattrib = &precv_frame->u.hdr.attrib;
	u16 seq_ctrl = (u16)((pattrib->seq_num << 4) | (pattrib->frag_num & 0xf));
	struct rtw_rx_dup *prxseq;

	if (pattrib->priority > 15)
		return _FAIL;

	if (pattrib->qos) {
		if (IS_MCAST(pattrib->ra))
			prxseq = &psta->sta_recvpriv.bmc_tid_rxseq[pattrib->priority];
		else
			prxseq = &psta->sta_recvpriv.rxcache.tid_rxseq[pattrib->priority];
	} else {
		if (IS_MCAST(pattrib->ra))
			prxseq = &psta->sta_recvpriv.nonqos_bmc_rxseq;
		else
			prxseq = &psta->sta_recvpriv.nonqos_rxseq;
	}

	if (rtw_rx_dup(prxseq, precv_frame->u.hdr.trust, GetRetry(precv_frame->u.hdr.rx_data), seq_ctrl)) {
		psta->sta_stats.duplicate_cnt++;

		if (psta->sta_stats.duplicate_cnt % 100 == 0)
			RTW_DBG("%s: tid=%u seq=%d frag=%d\n", __func__
				, pattrib->priority, pattrib->seq_num, pattrib->frag_num);

		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" recv_decache _FAIL for sta="MAC_FMT"\n"
			, FUNC_ADPT_ARG(psta->padapter), MAC_ARG(psta->cmn.mac_addr));
		#endif
		return _FAIL;
	}

	return _SUCCESS;
}

/*#define DBG_RX_BMC_FRAME*/
static int recv_func_posthandle(_adapter *padapter, union recv_frame *prframe)
{
	int ret = _SUCCESS;
	struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
	struct recv_priv *precvpriv = &padapter->recvpriv;
	_queue *pfree_recv_queue = &padapter->recvpriv.free_recv_queue;
	struct recv_reorder_ctrl *preorder_ctrl;
	u16 seq_num;
	u8 trust;
#ifdef CONFIG_TDLS
	u8 *psnap_type, *pcategory;
#endif /* CONFIG_TDLS */

	DBG_COUNTER(padapter->rx_logs.core_rx_post);

	prframe = decryptor(padapter, prframe);
	if (prframe == NULL) {
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" decryptor: drop pkt\n"
			, FUNC_ADPT_ARG(padapter));
		#endif
		ret = _FAIL;
		DBG_COUNTER(padapter->rx_logs.core_rx_post_decrypt_err);
		goto _recv_data_drop;
	}

	/* from here on the frame is held to what its trust allows it */
	prframe->u.hdr.trust = rtw_rx_frame_trust(padapter, prframe);

	/* a duplicate: freed like the frames the address filters turn away, and not a drop */
	if (recv_decache(prframe) == _FAIL) {
		rtw_free_recvframe(prframe, pfree_recv_queue);
		ret = _FAIL;
		goto _exit_recv_func;
	}

#ifdef DBG_RX_BMC_FRAME
	if (IS_MCAST(pattrib->ra))
		RTW_INFO("%s =>"ADPT_FMT" Rx BC/MC from "MAC_FMT"\n", __func__, ADPT_ARG(padapter), MAC_ARG(pattrib->ta));
#endif

#if 0
	if (is_primary_adapter(padapter)) {
		RTW_INFO("+++\n");
		{
			int i;
			u8	*ptr = get_recvframe_data(prframe);
			for (i = 0; i < 140; i = i + 8)
				RTW_INFO("%02X:%02X:%02X:%02X:%02X:%02X:%02X:%02X:", *(ptr + i),
					*(ptr + i + 1), *(ptr + i + 2) , *(ptr + i + 3) , *(ptr + i + 4), *(ptr + i + 5), *(ptr + i + 6), *(ptr + i + 7));

		}
		RTW_INFO("---\n");
	}
#endif

	prframe = recvframe_chk_defrag(padapter, prframe);
	if (prframe == NULL)	{
		#ifdef DBG_RX_DROP_FRAME
		RTW_INFO("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" recvframe_chk_defrag: drop pkt\n"
			, FUNC_ADPT_ARG(padapter));
		#endif
		DBG_COUNTER(padapter->rx_logs.core_rx_post_defrag_err);
		/* queued or dropped (and counted) by the defrag code: not a received packet */
		ret = _FAIL;
		goto _recv_data_drop;
	}
	/* a reassembled MSDU is another recv_frame: the first fragment's */
	pattrib = &prframe->u.hdr.attrib;

#ifdef CONFIG_TDLS
	/* check TDLS frame */
	psnap_type = get_recvframe_data(prframe) + pattrib->hdrlen + pattrib->iv_len + SNAP_SIZE;
	pcategory = psnap_type + ETH_TYPE_LEN + PAYLOAD_TYPE_LEN;

	/* only if the frame holds LLC/SNAP, the type, the payload type and the category in front of its ICV */
	if (prframe->u.hdr.len >= pattrib->hdrlen + pattrib->iv_len + SNAP_SIZE
			+ ETH_TYPE_LEN + PAYLOAD_TYPE_LEN + 1 + pattrib->icv_len &&
	    (_rtw_memcmp(psnap_type, SNAP_ETH_TYPE_TDLS, ETH_TYPE_LEN)) &&
	    ((*pcategory == RTW_WLAN_CATEGORY_TDLS) || (*pcategory == RTW_WLAN_CATEGORY_P2P))) {
		/*
		 * Only a frame its link vouches for: the handlers act on a frame
		 * at once (a direct link set up, one torn down), and the gate
		 * that turns an unprotected frame away on a link with a key for
		 * it (rtw_rx_gate()) and the replay check of the reordering come
		 * only after them.
		 */
		if (prframe->u.hdr.trust != RTW_RX_TRUSTED) {
			rtw_rx_drop(&padapter->recvpriv, prframe->u.hdr.trust == RTW_RX_STALE ? RTW_RX_DROP_REPLAY : RTW_RX_DROP_PLAINTEXT);
			rtw_free_recvframe(prframe, pfree_recv_queue);
			ret = _FAIL;
			goto _exit_recv_func;
		}
		if (OnTDLS(padapter, prframe) == _FAIL) {
			rtw_free_recvframe(prframe, pfree_recv_queue);
			ret = _FAIL;
			goto _exit_recv_func;
		}
	}
#endif /* CONFIG_TDLS */

	count_rx_stats(padapter, prframe, NULL);

#ifdef CONFIG_WAPI_SUPPORT
	rtw_wapi_update_info(padapter, prframe);
#endif

#if defined(CONFIG_80211N_HT) && defined(CONFIG_RECV_REORDERING_CTRL)
	/* including perform A-MPDU Rx Ordering Buffer Control */
	ret = recv_indicatepkt_reorder(padapter, prframe);
	if (ret == _FAIL) {
		/*
		 * prframe, not the frame this function was called with: after
		 * reassembly that one is the last fragment, already freed, and
		 * prframe the MSDU.
		 */
		rtw_free_recvframe(prframe, pfree_recv_queue);
		goto _recv_data_drop;
	} else if (ret == RTW_RX_HANDLED) /* queued OR indicated in order */
		goto _exit_recv_func;
#endif

	/* what the notes need, taken before the delivery frees the frame */
	preorder_ctrl = prframe->u.hdr.preorder_ctrl;
	seq_num = pattrib->seq_num;
	trust = prframe->u.hdr.trust;
	recv_set_iseq_before_mpdu_process(preorder_ctrl, seq_num, __func__);
	ret = recv_process_mpdu(padapter, prframe);
	recv_set_iseq_after_mpdu_process(preorder_ctrl, seq_num, __func__);
	if (ret == _FAIL)
		goto _recv_data_drop;
	/* gone up, past the replay check: a session that begins now starts after it */
	rtw_rx_reorder_note_trusted(preorder_ctrl, trust, seq_num);

_exit_recv_func:
	return ret;

_recv_data_drop:
	precvpriv->dbg_rx_drop_count++;
	return ret;
}

/*
 * A frame leaves uc_swdec_pending_queue. It was validated when it arrived,
 * and it keeps its station and pointers into it from then; the station may
 * have been freed since, and its entry given to another peer. So it is bound
 * again: it goes on only into the station it was validated against, and its
 * packet number is noted against the key that station has now. The frame
 * was left encrypted by the MAC (nothing else is parked), so software
 * decryption with the key in place is the next thing that happens to it.
 */
static int rtw_rx_park_release(_adapter *padapter, union recv_frame *rframe)
{
	struct sta_info *psta = rtw_get_stainfo(&padapter->stapriv, rframe->u.hdr.attrib.ta);

	if (!rtw_rx_park_release_ok(rframe->u.hdr.psta, psta)) {
		rtw_rx_drop(&padapter->recvpriv, RTW_RX_DROP_NO_KEY);
		rtw_free_recvframe(rframe, &padapter->recvpriv.free_recv_queue);
		return _FAIL;
	}
	if (rtw_rx_pn_note(padapter, rframe, psta) != _SUCCESS) {
		rtw_free_recvframe(rframe, &padapter->recvpriv.free_recv_queue);
		return _FAIL;
	}
	return recv_func_posthandle(padapter, rframe);
}

int recv_func(_adapter *padapter, union recv_frame *rframe)
{
	int ret;
	struct rx_pkt_attrib *prxattrib = &rframe->u.hdr.attrib;
	struct recv_priv *recvpriv = &padapter->recvpriv;
	struct security_priv *psecuritypriv = &padapter->securitypriv;
	struct mlme_priv *mlmepriv = &padapter->mlmepriv;
	enum rtw_rx_mon_walk_res fix;
	u8 rx_monitor;
#ifdef CONFIG_CUSTOMER_ALIBABA_GENERAL
	u8 type;
	u8 *ptr = rframe->u.hdr.rx_data;
#endif
	/* read once: the treatment of a frame walked for a monitor interface goes by it too */
	rx_monitor = check_fwstate(mlmepriv, WIFI_MONITOR_STATE) ? 1 : 0;
	if (rx_monitor) {
		/* monitor mode: a frame that did not reach the stack is not received */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 24))
		ret = recv_frame_monitor(padapter, rframe);
#else
		ret = _SUCCESS;
#endif
		goto exit;
	}

	/*
	 * A frame the walk of its transfer handed on for a monitor interface,
	 * here at one that is not (the mode changed since, or the frame is
	 * another interface's; rtw_rx_mon_walk.h): what the walk does for this
	 * interface is done here, ahead of the receive path. An FCS or ICV
	 * error is dropped and counted as the walk counts it, and the FCS
	 * comes off.
	 */
	fix = rtw_rx_mon_walk_fix(rx_monitor, prxattrib->for_monitor, prxattrib->crc_err, prxattrib->icv_err, prxattrib->fcs_kept);
	if (fix == RTW_RX_MON_WALK_CRC_ERR || fix == RTW_RX_MON_WALK_ICV_ERR) {
		rtw_rx_drop(&padapter->recvpriv, fix == RTW_RX_MON_WALK_CRC_ERR ? RTW_RX_SKIP_CRC_ERR : RTW_RX_SKIP_ICV_ERR);
		rtw_free_recvframe(rframe, &padapter->recvpriv.free_recv_queue);
		ret = _FAIL;
		goto exit;
	}
	if (fix == RTW_RX_MON_WALK_TRIM) {
		recvframe_pull_tail(rframe, prxattrib->fcs_kept);
		prxattrib->pkt_len -= prxattrib->fcs_kept;
	}
#ifdef CONFIG_CUSTOMER_ALIBABA_GENERAL
	type = GetFrameType(ptr);
	if ((type == WIFI_DATA_TYPE)&& check_fwstate(mlmepriv, WIFI_STATION_STATE)) {
		struct wlan_network *cur_network = &(mlmepriv->cur_network);
		if ( _rtw_memcmp(get_addr2_ptr(ptr), cur_network->network.MacAddress, ETH_ALEN)==0) {
			recv_frame_monitor(padapter, rframe);
			ret = _SUCCESS;
			goto exit;
		}
	}
#endif
		/*
		 * check if need to handle uc_swdec_pending_queue. Nearly always
		 * empty: look before taking its lock for every received frame; a
		 * frame queued this instant is found by the next one.
		 */
		if (check_fwstate(mlmepriv, WIFI_STATION_STATE) && psecuritypriv->busetkipkey
		    && !_rtw_queue_empty(&padapter->recvpriv.uc_swdec_pending_queue)) {
			union recv_frame *pending_frame;
			int cnt = 0;

			while ((pending_frame = rtw_alloc_recvframe(&padapter->recvpriv.uc_swdec_pending_queue))) {
				cnt++;
				DBG_COUNTER(padapter->rx_logs.core_rx_dequeue);
				rtw_rx_park_release(padapter, pending_frame);
			}

			if (cnt)
				RTW_INFO(FUNC_ADPT_FMT" dequeue %d from uc_swdec_pending_queue\n",
					 FUNC_ADPT_ARG(padapter), cnt);
		}

	DBG_COUNTER(padapter->rx_logs.core_rx);
	ret = recv_func_prehandle(padapter, rframe);

	if (ret == _SUCCESS) {

		/* check if need to enqueue into uc_swdec_pending_queue*/
		if (rtw_rx_park_wanted(check_fwstate(mlmepriv, WIFI_STATION_STATE), IS_MCAST(prxattrib->ra),
				       prxattrib->encrypt == _TKIP_ || prxattrib->encrypt == _AES_,
				       prxattrib->bdecrypted,
				       psecuritypriv->ndisauthtype == Ndis802_11AuthModeWPAPSK,
				       psecuritypriv->busetkipkey)) {
			DBG_COUNTER(padapter->rx_logs.core_rx_enqueue);
			rtw_enqueue_recvframe(rframe, &padapter->recvpriv.uc_swdec_pending_queue);
			/* RTW_INFO("%s: no key, enqueue uc_swdec_pending_queue\n", __func__); */

			if (recvpriv->free_recvframe_cnt < NR_RECVFRAME / 4) {
				/* to prevent from recvframe starvation, get recvframe from uc_swdec_pending_queue to free_recvframe_cnt */
				rframe = rtw_alloc_recvframe(&padapter->recvpriv.uc_swdec_pending_queue);
				if (rframe)
					ret = rtw_rx_park_release(padapter, rframe);
			}
			goto exit;
		}

		ret = recv_func_posthandle(padapter, rframe);
	}

exit:
	return ret;
}


s32 rtw_recv_entry(union recv_frame *precvframe)
{
	_adapter *padapter;
	struct recv_priv *precvpriv;
	s32 ret = _SUCCESS;



	padapter = precvframe->u.hdr.adapter;

	precvpriv = &padapter->recvpriv;


	ret = recv_func(padapter, precvframe);
	if (ret == _FAIL) {
		goto _recv_entry_drop;
	}


	precvpriv->rx_pkts++;


	return ret;

_recv_entry_drop:

#ifdef CONFIG_MP_INCLUDED
	if (padapter->registrypriv.mp_mode == 1)
		padapter->mppriv.rx_pktloss = rtw_rx_dropped(precvpriv);
#endif



	return ret;
}

#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
static void rtw_signal_stat_timer_hdl(void *ctx)
{
	_adapter *adapter = (_adapter *)ctx;
	struct recv_priv *recvpriv = &adapter->recvpriv;

	u32 tmp_s, tmp_q;
	u8 avg_signal_strength = 0;
	u8 avg_signal_qual = 0;
	u32 num_signal_strength = 0;
	u32 num_signal_qual = 0;
	u8 ratio_pre_stat = 0, ratio_curr_stat = 0, ratio_total = 0, ratio_profile = SIGNAL_STAT_CALC_PROFILE_0;

	if (adapter->recvpriv.is_signal_dbg) {
		/* update the user specific value, signal_strength_dbg, to signal_strength, rssi */
		adapter->recvpriv.signal_strength = adapter->recvpriv.signal_strength_dbg;
		adapter->recvpriv.rssi = (s8)translate_percentage_to_dbm((u8)adapter->recvpriv.signal_strength_dbg);
	} else {

		if (recvpriv->signal_strength_data.update_req == 0) { /* update_req is clear, means we got rx */
			avg_signal_strength = recvpriv->signal_strength_data.avg_val;
			num_signal_strength = recvpriv->signal_strength_data.total_num;
			/* after avg_vals are accquired, we can re-stat the signal values */
			recvpriv->signal_strength_data.update_req = 1;
		}

		if (recvpriv->signal_qual_data.update_req == 0) { /* update_req is clear, means we got rx */
			avg_signal_qual = recvpriv->signal_qual_data.avg_val;
			num_signal_qual = recvpriv->signal_qual_data.total_num;
			/* after avg_vals are accquired, we can re-stat the signal values */
			recvpriv->signal_qual_data.update_req = 1;
		}

		if (num_signal_strength == 0) {
			if (rtw_get_on_cur_ch_time(adapter) == 0
			    || rtw_get_passing_time_ms(rtw_get_on_cur_ch_time(adapter)) < 2 * adapter->mlmeextpriv.mlmext_info.bcn_interval
			   )
				goto set_timer;
		}

		if (check_fwstate(&adapter->mlmepriv, _FW_UNDER_SURVEY) == _TRUE
		    || check_fwstate(&adapter->mlmepriv, _FW_LINKED) == _FALSE
		   )
			goto set_timer;

#ifdef CONFIG_CONCURRENT_MODE
		if (rtw_mi_buddy_check_fwstate(adapter, _FW_UNDER_SURVEY) == _TRUE)
			goto set_timer;
#endif

		if (RTW_SIGNAL_STATE_CALC_PROFILE < SIGNAL_STAT_CALC_PROFILE_MAX)
			ratio_profile = RTW_SIGNAL_STATE_CALC_PROFILE;

		ratio_pre_stat = signal_stat_calc_profile[ratio_profile][0];
		ratio_curr_stat = signal_stat_calc_profile[ratio_profile][1];
		ratio_total = ratio_pre_stat + ratio_curr_stat;

		/* update value of signal_strength, rssi, signal_qual */
		tmp_s = (ratio_curr_stat * avg_signal_strength + ratio_pre_stat * recvpriv->signal_strength);
		if (tmp_s % ratio_total)
			tmp_s = tmp_s / ratio_total + 1;
		else
			tmp_s = tmp_s / ratio_total;
		if (tmp_s > 100)
			tmp_s = 100;

		tmp_q = (ratio_curr_stat * avg_signal_qual + ratio_pre_stat * recvpriv->signal_qual);
		if (tmp_q % ratio_total)
			tmp_q = tmp_q / ratio_total + 1;
		else
			tmp_q = tmp_q / ratio_total;
		if (tmp_q > 100)
			tmp_q = 100;

		recvpriv->signal_strength = tmp_s;
		recvpriv->rssi = (s8)translate_percentage_to_dbm(tmp_s);
		recvpriv->signal_qual = tmp_q;

#if defined(DBG_RX_SIGNAL_DISPLAY_PROCESSING) && 1
		RTW_INFO(FUNC_ADPT_FMT" signal_strength:%3u, rssi:%3d, signal_qual:%3u"
			 ", num_signal_strength:%u, num_signal_qual:%u"
			 ", on_cur_ch_ms:%d"
			 "\n"
			 , FUNC_ADPT_ARG(adapter)
			 , recvpriv->signal_strength
			 , recvpriv->rssi
			 , recvpriv->signal_qual
			 , num_signal_strength, num_signal_qual
			, rtw_get_on_cur_ch_time(adapter) ? rtw_get_passing_time_ms(rtw_get_on_cur_ch_time(adapter)) : 0
			);
#endif
	}

set_timer:
	rtw_set_signal_stat_timer(recvpriv);

}
#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */

static void rx_process_rssi(_adapter *padapter, union recv_frame *prframe)
{
	struct rx_pkt_attrib *pattrib = &prframe->u.hdr.attrib;
#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
	struct signal_stat *signal_stat = &padapter->recvpriv.signal_strength_data;
#else /* CONFIG_NEW_SIGNAL_STAT_PROCESS */
	u32 last_rssi, tmp_val;
#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */

	/* RTW_INFO("process_rssi=> pattrib->rssil(%d) signal_strength(%d)\n ",pattrib->recv_signal_power,pattrib->signal_strength); */
	/* if(pRfd->Status.bPacketToSelf || pRfd->Status.bPacketBeacon) */
	{
#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
		if (signal_stat->update_req) {
			signal_stat->total_num = 0;
			signal_stat->total_val = 0;
			signal_stat->update_req = 0;
		}

		signal_stat->total_num++;
		signal_stat->total_val  += pattrib->phy_info.signal_strength;
		signal_stat->avg_val = signal_stat->total_val / signal_stat->total_num;
#else /* CONFIG_NEW_SIGNAL_STAT_PROCESS */

		/* Adapter->RxStats.RssiCalculateCnt++;	 */ /* For antenna Test */
		if (padapter->recvpriv.signal_strength_data.total_num++ >= PHY_RSSI_SLID_WIN_MAX) {
			padapter->recvpriv.signal_strength_data.total_num = PHY_RSSI_SLID_WIN_MAX;
			last_rssi = padapter->recvpriv.signal_strength_data.elements[padapter->recvpriv.signal_strength_data.index];
			padapter->recvpriv.signal_strength_data.total_val -= last_rssi;
		}
		padapter->recvpriv.signal_strength_data.total_val  += pattrib->phy_info.signal_strength;

		padapter->recvpriv.signal_strength_data.elements[padapter->recvpriv.signal_strength_data.index++] = pattrib->phy_info.signal_strength;
		if (padapter->recvpriv.signal_strength_data.index >= PHY_RSSI_SLID_WIN_MAX)
			padapter->recvpriv.signal_strength_data.index = 0;


		tmp_val = padapter->recvpriv.signal_strength_data.total_val / padapter->recvpriv.signal_strength_data.total_num;

		if (padapter->recvpriv.is_signal_dbg) {
			padapter->recvpriv.signal_strength = padapter->recvpriv.signal_strength_dbg;
			padapter->recvpriv.rssi = (s8)translate_percentage_to_dbm(padapter->recvpriv.signal_strength_dbg);
		} else {
			padapter->recvpriv.signal_strength = tmp_val;
			padapter->recvpriv.rssi = (s8)translate_percentage_to_dbm(tmp_val);
		}

#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */
	}
}

static void rx_process_link_qual(_adapter *padapter, union recv_frame *prframe)
{
	struct rx_pkt_attrib *pattrib;
#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
	struct signal_stat *signal_stat;
#else /* CONFIG_NEW_SIGNAL_STAT_PROCESS */
	u32 last_evm = 0, tmpVal;
#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */

	if (prframe == NULL || padapter == NULL)
		return;

	pattrib = &prframe->u.hdr.attrib;
#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
	signal_stat = &padapter->recvpriv.signal_qual_data;
#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */

	/* RTW_INFO("process_link_qual=> pattrib->signal_qual(%d)\n ",pattrib->signal_qual); */

#ifdef CONFIG_NEW_SIGNAL_STAT_PROCESS
	if (signal_stat->update_req) {
		signal_stat->total_num = 0;
		signal_stat->total_val = 0;
		signal_stat->update_req = 0;
	}

	signal_stat->total_num++;
	signal_stat->total_val  += pattrib->phy_info.signal_quality;
	signal_stat->avg_val = signal_stat->total_val / signal_stat->total_num;

#else /* CONFIG_NEW_SIGNAL_STAT_PROCESS */
	if (pattrib->phy_info.signal_quality != 0) {
		/*  */
		/* 1. Record the general EVM to the sliding window. */
		/*  */
		if (padapter->recvpriv.signal_qual_data.total_num++ >= PHY_LINKQUALITY_SLID_WIN_MAX) {
			padapter->recvpriv.signal_qual_data.total_num = PHY_LINKQUALITY_SLID_WIN_MAX;
			last_evm = padapter->recvpriv.signal_qual_data.elements[padapter->recvpriv.signal_qual_data.index];
			padapter->recvpriv.signal_qual_data.total_val -= last_evm;
		}
		padapter->recvpriv.signal_qual_data.total_val += pattrib->phy_info.signal_quality;

		padapter->recvpriv.signal_qual_data.elements[padapter->recvpriv.signal_qual_data.index++] = pattrib->phy_info.signal_quality;
		if (padapter->recvpriv.signal_qual_data.index >= PHY_LINKQUALITY_SLID_WIN_MAX)
			padapter->recvpriv.signal_qual_data.index = 0;


		/* <1> Showed on UI for user, in percentage. */
		tmpVal = padapter->recvpriv.signal_qual_data.total_val / padapter->recvpriv.signal_qual_data.total_num;
		padapter->recvpriv.signal_qual = (u8)tmpVal;

	}
#endif /* CONFIG_NEW_SIGNAL_STAT_PROCESS */
}

void rx_process_phy_info(_adapter *padapter, union recv_frame *rframe)
{
	/* Check RSSI */
	rx_process_rssi(padapter, rframe);

	/* Check PWDB */
	/* process_PWDB(padapter, rframe); */

	/* UpdateRxSignalStatistics8192C(Adapter, pRfd); */

	/* Check EVM */
	rx_process_link_qual(padapter, rframe);
	rtw_store_phy_info(padapter, rframe);
}

/*
 * @foreign: a frame the station's own receive filter would not have taken,
 * here only for a monitor vif beside the station (rtw_mon_sniff.h). Its PHY
 * status is worked out for the vif's radiotap header and accounted to no
 * one: the signal statistics of the station and of the link see the frames
 * they saw without the vif, not the access point's frames to other stations
 * or the acknowledgments it sends them.
 */
static void rx_query_phy_status_of(
	union recv_frame	*precvframe,
	u8 *pphy_status, bool foreign)
{
	PADAPTER			padapter = precvframe->u.hdr.adapter;
	struct rx_pkt_attrib	*pattrib = &precvframe->u.hdr.attrib;
	HAL_DATA_TYPE		*pHalData = GET_HAL_DATA(padapter);
	struct phydm_phyinfo_struct *p_phy_info = &pattrib->phy_info;
	u8					*wlanhdr;
	struct phydm_perpkt_info_struct pkt_info;
	const u8 *ta, *ra, *bssid;
	u8 is_ra_bmc;
	struct sta_priv *pstapriv;
	struct sta_info *psta = NULL;
	struct recv_priv  *precvpriv = &padapter->recvpriv;
	/* _irqL		irqL; */

	pkt_info.is_packet_match_bssid = _FALSE;
	pkt_info.is_packet_to_self = _FALSE;
	pkt_info.is_packet_beacon = _FALSE;
	pkt_info.ppdu_cnt = pattrib->ppdu_cnt;
	pkt_info.station_id = 0xFF;

	wlanhdr = get_recvframe_data(precvframe);

	/*
	 * This runs before any validation of the frame, in monitor mode on
	 * frames with FCS errors too: the receiver address is always there
	 * (the aggregate parser hands on nothing shorter), the transmitter
	 * and the BSSID only if the frame is long enough to hold them.
	 */
	ta = rtw_rx_frame_ta(wlanhdr, precvframe->u.hdr.len);
	bssid = rtw_rx_frame_bssid(wlanhdr, precvframe->u.hdr.len);
	ra = get_ra(wlanhdr);
	is_ra_bmc = IS_MCAST(ra);

	if (!ta || foreign) {
		/* no transmitter, or not a frame of this station: no station to account the frame to */
	} else if (IS_MCAST(ta)) {
		/*
		 * A group transmitter address is nobody's: every lookup of one
		 * finds the one entry the interface keeps for all group
		 * addresses, which is no station to account a frame to. The
		 * validation that follows refuses such a frame.
		 */
		psta = NULL;
	} else if (_rtw_memcmp(adapter_mac_addr(padapter), ta, ETH_ALEN) == _TRUE) {
		static systime start_time = 0;

#if 0 /*For debug */
		if (IsFrameTypeCtrl(wlanhdr)) {
			RTW_INFO("-->Control frame: Y\n");
			RTW_INFO("-->pkt_len: %d\n", pattrib->pkt_len);
			RTW_INFO("-->Sub Type = 0x%X\n", get_frame_sub_type(wlanhdr));
		}

		/* Dump first 40 bytes of header */
		int i = 0;

		for (i = 0; i < 40; i++)
			RTW_INFO("%d: %X\n", i, *((u8 *)wlanhdr + i));

		RTW_INFO("\n");
#endif

		if ((start_time == 0) || (rtw_get_passing_time_ms(start_time) > 5000)) {
			RTW_PRINT("Warning!!! %s: Confilc mac addr!!\n", __func__);
			start_time = rtw_get_current_time();
		}
		precvpriv->dbg_rx_conflic_mac_addr_cnt++;
	} else {
		pstapriv = &padapter->stapriv;
		psta = rtw_get_stainfo(pstapriv, ta);
		if (psta)
			pkt_info.station_id = psta->cmn.mac_id;
	}

	pkt_info.is_packet_match_bssid = bssid && !foreign
		&& (!pattrib->icv_err) && (!pattrib->crc_err)
		&& ((!MLME_IS_MESH(padapter) && _rtw_memcmp(bssid, get_bssid(&padapter->mlmepriv), ETH_ALEN))
			|| (MLME_IS_MESH(padapter) && psta));

	pkt_info.is_to_self = !foreign && (!pattrib->icv_err) && (!pattrib->crc_err)
		&& _rtw_memcmp(ra, adapter_mac_addr(padapter), ETH_ALEN);

	pkt_info.is_packet_to_self = pkt_info.is_packet_match_bssid
		&& _rtw_memcmp(ra, adapter_mac_addr(padapter), ETH_ALEN);

	pkt_info.is_packet_beacon = pkt_info.is_packet_match_bssid
				 && (get_frame_sub_type(wlanhdr) == WIFI_BEACON);

	pkt_info.data_rate = pattrib->data_rate;

	odm_phy_status_query(&pHalData->odmpriv, p_phy_info, pphy_status, &pkt_info);

	/* If bw is initial value, get from phy status */
	if (pattrib->bw == CHANNEL_WIDTH_MAX)
		pattrib->bw = p_phy_info->band_width;

	/*
	 * After the width is known. For a unicast data frame the rate and the
	 * width go into the station's entry as they came, in one store beside
	 * the rate's own (a reader sees one frame's pair): what they say is
	 * worked out when a station dump asks, not here per frame.
	 */
	if (psta && IsFrameTypeData(wlanhdr)) {
		if (is_ra_bmc)
			psta->curr_rx_rate_bmc = pattrib->data_rate;
		else {
			psta->curr_rx_rate = pattrib->data_rate;
			WRITE_ONCE(psta->rx_rate_bw, rtw_rx_rate_raw(pattrib->data_rate, pattrib->bw));
		}
	}

	{
		precvframe->u.hdr.psta = NULL;
		if (padapter->registrypriv.mp_mode != 1) {
			if ((!MLME_IS_MESH(padapter) && pkt_info.is_packet_match_bssid)
				|| (MLME_IS_MESH(padapter) && psta)) {
				if (psta) {
					precvframe->u.hdr.psta = psta;
					rx_process_phy_info(padapter, precvframe);
				}
			} else if (pkt_info.is_packet_to_self || pkt_info.is_packet_beacon) {
				if (psta)
					precvframe->u.hdr.psta = psta;
				rx_process_phy_info(padapter, precvframe);
			}
		} else {
#ifdef CONFIG_MP_INCLUDED
			if (padapter->mppriv.brx_filter_beacon == _TRUE) {
				if (pkt_info.is_packet_beacon) {
					RTW_INFO("in MP Rx is_packet_beacon\n");
					if (psta)
						precvframe->u.hdr.psta = psta;
					rx_process_phy_info(padapter, precvframe);
				}
			} else 
#endif
			{
					if (psta)
						precvframe->u.hdr.psta = psta;
					rx_process_phy_info(padapter, precvframe);
			}
		}
	}

	/*
	 * Per-chain signal of the station, for the station queries: only of
	 * a frame without CRC or ICV error that was accounted to a station
	 * above. A frame without per-chain values (CCK) leaves the last ones
	 * in place.
	 */
	psta = precvframe->u.hdr.psta;
	if (psta && !pattrib->crc_err && !pattrib->icv_err) {
		s8 chain_signal[RTW_CHAIN_SIGNAL_NUM];
		u8 chain_mask, i;

		chain_mask = rtw_chain_signal_pick(pattrib->data_rate,
			pHalData->odmpriv.rx_ant_status,
			p_phy_info->rx_pwr, chain_signal);
		if (chain_mask) {
			for (i = 0; i < RTW_CHAIN_SIGNAL_NUM; i++)
				if (chain_mask & BIT(i))
					psta->rx_chain_signal[i] = chain_signal[i];
			psta->rx_chain_mask = chain_mask;
		}
	}

	rtw_odm_parse_rx_phy_status_chinfo(precvframe, pphy_status);
}

void rx_query_phy_status(union recv_frame *precvframe, u8 *pphy_status)
{
	rx_query_phy_status_of(precvframe, pphy_status, false);
}
/*
* Increase and check if the continual_no_rx_packet of this @param pmlmepriv is larger than MAX_CONTINUAL_NORXPACKET_COUNT
* @return _TRUE:
* @return _FALSE:
*/
int rtw_inc_and_chk_continual_no_rx_packet(struct sta_info *sta, int tid_index)
{

	int ret = _FALSE;
	int value = ATOMIC_INC_RETURN(&sta->continual_no_rx_packet[tid_index]);

	if (value >= MAX_CONTINUAL_NORXPACKET_COUNT)
		ret = _TRUE;

	return ret;
}

/*
* Set the continual_no_rx_packet of this @param pmlmepriv to 0
*/
void rtw_reset_continual_no_rx_packet(struct sta_info *sta, int tid_index)
{
	ATOMIC_SET(&sta->continual_no_rx_packet[tid_index], 0);
}

u8 adapter_allow_bmc_data_rx(_adapter *adapter)
{
	if (check_fwstate(&adapter->mlmepriv, WIFI_MONITOR_STATE | WIFI_MP_STATE) == _TRUE)
		return 1;

	if (MLME_IS_AP(adapter))
		return 0;

	if (rtw_linked_check(adapter) == _FALSE)
		return 0;

	return 1;
}

/*
 * Whether this PPDU's PHY status is worked out: past a few dozen data PPDUs
 * a tenth of a second a station keeps one in four, except while a monitor
 * vif beside it takes a copy of each frame (@sniff). The rule and why are in
 * rtw_rx_physt.h.
 */
static bool rx_phy_status_wanted(_adapter *adapter, const u8 *wlanhdr, enum rtw_mon_sniff_rx sniff)
{
	return rtw_rx_physt_wanted(GetFrameType(wlanhdr) == WIFI_DATA_TYPE, MLME_IS_STA(adapter),
				   MLME_IS_MONITOR(adapter), adapter->registrypriv.mp_mode != 0, sniff,
				   &adapter->recvpriv.rx_physt_gate, rtw_get_current_time(),
				   rtw_ms_to_systime(100));
}

/*
 * A monitor vif beside a station (rtw_mon_sniff.h): what is done with this
 * frame, and in *@flags the state it was decided on. Without a vif this is
 * two reads. The deadline of a close is cleared by the first frame behind
 * it, so that it cannot come true again when the counter wraps; a close in
 * between has written a new one, which stays.
 */
static enum rtw_mon_sniff_rx rx_mon_sniff_mode(_adapter *adapter, u8 *flags)
{
	HAL_DATA_TYPE *hal = GET_HAL_DATA(adapter);
	unsigned long until;
	bool draining = false;

	/* pairs with the release of the open (the saved maps) and of the close (the deadline) */
	*flags = smp_load_acquire(&hal->mon_sniff);
	if (!(*flags & RTW_MON_SNIFF_OPEN)) {
		until = READ_ONCE(hal->mon_sniff_drain);
		if (likely(!until))
			return RTW_MON_SNIFF_RX_OFF;
		if (rtw_mon_sniff_drained(jiffies, until)) {
			cmpxchg(&hal->mon_sniff_drain, until, 0);
			return RTW_MON_SNIFF_RX_OFF;
		}
		draining = true;
	}

	return rtw_mon_sniff_rx_mode(*flags, draining,
				     MLME_IS_MONITOR(adapter) || adapter->registrypriv.mp_mode != 0);
}

/* Would the MAC have handed the frame to the station without the overlay? */
static bool rx_mon_sniff_sta_takes(_adapter *adapter, union recv_frame *rframe, u8 flags)
{
	HAL_DATA_TYPE *hal = GET_HAL_DATA(adapter);
	struct rtw_mon_sniff_sta sta;

	sta.mac = adapter_mac_addr(adapter);
	/* the BSSID the MAC checks against: of the AP being joined, then of the link */
	sta.bssid = get_my_bssid(&adapter->mlmeextpriv.mlmext_info.network);
	sta.link = (get_fwstate(&adapter->mlmepriv) & (_FW_LINKED | _FW_UNDER_LINKING)) != 0;
	sta.bmc_data = adapter_allow_bmc_data_rx(adapter) != 0;
	sta.map0 = READ_ONCE(hal->mon_sniff_map0);
	sta.map1 = READ_ONCE(hal->mon_sniff_map1);
	sta.flags = flags;

	return rtw_mon_sniff_sta_takes(rframe->u.hdr.rx_data, rframe->u.hdr.len, &sta);
}

/*
 * The vif's copy of a frame received beside a station: a frame of its own
 * with the vif's radiotap header (its A-MPDU rule steps, as on every frame
 * the vif takes in monitor mode), taken here, before the station's receive
 * path changes or frees the frame. One allocation and one copy per frame,
 * only while the vif is up; without memory the vif counts a drop. An
 * adapter that is stopping delivers nothing, as in monitor mode.
 */
static void rx_mon_sniff_copy(_adapter *padapter, union recv_frame *rframe)
{
	struct sk_buff *skb, *unused;
	u32 len = rframe->u.hdr.len;

	if (RTW_CANNOT_RUN(padapter) || !rtw_mon_vif_takes(padapter))
		return;

	skb = __dev_alloc_skb(RTW_RX_RTAP_MAX_LEN + len, GFP_ATOMIC);
	if (skb) {
		skb_reserve(skb, RTW_RX_RTAP_MAX_LEN);
		memcpy(skb_put(skb, len), rframe->u.hdr.rx_data, len);
		if (fill_radiotap_hdr(padapter, rframe, (u8 *)skb, RTW_MON_FCSFAIL_VIF, &unused) == _FAIL) {
			dev_kfree_skb_any(skb);
			skb = NULL;
		}
	}
	rtw_mon_vif_rx_copy(padapter, skb);
}

s32 pre_recv_entry(union recv_frame *precvframe, u8 *pphy_status)
{
	s32 ret = _SUCCESS;
	u8 *pbuf = precvframe->u.hdr.rx_data;
	u8 *pda = get_ra(pbuf);
	u8 ra_is_bmc = IS_MCAST(pda);
	_adapter *primary_padapter = precvframe->u.hdr.adapter;
	enum rtw_mon_sniff_rx sniff = RTW_MON_SNIFF_RX_OFF;
	u8 sniff_flags = 0;
#ifdef CONFIG_CONCURRENT_MODE
	_adapter *iface = NULL;
#endif

	/*
	 * A monitor vif beside a station: the receive filter is open for the
	 * vif, so the station's own filter is applied here, ahead of everything
	 * that acts on a frame. One the station would not have got is the
	 * vif's alone: copied to it with its PHY status, or just dropped while
	 * the close drains, and never handed on. A frame with an FCS or ICV
	 * error is none of the overlay's (a station's filter takes none): it
	 * goes the way it always went.
	 */
	if (!precvframe->u.hdr.attrib.crc_err && !precvframe->u.hdr.attrib.icv_err)
		sniff = rx_mon_sniff_mode(primary_padapter, &sniff_flags);
	if (sniff != RTW_MON_SNIFF_RX_OFF && !rx_mon_sniff_sta_takes(primary_padapter, precvframe, sniff_flags)) {
		/* open, not draining: the vif gets it */
		if (sniff != RTW_MON_SNIFF_RX_DRAIN) {
			if (pphy_status)
				rx_query_phy_status_of(precvframe, pphy_status, true);
			rx_mon_sniff_copy(primary_padapter, precvframe);
		}
		rtw_free_recvframe(precvframe, &primary_padapter->recvpriv.free_recv_queue);
		goto exit;
	}

#ifdef CONFIG_CONCURRENT_MODE
	#ifdef CONFIG_MP_INCLUDED
	if (rtw_mp_mode_check(primary_padapter))
		goto bypass_concurrent_hdl;
	#endif

	/* a CRC/ICV-error frame (monitor only) has an untrustworthy RA */
	if (precvframe->u.hdr.attrib.crc_err || precvframe->u.hdr.attrib.icv_err)
		goto bypass_concurrent_hdl;

	if (ra_is_bmc == _FALSE) { /*unicast packets*/
		iface = rtw_get_iface_by_macddr(primary_padapter , pda);
		if (NULL == iface) {
		#ifdef CONFIG_RTW_CFGVENDOR_RANDOM_MAC_OUI
			if (_rtw_memcmp(pda, adapter_pno_mac_addr(primary_padapter),
					ETH_ALEN) != _TRUE)
		#endif
			RTW_INFO("%s [WARN] Cannot find appropriate adapter - mac_addr : "MAC_FMT"\n", __func__, MAC_ARG(pda));
			/*rtw_warn_on(1);*/
		} else
			precvframe->u.hdr.adapter = iface;
	} else   /* Handle BC/MC Packets	*/
		rtw_mi_buddy_clone_bcmc_packet(primary_padapter, precvframe, pphy_status);
bypass_concurrent_hdl:
#endif /* CONFIG_CONCURRENT_MODE */
	if (primary_padapter->registrypriv.mp_mode != 1) {
		/* skip unnecessary bmc data frame for primary adapter */
		if (ra_is_bmc == _TRUE && GetFrameType(pbuf) == WIFI_DATA_TYPE
			&& !adapter_allow_bmc_data_rx(precvframe->u.hdr.adapter)
		) {
			rtw_free_recvframe(precvframe, &precvframe->u.hdr.adapter->recvpriv.free_recv_queue);
			goto exit;
		}
	}

	if (pphy_status) {
		if (rx_phy_status_wanted(precvframe->u.hdr.adapter, pbuf, sniff))
			rx_query_phy_status(precvframe, pphy_status);
		else /* as for the later MPDUs of an A-MPDU */
			precvframe->u.hdr.attrib.physt = 0;
	}
	/* the station's frame: the vif beside it gets its copy before the receive path has the frame */
	if (sniff == RTW_MON_SNIFF_RX_COPY)
		rx_mon_sniff_copy(primary_padapter, precvframe);
	ret = rtw_recv_entry(precvframe);

exit:
	return ret;
}

#ifdef CONFIG_RECV_THREAD_MODE
thread_return rtw_recv_thread(thread_context context)
{
	_adapter *adapter = (_adapter *)context;
	struct recv_priv *recvpriv = &adapter->recvpriv;
	s32 err = _SUCCESS;
#ifdef RTW_RECV_THREAD_HIGH_PRIORITY
#ifdef PLATFORM_LINUX
	struct sched_param param = { .sched_priority = 1 };

	sched_setscheduler(current, SCHED_FIFO, &param);
#endif /* PLATFORM_LINUX */
#endif /*RTW_RECV_THREAD_HIGH_PRIORITY*/
	thread_enter("RTW_RECV_THREAD");

	RTW_INFO(FUNC_ADPT_FMT" enter\n", FUNC_ADPT_ARG(adapter));

	do {
		err = _rtw_down_sema(&recvpriv->recv_sema);
		if (_FAIL == err) {
			RTW_ERR(FUNC_ADPT_FMT" down recv_sema fail!\n", FUNC_ADPT_ARG(adapter));
			goto exit;
		}

		if (RTW_CANNOT_RUN(adapter)) {
			RTW_DBG(FUNC_ADPT_FMT "- bDriverStopped(%s) bSurpriseRemoved(%s)\n",
				FUNC_ADPT_ARG(adapter),
				rtw_is_drv_stopped(adapter) ? "True" : "False",
				rtw_is_surprise_removed(adapter) ? "True" : "False");
			goto exit;
		}

		err = rtw_hal_recv_hdl(adapter);

		if (err == RTW_RFRAME_UNAVAIL
			|| err == RTW_RFRAME_PKT_UNAVAIL
		) {
			rtw_msleep_os(1);
			_rtw_up_sema(&recvpriv->recv_sema);
		}

		flush_signals_thread();

	} while (err != _FAIL);

exit:

	RTW_INFO(FUNC_ADPT_FMT " Exit\n", FUNC_ADPT_ARG(adapter));

	rtw_thread_wait_stop();

	return 0;
}
#endif /* CONFIG_RECV_THREAD_MODE */

#if DBG_RX_BH_TRACKING
void rx_bh_tk_set_stage(struct recv_priv *recv, u32 s)
{
	recv->rx_bh_stage = s;
}

void rx_bh_tk_set_buf(struct recv_priv *recv, void *buf, void *data, u32 dlen)
{
	if (recv->rx_bh_cbuf)
		recv->rx_bh_lbuf = recv->rx_bh_cbuf;
	recv->rx_bh_cbuf = buf;
	if (buf) {
		recv->rx_bh_cbuf_data = data;
		recv->rx_bh_cbuf_dlen = dlen;
		recv->rx_bh_buf_dq_cnt++;
	} else {
		recv->rx_bh_cbuf_data = NULL;
		recv->rx_bh_cbuf_dlen = 0;
	}
}

void rx_bh_tk_set_buf_pos(struct recv_priv *recv, void *pos)
{
	if (recv->rx_bh_cbuf) {
		recv->rx_bh_cbuf_pos = pos - recv->rx_bh_cbuf_data;
	} else {
		rtw_warn_on(1);
		recv->rx_bh_cbuf_pos = 0;
	}
}

void rx_bh_tk_set_frame(struct recv_priv *recv, void *frame)
{
	recv->rx_bh_cframe = frame;
}

void dump_rx_bh_tk(void *sel, struct recv_priv *recv)
{
	RTW_PRINT_SEL(sel, "[RXBHTK]s:%u, buf_dqc:%u, lbuf:%p, cbuf:%p, dlen:%u, pos:%u, cframe:%p\n"
		, recv->rx_bh_stage
		, recv->rx_bh_buf_dq_cnt
		, recv->rx_bh_lbuf
		, recv->rx_bh_cbuf
		, recv->rx_bh_cbuf_dlen
		, recv->rx_bh_cbuf_pos
		, recv->rx_bh_cframe
	);
}
#endif /* DBG_RX_BH_TRACKING */
