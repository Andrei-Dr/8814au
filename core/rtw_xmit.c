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
#define _RTW_XMIT_C_

#include <drv_types.h>
#include <rtw_tx_key.h>
#include <rtw_rx_body.h>	/* RTW_EAPOL_KEY_END */
#include <hal_data.h>
#ifdef PLATFORM_LINUX
#include <net/sock.h>
#endif
#include <rtw_inject_tstamp.h>

static u8 P802_1H_OUI[P80211_OUI_LEN] = { 0x00, 0x00, 0xf8 };
static u8 RFC1042_OUI[P80211_OUI_LEN] = { 0x00, 0x00, 0x00 };

static void _init_txservq(struct tx_servq *ptxservq)
{
	_rtw_init_listhead(&ptxservq->tx_pending);
	/* the queue's lock is one of the station entry's, set up with the pool */
	_rtw_init_listhead(&ptxservq->sta_pending.queue);
	ptxservq->qcnt = 0;
}


void	_rtw_init_sta_xmit_priv(struct sta_xmit_priv *psta_xmitpriv)
{


	/*
	 * Zeroed by the caller, except its locks, which are set up once with
	 * the pool and must not be zeroed or set up again here: a late holder
	 * may hold one (rtw_stainfo_zero()).
	 */

	/* for(i = 0 ; i < MAX_NUMBLKS; i++) */
	/*	_init_txservq(&(psta_xmitpriv->blk_q[i])); */

	_init_txservq(&psta_xmitpriv->be_q);
	_init_txservq(&psta_xmitpriv->bk_q);
	_init_txservq(&psta_xmitpriv->vi_q);
	_init_txservq(&psta_xmitpriv->vo_q);
	_rtw_init_listhead(&psta_xmitpriv->legacy_dz);
	_rtw_init_listhead(&psta_xmitpriv->apsd);


}

void rtw_init_xmit_block(_adapter *padapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);

	_rtw_spinlock_init(&dvobj->xmit_block_lock);
	dvobj->xmit_block = XMIT_BLOCK_NONE;

}
void rtw_free_xmit_block(_adapter *padapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);

	_rtw_spinlock_free(&dvobj->xmit_block_lock);
}

#ifdef RTW_MON_AGG_HOLD
/*
 * The hold of a transfer that was kept for company is over (softirq
 * context). The transfer may have left already because it was full, and
 * another kind may be collecting by now: that one is not this timer's.
 *
 * The entry took the frames with the interface up and the hardware
 * initialized. Either may have changed during the hold (the interface was
 * closed, inactive power save turned the MAC off), and nothing on those
 * paths waits for this timer: the frames are dropped then, as a frame is
 * that the entry meets in that state. They were counted as sent when they
 * were taken, like every frame that a TX state change catches between the
 * entry and the bus.
 */
static enum hrtimer_restart rtw_mon_agg_hold_timeout(struct hrtimer *timer)
{
	struct xmit_priv *pxmitpriv = container_of(timer, struct xmit_priv, mon_agg_hold_timer);
	_adapter *padapter = pxmitpriv->adapter;
	struct xmit_frame *first;
	_irqL irqL;

	_enter_critical_bh(&pxmitpriv->mon_agg_lock, &irqL);
	switch (rtw_mgnt_agg_timeout(pxmitpriv->mon_agg_open,
				     padapter->bup && rtw_is_hw_init_completed(padapter))) {
	case RTW_MGNT_AGG_TIMEOUT_SEND:
		rtw_hal_mgnt_agg_xmit(padapter);
		break;
	case RTW_MGNT_AGG_TIMEOUT_DROP:
		first = pxmitpriv->mon_agg_first;
		pxmitpriv->mon_agg_first = NULL;
		WRITE_ONCE(pxmitpriv->mon_agg_open, RTW_MON_AGG_CLOSED);
		rtw_free_xmitbuf(pxmitpriv, first->pxmitbuf);
		rtw_free_xmitframe(pxmitpriv, first);
		break;
	default:
		break;
	}
	_exit_critical_bh(&pxmitpriv->mon_agg_lock, &irqL);

	return HRTIMER_NORESTART;
}
#endif /* RTW_MON_AGG_HOLD */

s32	_rtw_init_xmit_priv(struct xmit_priv *pxmitpriv, _adapter *padapter)
{
	int i;
	int nbuf = 0, next = 0, ncmd = 0;	/* transmit buffers this call has allocated whole */
	struct xmit_buf *pxmitbuf;
	struct xmit_frame *pxframe;
	sint	res = _SUCCESS;


	/* We don't need to memset padapter->XXX to zero, because adapter is allocated by rtw_zvmalloc(). */
	/* _rtw_memset((unsigned char *)pxmitpriv, 0, sizeof(struct xmit_priv)); */

	_rtw_spinlock_init(&pxmitpriv->lock);
	_rtw_spinlock_init(&pxmitpriv->lock_sctx);
	_rtw_spinlock_init(&pxmitpriv->mon_agg_lock);
	pxmitpriv->mon_agg_first = NULL;
	pxmitpriv->mon_agg_open = RTW_MON_AGG_CLOSED;
	pxmitpriv->mon_agg_inflight = 0;
	ATOMIC_SET(&pxmitpriv->mon_ext_inflight, 0);
	ATOMIC_SET(&pxmitpriv->mon_agg_over, 0);
	ATOMIC_SET(&pxmitpriv->tx_frag_drop, 0);
	ATOMIC_SET(&pxmitpriv->tx_inject_req_ignored, 0);
	ATOMIC_SET(&pxmitpriv->tx_urb_err_transient, 0);
	ATOMIC_SET(&pxmitpriv->tx_urb_err_stall, 0);
	pxmitpriv->tx_urb_err_last = 0;
#ifdef PLATFORM_LINUX
	skb_queue_head_init(&pxmitpriv->mon_pend);
#endif
	_rtw_init_sema(&pxmitpriv->xmit_sema, 0);

	/*
	Please insert all the queue initializaiton using _rtw_init_queue below
	*/

	pxmitpriv->adapter = padapter;

	/*
	 * The blocks this call allocates. On the adapter of a virtual interface
	 * they start as the primary's pointers (the adapter is a copy of it):
	 * from here on what is not NULL is this call's own to take back.
	 */
	pxmitpriv->pallocated_frame_buf = NULL;
	pxmitpriv->pallocated_xmitbuf = NULL;
	pxmitpriv->xframe_ext_alloc_addr = NULL;
	pxmitpriv->pallocated_xmit_extbuf = NULL;

#ifdef RTW_MON_AGG_HOLD
#if RTW_HRTIMER_HAS_SETUP
	hrtimer_setup(&pxmitpriv->mon_agg_hold_timer, rtw_mon_agg_hold_timeout, CLOCK_MONOTONIC,
		      HRTIMER_MODE_REL_SOFT);
#else
	hrtimer_init(&pxmitpriv->mon_agg_hold_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL_SOFT);
	pxmitpriv->mon_agg_hold_timer.function = rtw_mon_agg_hold_timeout;
#endif
	pxmitpriv->mon_agg_hold_ready = 1;
#endif

	/* for(i = 0 ; i < MAX_NUMBLKS; i++) */
	/*	_rtw_init_queue(&pxmitpriv->blk_strms[i]); */

	_rtw_init_queue(&pxmitpriv->be_pending);
	_rtw_init_queue(&pxmitpriv->bk_pending);
	_rtw_init_queue(&pxmitpriv->vi_pending);
	_rtw_init_queue(&pxmitpriv->vo_pending);
	_rtw_init_queue(&pxmitpriv->bm_pending);

	/* _rtw_init_queue(&pxmitpriv->legacy_dz_queue); */
	/* _rtw_init_queue(&pxmitpriv->apsd_queue); */

	_rtw_init_queue(&pxmitpriv->free_xmit_queue);

	/*
	Please allocate memory with the sz = (struct xmit_frame) * NR_XMITFRAME,
	and initialize free_xmit_frame below.
	Please also apply  free_txobj to link_up all the xmit_frames...
	*/

	pxmitpriv->pallocated_frame_buf = rtw_zvmalloc(NR_XMITFRAME * sizeof(struct xmit_frame) + 4);

	if (pxmitpriv->pallocated_frame_buf  == NULL) {
		pxmitpriv->pxmit_frame_buf = NULL;
		res = _FAIL;
		goto exit;
	}
	pxmitpriv->pxmit_frame_buf = (u8 *)N_BYTE_ALIGMENT((SIZE_PTR)(pxmitpriv->pallocated_frame_buf), 4);
	/* pxmitpriv->pxmit_frame_buf = pxmitpriv->pallocated_frame_buf + 4 - */
	/*						((SIZE_PTR) (pxmitpriv->pallocated_frame_buf) &3); */

	pxframe = (struct xmit_frame *) pxmitpriv->pxmit_frame_buf;

	for (i = 0; i < NR_XMITFRAME; i++) {
		_rtw_init_listhead(&(pxframe->list));

		pxframe->padapter = padapter;
		pxframe->frame_tag = NULL_FRAMETAG;

		pxframe->pkt = NULL;

		pxframe->buf_addr = NULL;
		pxframe->pxmitbuf = NULL;

		rtw_list_insert_tail(&(pxframe->list), &(pxmitpriv->free_xmit_queue.queue));

		pxframe++;
	}

	pxmitpriv->free_xmitframe_cnt = NR_XMITFRAME;

	pxmitpriv->frag_len = MAX_FRAG_THRESHOLD;


	/* init xmit_buf */
	_rtw_init_queue(&pxmitpriv->free_xmitbuf_queue);
	_rtw_init_queue(&pxmitpriv->pending_xmitbuf_queue);

	pxmitpriv->pallocated_xmitbuf = rtw_zvmalloc(NR_XMITBUFF * sizeof(struct xmit_buf) + 4);

	if (pxmitpriv->pallocated_xmitbuf  == NULL) {
		res = _FAIL;
		goto exit;
	}

	pxmitpriv->pxmitbuf = (u8 *)N_BYTE_ALIGMENT((SIZE_PTR)(pxmitpriv->pallocated_xmitbuf), 4);
	/* pxmitpriv->pxmitbuf = pxmitpriv->pallocated_xmitbuf + 4 - */
	/*						((SIZE_PTR) (pxmitpriv->pallocated_xmitbuf) &3); */

	pxmitbuf = (struct xmit_buf *)pxmitpriv->pxmitbuf;

	for (i = 0; i < NR_XMITBUFF; i++) {
		_rtw_init_listhead(&pxmitbuf->list);

		pxmitbuf->priv_data = NULL;
		pxmitbuf->padapter = padapter;
		pxmitbuf->buf_tag = XMITBUF_DATA;

		/* Tx buf allocation may fail sometimes, so sleep and retry. */
		res = rtw_os_xmit_resource_alloc(padapter, pxmitbuf, (MAX_XMITBUF_SZ + XMITBUF_ALIGN_SZ), _TRUE);
		if (res == _FAIL) {
			rtw_msleep_os(10);
			res = rtw_os_xmit_resource_alloc(padapter, pxmitbuf, (MAX_XMITBUF_SZ + XMITBUF_ALIGN_SZ), _TRUE);
			if (res == _FAIL)
				goto exit;
		}

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
		pxmitbuf->phead = pxmitbuf->pbuf;
		pxmitbuf->pend = pxmitbuf->pbuf + MAX_XMITBUF_SZ;
		pxmitbuf->len = 0;
		pxmitbuf->pdata = pxmitbuf->ptail = pxmitbuf->phead;
#endif

		nbuf++;
		pxmitbuf->flags = XMIT_VO_QUEUE;

		rtw_list_insert_tail(&pxmitbuf->list, &(pxmitpriv->free_xmitbuf_queue.queue));
#ifdef DBG_XMIT_BUF
		pxmitbuf->no = i;
#endif

		pxmitbuf++;

	}

	pxmitpriv->free_xmitbuf_cnt = NR_XMITBUFF;

	/* init xframe_ext queue,  the same count as extbuf */
	_rtw_init_queue(&pxmitpriv->free_xframe_ext_queue);

	pxmitpriv->xframe_ext_alloc_addr = rtw_zvmalloc(NR_XMIT_EXTBUFF * sizeof(struct xmit_frame) + 4);

	if (pxmitpriv->xframe_ext_alloc_addr  == NULL) {
		pxmitpriv->xframe_ext = NULL;
		res = _FAIL;
		goto exit;
	}
	pxmitpriv->xframe_ext = (u8 *)N_BYTE_ALIGMENT((SIZE_PTR)(pxmitpriv->xframe_ext_alloc_addr), 4);
	pxframe = (struct xmit_frame *)pxmitpriv->xframe_ext;

	for (i = 0; i < NR_XMIT_EXTBUFF; i++) {
		_rtw_init_listhead(&(pxframe->list));

		pxframe->padapter = padapter;
		pxframe->frame_tag = NULL_FRAMETAG;

		pxframe->pkt = NULL;

		pxframe->buf_addr = NULL;
		pxframe->pxmitbuf = NULL;

		pxframe->ext_tag = 1;

		rtw_list_insert_tail(&(pxframe->list), &(pxmitpriv->free_xframe_ext_queue.queue));

		pxframe++;
	}
	pxmitpriv->free_xframe_ext_cnt = NR_XMIT_EXTBUFF;

	/* Init xmit extension buff */
	_rtw_init_queue(&pxmitpriv->free_xmit_extbuf_queue);

	/* one frame's room in them: the buffers are allocated XMIT_EXTBUF_SHARE_SZ, a frame never takes more than this */
	pxmitpriv->mgnt_frame_room = XMIT_EXTBUF_ALLOC_SZ;

	pxmitpriv->pallocated_xmit_extbuf = rtw_zvmalloc(NR_XMIT_EXTBUFF * sizeof(struct xmit_buf) + 4);

	if (pxmitpriv->pallocated_xmit_extbuf  == NULL) {
		res = _FAIL;
		goto exit;
	}

	pxmitpriv->pxmit_extbuf = (u8 *)N_BYTE_ALIGMENT((SIZE_PTR)(pxmitpriv->pallocated_xmit_extbuf), 4);

	pxmitbuf = (struct xmit_buf *)pxmitpriv->pxmit_extbuf;

	for (i = 0; i < NR_XMIT_EXTBUFF; i++) {
		_rtw_init_listhead(&pxmitbuf->list);

		pxmitbuf->priv_data = NULL;
		pxmitbuf->padapter = padapter;
		pxmitbuf->buf_tag = XMITBUF_MGNT;

		res = rtw_os_xmit_resource_alloc(padapter, pxmitbuf, XMIT_EXTBUF_SHARE_SZ + XMITBUF_ALIGN_SZ, _TRUE);
		if (res == _FAIL) {
			res = _FAIL;
			goto exit;
		}
		next++;

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
		pxmitbuf->phead = pxmitbuf->pbuf;
		pxmitbuf->pend = pxmitbuf->pbuf + XMIT_EXTBUF_SHARE_SZ;
		pxmitbuf->len = 0;
		pxmitbuf->pdata = pxmitbuf->ptail = pxmitbuf->phead;
#endif

		rtw_list_insert_tail(&pxmitbuf->list, &(pxmitpriv->free_xmit_extbuf_queue.queue));
#ifdef DBG_XMIT_BUF_EXT
		pxmitbuf->no = i;
#endif
		pxmitbuf++;

	}

	pxmitpriv->free_xmit_extbuf_cnt = NR_XMIT_EXTBUFF;

	for (i = 0; i < CMDBUF_MAX; i++) {
		pxmitbuf = &pxmitpriv->pcmd_xmitbuf[i];
		if (pxmitbuf) {
			_rtw_init_listhead(&pxmitbuf->list);

			pxmitbuf->priv_data = NULL;
			pxmitbuf->padapter = padapter;
			pxmitbuf->buf_tag = XMITBUF_CMD;

			res = rtw_os_xmit_resource_alloc(padapter, pxmitbuf, MAX_CMDBUF_SZ + XMITBUF_ALIGN_SZ, _TRUE);
			if (res == _FAIL) {
				res = _FAIL;
				goto exit;
			}
			ncmd++;

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
			pxmitbuf->phead = pxmitbuf->pbuf;
			pxmitbuf->pend = pxmitbuf->pbuf + MAX_CMDBUF_SZ;
			pxmitbuf->len = 0;
			pxmitbuf->pdata = pxmitbuf->ptail = pxmitbuf->phead;
#endif
			pxmitbuf->alloc_sz = MAX_CMDBUF_SZ + XMITBUF_ALIGN_SZ;
		}
	}

	rtw_alloc_hwxmits(padapter);
	/* it allocates the table the next line writes */
	if (pxmitpriv->hwxmits == NULL) {
		res = _FAIL;
		goto exit;
	}
	rtw_init_hwxmits(pxmitpriv->hwxmits, pxmitpriv->hwxmit_entry);

	for (i = 0; i < 4; i++)
		pxmitpriv->wmm_para_seq[i] = i;

#ifdef CONFIG_USB_HCI
	pxmitpriv->txirp_cnt = 1;

	_rtw_init_sema(&(pxmitpriv->tx_retevt), 0);

	/* per AC pending irp */
	pxmitpriv->beq_cnt = 0;
	pxmitpriv->bkq_cnt = 0;
	pxmitpriv->viq_cnt = 0;
	pxmitpriv->voq_cnt = 0;
#endif


#ifdef CONFIG_XMIT_ACK
	pxmitpriv->ack_tx = _FALSE;
	_rtw_mutex_init(&pxmitpriv->ack_tx_mutex);
	rtw_sctx_init(&pxmitpriv->ack_tx_ops, 0);
#endif

#ifdef CONFIG_TX_AMSDU
	rtw_init_timer(&(pxmitpriv->amsdu_vo_timer), padapter,
		rtw_amsdu_vo_timeout_handler, padapter);
	pxmitpriv->amsdu_vo_timeout = RTW_AMSDU_TIMER_UNSET;

	rtw_init_timer(&(pxmitpriv->amsdu_vi_timer), padapter,
		rtw_amsdu_vi_timeout_handler, padapter);
	pxmitpriv->amsdu_vi_timeout = RTW_AMSDU_TIMER_UNSET;

	rtw_init_timer(&(pxmitpriv->amsdu_be_timer), padapter,
		rtw_amsdu_be_timeout_handler, padapter);
	pxmitpriv->amsdu_be_timeout = RTW_AMSDU_TIMER_UNSET;

	rtw_init_timer(&(pxmitpriv->amsdu_bk_timer), padapter,
		rtw_amsdu_bk_timeout_handler, padapter);
	pxmitpriv->amsdu_bk_timeout = RTW_AMSDU_TIMER_UNSET;

	pxmitpriv->amsdu_debug_set_timer = 0;
	pxmitpriv->amsdu_debug_timeout = 0;
	pxmitpriv->amsdu_debug_coalesce_one = 0;
	pxmitpriv->amsdu_debug_coalesce_two = 0;
#endif
#ifdef DBG_TXBD_DESC_DUMP
	pxmitpriv->dump_txbd_desc = 0;
#endif
	rtw_init_xmit_block(padapter);
	rtw_hal_init_xmit_priv(padapter);

exit:
	/*
	 * The step takes back what it allocated and nothing else: who gets
	 * _FAIL from here frees the adapter without _rtw_free_xmit_priv()
	 * (rtw_init_drv_sw()). The transmit buffers counted are whole; the one
	 * that failed has taken itself back (rtw_os_xmit_resource_alloc()). The
	 * queues that listed the freed frames and buffers are empty again.
	 */
	if (res == _FAIL) {
		for (i = 0; i < ncmd; i++)
			rtw_os_xmit_resource_free(padapter, &pxmitpriv->pcmd_xmitbuf[i], MAX_CMDBUF_SZ + XMITBUF_ALIGN_SZ, _TRUE);

		if (pxmitpriv->pallocated_xmit_extbuf) {
			pxmitbuf = (struct xmit_buf *)pxmitpriv->pxmit_extbuf;
			for (i = 0; i < next; i++)
				rtw_os_xmit_resource_free(padapter, &pxmitbuf[i], XMIT_EXTBUF_SHARE_SZ + XMITBUF_ALIGN_SZ, _TRUE);
			rtw_vmfree(pxmitpriv->pallocated_xmit_extbuf, NR_XMIT_EXTBUFF * sizeof(struct xmit_buf) + 4);
			pxmitpriv->pallocated_xmit_extbuf = NULL;
			pxmitpriv->pxmit_extbuf = NULL;
			_rtw_init_listhead(&pxmitpriv->free_xmit_extbuf_queue.queue);
		}

		if (pxmitpriv->xframe_ext_alloc_addr) {
			rtw_vmfree(pxmitpriv->xframe_ext_alloc_addr, NR_XMIT_EXTBUFF * sizeof(struct xmit_frame) + 4);
			pxmitpriv->xframe_ext_alloc_addr = NULL;
			pxmitpriv->xframe_ext = NULL;
			_rtw_init_listhead(&pxmitpriv->free_xframe_ext_queue.queue);
		}

		if (pxmitpriv->pallocated_xmitbuf) {
			pxmitbuf = (struct xmit_buf *)pxmitpriv->pxmitbuf;
			for (i = 0; i < nbuf; i++)
				rtw_os_xmit_resource_free(padapter, &pxmitbuf[i], MAX_XMITBUF_SZ + XMITBUF_ALIGN_SZ, _TRUE);
			rtw_vmfree(pxmitpriv->pallocated_xmitbuf, NR_XMITBUFF * sizeof(struct xmit_buf) + 4);
			pxmitpriv->pallocated_xmitbuf = NULL;
			pxmitpriv->pxmitbuf = NULL;
			_rtw_init_listhead(&pxmitpriv->free_xmitbuf_queue.queue);
		}

		if (pxmitpriv->pallocated_frame_buf) {
			rtw_vmfree(pxmitpriv->pallocated_frame_buf, NR_XMITFRAME * sizeof(struct xmit_frame) + 4);
			pxmitpriv->pallocated_frame_buf = NULL;
			pxmitpriv->pxmit_frame_buf = NULL;
			_rtw_init_listhead(&pxmitpriv->free_xmit_queue.queue);
		}
	}

	return res;
}

void  rtw_mfree_xmit_priv_lock(struct xmit_priv *pxmitpriv);
void  rtw_mfree_xmit_priv_lock(struct xmit_priv *pxmitpriv)
{
	_rtw_spinlock_free(&pxmitpriv->lock);
	_rtw_spinlock_free(&pxmitpriv->mon_agg_lock);
	_rtw_free_sema(&pxmitpriv->xmit_sema);

	_rtw_spinlock_free(&pxmitpriv->be_pending.lock);
	_rtw_spinlock_free(&pxmitpriv->bk_pending.lock);
	_rtw_spinlock_free(&pxmitpriv->vi_pending.lock);
	_rtw_spinlock_free(&pxmitpriv->vo_pending.lock);
	_rtw_spinlock_free(&pxmitpriv->bm_pending.lock);

	/* _rtw_spinlock_free(&pxmitpriv->legacy_dz_queue.lock); */
	/* _rtw_spinlock_free(&pxmitpriv->apsd_queue.lock); */

	_rtw_spinlock_free(&pxmitpriv->free_xmit_queue.lock);
	_rtw_spinlock_free(&pxmitpriv->free_xmitbuf_queue.lock);
	_rtw_spinlock_free(&pxmitpriv->pending_xmitbuf_queue.lock);
}


void _rtw_free_xmit_priv(struct xmit_priv *pxmitpriv)
{
	int i;
	_adapter *padapter = pxmitpriv->adapter;
	struct xmit_frame	*pxmitframe = (struct xmit_frame *) pxmitpriv->pxmit_frame_buf;
	struct xmit_buf *pxmitbuf = (struct xmit_buf *)pxmitpriv->pxmitbuf;


#ifdef RTW_MON_AGG_HOLD
	/*
	 * The timer hands a transfer to the bus under mon_agg_lock: it must
	 * not run past this point, where the HAL stops the bus side and the
	 * lock and the buffers are freed. Nothing arms it again: the net
	 * devices that inject are unregistered by now.
	 */
	if (pxmitpriv->mon_agg_hold_ready) {
		hrtimer_cancel(&pxmitpriv->mon_agg_hold_timer);
		pxmitpriv->mon_agg_hold_ready = 0;
	}
#endif

	rtw_hal_free_xmit_priv(padapter);

	rtw_mfree_xmit_priv_lock(pxmitpriv);

	if (pxmitpriv->pxmit_frame_buf == NULL)
		goto out;

#if defined(PLATFORM_LINUX) && (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 24))
	/*
	 * The tasklet that takes them is gone: injected frames that still wait
	 * are dropped. Behind the test above: an xmit_priv that was never set
	 * up has no queue to walk.
	 */
	rtw_mon_pend_purge(padapter, NULL);
#endif

	for (i = 0; i < NR_XMITFRAME; i++) {
		rtw_os_xmit_complete(padapter, pxmitframe);

		pxmitframe++;
	}

	for (i = 0; i < NR_XMITBUFF; i++) {
		rtw_os_xmit_resource_free(padapter, pxmitbuf, (MAX_XMITBUF_SZ + XMITBUF_ALIGN_SZ), _TRUE);

		pxmitbuf++;
	}

	if (pxmitpriv->pallocated_frame_buf)
		rtw_vmfree(pxmitpriv->pallocated_frame_buf, NR_XMITFRAME * sizeof(struct xmit_frame) + 4);


	if (pxmitpriv->pallocated_xmitbuf)
		rtw_vmfree(pxmitpriv->pallocated_xmitbuf, NR_XMITBUFF * sizeof(struct xmit_buf) + 4);

	/* free xframe_ext queue,  the same count as extbuf */
	if ((pxmitframe = (struct xmit_frame *)pxmitpriv->xframe_ext)) {
		for (i = 0; i < NR_XMIT_EXTBUFF; i++) {
			rtw_os_xmit_complete(padapter, pxmitframe);
			pxmitframe++;
		}
	}
	if (pxmitpriv->xframe_ext_alloc_addr)
		rtw_vmfree(pxmitpriv->xframe_ext_alloc_addr, NR_XMIT_EXTBUFF * sizeof(struct xmit_frame) + 4);
	_rtw_spinlock_free(&pxmitpriv->free_xframe_ext_queue.lock);

	/* free xmit extension buff */
	_rtw_spinlock_free(&pxmitpriv->free_xmit_extbuf_queue.lock);

	pxmitbuf = (struct xmit_buf *)pxmitpriv->pxmit_extbuf;
	for (i = 0; i < NR_XMIT_EXTBUFF; i++) {
		/*
		 * A transfer still kept for company or still collecting when the
		 * transmit side goes away never reaches the bus or the pool: the
		 * frames it holds for a transmit stamp leave here, unstamped, as on
		 * every other path without a submit. The hold timer, the tasklet and
		 * the URBs are stopped by now: nothing else reaches these lists.
		 */
		rtw_inject_tstamp_drop(rtw_inject_tstamp_take(&pxmitbuf->inject_tstamp));
		rtw_os_xmit_resource_free(padapter, pxmitbuf, (XMIT_EXTBUF_SHARE_SZ + XMITBUF_ALIGN_SZ), _TRUE);

		pxmitbuf++;
	}

	if (pxmitpriv->pallocated_xmit_extbuf)
		rtw_vmfree(pxmitpriv->pallocated_xmit_extbuf, NR_XMIT_EXTBUFF * sizeof(struct xmit_buf) + 4);

	for (i = 0; i < CMDBUF_MAX; i++) {
		pxmitbuf = &pxmitpriv->pcmd_xmitbuf[i];
		if (pxmitbuf != NULL)
			rtw_os_xmit_resource_free(padapter, pxmitbuf, MAX_CMDBUF_SZ + XMITBUF_ALIGN_SZ , _TRUE);
	}

	rtw_free_hwxmits(padapter);

#ifdef CONFIG_XMIT_ACK
	_rtw_mutex_free(&pxmitpriv->ack_tx_mutex);
#endif
	rtw_free_xmit_block(padapter);
out:
	return;
}

u8 rtw_get_tx_bw_mode(_adapter *adapter, struct sta_info *sta)
{
	u8 bw;

	bw = sta->cmn.bw_mode;
	if (MLME_STATE(adapter) & WIFI_ASOC_STATE) {
		if (adapter->mlmeextpriv.cur_channel <= 14)
			bw = rtw_min(bw, ADAPTER_TX_BW_2G(adapter));
		else
			bw = rtw_min(bw, ADAPTER_TX_BW_5G(adapter));
	}

	return bw;
}

void rtw_get_adapter_tx_rate_bmp_by_bw(_adapter *adapter, u8 bw, u16 *r_bmp_cck_ofdm, u32 *r_bmp_ht, u64 *r_bmp_vht)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct macid_ctl_t *macid_ctl = dvobj_to_macidctl(dvobj);
	u8 fix_bw = 0xFF;
	u16 bmp_cck_ofdm = 0;
	u32 bmp_ht = 0;
	u64 bmp_vht = 0;
	int i;

	if (adapter->fix_rate != 0xFF && adapter->fix_bw != 0xFF)
		fix_bw = adapter->fix_bw;

	/* TODO: adapter->fix_rate */

	for (i = 0; i < macid_ctl->num; i++) {
		if (!rtw_macid_is_used(macid_ctl, i))
			continue;
		if (!rtw_macid_is_iface_specific(macid_ctl, i, adapter))
			continue;

		if (bw == CHANNEL_WIDTH_20) /* CCK, OFDM always 20MHz */
			bmp_cck_ofdm |= macid_ctl->rate_bmp0[i] & 0x00000FFF;

		/* bypass mismatch bandwidth for HT, VHT */
		if ((fix_bw != 0xFF && fix_bw != bw) || (fix_bw == 0xFF && macid_ctl->bw[i] != bw))
			continue;

		if (macid_ctl->vht_en[i])
			bmp_vht |= (macid_ctl->rate_bmp0[i] >> 12) | (macid_ctl->rate_bmp1[i] << 20);
		else
			bmp_ht |= (macid_ctl->rate_bmp0[i] >> 12) | (macid_ctl->rate_bmp1[i] << 20);
	}

	/* TODO: mlmeext->tx_rate*/

	if (r_bmp_cck_ofdm)
		*r_bmp_cck_ofdm = bmp_cck_ofdm;
	if (r_bmp_ht)
		*r_bmp_ht = bmp_ht;
	if (r_bmp_vht)
		*r_bmp_vht = bmp_vht;
}

void rtw_get_shared_macid_tx_rate_bmp_by_bw(struct dvobj_priv *dvobj, u8 bw, u16 *r_bmp_cck_ofdm, u32 *r_bmp_ht, u64 *r_bmp_vht)
{
	struct macid_ctl_t *macid_ctl = dvobj_to_macidctl(dvobj);
	u16 bmp_cck_ofdm = 0;
	u32 bmp_ht = 0;
	u64 bmp_vht = 0;
	int i;

	for (i = 0; i < macid_ctl->num; i++) {
		if (!rtw_macid_is_used(macid_ctl, i))
			continue;
		if (!rtw_macid_is_iface_shared(macid_ctl, i))
			continue;

		if (bw == CHANNEL_WIDTH_20) /* CCK, OFDM always 20MHz */
			bmp_cck_ofdm |= macid_ctl->rate_bmp0[i] & 0x00000FFF;

		/* bypass mismatch bandwidth for HT, VHT */
		if (macid_ctl->bw[i] != bw)
			continue;

		if (macid_ctl->vht_en[i])
			bmp_vht |= (macid_ctl->rate_bmp0[i] >> 12) | (macid_ctl->rate_bmp1[i] << 20);
		else
			bmp_ht |= (macid_ctl->rate_bmp0[i] >> 12) | (macid_ctl->rate_bmp1[i] << 20);
	}

	if (r_bmp_cck_ofdm)
		*r_bmp_cck_ofdm = bmp_cck_ofdm;
	if (r_bmp_ht)
		*r_bmp_ht = bmp_ht;
	if (r_bmp_vht)
		*r_bmp_vht = bmp_vht;
}

void rtw_update_tx_rate_bmp(struct dvobj_priv *dvobj)
{
	struct rf_ctl_t *rf_ctl = dvobj_to_rfctl(dvobj);
	_adapter *adapter = dvobj_get_primary_adapter(dvobj);
	HAL_DATA_TYPE *hal_data = GET_HAL_DATA(adapter);
	u8 bw;
	u16 bmp_cck_ofdm, tmp_cck_ofdm;
	u32 bmp_ht, tmp_ht, ori_bmp_ht[2];
	u64 bmp_vht, tmp_vht, ori_bmp_vht[4];
	int i;

	for (bw = CHANNEL_WIDTH_20; bw <= CHANNEL_WIDTH_160; bw++) {
		/* backup the original ht & vht bmp */
		if (bw <= CHANNEL_WIDTH_40)
			ori_bmp_ht[bw] = rf_ctl->rate_bmp_ht_by_bw[bw];
		if (bw <= CHANNEL_WIDTH_160)
			ori_bmp_vht[bw] = rf_ctl->rate_bmp_vht_by_bw[bw];

		bmp_cck_ofdm = bmp_ht = bmp_vht = 0;
		if (hal_is_bw_support(dvobj_get_primary_adapter(dvobj), bw)) {
			for (i = 0; i < dvobj->iface_nums; i++) {
				if (!dvobj->padapters[i])
					continue;
				rtw_get_adapter_tx_rate_bmp_by_bw(dvobj->padapters[i], bw, &tmp_cck_ofdm, &tmp_ht, &tmp_vht);
				bmp_cck_ofdm |= tmp_cck_ofdm;
				bmp_ht |= tmp_ht;
				bmp_vht |= tmp_vht;
			}
			rtw_get_shared_macid_tx_rate_bmp_by_bw(dvobj, bw, &tmp_cck_ofdm, &tmp_ht, &tmp_vht);
			bmp_cck_ofdm |= tmp_cck_ofdm;
			bmp_ht |= tmp_ht;
			bmp_vht |= tmp_vht;
		}
		if (bw == CHANNEL_WIDTH_20)
			rf_ctl->rate_bmp_cck_ofdm = bmp_cck_ofdm;
		if (bw <= CHANNEL_WIDTH_40)
			rf_ctl->rate_bmp_ht_by_bw[bw] = bmp_ht;
		if (bw <= CHANNEL_WIDTH_160)
			rf_ctl->rate_bmp_vht_by_bw[bw] = bmp_vht;
	}

#if CONFIG_TXPWR_LIMIT
#ifndef DBG_HIGHEST_RATE_BMP_BW_CHANGE
#define DBG_HIGHEST_RATE_BMP_BW_CHANGE 0
#endif

	if (hal_data->txpwr_limit_loaded) {
		u8 ori_highest_ht_rate_bw_bmp;
		u8 ori_highest_vht_rate_bw_bmp;
		u8 highest_rate_bw;
		u8 highest_rate_bw_bmp;
		u8 update_ht_rs = _FALSE;
		u8 update_vht_rs = _FALSE;

		/* backup the original ht & vht highest bw bmp */
		ori_highest_ht_rate_bw_bmp = rf_ctl->highest_ht_rate_bw_bmp;
		ori_highest_vht_rate_bw_bmp = rf_ctl->highest_vht_rate_bw_bmp;

		highest_rate_bw_bmp = BW_CAP_20M;
		highest_rate_bw = CHANNEL_WIDTH_20;
		for (bw = CHANNEL_WIDTH_20; bw <= CHANNEL_WIDTH_40; bw++) {
			if (rf_ctl->rate_bmp_ht_by_bw[highest_rate_bw] < rf_ctl->rate_bmp_ht_by_bw[bw]) {
				highest_rate_bw_bmp = ch_width_to_bw_cap(bw);
				highest_rate_bw = bw;
			} else if (rf_ctl->rate_bmp_ht_by_bw[highest_rate_bw] == rf_ctl->rate_bmp_ht_by_bw[bw])
				highest_rate_bw_bmp |= ch_width_to_bw_cap(bw);
		}
		rf_ctl->highest_ht_rate_bw_bmp = highest_rate_bw_bmp;

		if (ori_highest_ht_rate_bw_bmp != rf_ctl->highest_ht_rate_bw_bmp
			|| largest_bit(ori_bmp_ht[highest_rate_bw]) != largest_bit(rf_ctl->rate_bmp_ht_by_bw[highest_rate_bw])
		) {
			if (DBG_HIGHEST_RATE_BMP_BW_CHANGE) {
				RTW_INFO("highest_ht_rate_bw_bmp:0x%02x=>0x%02x\n", ori_highest_ht_rate_bw_bmp, rf_ctl->highest_ht_rate_bw_bmp);
				RTW_INFO("rate_bmp_ht_by_bw[%u]:0x%08x=>0x%08x\n", highest_rate_bw, ori_bmp_ht[highest_rate_bw], rf_ctl->rate_bmp_ht_by_bw[highest_rate_bw]);
			}
			if (rf_ctl->rate_bmp_ht_by_bw[highest_rate_bw])
				update_ht_rs = _TRUE;
		}

		highest_rate_bw_bmp = BW_CAP_20M;
		highest_rate_bw = CHANNEL_WIDTH_20;
		for (bw = CHANNEL_WIDTH_20; bw <= CHANNEL_WIDTH_160; bw++) {
			if (rf_ctl->rate_bmp_vht_by_bw[highest_rate_bw] < rf_ctl->rate_bmp_vht_by_bw[bw]) {
				highest_rate_bw_bmp = ch_width_to_bw_cap(bw);
				highest_rate_bw = bw;
			} else if (rf_ctl->rate_bmp_vht_by_bw[highest_rate_bw] == rf_ctl->rate_bmp_vht_by_bw[bw])
				highest_rate_bw_bmp |= ch_width_to_bw_cap(bw);
		}
		rf_ctl->highest_vht_rate_bw_bmp = highest_rate_bw_bmp;

		if (ori_highest_vht_rate_bw_bmp != rf_ctl->highest_vht_rate_bw_bmp
			|| largest_bit_64(ori_bmp_vht[highest_rate_bw]) != largest_bit_64(rf_ctl->rate_bmp_vht_by_bw[highest_rate_bw])
		) {
			if (DBG_HIGHEST_RATE_BMP_BW_CHANGE) {
				RTW_INFO("highest_vht_rate_bw_bmp:0x%02x=>0x%02x\n", ori_highest_vht_rate_bw_bmp, rf_ctl->highest_vht_rate_bw_bmp);
				RTW_INFO("rate_bmp_vht_by_bw[%u]:0x%016llx=>0x%016llx\n", highest_rate_bw, ori_bmp_vht[highest_rate_bw], rf_ctl->rate_bmp_vht_by_bw[highest_rate_bw]);
			}
			if (rf_ctl->rate_bmp_vht_by_bw[highest_rate_bw])
				update_vht_rs = _TRUE;
		}

		/*
		 * The power indexes of the current channel are written again.
		 * A channel switch and a TX power request write them under the
		 * channel lock (set_channel_bwmode(), cfg80211_rtw_set_txpower()),
		 * so this write takes it too, and reads the channel under it:
		 * otherwise the three interleave, and the chip is left with
		 * the indexes of two channels or of two requests. Sleeps, as
		 * the register writes below always did. No caller holds the
		 * lock: nothing under it registers a station's rates or
		 * reports a media status. A chip that is not up gets its
		 * indexes with its first channel.
		 */
		/* TODO: per rfpath and rate section handling? */
		if (update_ht_rs == _TRUE || update_vht_rs == _TRUE) {
			_enter_critical_mutex_lock(&dvobj->setch_mutex, NULL);
			if (rtw_is_hw_init_completed(adapter))
				rtw_hal_set_tx_power_level(adapter, hal_data->current_channel);
			_exit_critical_mutex(&dvobj->setch_mutex, NULL);
		}
	}
#endif /* CONFIG_TXPWR_LIMIT */
}

u8 rtw_get_tx_bw_bmp_of_ht_rate(struct dvobj_priv *dvobj, u8 rate, u8 max_bw)
{
	struct rf_ctl_t *rf_ctl = dvobj_to_rfctl(dvobj);
	u8 bw;
	u8 bw_bmp = 0;
	u32 rate_bmp;

	if (!IS_HT_RATE(rate)) {
		rtw_warn_on(1);
		goto exit;
	}

	rate_bmp = 1 << (rate - MGN_MCS0);

	if (max_bw > CHANNEL_WIDTH_40)
		max_bw = CHANNEL_WIDTH_40;

	for (bw = CHANNEL_WIDTH_20; bw <= max_bw; bw++) {
		/* RA may use lower rate for retry */
		if (rf_ctl->rate_bmp_ht_by_bw[bw] >= rate_bmp)
			bw_bmp |= ch_width_to_bw_cap(bw);
	}

exit:
	return bw_bmp;
}

u8 rtw_get_tx_bw_bmp_of_vht_rate(struct dvobj_priv *dvobj, u8 rate, u8 max_bw)
{
	struct rf_ctl_t *rf_ctl = dvobj_to_rfctl(dvobj);
	u8 bw;
	u8 bw_bmp = 0;
	u64 rate_bmp;

	if (!IS_VHT_RATE(rate)) {
		rtw_warn_on(1);
		goto exit;
	}

	rate_bmp = 1ULL << (rate - MGN_VHT1SS_MCS0);

	if (max_bw > CHANNEL_WIDTH_160)
		max_bw = CHANNEL_WIDTH_160;

	for (bw = CHANNEL_WIDTH_20; bw <= max_bw; bw++) {
		/* RA may use lower rate for retry */
		if (rf_ctl->rate_bmp_vht_by_bw[bw] >= rate_bmp)
			bw_bmp |= ch_width_to_bw_cap(bw);
	}

exit:
	return bw_bmp;
}

u8 query_ra_short_GI(struct sta_info *psta, u8 bw)
{
	u8	sgi = _FALSE, sgi_20m = _FALSE, sgi_40m = _FALSE, sgi_80m = _FALSE;

#ifdef CONFIG_80211N_HT
#ifdef CONFIG_80211AC_VHT
	if (psta->vhtpriv.vht_option)
		sgi_80m = psta->vhtpriv.sgi_80m;
#endif
	sgi_20m = psta->htpriv.sgi_20m;
	sgi_40m = psta->htpriv.sgi_40m;
#endif

	switch (bw) {
	case CHANNEL_WIDTH_80:
		sgi = sgi_80m;
		break;
	case CHANNEL_WIDTH_40:
		sgi = sgi_40m;
		break;
	case CHANNEL_WIDTH_20:
	default:
		sgi = sgi_20m;
		break;
	}

	return sgi;
}

static void update_attrib_vcs_info(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	u32	sz;
	struct pkt_attrib	*pattrib = &pxmitframe->attrib;
	/* struct sta_info	*psta = pattrib->psta; */
	struct mlme_ext_priv	*pmlmeext = &(padapter->mlmeextpriv);
	struct mlme_ext_info	*pmlmeinfo = &(pmlmeext->mlmext_info);

	/*
		if(pattrib->psta)
		{
			psta = pattrib->psta;
		}
		else
		{
			RTW_INFO("%s, call rtw_get_stainfo()\n", __func__);
			psta=rtw_get_stainfo(&padapter->stapriv ,&pattrib->ra[0] );
		}

		if(psta==NULL)
		{
			RTW_INFO("%s, psta==NUL\n", __func__);
			return;
		}

		if(!(psta->state &_FW_LINKED))
		{
			RTW_INFO("%s, psta->state(0x%x) != _FW_LINKED\n", __func__, psta->state);
			return;
		}
	*/

	if (pattrib->nr_frags != 1)
		sz = padapter->xmitpriv.frag_len;
	else /* no frag */
		sz = pattrib->last_txcmdsz;

	/* (1) RTS_Threshold is compared to the MPDU, not MSDU. */
	/* (2) If there are more than one frag in  this MSDU, only the first frag uses protection frame. */
	/*		Other fragments are protected by previous fragment. */
	/*		So we only need to check the length of first fragment. */
	if (pmlmeext->cur_wireless_mode < WIRELESS_11_24N  || padapter->registrypriv.wifi_spec) {
		if (sz > padapter->registrypriv.rts_thresh)
			pattrib->vcs_mode = RTS_CTS;
		else {
			if (pattrib->rtsen)
				pattrib->vcs_mode = RTS_CTS;
			else if (pattrib->cts2self)
				pattrib->vcs_mode = CTS_TO_SELF;
			else
				pattrib->vcs_mode = NONE_VCS;
		}
	} else {
		while (_TRUE) {
#if 0 /* Todo */
			/* check IOT action */
			if (pHTInfo->IOTAction & HT_IOT_ACT_FORCED_CTS2SELF) {
				pattrib->vcs_mode = CTS_TO_SELF;
				pattrib->rts_rate = MGN_24M;
				break;
			} else if (pHTInfo->IOTAction & (HT_IOT_ACT_FORCED_RTS | HT_IOT_ACT_PURE_N_MODE)) {
				pattrib->vcs_mode = RTS_CTS;
				pattrib->rts_rate = MGN_24M;
				break;
			}
#endif

			/* IOT action */
			if ((pmlmeinfo->assoc_AP_vendor == HT_IOT_PEER_ATHEROS) && (pattrib->ampdu_en == _TRUE) &&
			    (padapter->securitypriv.dot11PrivacyAlgrthm == _AES_)) {
				pattrib->vcs_mode = CTS_TO_SELF;
				break;
			}


			/* check ERP protection */
			if (pattrib->rtsen || pattrib->cts2self) {
				if (pattrib->rtsen)
					pattrib->vcs_mode = RTS_CTS;
				else if (pattrib->cts2self)
					pattrib->vcs_mode = CTS_TO_SELF;

				break;
			}

			/* check HT op mode */
			if (pattrib->ht_en) {
				u8 HTOpMode = pmlmeinfo->HT_protection;
				if ((pmlmeext->cur_bwmode && (HTOpMode == 2 || HTOpMode == 3)) ||
				    (!pmlmeext->cur_bwmode && HTOpMode == 3)) {
					pattrib->vcs_mode = RTS_CTS;
					break;
				}
			}

			/* check rts */
			if (sz > padapter->registrypriv.rts_thresh) {
				pattrib->vcs_mode = RTS_CTS;
				break;
			}

			/* to do list: check MIMO power save condition. */

			/* check AMPDU aggregation for TXOP */
			if ((pattrib->ampdu_en == _TRUE) && (!IS_HARDWARE_TYPE_8812(padapter))) {
				pattrib->vcs_mode = RTS_CTS;
				break;
			}

			pattrib->vcs_mode = NONE_VCS;
			break;
		}
	}

	/* for debug : force driver control vrtl_carrier_sense. */
	if (padapter->driver_vcs_en == 1) {
		/* u8 driver_vcs_en; */ /* Enable=1, Disable=0 driver control vrtl_carrier_sense. */
		/* u8 driver_vcs_type; */ /* force 0:disable VCS, 1:RTS-CTS, 2:CTS-to-self when vcs_en=1. */
		pattrib->vcs_mode = padapter->driver_vcs_type;
	}

}

#ifdef CONFIG_WMMPS_STA
/*
 * update_attrib_trigger_frame_info
 * For Station mode, if a specific TID of driver setting and an AP support uapsd function, the data
 * frame with corresponding TID will be a trigger frame when driver is in wmm power saving mode.
 *
 * Arguments:
 * @padapter: _adapter pointer.
 * @pattrib: pkt_attrib pointer.
 *
 * Auther: Arvin Liu
 * Date: 2017/06/05
 */
static void update_attrib_trigger_frame_info(_adapter *padapter, struct pkt_attrib *pattrib) {
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct pwrctrl_priv 	*pwrpriv = adapter_to_pwrctl(padapter);
	struct qos_priv 	*pqospriv = &pmlmepriv->qospriv;
	u8 trigger_frame_en = 0;

	if (check_fwstate(pmlmepriv, WIFI_STATION_STATE) == _TRUE) {
		if ((pwrpriv->pwr_mode == PS_MODE_MIN) || (pwrpriv->pwr_mode == PS_MODE_MAX)) {
			if((pqospriv->uapsd_ap_supported) && ((pqospriv->uapsd_tid & BIT(pattrib->priority)) == _TRUE)) {
				trigger_frame_en = 1;
				RTW_INFO("[WMMPS]"FUNC_ADPT_FMT": This is a Trigger Frame\n", FUNC_ADPT_ARG(padapter));
			}
		}
	}

	pattrib->trigger_frame = trigger_frame_en;
}
#endif /* CONFIG_WMMPS_STA */

static void update_attrib_phy_info(_adapter *padapter, struct pkt_attrib *pattrib, struct sta_info *psta)
{
	struct mlme_ext_priv *mlmeext = &padapter->mlmeextpriv;
	u8 bw;

	pattrib->rtsen = psta->rtsen;
	pattrib->cts2self = psta->cts2self;

	pattrib->mdata = 0;
	pattrib->eosp = 0;
	pattrib->triggered = 0;
	pattrib->ampdu_spacing = 0;

	/* ht_en, init rate, ,bw, ch_offset, sgi */

	pattrib->raid = psta->cmn.ra_info.rate_id;

	bw = rtw_get_tx_bw_mode(padapter, psta);
	pattrib->bwmode = rtw_min(bw, mlmeext->cur_bwmode);
	pattrib->sgi = query_ra_short_GI(psta, pattrib->bwmode);

	pattrib->ldpc = psta->cmn.ldpc_en;
	pattrib->stbc = psta->cmn.stbc_en;

#ifdef CONFIG_80211N_HT
	if(padapter->registrypriv.ht_enable &&
		is_supported_ht(padapter->registrypriv.wireless_mode)) {
		pattrib->ht_en = psta->htpriv.ht_option;
		pattrib->ch_offset = psta->htpriv.ch_offset;
		pattrib->ampdu_en = _FALSE;

		if (padapter->driver_ampdu_spacing != 0xFF) /* driver control AMPDU Density for peer sta's rx */
			pattrib->ampdu_spacing = padapter->driver_ampdu_spacing;
		else
			pattrib->ampdu_spacing = psta->htpriv.rx_ampdu_min_spacing;

		/* check if enable ampdu */
		if (pattrib->ht_en && psta->htpriv.ampdu_enable) {
			if (psta->htpriv.agg_enable_bitmap & BIT(pattrib->priority)) {
				pattrib->ampdu_en = _TRUE;
				if (psta->htpriv.tx_amsdu_enable == _TRUE)
					pattrib->amsdu_ampdu_en = _TRUE;
				else
					pattrib->amsdu_ampdu_en = _FALSE;
			}
		}
	}
#endif /* CONFIG_80211N_HT */
	/* if(pattrib->ht_en && psta->htpriv.ampdu_enable) */
	/* { */
	/*	if(psta->htpriv.agg_enable_bitmap & BIT(pattrib->priority)) */
	/*		pattrib->ampdu_en = _TRUE; */
	/* }	 */

#ifdef CONFIG_TDLS
	if (pattrib->direct_link == _TRUE) {
		psta = pattrib->ptdls_sta;

		pattrib->raid = psta->cmn.ra_info.rate_id;
#ifdef CONFIG_80211N_HT
	if(padapter->registrypriv.ht_enable &&
		is_supported_ht(padapter->registrypriv.wireless_mode)) {
			pattrib->bwmode = rtw_get_tx_bw_mode(padapter, psta);
			pattrib->ht_en = psta->htpriv.ht_option;
			pattrib->ch_offset = psta->htpriv.ch_offset;
			pattrib->sgi = query_ra_short_GI(psta, pattrib->bwmode);
	}
#endif /* CONFIG_80211N_HT */
	}
#endif /* CONFIG_TDLS */

	pattrib->retry_ctrl = _FALSE;
}

/*
 * A protected frame is encrypted in software when the registry asks for
 * it, or when the key the MAC would use for it is not in the security CAM:
 * group-addressed frames and WEP use the interface's group / default key,
 * unicast frames the receiver's pairwise key. The two flags are owned by
 * the code that writes and clears the CAM.
 */
static inline u8 tx_sec_sw_encrypt(u8 encrypt, bool sw_encrypt, bool bmcast,
				   u8 group_key_in_hw, u8 pairwise_key_in_hw)
{
	u8 key_in_hw;

	if (!encrypt)
		return _FALSE;
	if (sw_encrypt)
		return _TRUE;

	if (bmcast || encrypt == _WEP40_ || encrypt == _WEP104_)
		key_in_hw = group_key_in_hw;
	else
		key_in_hw = pairwise_key_in_hw;

	return key_in_hw ? _FALSE : _TRUE;
}

static s32 update_attrib_sec_info(_adapter *padapter, struct pkt_attrib *pattrib, struct sta_info *psta)
{
	sint res = _SUCCESS;
	struct mlme_priv	*pmlmepriv = &padapter->mlmepriv;
	struct security_priv *psecuritypriv = &padapter->securitypriv;
	sint bmcast = IS_MCAST(pattrib->ra);

	_rtw_memset(pattrib->dot118021x_UncstKey.skey,  0, 16);
	_rtw_memset(pattrib->dot11tkiptxmickey.skey,  0, 16);

	/*
	 * The cipher, the packet number, the key copy and who encrypts belong
	 * together: one step against a key hand-over, and one draw per number
	 * however many TX queues run. BH is off here (see tx_key_lock).
	 */
	spin_lock(&psta->sta_xmitpriv.tx_key_lock);

	pattrib->key_gen = psta->sta_xmitpriv.tx_key_gen;
	if (unlikely(rtw_tx_key_held(pattrib->key_gen))) {
		/* a key hand-over lets the frames of the old key out first */
		ATOMIC_INC(&padapter->xmitpriv.tx_drop_rekey);
		res = _FAIL;
		goto exit;
	}
	/*
	 * The HAL id after the hold's test, in its lock: the group entry's
	 * restart in place zeroes it under the hold and takes it again before
	 * the hold ends in this lock (rtw_bcmc_sta_restart()).
	 */
	pattrib->mac_id = psta->cmn.mac_id;

	if (psta->ieee8021x_blocked == _TRUE) {

		pattrib->encrypt = 0;

		if ((pattrib->ether_type != 0x888e) && (check_fwstate(pmlmepriv, WIFI_MP_STATE) == _FALSE)) {
#ifdef DBG_TX_DROP_FRAME
			RTW_INFO("DBG_TX_DROP_FRAME %s psta->ieee8021x_blocked == _TRUE,  pattrib->ether_type(%04x) != 0x888e\n", __FUNCTION__, pattrib->ether_type);
#endif
			ATOMIC_INC(&padapter->xmitpriv.tx_drop_port);
			res = _FAIL;
			goto exit;
		}
	} else {
		GET_ENCRY_ALGO(psecuritypriv, psta, pattrib->encrypt, bmcast);

#ifdef CONFIG_WAPI_SUPPORT
		if (pattrib->ether_type == 0x88B4)
			pattrib->encrypt = _NO_PRIVACY_;
#endif

		switch (RTW_STA_AUTH_ALGO(psecuritypriv, psta)) {
		case dot11AuthAlgrthm_Open:
		case dot11AuthAlgrthm_Shared:
		case dot11AuthAlgrthm_Auto:
			pattrib->key_idx = (u8)psecuritypriv->dot11PrivacyKeyIndex;
			break;
		case dot11AuthAlgrthm_8021X:
			if (bmcast)
				pattrib->key_idx = (u8)psecuritypriv->dot118021XGrpKeyid;
			else
				pattrib->key_idx = 0;
			break;
		default:
			pattrib->key_idx = 0;
			break;
		}

		/* For WPS 1.0 WEP, driver should not encrypt EAPOL Packet for WPS handshake. */
		if (((pattrib->encrypt == _WEP40_) || (pattrib->encrypt == _WEP104_)) && (pattrib->ether_type == 0x888e))
			pattrib->encrypt = _NO_PRIVACY_;

	}

#ifdef CONFIG_TDLS
	if (pattrib->direct_link == _TRUE) {
		if (pattrib->encrypt > 0)
			pattrib->encrypt = _AES_;
	}
#endif

	switch (pattrib->encrypt) {
	case _WEP40_:
	case _WEP104_:
		/*
		 * A WEP default key slot without a key: software would key RC4
		 * with the IV alone, the CAM holds no key. The frame is not sent.
		 */
		if (RTW_STA_AUTH_ALGO(psecuritypriv, psta) != dot11AuthAlgrthm_8021X
		    && !rtw_wep_keylen_ok(psecuritypriv->dot11DefKeylen[pattrib->key_idx])) {
#ifdef DBG_TX_DROP_FRAME
			RTW_INFO("DBG_TX_DROP_FRAME %s WEP key %u holds no key\n", __FUNCTION__, pattrib->key_idx);
#endif
			res = _FAIL;
			goto exit;
		}
		/*
		 * The default key slot software encrypts the frame with, read
		 * once, here: the transmit index may change while the frame
		 * waits in a queue (rtw_wep_encrypt(), xmitframe_swencrypt()).
		 * With open, shared or automatic authentication it is the key ID
		 * the IV names. 802.1X names key ID 0, or the group key ID, in the
		 * IV, and encrypts with the transmit index as before.
		 */
		if (RTW_STA_AUTH_ALGO(psecuritypriv, psta) == dot11AuthAlgrthm_8021X)
			pattrib->wep_keyid = (u8)psecuritypriv->dot11PrivacyKeyIndex;
		else
			pattrib->wep_keyid = pattrib->key_idx;
		pattrib->iv_len = 4;
		pattrib->icv_len = 4;
		WEP_IV(pattrib->iv, psta->dot11txpn, pattrib->key_idx);
		break;

	case _TKIP_:
		pattrib->iv_len = 8;
		pattrib->icv_len = 4;

		if (psecuritypriv->busetkipkey == _FAIL) {
#ifdef DBG_TX_DROP_FRAME
			RTW_INFO("DBG_TX_DROP_FRAME %s psecuritypriv->busetkipkey(%d)==_FAIL drop packet\n", __FUNCTION__, psecuritypriv->busetkipkey);
#endif
			res = _FAIL;
			goto exit;
		}

		if (bmcast)
			TKIP_IV(pattrib->iv, psta->dot11txpn, pattrib->key_idx);
		else
			TKIP_IV(pattrib->iv, psta->dot11txpn, 0);


		_rtw_memcpy(pattrib->dot11tkiptxmickey.skey, psta->dot11tkiptxmickey.skey, 16);

		break;

	case _AES_:

		pattrib->iv_len = 8;
		pattrib->icv_len = 8;

		if (bmcast)
			AES_IV(pattrib->iv, psta->dot11txpn, pattrib->key_idx);
		else
			AES_IV(pattrib->iv, psta->dot11txpn, 0);

		break;

#ifdef CONFIG_WAPI_SUPPORT
	case _SMS4_:
		pattrib->iv_len = 18;
		pattrib->icv_len = 16;
		rtw_wapi_get_iv(padapter, pattrib->ra, pattrib->iv);
		break;
#endif
	default:
		pattrib->iv_len = 0;
		pattrib->icv_len = 0;
		break;
	}

	if (pattrib->encrypt > 0)
		_rtw_memcpy(pattrib->dot118021x_UncstKey.skey, psta->dot118021x_UncstKey.skey, 16);


	pattrib->bswenc = tx_sec_sw_encrypt(pattrib->encrypt,
					    psecuritypriv->sw_encrypt == _TRUE,
					    bmcast ? _TRUE : _FALSE,
					    psecuritypriv->group_key_in_hw,
					    psta->pairwise_key_in_hw);

#if defined(CONFIG_CONCURRENT_MODE)
	pattrib->bmc_camid = padapter->securitypriv.dot118021x_bmc_cam_id;
#endif

	if (pattrib->encrypt && bmcast && _rtw_camctl_chk_flags(padapter, SEC_STATUS_STA_PK_GK_CONFLICT_DIS_BMC_SEARCH))
		pattrib->bswenc = _TRUE;

#ifdef CONFIG_WAPI_SUPPORT
	if (pattrib->encrypt == _SMS4_)
		pattrib->bswenc = _FALSE;
#endif

exit:
	spin_unlock(&psta->sta_xmitpriv.tx_key_lock);

	return res;

}

u8	qos_acm(u8 acm_mask, u8 priority)
{
	u8	change_priority = priority;

	switch (priority) {
	case 0:
	case 3:
		if (acm_mask & BIT(1))
			change_priority = 1;
		break;
	case 1:
	case 2:
		break;
	case 4:
	case 5:
		if (acm_mask & BIT(2))
			change_priority = 0;
		break;
	case 6:
	case 7:
		if (acm_mask & BIT(3))
			change_priority = 5;
		break;
	default:
		RTW_INFO("qos_acm(): invalid pattrib->priority: %d!!!\n", priority);
		break;
	}

	return change_priority;
}

/* refer to IEEE802.11-2016 Table R-3; Comply with IETF RFC4594 */
static u8 tos_to_up(u8 tos)
{
	u8 up = 0;
	u8 dscp;
	u8 mode = CONFIG_RTW_UP_MAPPING_RULE;


	/* tos precedence mapping */
	if (mode == 0) {
		up = tos >> 5;
		return up;
	}

	/* refer to IEEE802.11-2016 Table R-3;
	 * DCSP 32(CS4) comply with IETF RFC4594
	 */
	dscp = (tos >> 2);

	if ( dscp == 0 )
		up = 0;
	else if ( dscp >= 1 && dscp <= 9)
		up = 1;
	else if ( dscp >= 10 && dscp <= 16)
		up = 2;
	else if ( dscp >= 17 && dscp <= 23)
		up = 3;
	else if ( dscp >= 24 && dscp <= 31)
		up = 4;
	else if ( dscp >= 33 && dscp <= 40)
		up = 5;
	else if ((dscp >= 41 && dscp <= 47) || (dscp == 32))
		up = 6;
	else if ( dscp >= 48 && dscp <= 63)
		up = 7;

	return up;
}

static void set_qos(_pkt *pkt, struct pkt_attrib *pattrib)
{
	s32 UserPriority = 0;

	if (!pkt)
		goto null_pkt;

	/* get UserPriority from IP hdr */
	if (pattrib->ether_type == 0x0800) {
		struct pkt_file ppktfile;
		struct iphdr ip_hdr;

		_rtw_open_pktfile(pkt, &ppktfile);
		_rtw_pktfile_read(&ppktfile, NULL, ETH_HLEN);
		/*		UserPriority = (ntohs(ip_hdr.tos) >> 5) & 0x3; */
		/* the TOS of a header the frame holds whole: any other frame keeps priority 0 */
		if (_rtw_pktfile_read(&ppktfile, (u8 *)&ip_hdr, sizeof(ip_hdr)) == sizeof(ip_hdr))
			UserPriority = tos_to_up(ip_hdr.tos);
	}
	/*
		else if (pattrib->ether_type == 0x888e) {


			UserPriority = 7;
		}
	*/

	#ifdef CONFIG_ICMP_VOQ
	if(pattrib->icmp_pkt==1)/*use VO queue to send icmp packet*/
		UserPriority = 7;
	#endif
	#ifdef CONFIG_IP_R_MONITOR
	if (pattrib->ether_type == ETH_P_ARP)
		UserPriority = 7;
	#endif/*CONFIG_IP_R_MONITOR*/

null_pkt:
	pattrib->priority = UserPriority;
	pattrib->hdrlen = WLAN_HDR_A3_QOS_LEN;
	pattrib->subtype = WIFI_QOS_DATA_TYPE;
}

#ifdef CONFIG_TDLS
u8 rtw_check_tdls_established(_adapter *padapter, struct pkt_attrib *pattrib)
{
	pattrib->ptdls_sta = NULL;

	pattrib->direct_link = _FALSE;
	if (padapter->tdlsinfo.link_established == _TRUE) {
		pattrib->ptdls_sta = rtw_get_stainfo(&padapter->stapriv, pattrib->dst);
#if 1
		if ((pattrib->ptdls_sta != NULL) &&
		    (pattrib->ptdls_sta->tdls_sta_state & TDLS_LINKED_STATE) &&
		    (pattrib->ether_type != 0x0806)) {
			pattrib->direct_link = _TRUE;
			/* RTW_INFO("send ptk to "MAC_FMT" using direct link\n", MAC_ARG(pattrib->dst)); */
		}
#else
		if (pattrib->ptdls_sta != NULL &&
		    pattrib->ptdls_sta->tdls_sta_state & TDLS_LINKED_STATE) {
			pattrib->direct_link = _TRUE;
#if 0
			RTW_INFO("send ptk to "MAC_FMT" using direct link\n", MAC_ARG(pattrib->dst));
#endif
		}

		/* ARP frame may be helped by AP*/
		if (pattrib->ether_type != 0x0806)
			pattrib->direct_link = _FALSE;
#endif
	}

	return pattrib->direct_link;
}

s32 update_tdls_attrib(_adapter *padapter, struct pkt_attrib *pattrib)
{

	struct sta_info *psta = NULL;
	struct sta_priv		*pstapriv = &padapter->stapriv;
	struct security_priv	*psecuritypriv = &padapter->securitypriv;
	struct mlme_priv	*pmlmepriv = &padapter->mlmepriv;
	struct qos_priv		*pqospriv = &pmlmepriv->qospriv;

	s32 res = _SUCCESS;

	psta = rtw_get_stainfo(pstapriv, pattrib->ra);
	if (psta == NULL)	{
		res = _FAIL;
		goto exit;
	}

	pattrib->mac_id = psta->cmn.mac_id;
	pattrib->psta = psta;
	pattrib->ack_policy = 0;
	/* get ether_hdr_len */
	pattrib->pkt_hdrlen = ETH_HLEN;

	pattrib->qos_en = psta->qos_option;

	/* [TDLS] TODO: setup req/rsp should be AC_BK */
	if (pqospriv->qos_option &&  psta->qos_option) {
		pattrib->priority = 4;	/* tdls management frame should be AC_VI */
		pattrib->hdrlen = WLAN_HDR_A3_QOS_LEN;
		pattrib->subtype = WIFI_QOS_DATA_TYPE;
	} else {
		pattrib->priority = 0;
		pattrib->hdrlen = WLAN_HDR_A3_LEN;
		pattrib->subtype = WIFI_DATA_TYPE;
	}

	/*
	 * The binding takes the station's tx_key_lock without _bh, which is
	 * right for the data path (softirq or BH off). TDLS frames are built from
	 * process context (cfg80211 tdls_mgmt, the command thread): BH off around
	 * the binding, so the transmit softirq cannot run into the lock, or draw
	 * a number, under its holder. The number drawn here is the frame's:
	 * rtw_xmit_tdls_coalesce() writes it out and draws none of its own.
	 */
	local_bh_disable();
	res = update_attrib_sec_info(padapter, pattrib, psta);
	local_bh_enable();
	if (res == _FAIL)
		goto exit;

	update_attrib_phy_info(padapter, pattrib, psta);


exit:
	/*
	 * No station, or no key and number bound: the callers go on to
	 * rtw_xmit_tdls_coalesce() without a look at this result, and it
	 * builds no frame for an attribute without its station.
	 */
	if (res == _FAIL)
		pattrib->psta = NULL;

	return res;
}

#endif /* CONFIG_TDLS */

/*get non-qos hw_ssn control register,mapping to REG_HW_SEQ 0,1,2,3*/
inline u8 rtw_get_hwseq_no(_adapter *padapter)
{
	u8 hwseq_num = 0;

#ifdef CONFIG_CONCURRENT_MODE
	#if defined(CONFIG_RTL8822B) || defined(CONFIG_RTL8821C) || defined(CONFIG_RTL8822C) || defined(CONFIG_RTL8814B)
	hwseq_num = padapter->iface_id;
	if (hwseq_num > 3)
		hwseq_num = 3;
	#else
	if (!is_primary_adapter(padapter))
		hwseq_num = 1;
	#endif
#endif /* CONFIG_CONCURRENT_MODE */
	return hwseq_num;
}
#ifdef CONFIG_LPS
#define LPS_PT_NORMAL	0
#define LPS_PT_SP		1/* only DHCP packets is as SPECIAL_PACKET*/
#define LPS_PT_ICMP		2

/*If EAPOL , ARP , OR DHCP packet, driver must be in active mode.*/
static u8 _rtw_lps_chk_packet_type(struct pkt_attrib *pattrib)
{
	u8 pkt_type = LPS_PT_NORMAL; /*normal data frame*/

	#ifdef CONFIG_WAPI_SUPPORT
	if ((pattrib->ether_type == 0x88B4) || (pattrib->ether_type == 0x0806) || (pattrib->ether_type == 0x888e) || (pattrib->dhcp_pkt == 1))
		pkt_type = LPS_PT_SP;
	#else /* !CONFIG_WAPI_SUPPORT */

	#ifndef CONFIG_LPS_NOT_LEAVE_FOR_ICMP
	if (pattrib->icmp_pkt == 1)
		pkt_type = LPS_PT_ICMP;
	else
	#endif
		if (pattrib->dhcp_pkt == 1)
			pkt_type = LPS_PT_SP;
	#endif
	return pkt_type;
}
#endif
static s32 update_attrib(_adapter *padapter, _pkt *pkt, struct pkt_attrib *pattrib)
{
	uint i;
	struct pkt_file pktfile;
	struct sta_info *psta = NULL;
	struct ethhdr etherhdr;

	sint bmcast;
	struct sta_priv		*pstapriv = &padapter->stapriv;
	struct mlme_priv		*pmlmepriv = &padapter->mlmepriv;
	struct qos_priv		*pqospriv = &pmlmepriv->qospriv;
	struct xmit_priv		*pxmitpriv = &padapter->xmitpriv;
	sint res = _SUCCESS;
#ifdef CONFIG_LPS
	u8 pkt_type = 0;
#endif

	DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib);

	_rtw_open_pktfile(pkt, &pktfile);
	i = _rtw_pktfile_read(&pktfile, (u8 *)&etherhdr, ETH_HLEN);

	/*
	 * The reader copies as far as the frame goes and says how far. A frame
	 * shorter than its Ethernet header has no type and no addresses to be
	 * sent by: what etherhdr would hold of them is not the frame's.
	 */
	if (i != ETH_HLEN) {
		res = _FAIL;
		goto exit;
	}

	pattrib->ether_type = ntohs(etherhdr.h_proto);

	if (MLME_IS_MESH(padapter)) /* address resolve is done for mesh */
		goto get_sta_info;

	_rtw_memcpy(pattrib->dst, &etherhdr.h_dest, ETH_ALEN);
	_rtw_memcpy(pattrib->src, &etherhdr.h_source, ETH_ALEN);

	if ((check_fwstate(pmlmepriv, WIFI_ADHOC_STATE) == _TRUE) ||
	    (check_fwstate(pmlmepriv, WIFI_ADHOC_MASTER_STATE) == _TRUE)) {
		_rtw_memcpy(pattrib->ra, pattrib->dst, ETH_ALEN);
		_rtw_memcpy(pattrib->ta, adapter_mac_addr(padapter), ETH_ALEN);
		DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_adhoc);
	} else if (check_fwstate(pmlmepriv, WIFI_STATION_STATE)) {
#ifdef CONFIG_TDLS
		if (rtw_check_tdls_established(padapter, pattrib) == _TRUE)
			_rtw_memcpy(pattrib->ra, pattrib->dst, ETH_ALEN);	/* For TDLS direct link Tx, set ra to be same to dst */
		else
#endif
			_rtw_memcpy(pattrib->ra, get_bssid(pmlmepriv), ETH_ALEN);
		_rtw_memcpy(pattrib->ta, adapter_mac_addr(padapter), ETH_ALEN);
		DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_sta);
	} else if (check_fwstate(pmlmepriv, WIFI_AP_STATE)) {
		_rtw_memcpy(pattrib->ra, pattrib->dst, ETH_ALEN);
		_rtw_memcpy(pattrib->ta, get_bssid(pmlmepriv), ETH_ALEN);
		DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_ap);
	} else
		DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_unknown);

get_sta_info:
	bmcast = IS_MCAST(pattrib->ra);
	if (bmcast) {
		psta = rtw_get_bcmc_stainfo(padapter);
		if (psta == NULL) { /* if we cannot get psta => drop the pkt */
			DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_err_sta);
			#ifdef DBG_TX_DROP_FRAME
			RTW_INFO("DBG_TX_DROP_FRAME %s get sta_info fail, ra:" MAC_FMT"\n", __func__, MAC_ARG(pattrib->ra));
			#endif
			res = _FAIL;
			goto exit;
		}
	} else {
		psta = rtw_get_stainfo(pstapriv, pattrib->ra);
		if (psta == NULL) { /* if we cannot get psta => drop the pkt */
			DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_err_ucast_sta);
			#ifdef DBG_TX_DROP_FRAME
			RTW_INFO("DBG_TX_DROP_FRAME %s get sta_info fail, ra:" MAC_FMT"\n", __func__, MAC_ARG(pattrib->ra));
			#endif
			res = _FAIL;
			goto exit;
		} else if (check_fwstate(pmlmepriv, WIFI_AP_STATE) == _TRUE && !(psta->state & _FW_LINKED)) {
			DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_err_ucast_ap_link);
			res = _FAIL;
			goto exit;
		}
	}

	if (!(psta->state & _FW_LINKED)) {
		DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_err_link);
		RTW_INFO("%s-"ADPT_FMT" psta("MAC_FMT")->state(0x%x) != _FW_LINKED\n",
			__func__, ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr), psta->state);
		res = _FAIL;
		goto exit;
	}

	pattrib->pktlen = pktfile.pkt_len;

	/* TODO: 802.1Q VLAN header */
	/* TODO: IPV6 */

	if (ETH_P_IP == pattrib->ether_type) {
		u8 ip[20];
		uint ip_opt;

		pattrib->icmp_pkt = 0;
		pattrib->dhcp_pkt = 0;
		pattrib->hipriority_pkt = 0;

		/*
		 * Nothing below is decided from a byte the frame did not
		 * deliver: a header it does not hold whole is not classified
		 * (not ICMP, not DHCP, not the test tool's, no tracked session)
		 * and the frame goes out with the default priority.
		 */
		if (_rtw_pktfile_read(&pktfile, ip, 20) != 20)
			goto classified;

		if (GET_IPV4_IHL(ip) * 4 > 20) {
			/* the IHL counts 32-bit words: the options are skipped in bytes */
			ip_opt = GET_IPV4_IHL(ip) * 4 - 20;
			if (_rtw_pktfile_read(&pktfile, NULL, ip_opt) != ip_opt)
				goto classified;
		}

		if (GET_IPV4_PROTOCOL(ip) == 0x01) { /* ICMP */
			pattrib->icmp_pkt = 1;
			DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_icmp);

		} else if (GET_IPV4_PROTOCOL(ip) == 0x11) { /* UDP */
			u8 udp[24];
			/* the 8 bytes of the UDP header and the first 16 behind it, as far as the frame has them */
			uint udp_len = _rtw_pktfile_read(&pktfile, udp, 24);

			if (udp_len >= 8 && ((GET_UDP_SRC(udp) == 68 && GET_UDP_DST(udp) == 67)
				|| (GET_UDP_SRC(udp) == 67 && GET_UDP_DST(udp) == 68))
			) {
				/* 67 : UDP BOOTP server, 68 : UDP BOOTP client */
				if (pattrib->pktlen > 282) { /* MINIMUM_DHCP_PACKET_SIZE */
					pattrib->dhcp_pkt = 1;
					DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_dhcp);
					if (0)
						RTW_INFO("send DHCP packet\n");
				}
			}

			/* WaveAgent packet, increase priority so that the system can read data in time */
			if (udp_len == 24 && ((GET_UDP_SIG1(udp) == 0xcc) || (GET_UDP_SIG1(udp) == 0xdd)) &&
				(GET_UDP_SIG2(udp) == 0xe2)) {
				pattrib->hipriority_pkt = 1;
			}

		} else if (GET_IPV4_PROTOCOL(ip) == 0x06 /* TCP */
			&& rtw_st_ctl_chk_reg_s_proto(&psta->st_ctl, 0x06) == _TRUE
		) {
			u8 tcp[20];

			if (_rtw_pktfile_read(&pktfile, tcp, 20) != 20)
				goto classified;

			if (rtw_st_ctl_chk_reg_rule(&psta->st_ctl, padapter, IPV4_SRC(ip), TCP_SRC(tcp), IPV4_DST(ip), TCP_DST(tcp)) == _TRUE) {
				if (GET_TCP_SYN(tcp) && GET_TCP_ACK(tcp)) {
					session_tracker_add_cmd(padapter, psta
						, IPV4_SRC(ip), TCP_SRC(tcp)
						, IPV4_SRC(ip), TCP_DST(tcp));
					if (DBG_SESSION_TRACKER)
						RTW_INFO(FUNC_ADPT_FMT" local:"IP_FMT":"PORT_FMT", remote:"IP_FMT":"PORT_FMT" SYN-ACK\n"
							, FUNC_ADPT_ARG(padapter)
							, IP_ARG(IPV4_SRC(ip)), PORT_ARG(TCP_SRC(tcp))
							, IP_ARG(IPV4_DST(ip)), PORT_ARG(TCP_DST(tcp)));
				}
				if (GET_TCP_FIN(tcp)) {
					session_tracker_del_cmd(padapter, psta
						, IPV4_SRC(ip), TCP_SRC(tcp)
						, IPV4_SRC(ip), TCP_DST(tcp));
					if (DBG_SESSION_TRACKER)
						RTW_INFO(FUNC_ADPT_FMT" local:"IP_FMT":"PORT_FMT", remote:"IP_FMT":"PORT_FMT" FIN\n"
							, FUNC_ADPT_ARG(padapter)
							, IP_ARG(IPV4_SRC(ip)), PORT_ARG(TCP_SRC(tcp))
							, IP_ARG(IPV4_DST(ip)), PORT_ARG(TCP_DST(tcp)));
				}
			}
		}

	} else if (0x888e == pattrib->ether_type) {
		/*
		 * The parser tells the message by its first RTW_EAPOL_KEY_END
		 * bytes and is handed those, as far as the frame has them,
		 * through the reader. cur_addr can be read only as far as the
		 * linear part of the frame goes, and pkt_len counts all of it.
		 */
		u8 eapol[RTW_EAPOL_KEY_END];
		uint eapol_len = _rtw_pktfile_read(&pktfile, eapol, sizeof(eapol));

		parsing_eapol_packet(padapter, eapol, eapol_len, psta, 1);
	}
#if defined (DBG_ARP_DUMP) || defined (DBG_IP_R_MONITOR)
	else if (pattrib->ether_type == ETH_P_ARP) {
		u8 arp[28] = {0};

		_rtw_pktfile_read(&pktfile, arp, 28);
		dump_arp_pkt(RTW_DBGDUMP, etherhdr.h_dest, etherhdr.h_source, arp, 1);
	}
#endif

classified:
	if ((pattrib->ether_type == 0x888e) || (pattrib->dhcp_pkt == 1))
		rtw_mi_set_scan_deny(padapter, 3000);

	/*
	 * No other frame on its way out touches the state of a scan. An ARP
	 * frame is sent whenever a host on the network asks for one: it holds
	 * no scan off and ends none.
	 */

#ifdef CONFIG_LPS
	pkt_type = _rtw_lps_chk_packet_type(pattrib);

	if (pkt_type == LPS_PT_SP) {/*packet is as SPECIAL_PACKET*/
		DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_active);
		rtw_lps_ctrl_wk_cmd(padapter, LPS_CTRL_SPECIAL_PACKET, 0);
	} else if (pkt_type == LPS_PT_ICMP)
		rtw_lps_ctrl_wk_cmd(padapter, LPS_CTRL_LEAVE, 0);
#endif /* CONFIG_LPS */

#ifdef CONFIG_BEAMFORMING
	update_attrib_txbf_info(padapter, pattrib, psta);
#endif

	/* TODO:_lock */
	if (update_attrib_sec_info(padapter, pattrib, psta) == _FAIL) {
		DBG_COUNTER(padapter->tx_logs.core_tx_upd_attrib_err_sec);
		res = _FAIL;
		goto exit;
	}

	/* get ether_hdr_len */
	pattrib->pkt_hdrlen = ETH_HLEN;/* (pattrib->ether_type == 0x8100) ? (14 + 4 ): 14; */ /* vlan tag */

	pattrib->hdrlen = WLAN_HDR_A3_LEN;
	pattrib->subtype = WIFI_DATA_TYPE;
	pattrib->qos_en = psta->qos_option;
	pattrib->priority = 0;

	if (check_fwstate(pmlmepriv, WIFI_AP_STATE | WIFI_MESH_STATE
		| WIFI_ADHOC_STATE | WIFI_ADHOC_MASTER_STATE)
	) {
		if (pattrib->qos_en) {
			set_qos(pkt, pattrib);
			#ifdef CONFIG_RTW_MESH
			if (MLME_IS_MESH(padapter))
				rtw_mesh_tx_set_whdr_mctrl_len(pattrib->mesh_frame_mode, pattrib);
			#endif
		}
	} else {
#ifdef CONFIG_TDLS
		if (pattrib->direct_link == _TRUE) {
			if (pattrib->qos_en)
				set_qos(pkt, pattrib);
		} else
#endif
		{
			if (pqospriv->qos_option) {
				set_qos(pkt, pattrib);

				if (pmlmepriv->acm_mask != 0)
					pattrib->priority = qos_acm(pmlmepriv->acm_mask, pattrib->priority);
			}
		}
	}

	update_attrib_phy_info(padapter, pattrib, psta);

	/* RTW_INFO("%s ==> mac_id(%d)\n",__FUNCTION__,pattrib->mac_id ); */

	pattrib->psta = psta;
	/* TODO:_unlock */

#ifdef CONFIG_AUTO_AP_MODE
	if (psta->isrc && psta->pid > 0)
		pattrib->pctrl = _TRUE;
	else
#endif
		pattrib->pctrl = 0;

	pattrib->ack_policy = 0;

	if (bmcast)
		pattrib->rate = psta->init_rate;


#ifdef CONFIG_WMMPS_STA
	update_attrib_trigger_frame_info(padapter, pattrib);
#endif /* CONFIG_WMMPS_STA */

	/* pattrib->priority = 5; */ /* force to used VI queue, for testing */
	pattrib->hw_ssn_sel = pxmitpriv->hw_ssn_seq_no;
	rtw_set_tx_chksum_offload(pkt, pattrib);

exit:


	return res;
}

static s32 xmitframe_addmic(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	sint			curfragnum, length;
	u8	*pframe, *payload, mic[8];
	struct	mic_data		micdata;
	/* struct	sta_info		*stainfo; */
	struct	pkt_attrib	*pattrib = &pxmitframe->attrib;
	struct	security_priv	*psecuritypriv = &padapter->securitypriv;
	struct	xmit_priv		*pxmitpriv = &padapter->xmitpriv;
	u8 priority[4] = {0x0, 0x0, 0x0, 0x0};
	u8 hw_hdr_offset = 0;
	sint bmcst = IS_MCAST(pattrib->ra);

	/*
		if(pattrib->psta)
		{
			stainfo = pattrib->psta;
		}
		else
		{
			RTW_INFO("%s, call rtw_get_stainfo()\n", __func__);
			stainfo=rtw_get_stainfo(&padapter->stapriv ,&pattrib->ra[0]);
		}

		if(stainfo==NULL)
		{
			RTW_INFO("%s, psta==NUL\n", __func__);
			return _FAIL;
		}

		if(!(stainfo->state &_FW_LINKED))
		{
			RTW_INFO("%s, psta->state(0x%x) != _FW_LINKED\n", __func__, stainfo->state);
			return _FAIL;
		}
	*/


#ifdef CONFIG_USB_TX_AGGREGATION
	hw_hdr_offset = TXDESC_SIZE + (pxmitframe->pkt_offset * PACKET_OFFSET_SZ);;
#else
#ifdef CONFIG_TX_EARLY_MODE
	hw_hdr_offset = TXDESC_OFFSET + EARLY_MODE_INFO_SIZE;
#else
	hw_hdr_offset = TXDESC_OFFSET;
#endif
#endif

	if (pattrib->encrypt == _TKIP_) { /* if(psecuritypriv->dot11PrivacyAlgrthm==_TKIP_PRIVACY_) */
		/* encode mic code */
		/* if(stainfo!= NULL) */
		{
			u8 null_key[16] = {0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0};

			pframe = pxmitframe->buf_addr + hw_hdr_offset;

			/*
			 * A group-addressed frame: the MIC key of the group key of
			 * the key ID the frame was bound to, which its IV names
			 * (key_idx), copied once into the frame, as a unicast frame
			 * carries its pairwise MIC key. Whether the MAC or software
			 * encrypts the frame, its MIC is made here. The key ID is
			 * asked before the copy and again behind smp_rmb() after
			 * it: whoever takes the key away clears that first, then
			 * smp_wmb(), then the bytes (rtw_shared_key_remove(),
			 * stop_ap_mode(), rtw_sec_state_reset()), so a copy that
			 * took a zeroed byte finds no key.
			 */
			if (bmcst) {
				if (!rtw_tx_shared_key_there(psecuritypriv, _TKIP_, true, pattrib->key_idx))
					return _FAIL;
				_rtw_memcpy(pattrib->dot11tkiptxmickey.skey, psecuritypriv->dot118021XGrptxmickey[pattrib->key_idx].skey, 16);
				smp_rmb();
				if (!rtw_tx_shared_key_there(psecuritypriv, _TKIP_, true, pattrib->key_idx))
					return _FAIL;
			}
			if (_rtw_memcmp(&pattrib->dot11tkiptxmickey.skey[0], null_key, 16) == _TRUE) {
				/* DbgPrint("\nxmitframe_addmic:stainfo->dot11tkiptxmickey==0\n"); */
				/* rtw_msleep_os(10); */
				return _FAIL;
			}
			/* start to calculate the mic code */
			rtw_secmicsetkey(&micdata, &pattrib->dot11tkiptxmickey.skey[0]);

			if (pframe[1] & 1) { /* ToDS==1 */
				rtw_secmicappend(&micdata, &pframe[16], 6);  /* DA */
				if (pframe[1] & 2) /* From Ds==1 */
					rtw_secmicappend(&micdata, &pframe[24], 6);
				else
					rtw_secmicappend(&micdata, &pframe[10], 6);
			} else {	/* ToDS==0 */
				rtw_secmicappend(&micdata, &pframe[4], 6);   /* DA */
				if (pframe[1] & 2) /* From Ds==1 */
					rtw_secmicappend(&micdata, &pframe[16], 6);
				else
					rtw_secmicappend(&micdata, &pframe[10], 6);

			}

			if (pattrib->qos_en)
				priority[0] = (u8)pxmitframe->attrib.priority;


			rtw_secmicappend(&micdata, &priority[0], 4);

			payload = pframe;

			for (curfragnum = 0; curfragnum < pattrib->nr_frags; curfragnum++) {
				payload = (u8 *)RND4((SIZE_PTR)(payload));

				payload = payload + pattrib->hdrlen + pattrib->iv_len;
				if ((curfragnum + 1) == pattrib->nr_frags) {
					length = pattrib->last_txcmdsz - pattrib->hdrlen - pattrib->iv_len - ((pattrib->bswenc) ? pattrib->icv_len : 0);
					rtw_secmicappend(&micdata, payload, length);
					payload = payload + length;
				} else {
					length = pxmitpriv->frag_len - pattrib->hdrlen - pattrib->iv_len - ((pattrib->bswenc) ? pattrib->icv_len : 0);
					rtw_secmicappend(&micdata, payload, length);
					payload = payload + length + pattrib->icv_len;
				}
			}
			rtw_secgetmic(&micdata, &(mic[0]));
			/* add mic code  and add the mic code length in last_txcmdsz */

			_rtw_memcpy(payload, &(mic[0]), 8);
			pattrib->last_txcmdsz += 8;

			payload = payload - pattrib->last_txcmdsz + 8;
		}
	}


	return _SUCCESS;
}

/*#define DBG_TX_SW_ENCRYPTOR*/

static s32 xmitframe_swencrypt(_adapter *padapter, struct xmit_frame *pxmitframe)
{

	struct	pkt_attrib	*pattrib = &pxmitframe->attrib;
	struct	security_priv	*psecuritypriv = &padapter->securitypriv;
	bool group = IS_MCAST(pattrib->ra) ? true : false;
	/*
	 * Where the frame's key is read: a WEP frame's default key slot, a
	 * group-addressed TKIP or CCMP frame's key ID, each bound with the
	 * frame (wep_keyid, key_idx), not read from the interface again.
	 */
	u32 keyid = is_wep_enc(pattrib->encrypt) ? pattrib->wep_keyid : pattrib->key_idx;


	/* if((psecuritypriv->sw_encrypt)||(pattrib->bswenc))	 */
	if (pattrib->bswenc) {
#ifdef DBG_TX_SW_ENCRYPTOR
		RTW_INFO(ADPT_FMT" - sec_type:%s DO SW encryption\n",
			ADPT_ARG(padapter), security_type_str(pattrib->encrypt));
#endif

		/*
		 * A WEP frame and a group-addressed TKIP or CCMP frame are
		 * encrypted with a key of the interface, of the slot or key ID
		 * the frame was bound to, and the frame may have waited in a
		 * queue since (rtw_tx_shared_key_there()). With the key gone,
		 * the encryption below would be under zeroes or under the
		 * frame's own IV: the frame fails instead, and its caller does
		 * not send it.
		 */
		if (!rtw_tx_shared_key_there(psecuritypriv, pattrib->encrypt, group, keyid))
			return _FAIL;

		/*
		 * A group-addressed TKIP or CCMP frame is encrypted with the
		 * group key of the key ID it was bound to, which its IV names
		 * (key_idx), not with the current one: across a group rekey the
		 * two differ, and a receiver decrypts with the key its IV
		 * names. The key is copied once into the frame, as a unicast
		 * frame carries its pairwise key, and every fragment is
		 * encrypted with that copy (rtw_tkip_encrypt(),
		 * rtw_aes_encrypt()).
		 */
		if (group && (pattrib->encrypt == _TKIP_ || pattrib->encrypt == _AES_))
			_rtw_memcpy(pattrib->dot118021x_UncstKey.skey, psecuritypriv->dot118021XGrpKey[pattrib->key_idx].skey, 16);

		switch (pattrib->encrypt) {
		case _WEP40_:
		case _WEP104_:
			rtw_wep_encrypt(padapter, (u8 *)pxmitframe);
			break;
		case _TKIP_:
			rtw_tkip_encrypt(padapter, (u8 *)pxmitframe);
			break;
		case _AES_:
			rtw_aes_encrypt(padapter, (u8 *)pxmitframe);
			break;
#ifdef CONFIG_WAPI_SUPPORT
		case _SMS4_:
			rtw_sms4_encrypt(padapter, (u8 *)pxmitframe);
#endif
		default:
			break;
		}

		/*
		 * The key may have gone while it was read. Whoever zeroes it
		 * stores "no key" first, then smp_wmb(), then the zeroes
		 * (stop_ap_mode(), rtw_sec_state_reset(),
		 * rtw_shared_key_remove()): an encryption, or a copy, that read
		 * a zeroed byte finds no key here.
		 */
		smp_rmb();
		if (!rtw_tx_shared_key_there(psecuritypriv, pattrib->encrypt, group, keyid))
			return _FAIL;
	}


	return _SUCCESS;
}

s32 rtw_make_wlanhdr(_adapter *padapter , u8 *hdr, struct pkt_attrib *pattrib)
{
	u16 *qc;

	struct rtw_ieee80211_hdr *pwlanhdr = (struct rtw_ieee80211_hdr *)hdr;
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct qos_priv *pqospriv = &pmlmepriv->qospriv;
	u8 qos_option = _FALSE;
	sint res = _SUCCESS;
	u16 *fctrl = &pwlanhdr->frame_ctl;

	/* struct sta_info *psta; */

	/* sint bmcst = IS_MCAST(pattrib->ra); */


	/*
		psta = rtw_get_stainfo(&padapter->stapriv, pattrib->ra);
		if(pattrib->psta != psta)
		{
			RTW_INFO("%s, pattrib->psta(%p) != psta(%p)\n", __func__, pattrib->psta, psta);
			return;
		}

		if(psta==NULL)
		{
			RTW_INFO("%s, psta==NUL\n", __func__);
			return _FAIL;
		}

		if(!(psta->state &_FW_LINKED))
		{
			RTW_INFO("%s, psta->state(0x%x) != _FW_LINKED\n", __func__, psta->state);
			return _FAIL;
		}
	*/

	_rtw_memset(hdr, 0, WLANHDR_OFFSET);

	set_frame_sub_type(fctrl, pattrib->subtype);

	if (pattrib->subtype & WIFI_DATA_TYPE) {
		if ((check_fwstate(pmlmepriv,  WIFI_STATION_STATE) == _TRUE)) {
#ifdef CONFIG_TDLS
			if (pattrib->direct_link == _TRUE) {
				/* TDLS data transfer, ToDS=0, FrDs=0 */
				_rtw_memcpy(pwlanhdr->addr1, pattrib->dst, ETH_ALEN);
				_rtw_memcpy(pwlanhdr->addr2, pattrib->src, ETH_ALEN);
				_rtw_memcpy(pwlanhdr->addr3, get_bssid(pmlmepriv), ETH_ALEN);

				if (pattrib->qos_en)
					qos_option = _TRUE;
			} else
#endif /* CONFIG_TDLS */
			{
				/* to_ds = 1, fr_ds = 0; */
				/* 1.Data transfer to AP */
				/* 2.Arp pkt will relayed by AP */
				SetToDs(fctrl);
				_rtw_memcpy(pwlanhdr->addr1, get_bssid(pmlmepriv), ETH_ALEN);
				_rtw_memcpy(pwlanhdr->addr2, pattrib->ta, ETH_ALEN);
				_rtw_memcpy(pwlanhdr->addr3, pattrib->dst, ETH_ALEN);

				if (pqospriv->qos_option)
					qos_option = _TRUE;
			}
		} else if ((check_fwstate(pmlmepriv,  WIFI_AP_STATE) == _TRUE)) {
			/* to_ds = 0, fr_ds = 1; */
			SetFrDs(fctrl);
			_rtw_memcpy(pwlanhdr->addr1, pattrib->dst, ETH_ALEN);
			_rtw_memcpy(pwlanhdr->addr2, get_bssid(pmlmepriv), ETH_ALEN);
			_rtw_memcpy(pwlanhdr->addr3, pattrib->src, ETH_ALEN);

			if (pattrib->qos_en)
				qos_option = _TRUE;
		} else if ((check_fwstate(pmlmepriv, WIFI_ADHOC_STATE) == _TRUE) ||
			(check_fwstate(pmlmepriv, WIFI_ADHOC_MASTER_STATE) == _TRUE)) {
			_rtw_memcpy(pwlanhdr->addr1, pattrib->dst, ETH_ALEN);
			_rtw_memcpy(pwlanhdr->addr2, pattrib->ta, ETH_ALEN);
			_rtw_memcpy(pwlanhdr->addr3, get_bssid(pmlmepriv), ETH_ALEN);

			if (pattrib->qos_en)
				qos_option = _TRUE;
#ifdef CONFIG_RTW_MESH
		} else if (check_fwstate(pmlmepriv, WIFI_MESH_STATE) == _TRUE) {
			rtw_mesh_tx_build_whdr(padapter, pattrib, fctrl, pwlanhdr);
			if (pattrib->qos_en)
				qos_option = _TRUE;
			else {
				RTW_WARN("[%s] !qos_en in Mesh\n", __FUNCTION__);
				res = _FAIL;
				goto exit;
			}
#endif
		} else {
			res = _FAIL;
			goto exit;
		}

		if (pattrib->mdata)
			SetMData(fctrl);

		if (pattrib->encrypt)
			SetPrivacy(fctrl);

		if (qos_option) {
			qc = (unsigned short *)(hdr + pattrib->hdrlen - 2);

			if (pattrib->priority)
				SetPriority(qc, pattrib->priority);

			SetEOSP(qc, pattrib->eosp);

			SetAckpolicy(qc, pattrib->ack_policy);

			if(pattrib->amsdu)
				SetAMsdu(qc, pattrib->amsdu);
#ifdef CONFIG_RTW_MESH
			if (MLME_IS_MESH(padapter)) {
				/* active: don't care, light sleep: 0, deep sleep: 1*/
				set_mps_lv(qc, 0); //TBD

				/* TBD: temporary set (rspi, eosp) = (0, 1) which means End MPSP */
				set_rspi(qc, 0);
				SetEOSP(qc, 1);

				set_mctrl_present(qc, 1);
			}
#endif
		}

		/* TODO: fill HT Control Field */

		/* Update Seq Num will be handled by f/w */
		{
			struct sta_info *psta;
			psta = rtw_get_stainfo(&padapter->stapriv, pattrib->ra);
			if (pattrib->psta != psta) {
				RTW_INFO("%s, pattrib->psta(%p) != psta(%p)\n", __func__, pattrib->psta, psta);
				return _FAIL;
			}

			if (psta == NULL) {
				RTW_INFO("%s, psta==NUL\n", __func__);
				return _FAIL;
			}

			if (!(psta->state & _FW_LINKED)) {
				RTW_INFO("%s, psta->state(0x%x) != _FW_LINKED\n", __func__, psta->state);
				return _FAIL;
			}


			if (psta) {
				unsigned int draw;

				/* one atomic draw: senders of this station and TID get here without a common lock (rtw_seq.h) */
				draw = rtw_seq_draw(&psta->sta_xmitpriv.txseq_tid[pattrib->priority]);
				pattrib->seqnum = rtw_seq_of(draw);

				SetSeqNum(hdr, pattrib->seqnum);

#ifdef CONFIG_80211N_HT
#if 0 /* move into update_attrib_phy_info(). */
				/* check if enable ampdu */
				if (pattrib->ht_en && psta->htpriv.ampdu_enable) {
					if (psta->htpriv.agg_enable_bitmap & BIT(pattrib->priority))
						pattrib->ampdu_en = _TRUE;
				}
#endif
				/*
				 * a frame drawn before the block-ack session's start leaves
				 * outside an aggregate; decided from this frame's own draw,
				 * the start moved forward only (rtw_seq.h)
				 */
				if (pattrib->ampdu_en == _TRUE
				    && !rtw_ba_start_admit(&psta->BA_starting_seqctrl[pattrib->priority & 0x0f], draw))
					pattrib->ampdu_en = _FALSE;
#endif /* CONFIG_80211N_HT */
			}
		}

	} else {

	}

exit:


	return res;
}

s32 rtw_txframes_pending(_adapter *padapter)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

	return ((_rtw_queue_empty(&pxmitpriv->be_pending) == _FALSE) ||
		(_rtw_queue_empty(&pxmitpriv->bk_pending) == _FALSE) ||
		(_rtw_queue_empty(&pxmitpriv->vi_pending) == _FALSE) ||
		(_rtw_queue_empty(&pxmitpriv->vo_pending) == _FALSE));
}

s32 rtw_txframes_sta_ac_pending(_adapter *padapter, struct pkt_attrib *pattrib)
{
	struct sta_info *psta;
	struct tx_servq *ptxservq;
	int priority = pattrib->priority;
	/*
		if(pattrib->psta)
		{
			psta = pattrib->psta;
		}
		else
		{
			RTW_INFO("%s, call rtw_get_stainfo()\n", __func__);
			psta=rtw_get_stainfo(&padapter->stapriv ,&pattrib->ra[0]);
		}
	*/
	psta = rtw_get_stainfo(&padapter->stapriv, pattrib->ra);
	if (pattrib->psta != psta) {
		RTW_INFO("%s, pattrib->psta(%p) != psta(%p)\n", __func__, pattrib->psta, psta);
		return 0;
	}

	if (psta == NULL) {
		RTW_INFO("%s, psta==NUL\n", __func__);
		return 0;
	}

	if (!(psta->state & _FW_LINKED)) {
		RTW_INFO("%s, psta->state(0x%x) != _FW_LINKED\n", __func__, psta->state);
		return 0;
	}

	switch (priority) {
	case 1:
	case 2:
		ptxservq = &(psta->sta_xmitpriv.bk_q);
		break;
	case 4:
	case 5:
		ptxservq = &(psta->sta_xmitpriv.vi_q);
		break;
	case 6:
	case 7:
		ptxservq = &(psta->sta_xmitpriv.vo_q);
		break;
	case 0:
	case 3:
	default:
		ptxservq = &(psta->sta_xmitpriv.be_q);
		break;

	}

	return ptxservq->qcnt;
}

#ifdef CONFIG_TDLS

int rtw_build_tdls_ies(_adapter *padapter, struct xmit_frame *pxmitframe, u8 *pframe, struct tdls_txmgmt *ptxmgmt)
{
	struct pkt_attrib *pattrib = &pxmitframe->attrib;
	struct sta_info *ptdls_sta = NULL;
	int res = _SUCCESS;

	ptdls_sta = rtw_get_stainfo((&padapter->stapriv), pattrib->dst);
	if (ptdls_sta == NULL) {
		switch (ptxmgmt->action_code) {
		case TDLS_DISCOVERY_REQUEST:
		case TUNNELED_PROBE_REQ:
		case TUNNELED_PROBE_RSP:
			break;
		default:
			RTW_INFO("[TDLS] %s - Direct Link Peer = "MAC_FMT" not found for action = %d\n", __func__, MAC_ARG(pattrib->dst), ptxmgmt->action_code);
			res = _FAIL;
			goto exit;
		}
	}

	switch (ptxmgmt->action_code) {
	case TDLS_SETUP_REQUEST:
		rtw_build_tdls_setup_req_ies(padapter, pxmitframe, pframe, ptxmgmt, ptdls_sta);
		break;
	case TDLS_SETUP_RESPONSE:
		rtw_build_tdls_setup_rsp_ies(padapter, pxmitframe, pframe, ptxmgmt, ptdls_sta);
		break;
	case TDLS_SETUP_CONFIRM:
		rtw_build_tdls_setup_cfm_ies(padapter, pxmitframe, pframe, ptxmgmt, ptdls_sta);
		break;
	case TDLS_TEARDOWN:
		rtw_build_tdls_teardown_ies(padapter, pxmitframe, pframe, ptxmgmt, ptdls_sta);
		break;
	case TDLS_DISCOVERY_REQUEST:
		rtw_build_tdls_dis_req_ies(padapter, pxmitframe, pframe, ptxmgmt);
		break;
	case TDLS_PEER_TRAFFIC_INDICATION:
		rtw_build_tdls_peer_traffic_indication_ies(padapter, pxmitframe, pframe, ptxmgmt, ptdls_sta);
		break;
#ifdef CONFIG_TDLS_CH_SW
	case TDLS_CHANNEL_SWITCH_REQUEST:
		rtw_build_tdls_ch_switch_req_ies(padapter, pxmitframe, pframe, ptxmgmt, ptdls_sta);
		break;
	case TDLS_CHANNEL_SWITCH_RESPONSE:
		rtw_build_tdls_ch_switch_rsp_ies(padapter, pxmitframe, pframe, ptxmgmt, ptdls_sta);
		break;
#endif
	case TDLS_PEER_TRAFFIC_RESPONSE:
		rtw_build_tdls_peer_traffic_rsp_ies(padapter, pxmitframe, pframe, ptxmgmt, ptdls_sta);
		break;
#ifdef CONFIG_WFD
	case TUNNELED_PROBE_REQ:
		rtw_build_tunneled_probe_req_ies(padapter, pxmitframe, pframe);
		break;
	case TUNNELED_PROBE_RSP:
		rtw_build_tunneled_probe_rsp_ies(padapter, pxmitframe, pframe);
		break;
#endif /* CONFIG_WFD */
	default:
		res = _FAIL;
		break;
	}

exit:
	return res;
}

s32 rtw_make_tdls_wlanhdr(_adapter *padapter , u8 *hdr, struct pkt_attrib *pattrib, struct tdls_txmgmt *ptxmgmt)
{
	u16 *qc;
	struct rtw_ieee80211_hdr *pwlanhdr = (struct rtw_ieee80211_hdr *)hdr;
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct qos_priv *pqospriv = &pmlmepriv->qospriv;
	struct sta_priv	*pstapriv = &padapter->stapriv;
	struct sta_info *psta = NULL, *ptdls_sta = NULL;
	u8 tdls_seq = 0, baddr[ETH_ALEN] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

	sint res = _SUCCESS;
	u16 *fctrl = &pwlanhdr->frame_ctl;


	_rtw_memset(hdr, 0, WLANHDR_OFFSET);

	set_frame_sub_type(fctrl, pattrib->subtype);

	switch (ptxmgmt->action_code) {
	case TDLS_SETUP_REQUEST:
	case TDLS_SETUP_RESPONSE:
	case TDLS_SETUP_CONFIRM:
	case TDLS_PEER_TRAFFIC_INDICATION:
	case TDLS_PEER_PSM_REQUEST:
	case TUNNELED_PROBE_REQ:
	case TUNNELED_PROBE_RSP:
	case TDLS_DISCOVERY_REQUEST:
		SetToDs(fctrl);
		_rtw_memcpy(pwlanhdr->addr1, get_bssid(pmlmepriv), ETH_ALEN);
		_rtw_memcpy(pwlanhdr->addr2, pattrib->src, ETH_ALEN);
		_rtw_memcpy(pwlanhdr->addr3, pattrib->dst, ETH_ALEN);
		break;
	case TDLS_CHANNEL_SWITCH_REQUEST:
	case TDLS_CHANNEL_SWITCH_RESPONSE:
	case TDLS_PEER_PSM_RESPONSE:
	case TDLS_PEER_TRAFFIC_RESPONSE:
		_rtw_memcpy(pwlanhdr->addr1, pattrib->dst, ETH_ALEN);
		_rtw_memcpy(pwlanhdr->addr2, pattrib->src, ETH_ALEN);
		_rtw_memcpy(pwlanhdr->addr3, get_bssid(pmlmepriv), ETH_ALEN);
		tdls_seq = 1;
		break;
	case TDLS_TEARDOWN:
		/* by the path _issue_tdls_teardown() chose: direct when its receiver is not the AP */
		if (!_rtw_memcmp(pattrib->ra, get_bssid(pmlmepriv), ETH_ALEN)) {
			_rtw_memcpy(pwlanhdr->addr1, pattrib->dst, ETH_ALEN);
			_rtw_memcpy(pwlanhdr->addr2, pattrib->src, ETH_ALEN);
			_rtw_memcpy(pwlanhdr->addr3, get_bssid(pmlmepriv), ETH_ALEN);
			tdls_seq = 1;
		} else {
			SetToDs(fctrl);
			_rtw_memcpy(pwlanhdr->addr1, get_bssid(pmlmepriv), ETH_ALEN);
			_rtw_memcpy(pwlanhdr->addr2, pattrib->src, ETH_ALEN);
			_rtw_memcpy(pwlanhdr->addr3, pattrib->dst, ETH_ALEN);
		}
		break;
	}

	if (pattrib->encrypt)
		SetPrivacy(fctrl);

	if (ptxmgmt->action_code == TDLS_PEER_TRAFFIC_RESPONSE)
		SetPwrMgt(fctrl);

	if (pqospriv->qos_option) {
		qc = (unsigned short *)(hdr + pattrib->hdrlen - 2);
		if (pattrib->priority)
			SetPriority(qc, pattrib->priority);
		SetAckpolicy(qc, pattrib->ack_policy);
	}

	psta = pattrib->psta;

	/* 1. update seq_num per link by sta_info */
	/* 2. rewrite encrypt to _AES_, also rewrite iv_len, icv_len */
	if (tdls_seq == 1) {
		ptdls_sta = rtw_get_stainfo(pstapriv, pattrib->dst);
		if (ptdls_sta) {
			pattrib->seqnum = rtw_seq_next(&ptdls_sta->sta_xmitpriv.txseq_tid[pattrib->priority]);
			SetSeqNum(hdr, pattrib->seqnum);

			if (pattrib->encrypt) {
				pattrib->encrypt = _AES_;
				pattrib->iv_len = 8;
				pattrib->icv_len = 8;
				pattrib->bswenc = _FALSE;
			}
			pattrib->mac_id = ptdls_sta->cmn.mac_id;
		} else {
			res = _FAIL;
			goto exit;
		}
	} else if (psta) {
		pattrib->seqnum = rtw_seq_next(&psta->sta_xmitpriv.txseq_tid[pattrib->priority]);
		SetSeqNum(hdr, pattrib->seqnum);
	}


exit:


	return res;
}

s32 rtw_xmit_tdls_coalesce(_adapter *padapter, struct xmit_frame *pxmitframe, struct tdls_txmgmt *ptxmgmt)
{
	s32 llc_sz;

	u8 *pframe, *mem_start;

	struct sta_info		*psta;
	struct sta_priv		*pstapriv = &padapter->stapriv;
	struct mlme_priv	*pmlmepriv = &padapter->mlmepriv;
	struct pkt_attrib	*pattrib = &pxmitframe->attrib;
	u8 *pbuf_start;
	s32 res = _SUCCESS;


	/*
	 * The station update_tdls_attrib() bound the frame's key and packet
	 * number for. Without it (no such station, or nothing bound) there is
	 * no frame: a station looked up again here would have no number.
	 */
	psta = pattrib->psta;
	if (psta == NULL) {
		res = _FAIL;
		goto exit;
	}

	if (pxmitframe->buf_addr == NULL) {
		res = _FAIL;
		goto exit;
	}

	pbuf_start = pxmitframe->buf_addr;
	mem_start = pbuf_start + TXDESC_OFFSET;

	if (rtw_make_tdls_wlanhdr(padapter, mem_start, pattrib, ptxmgmt) == _FAIL) {
		res = _FAIL;
		goto exit;
	}

	pframe = mem_start;
	pframe += pattrib->hdrlen;

	/*
	 * The IV is the one update_tdls_attrib() drew for this frame under the
	 * station's tx_key_lock, as the data path's is (rtw_xmitframe_coalesce()).
	 * A second number drawn here, without the lock and from process
	 * context, raced the data path's draws of the same counter.
	 */
	if (pattrib->iv_len) {
		_rtw_memcpy(pframe, pattrib->iv, pattrib->iv_len);
		pframe += pattrib->iv_len;

	}

	llc_sz = rtw_put_snap(pframe, pattrib->ether_type);
	pframe += llc_sz;

	/* pattrib->pktlen will be counted in rtw_build_tdls_ies */
	pattrib->pktlen = 0;

	rtw_build_tdls_ies(padapter, pxmitframe, pframe, ptxmgmt);

	if ((pattrib->icv_len > 0) && (pattrib->bswenc)) {
		pframe += pattrib->pktlen;
		_rtw_memcpy(pframe, pattrib->icv, pattrib->icv_len);
		pframe += pattrib->icv_len;
	}

	pattrib->nr_frags = 1;
	pattrib->last_txcmdsz = pattrib->hdrlen + pattrib->iv_len + llc_sz +
		((pattrib->bswenc) ? pattrib->icv_len : 0) + pattrib->pktlen;

	if (xmitframe_addmic(padapter, pxmitframe) == _FAIL) {
		res = _FAIL;
		goto exit;
	}

	if (xmitframe_swencrypt(padapter, pxmitframe) == _FAIL) {
		res = _FAIL;
		goto exit;
	}

	update_attrib_vcs_info(padapter, pxmitframe);

exit:


	return res;
}
#endif /* CONFIG_TDLS */

/*
 * Calculate wlan 802.11 packet MAX size from pkt_attrib
 * This function doesn't consider fragment case
 */
u32 rtw_calculate_wlan_pkt_size_by_attribue(struct pkt_attrib *pattrib)
{
	u32	len = 0;

	len = pattrib->hdrlen /* WLAN Header */
		+ pattrib->iv_len /* IV */
		+ XATTRIB_GET_MCTRL_LEN(pattrib)
		+ SNAP_SIZE + sizeof(u16) /* LLC */
		+ pattrib->pktlen
		+ (pattrib->encrypt == _TKIP_ ? 8 : 0) /* MIC */
		+ (pattrib->bswenc ? pattrib->icv_len : 0) /* ICV */
		;

	return len;
}

#ifdef CONFIG_TX_AMSDU
s32 check_amsdu(struct xmit_frame *pxmitframe)
{
	struct pkt_attrib *pattrib;
	s32 ret = _TRUE;

	if (!pxmitframe)
		ret = _FALSE;

	pattrib = &pxmitframe->attrib;

	if (IS_MCAST(pattrib->ra))
		ret = _FALSE;

	if ((pattrib->ether_type == 0x888e) ||
		(pattrib->ether_type == 0x0806) ||
		(pattrib->ether_type == 0x88b4) ||
		(pattrib->dhcp_pkt == 1))
		ret = _FALSE;

	if ((pattrib->encrypt == _WEP40_) ||
	    (pattrib->encrypt == _WEP104_) ||
	    (pattrib->encrypt == _TKIP_))
		ret = _FALSE;

	if (!pattrib->qos_en)
		ret = _FALSE;

	if (IS_AMSDU_AMPDU_NOT_VALID(pattrib))
		ret = _FALSE;

	return ret;
}

s32 check_amsdu_tx_support(_adapter *padapter)
{
	struct dvobj_priv *pdvobjpriv;
	int tx_amsdu;
	int tx_amsdu_rate;
	int current_tx_rate;
	s32 ret = _FALSE;

	pdvobjpriv = adapter_to_dvobj(padapter);
	tx_amsdu = padapter->tx_amsdu;
	tx_amsdu_rate = padapter->tx_amsdu_rate;
	current_tx_rate = pdvobjpriv->traffic_stat.cur_tx_tp;

	if (tx_amsdu == 1)
		ret = _TRUE;
	else if (tx_amsdu == 2 && (tx_amsdu_rate == 0 || current_tx_rate > tx_amsdu_rate))
		ret = _TRUE;
	else
		ret = _FALSE;

	return ret;
}

s32 rtw_xmitframe_coalesce_amsdu(_adapter *padapter, struct xmit_frame *pxmitframe, struct xmit_frame *pxmitframe_queue)
{

	struct pkt_file pktfile;
	struct pkt_attrib *pattrib;
	_pkt *pkt;

	struct pkt_file pktfile_queue;
	struct pkt_attrib *pattrib_queue;
	_pkt *pkt_queue;

	s32 llc_sz, mem_sz;

	s32 padding = 0;

	u8 *pframe, *mem_start;
	u8 hw_hdr_offset;

	u16* len;
	u8 *pbuf_start;
	s32 res = _SUCCESS;

	if (pxmitframe->buf_addr == NULL) {
		RTW_INFO("==> %s buf_addr==NULL\n", __FUNCTION__);
		return _FAIL;
	}


	pbuf_start = pxmitframe->buf_addr;

#ifdef CONFIG_USB_TX_AGGREGATION
	hw_hdr_offset =  TXDESC_SIZE + (pxmitframe->pkt_offset * PACKET_OFFSET_SZ);
#else
#ifdef CONFIG_TX_EARLY_MODE /* for SDIO && Tx Agg */
	hw_hdr_offset = TXDESC_OFFSET + EARLY_MODE_INFO_SIZE;
#else
	hw_hdr_offset = TXDESC_OFFSET;
#endif
#endif

	mem_start = pbuf_start + hw_hdr_offset; //for DMA

	pattrib = &pxmitframe->attrib;

	pattrib->amsdu = 1;

	if (rtw_make_wlanhdr(padapter, mem_start, pattrib) == _FAIL) {
		RTW_INFO("rtw_xmitframe_coalesce: rtw_make_wlanhdr fail; drop pkt\n");
		res = _FAIL;
		goto exit;
	}

	llc_sz = 0;

	pframe = mem_start;

	//SetMFrag(mem_start);
	ClearMFrag(mem_start);

	pframe += pattrib->hdrlen;

	/* adding icv, if necessary... */
	if (pattrib->iv_len) {
		_rtw_memcpy(pframe, pattrib->iv, pattrib->iv_len); // queue or new?

		RTW_DBG("rtw_xmitframe_coalesce: keyid=%d pattrib->iv[3]=%.2x pframe=%.2x %.2x %.2x %.2x\n",
			padapter->securitypriv.dot11PrivacyKeyIndex, pattrib->iv[3], *pframe, *(pframe + 1), *(pframe + 2), *(pframe + 3));

		pframe += pattrib->iv_len;
	}

	pattrib->last_txcmdsz = pattrib->hdrlen + pattrib->iv_len;

	if(pxmitframe_queue)
	{
		pattrib_queue = &pxmitframe_queue->attrib;
		pkt_queue = pxmitframe_queue->pkt;

		_rtw_open_pktfile(pkt_queue, &pktfile_queue);
		_rtw_pktfile_read(&pktfile_queue, NULL, pattrib_queue->pkt_hdrlen);

		#ifdef CONFIG_RTW_MESH
		if (MLME_IS_MESH(padapter)) {
			/* mDA(6), mSA(6), len(2), mctrl */
			_rtw_memcpy(pframe, pattrib_queue->mda, ETH_ALEN);
			pframe += ETH_ALEN;
			_rtw_memcpy(pframe, pattrib_queue->msa, ETH_ALEN);
			pframe += ETH_ALEN;
			len = (u16*)pframe;
			pframe += 2;
			rtw_mesh_tx_build_mctrl(padapter, pattrib_queue, pframe);
			pframe += XATTRIB_GET_MCTRL_LEN(pattrib_queue);
		} else
		#endif
		{
			/* 802.3 MAC Header DA(6)  SA(6)  Len(2)*/
			_rtw_memcpy(pframe, pattrib_queue->dst, ETH_ALEN);
			pframe += ETH_ALEN;
			_rtw_memcpy(pframe, pattrib_queue->src, ETH_ALEN);
			pframe += ETH_ALEN;
			len = (u16*)pframe;
			pframe += 2;
		}

		llc_sz = rtw_put_snap(pframe, pattrib_queue->ether_type);
		pframe += llc_sz;

		mem_sz = _rtw_pktfile_read(&pktfile_queue, pframe, pattrib_queue->pktlen);
		pframe += mem_sz;

		*len = htons(XATTRIB_GET_MCTRL_LEN(pattrib_queue) + llc_sz + mem_sz);

		//calc padding
		padding = 4 - ((ETH_HLEN + XATTRIB_GET_MCTRL_LEN(pattrib_queue) + llc_sz + mem_sz) & (4-1));
		if(padding == 4)
			padding = 0;

		//_rtw_memset(pframe,0xaa, padding);
		pframe += padding;

		pattrib->last_txcmdsz += ETH_HLEN + XATTRIB_GET_MCTRL_LEN(pattrib_queue) + llc_sz + mem_sz + padding ;
	}

	//2nd mpdu

	pkt = pxmitframe->pkt;
	_rtw_open_pktfile(pkt, &pktfile);
	_rtw_pktfile_read(&pktfile, NULL, pattrib->pkt_hdrlen);

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(padapter)) {
		/* mDA(6), mSA(6), len(2), mctrl */
		_rtw_memcpy(pframe, pattrib->mda, ETH_ALEN);
		pframe += ETH_ALEN;
		_rtw_memcpy(pframe, pattrib->msa, ETH_ALEN);
		pframe += ETH_ALEN;
		len = (u16*)pframe;
		pframe += 2;
		rtw_mesh_tx_build_mctrl(padapter, pattrib, pframe);
		pframe += XATTRIB_GET_MCTRL_LEN(pattrib);
	} else
#endif
	{
		/* 802.3 MAC Header  DA(6)  SA(6)  Len(2) */
		_rtw_memcpy(pframe, pattrib->dst, ETH_ALEN);
		pframe += ETH_ALEN;
		_rtw_memcpy(pframe, pattrib->src, ETH_ALEN);
		pframe += ETH_ALEN;
		len = (u16*)pframe;
		pframe += 2;
	}

	llc_sz = rtw_put_snap(pframe, pattrib->ether_type);
	pframe += llc_sz;

	mem_sz = _rtw_pktfile_read(&pktfile, pframe, pattrib->pktlen);

	pframe += mem_sz;

	*len = htons(XATTRIB_GET_MCTRL_LEN(pattrib) + llc_sz + mem_sz);

	//the last ampdu has no padding
	padding = 0;

	pattrib->nr_frags = 1;

	pattrib->last_txcmdsz += ETH_HLEN + XATTRIB_GET_MCTRL_LEN(pattrib) + llc_sz + mem_sz + padding +
		((pattrib->bswenc) ? pattrib->icv_len : 0) ;

	if ((pattrib->icv_len > 0) && (pattrib->bswenc)) {
		_rtw_memcpy(pframe, pattrib->icv, pattrib->icv_len);
		pframe += pattrib->icv_len;
	}

	if (xmitframe_addmic(padapter, pxmitframe) == _FAIL) {
		RTW_INFO("xmitframe_addmic(padapter, pxmitframe)==_FAIL\n");
		res = _FAIL;
		goto exit;
	}

	if (xmitframe_swencrypt(padapter, pxmitframe) == _FAIL) {
		res = _FAIL;
		goto exit;
	}

	update_attrib_vcs_info(padapter, pxmitframe);

exit:
	return res;
}
#endif /* CONFIG_TX_AMSDU */

/*

This sub-routine will perform all the following:

1. remove 802.3 header.
2. create wlan_header, based on the info in pxmitframe
3. append sta's iv/ext-iv
4. append LLC
5. move frag chunk from pframe to pxmitframe->mem
6. apply sw-encrypt, if necessary.

*/
s32 rtw_xmitframe_coalesce(_adapter *padapter, _pkt *pkt, struct xmit_frame *pxmitframe)
{
	struct pkt_file pktfile;

	s32 frg_inx, frg_len, mpdu_len, llc_sz, mem_sz;

	u8 *pframe, *mem_start;
	u8 hw_hdr_offset;

	/* struct sta_info		*psta; */
	/* struct sta_priv		*pstapriv = &padapter->stapriv; */
	/* struct mlme_priv	*pmlmepriv = &padapter->mlmepriv; */
	struct xmit_priv	*pxmitpriv = &padapter->xmitpriv;

	struct pkt_attrib	*pattrib = &pxmitframe->attrib;

	u8 *pbuf_start;

	s32 bmcst = IS_MCAST(pattrib->ra);
	s32 res = _SUCCESS;


	/*
		if (pattrib->psta)
		{
			psta = pattrib->psta;
		} else
		{
			RTW_INFO("%s, call rtw_get_stainfo()\n", __func__);
			psta = rtw_get_stainfo(&padapter->stapriv, pattrib->ra);
		}

		if(psta==NULL)
		{

			RTW_INFO("%s, psta==NUL\n", __func__);
			return _FAIL;
		}


		if(!(psta->state &_FW_LINKED))
		{
			RTW_INFO("%s, psta->state(0x%x) != _FW_LINKED\n", __func__, psta->state);
			return _FAIL;
		}
	*/
	if (pxmitframe->buf_addr == NULL) {
		RTW_INFO("==> %s buf_addr==NULL\n", __FUNCTION__);
		return _FAIL;
	}

	/*
	 * The MAC is to encrypt this frame, and the key its number was drawn
	 * for has left the security CAM since (rtw_tx_key.h): it does not go
	 * out. Every frame serialized here was bound by update_attrib_sec_info.
	 */
	if (unlikely(rtw_tx_key_frame_stale(READ_ONCE(pattrib->psta->sta_xmitpriv.tx_key_gen), pattrib->key_gen,
					    pattrib->encrypt, pattrib->bswenc))) {
		ATOMIC_INC(&pxmitpriv->tx_drop_key_stale);
		return _FAIL;
	}

	pbuf_start = pxmitframe->buf_addr;

#ifdef CONFIG_USB_TX_AGGREGATION
	hw_hdr_offset =  TXDESC_SIZE + (pxmitframe->pkt_offset * PACKET_OFFSET_SZ);
#else
#ifdef CONFIG_TX_EARLY_MODE /* for SDIO && Tx Agg */
	hw_hdr_offset = TXDESC_OFFSET + EARLY_MODE_INFO_SIZE;
#else
	hw_hdr_offset = TXDESC_OFFSET;
#endif
#endif

	mem_start = pbuf_start +	hw_hdr_offset;

	if (rtw_make_wlanhdr(padapter, mem_start, pattrib) == _FAIL) {
		RTW_INFO("rtw_xmitframe_coalesce: rtw_make_wlanhdr fail; drop pkt\n");
		res = _FAIL;
		goto exit;
	}

	_rtw_open_pktfile(pkt, &pktfile);
	_rtw_pktfile_read(&pktfile, NULL, pattrib->pkt_hdrlen);

	frg_inx = 0;
	frg_len = pxmitpriv->frag_len - 4;/* 2346-4 = 2342 */

	while (1) {
		llc_sz = 0;

		mpdu_len = frg_len;

		pframe = mem_start;

		SetMFrag(mem_start);

		pframe += pattrib->hdrlen;
		mpdu_len -= pattrib->hdrlen;

		/* adding icv, if necessary... */
		if (pattrib->iv_len) {
#if 0
			/* if (check_fwstate(pmlmepriv, WIFI_MP_STATE)) */
			/*	psta = rtw_get_stainfo(pstapriv, get_bssid(pmlmepriv)); */
			/* else */
			/*	psta = rtw_get_stainfo(pstapriv, pattrib->ra); */

			if (psta != NULL) {
				switch (pattrib->encrypt) {
				case _WEP40_:
				case _WEP104_:
					WEP_IV(pattrib->iv, psta->dot11txpn, pattrib->key_idx);
					break;
				case _TKIP_:
					if (bmcst)
						TKIP_IV(pattrib->iv, psta->dot11txpn, pattrib->key_idx);
					else
						TKIP_IV(pattrib->iv, psta->dot11txpn, 0);
					break;
				case _AES_:
					if (bmcst)
						AES_IV(pattrib->iv, psta->dot11txpn, pattrib->key_idx);
					else
						AES_IV(pattrib->iv, psta->dot11txpn, 0);
					break;
#ifdef CONFIG_WAPI_SUPPORT
				case _SMS4_:
					rtw_wapi_get_iv(padapter, pattrib->ra, pattrib->iv);
					break;
#endif
				}
			}
#endif
			_rtw_memcpy(pframe, pattrib->iv, pattrib->iv_len);


			pframe += pattrib->iv_len;

			mpdu_len -= pattrib->iv_len;
		}

		if (frg_inx == 0) {
			#ifdef CONFIG_RTW_MESH
			if (MLME_IS_MESH(padapter)) {
				rtw_mesh_tx_build_mctrl(padapter, pattrib, pframe);
				pframe += XATTRIB_GET_MCTRL_LEN(pattrib);
				mpdu_len -= XATTRIB_GET_MCTRL_LEN(pattrib);
			}
			#endif

			llc_sz = rtw_put_snap(pframe, pattrib->ether_type);
			pframe += llc_sz;
			mpdu_len -= llc_sz;
		}

		if ((pattrib->icv_len > 0) && (pattrib->bswenc))
			mpdu_len -= pattrib->icv_len;


		if (bmcst) {
			/* don't do fragment to broadcat/multicast packets */
			mem_sz = _rtw_pktfile_read(&pktfile, pframe, pattrib->pktlen);
		} else
			mem_sz = _rtw_pktfile_read(&pktfile, pframe, mpdu_len);

		pframe += mem_sz;

		if ((pattrib->icv_len > 0) && (pattrib->bswenc)) {
			_rtw_memcpy(pframe, pattrib->icv, pattrib->icv_len);
			pframe += pattrib->icv_len;
		}

		frg_inx++;

		if (bmcst || (rtw_endofpktfile(&pktfile) == _TRUE)) {
			pattrib->nr_frags = frg_inx;

			pattrib->last_txcmdsz = pattrib->hdrlen + pattrib->iv_len +
				((pattrib->nr_frags == 1) ? (XATTRIB_GET_MCTRL_LEN(pattrib) + llc_sz) : 0) +
				((pattrib->bswenc) ? pattrib->icv_len : 0) + mem_sz;

			ClearMFrag(mem_start);

			break;
		}

		/*
		 * The frame does not fit in one MPDU of the fragmentation
		 * threshold. Neither sender can transmit the fragments: the
		 * xmit buffer carries one USB transfer (rtw_dump_xframe()),
		 * the aggregator places and describes each frame as one MPDU,
		 * and the descriptor never marks a fragment that has more to
		 * follow. The threshold is the maximum and a frame of the
		 * interface's MTU never reaches it; one that does is dropped.
		 */
		res = _FAIL;
		goto exit;
	}

	if (xmitframe_addmic(padapter, pxmitframe) == _FAIL) {
		RTW_INFO("xmitframe_addmic(padapter, pxmitframe)==_FAIL\n");
		res = _FAIL;
		goto exit;
	}

	if (xmitframe_swencrypt(padapter, pxmitframe) == _FAIL) {
		res = _FAIL;
		goto exit;
	}

	if (bmcst == _FALSE)
		update_attrib_vcs_info(padapter, pxmitframe);
	else
		pattrib->vcs_mode = NONE_VCS;

exit:


	return res;
}

#if defined(CONFIG_IEEE80211W) || defined(CONFIG_RTW_MESH)
/*
 * CCMP encryption for unicast robust mgmt frame and broadcast group privicy action
 * BIP for broadcast robust mgmt frame
 *
 * Returns RTW_MGMT_PROTECTED when the frame was protected, RTW_MGMT_UNPROTECTED
 * when 802.11w sends it as given (not a robust frame, a peer without MFP or
 * without a station entry or pairwise key yet, a group-addressed frame without
 * an IGTK, a test
 * frame sent unprotected on purpose), and RTW_MGMT_REFUSED when it needed
 * protection and could not get it: the caller must drop it.
 */
enum rtw_mgmt_protect rtw_mgmt_xmitframe_coalesce(_adapter *padapter, _pkt *pkt, struct xmit_frame *pxmitframe)
{
#define DBG_MGMT_XMIT_COALESEC_DUMP 0
#define DBG_MGMT_XMIT_BIP_DUMP 0
#define DBG_MGMT_XMIT_ENC_DUMP 0

	struct pkt_file pktfile;
	s32 frg_inx, frg_len, mpdu_len, llc_sz, mem_sz;
	SIZE_PTR addr;
	u8 *pframe, *mem_start = NULL, *tmp_buf = NULL;
	u8 hw_hdr_offset, subtype ;
	u8 category = 0xFF;
	struct sta_info		*psta = NULL;
	struct xmit_priv	*pxmitpriv = &padapter->xmitpriv;
	struct pkt_attrib	*pattrib = &pxmitframe->attrib;
	u8 *pbuf_start;
	s32 bmcst = IS_MCAST(pattrib->ra);
	enum rtw_mgmt_protect res = RTW_MGMT_REFUSED;
	bool truncated;
	u8 *BIP_AAD = NULL;
	u8 *MGMT_body = NULL;

	struct mlme_ext_priv	*pmlmeext = &padapter->mlmeextpriv;
	struct mlme_priv	*pmlmepriv = &padapter->mlmepriv;
	struct rtw_ieee80211_hdr	*pwlanhdr;
	u8 MME[_MME_IE_LENGTH_];

	_irqL irqL;
	u32	ori_len;
	union pn48 *pn = NULL;
	struct sta_info *pn_sta = NULL;	/* the station pn belongs to, when it is a station's */
	u8 pn_uc = _FALSE;		/* and the frame uses that station's pairwise key */
	u8 kid;

	if (pxmitframe->buf_addr == NULL) {
		RTW_WARN(FUNC_ADPT_FMT" pxmitframe->buf_addr\n"
			, FUNC_ADPT_ARG(padapter));
		return RTW_MGMT_REFUSED;
	}

	mem_start = pframe = (u8 *)(pxmitframe->buf_addr) + TXDESC_OFFSET;
	pwlanhdr = (struct rtw_ieee80211_hdr *)pframe;

	/* without a frame control field it is not a robust management frame */
	if (pattrib->pktlen < 2)
		return RTW_MGMT_UNPROTECTED;

	subtype = get_frame_sub_type(pframe); /* bit(7)~bit(2) */

	/* check if robust mgmt frame */
	if (subtype != WIFI_DEAUTH && subtype != WIFI_DISASSOC && subtype != WIFI_ACTION)
		return RTW_MGMT_UNPROTECTED;

	/*
	 * attrib.ra (the peer, and bmcst) was copied from addr1: a robust frame
	 * that ends inside addr1 has no peer to decide protection for
	 */
	if (pattrib->pktlen < offsetof(struct rtw_ieee80211_hdr_3addr, addr2)) {
		RTW_INFO(FUNC_ADPT_FMT" robust frame of %u bytes without a receiver address\n"
			, FUNC_ADPT_ARG(padapter), pattrib->pktlen);
		return RTW_MGMT_REFUSED;
	}

	/*
	 * the body arithmetic below (pktlen - hdrlen, a u32) needs the whole
	 * header, and an Action frame's category byte follows it. A truncated
	 * frame goes out as given where 802.11w sends it unprotected anyway, and
	 * is refused where it needs protection. A truncated Action frame's
	 * category is unknown: it counts as robust.
	 */
	truncated = pattrib->pktlen < pattrib->hdrlen ||
		    (subtype == WIFI_ACTION &&
		     pattrib->pktlen <= sizeof(struct rtw_ieee80211_hdr_3addr));

	if (subtype == WIFI_ACTION && !truncated) {
		category = *(pframe + sizeof(struct rtw_ieee80211_hdr_3addr));
		if (CATEGORY_IS_NON_ROBUST(category))
			return RTW_MGMT_UNPROTECTED;
	}
	if (!bmcst) {
		if (pattrib->psta)
			psta = pattrib->psta;
		else
			pattrib->psta = psta = rtw_get_stainfo(&padapter->stapriv, pattrib->ra);
		if (psta == NULL) {
			RTW_INFO(FUNC_ADPT_FMT" unicast sta == NULL\n", FUNC_ADPT_ARG(padapter));
			return RTW_MGMT_UNPROTECTED;
		}
		if (!(psta->flags & WLAN_STA_MFP)) {
			/* peer is not MFP capable, no need to encrypt */
			return RTW_MGMT_UNPROTECTED;
		}
		/* a test frame (issue_deauth_11w) sent unprotected on purpose */
		if (pattrib->key_type == IEEE80211W_NO_KEY)
			return RTW_MGMT_UNPROTECTED;
		if (psta->bpairwise_key_installed != _TRUE) {
			RTW_INFO(FUNC_ADPT_FMT" PTK is not installed\n"
				, FUNC_ADPT_ARG(padapter));
			return RTW_MGMT_UNPROTECTED;
		}
		if (truncated) {
			RTW_INFO(FUNC_ADPT_FMT" frame of %u bytes too short to protect\n"
				, FUNC_ADPT_ARG(padapter), pattrib->pktlen);
			return RTW_MGMT_REFUSED;
		}
	}

	/*
	 * a group-addressed frame that goes as given is told so before it costs
	 * an allocation or the key lock, which it could only fail on; under the
	 * lock the keys are checked again
	 */
	if (bmcst && !rtw_pmf_tx_group_protected(
			subtype == WIFI_ACTION && CATEGORY_IS_GROUP_PRIVACY(category),
			MLME_IS_MESH(padapter),
			SEC_IS_BIP_KEY_INSTALLED(&padapter->securitypriv) == _TRUE))
		return RTW_MGMT_UNPROTECTED;

	ori_len = BIP_AAD_SIZE + pattrib->pktlen;
	tmp_buf = BIP_AAD = rtw_zmalloc(ori_len);
	if (BIP_AAD == NULL)
		return RTW_MGMT_REFUSED;

	_enter_critical_bh(&padapter->security_key_mutex, &irqL);

	if (bmcst) {
		if (subtype == WIFI_ACTION && CATEGORY_IS_GROUP_PRIVACY(category)) {
			/* broadcast group privacy action frame */
			#if DBG_MGMT_XMIT_COALESEC_DUMP
			RTW_INFO(FUNC_ADPT_FMT" broadcast gp action(%u)\n"
				, FUNC_ADPT_ARG(padapter), category);
			#endif

			if (pattrib->psta)
				psta = pattrib->psta;
			else
				pattrib->psta = psta = rtw_get_bcmc_stainfo(padapter);
			if (psta == NULL) {
				RTW_INFO(FUNC_ADPT_FMT" broadcast sta == NULL\n"
					, FUNC_ADPT_ARG(padapter));
				goto xmitframe_coalesce_fail;
			}
			if (padapter->securitypriv.binstallGrpkey != _TRUE) {
				RTW_INFO(FUNC_ADPT_FMT" GTK is not installed\n"
					, FUNC_ADPT_ARG(padapter));
				goto xmitframe_coalesce_fail;
			}

			pn = &psta->dot11txpn;
			pn_sta = psta;
			kid = padapter->securitypriv.dot118021XGrpKeyid;
		} else {
			#ifdef CONFIG_IEEE80211W
			/* broadcast robust mgmt frame, using BIP */
			int frame_body_len;
			u8 mic[16];

			/* no IGTK (yet, or a mesh MFP without one): the frame goes as given */
			if (SEC_IS_BIP_KEY_INSTALLED(&padapter->securitypriv) != _TRUE) {
				res = RTW_MGMT_UNPROTECTED;
				goto xmitframe_coalesce_exit;
			}

			if (truncated) {
				RTW_INFO(FUNC_ADPT_FMT" frame of %u bytes too short to protect\n"
					, FUNC_ADPT_ARG(padapter), pattrib->pktlen);
				goto xmitframe_coalesce_fail;
			}

			#if DBG_MGMT_XMIT_COALESEC_DUMP
			if (subtype == WIFI_DEAUTH)
				RTW_INFO(FUNC_ADPT_FMT" braodcast deauth\n", FUNC_ADPT_ARG(padapter));
			else if (subtype == WIFI_DISASSOC)
				RTW_INFO(FUNC_ADPT_FMT" braodcast disassoc\n", FUNC_ADPT_ARG(padapter));
			else if (subtype == WIFI_ACTION) {
				RTW_INFO(FUNC_ADPT_FMT" braodcast action(%u)\n"
					, FUNC_ADPT_ARG(padapter), category);
			}
			#endif

			_rtw_memset(MME, 0, _MME_IE_LENGTH_);

			MGMT_body = pframe + sizeof(struct rtw_ieee80211_hdr_3addr);
			pframe += pattrib->pktlen;

			/* octent 0 and 1 is key index ,BIP keyid is 4 or 5, LSB only need octent 0 */
			MME[0] = padapter->securitypriv.dot11wBIPKeyid;
			/* increase PN and apply to packet */
			padapter->securitypriv.dot11wBIPtxpn.val++;
			RTW_PUT_LE64(&MME[2], padapter->securitypriv.dot11wBIPtxpn.val);

			/* add MME IE with MIC all zero, MME string doesn't include element id and length */
			pframe = rtw_set_ie(pframe, _MME_IE_ , 16 , MME, &(pattrib->pktlen));
			pattrib->last_txcmdsz = pattrib->pktlen;
			/* total frame length - header length */
			frame_body_len = pattrib->pktlen - sizeof(struct rtw_ieee80211_hdr_3addr);

			/* conscruct AAD, copy frame control field */
			_rtw_memcpy(BIP_AAD, &pwlanhdr->frame_ctl, 2);
			ClearRetry(BIP_AAD);
			ClearPwrMgt(BIP_AAD);
			ClearMData(BIP_AAD);
			/* conscruct AAD, copy address 1 to address 3 */
			_rtw_memcpy(BIP_AAD + 2, pwlanhdr->addr1, 18);
			/* copy management fram body */
			_rtw_memcpy(BIP_AAD + BIP_AAD_SIZE, MGMT_body, frame_body_len);

			#if DBG_MGMT_XMIT_BIP_DUMP
			/* dump total packet include MME with zero MIC */
			{
				int i;
				printk("Total packet: ");
				for (i = 0; i < BIP_AAD_SIZE + frame_body_len; i++)
					printk(" %02x ", BIP_AAD[i]);
				printk("\n");
			}
			#endif

			/* calculate mic */
			if (omac1_aes_128(padapter->securitypriv.dot11wBIPKey[padapter->securitypriv.dot11wBIPKeyid].skey
				  , BIP_AAD, BIP_AAD_SIZE + frame_body_len, mic))
				goto xmitframe_coalesce_fail;

			#if DBG_MGMT_XMIT_BIP_DUMP
			/* dump calculated mic result */
			{
				int i;
				printk("Calculated mic result: ");
				for (i = 0; i < 16; i++)
					printk(" %02x ", mic[i]);
				printk("\n");
			}
			#endif

			/* copy right BIP mic value, total is 128bits, we use the 0~63 bits */
			_rtw_memcpy(pframe - 8, mic, 8);

			#if DBG_MGMT_XMIT_BIP_DUMP
			/*dump all packet after mic ok */
			{
				int pp;
				printk("pattrib->pktlen = %d\n", pattrib->pktlen);
				for(pp=0;pp< pattrib->pktlen; pp++)
					printk(" %02x ", mem_start[pp]);
				printk("\n");
			}
			#endif

			goto xmitframe_coalesce_success;
			#else
			/* no BIP without CONFIG_IEEE80211W: sent as given */
			res = RTW_MGMT_UNPROTECTED;
			goto xmitframe_coalesce_exit;
			#endif /* CONFIG_IEEE80211W */
		}
	}
	else {
		/* unicast robust mgmt frame */
		#if DBG_MGMT_XMIT_COALESEC_DUMP
		if (subtype == WIFI_DEAUTH) {
			RTW_INFO(FUNC_ADPT_FMT" unicast deauth to "MAC_FMT"\n"
				, FUNC_ADPT_ARG(padapter), MAC_ARG(pattrib->ra));
		} else if (subtype == WIFI_DISASSOC) {
			RTW_INFO(FUNC_ADPT_FMT" unicast disassoc to "MAC_FMT"\n"
				, FUNC_ADPT_ARG(padapter), MAC_ARG(pattrib->ra));
		} else if (subtype == WIFI_ACTION) {
			RTW_INFO(FUNC_ADPT_FMT" unicast action(%u) to "MAC_FMT"\n"
				, FUNC_ADPT_ARG(padapter), category, MAC_ARG(pattrib->ra));
		}
		#endif

		_rtw_memcpy(pattrib->dot118021x_UncstKey.skey, psta->dot118021x_UncstKey.skey, 16);

		/* To use wrong key */
		if (pattrib->key_type == IEEE80211W_WRONG_KEY) {
			RTW_INFO("use wrong key\n");
			pattrib->dot118021x_UncstKey.skey[0] = 0xff;
		}

		pn = &psta->dot11txpn;
		pn_sta = psta;
		pn_uc = _TRUE;
		kid = 0;
	}

	#if DBG_MGMT_XMIT_ENC_DUMP
	/* before encrypt dump the management packet content */
	{
		int i;
		printk("Management pkt: ");
		for(i=0; i<pattrib->pktlen; i++)
		printk(" %02x ", pframe[i]);
		printk("=======\n");
	}
	#endif

	/* bakeup original management packet */
	_rtw_memcpy(tmp_buf, pframe, pattrib->pktlen);
	/* move to data portion */
	pframe += pattrib->hdrlen;

	/* 802.11w encrypted management packet must be _AES_ */
	if (pattrib->key_type != IEEE80211W_NO_KEY) {
		pattrib->encrypt = _AES_;
		pattrib->bswenc = _TRUE;
	}

	pattrib->iv_len = 8;
	/* it's MIC of AES */
	pattrib->icv_len = 8;

	switch (pattrib->encrypt) {
	case _AES_:
		/*
		 * set AES IV header: the number and, for a unicast frame, the
		 * key it goes with, in one step against a key hand-over
		 */
		if (pn_sta)
			spin_lock_bh(&pn_sta->sta_xmitpriv.tx_key_lock);
		/*
		 * The mark was read before this lock was taken. A join, or
		 * the key's removal, clears it and zeroes the key under this
		 * lock (rtw_sta_pairwise_key_forget(),
		 * rtw_pairwise_key_remove()): a frame that saw the key
		 * installed before that is not sent under zeroes.
		 */
		if (pn_uc && pn_sta->bpairwise_key_installed != _TRUE) {
			spin_unlock_bh(&pn_sta->sta_xmitpriv.tx_key_lock);
			goto xmitframe_coalesce_fail;
		}
		if (pn_uc && pattrib->key_type != IEEE80211W_WRONG_KEY)
			_rtw_memcpy(pattrib->dot118021x_UncstKey.skey, pn_sta->dot118021x_UncstKey.skey, 16);
		AES_IV(pattrib->iv, (*pn), kid);
		/* the key ID the IV names: a group-addressed frame is encrypted with its key (xmitframe_swencrypt()) */
		pattrib->key_idx = kid;
		if (pn_sta)
			spin_unlock_bh(&pn_sta->sta_xmitpriv.tx_key_lock);
		break;
	default:
		goto xmitframe_coalesce_fail;
	}

	/* insert iv header into management frame */
	_rtw_memcpy(pframe, pattrib->iv, pattrib->iv_len);
	pframe += pattrib->iv_len;
	/* copy mgmt data portion after CCMP header */
	_rtw_memcpy(pframe, tmp_buf + pattrib->hdrlen, pattrib->pktlen - pattrib->hdrlen);
	/* move pframe to end of mgmt pkt */
	pframe += pattrib->pktlen - pattrib->hdrlen;
	/* add 8 bytes CCMP IV header to length */
	pattrib->pktlen += pattrib->iv_len;

	#if DBG_MGMT_XMIT_ENC_DUMP
	/* dump management packet include AES IV header */
	{
		int i;
		printk("Management pkt + IV: ");
		/* for(i=0; i<pattrib->pktlen; i++) */

		printk("@@@@@@@@@@@@@\n");
	}
	#endif

	if ((pattrib->icv_len > 0) && (pattrib->bswenc)) {
		_rtw_memcpy(pframe, pattrib->icv, pattrib->icv_len);
		pframe += pattrib->icv_len;
	}
	/* add 8 bytes MIC */
	pattrib->pktlen += pattrib->icv_len;
	/* set final tx command size */
	pattrib->last_txcmdsz = pattrib->pktlen;

	/* set protected bit must be beofre SW encrypt */
	SetPrivacy(mem_start);

	#if DBG_MGMT_XMIT_ENC_DUMP
	/* dump management packet include AES header */
	{
		int i;
		printk("prepare to enc Management pkt + IV: ");
		for (i = 0; i < pattrib->pktlen; i++)
			printk(" %02x ", mem_start[i]);
		printk("@@@@@@@@@@@@@\n");
	}
	#endif

	/* software encrypt */
	if (xmitframe_swencrypt(padapter, pxmitframe) == _FAIL)
		goto xmitframe_coalesce_fail;

xmitframe_coalesce_success:
	res = RTW_MGMT_PROTECTED;
	goto xmitframe_coalesce_exit;

xmitframe_coalesce_fail:
	res = RTW_MGMT_REFUSED;

xmitframe_coalesce_exit:
	_exit_critical_bh(&padapter->security_key_mutex, &irqL);
	rtw_mfree(BIP_AAD, ori_len);

	return res;
}
#endif /* defined(CONFIG_IEEE80211W) || defined(CONFIG_RTW_MESH) */

/* Logical Link Control(LLC) SubNetwork Attachment Point(SNAP) header
 * IEEE LLC/SNAP header contains 8 octets
 * First 3 octets comprise the LLC portion
 * SNAP portion, 5 octets, is divided into two fields:
 *	Organizationally Unique Identifier(OUI), 3 octets,
 *	type, defined by that organization, 2 octets.
 */
s32 rtw_put_snap(u8 *data, u16 h_proto)
{
	struct ieee80211_snap_hdr *snap;
	u8 *oui;


	snap = (struct ieee80211_snap_hdr *)data;
	snap->dsap = 0xaa;
	snap->ssap = 0xaa;
	snap->ctrl = 0x03;

	if (h_proto == 0x8137 || h_proto == 0x80f3)
		oui = P802_1H_OUI;
	else
		oui = RFC1042_OUI;

	snap->oui[0] = oui[0];
	snap->oui[1] = oui[1];
	snap->oui[2] = oui[2];

	*(u16 *)(data + SNAP_SIZE) = htons(h_proto);


	return SNAP_SIZE + sizeof(u16);
}

void rtw_update_protection(_adapter *padapter, u8 *ie, uint ie_len)
{

	uint	protection;
	u8	*perp;
	sint	 erp_len;
	struct	xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct	registry_priv *pregistrypriv = &padapter->registrypriv;


	switch (pxmitpriv->vcs_setting) {
	case DISABLE_VCS:
		pxmitpriv->vcs = NONE_VCS;
		break;

	case ENABLE_VCS:
		break;

	case AUTO_VCS:
	default:
		perp = rtw_get_ie(ie, _ERPINFO_IE_, &erp_len, ie_len);
		/* an ERP element with an empty body has no protection bit to read */
		if (perp == NULL || erp_len < 1)
			pxmitpriv->vcs = NONE_VCS;
		else {
			protection = (*(perp + 2)) & BIT(1);
			if (protection) {
				if (pregistrypriv->vcs_type == RTS_CTS)
					pxmitpriv->vcs = RTS_CTS;
				else
					pxmitpriv->vcs = CTS_TO_SELF;
			} else
				pxmitpriv->vcs = NONE_VCS;
		}

		break;

	}


}

void rtw_count_tx_stats(PADAPTER padapter, struct xmit_frame *pxmitframe, int sz)
{
	struct sta_info *psta = NULL;
	struct stainfo_stats *pstats = NULL;
	struct xmit_priv	*pxmitpriv = &padapter->xmitpriv;
	struct mlme_priv	*pmlmepriv = &padapter->mlmepriv;
	u8	pkt_num = 1;

	if ((pxmitframe->frame_tag & 0x0f) == DATA_FRAMETAG) {
#if defined(CONFIG_USB_TX_AGGREGATION) || defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
		pkt_num = pxmitframe->agg_num;
#endif
		pmlmepriv->LinkDetectInfo.NumTxOkInPeriod += pkt_num;

		pxmitpriv->tx_pkts += pkt_num;

		pxmitpriv->tx_bytes += sz;

		psta = pxmitframe->attrib.psta;
		if (psta) {
			pstats = &psta->sta_stats;

			pstats->tx_pkts += pkt_num;

			pstats->tx_bytes += sz;
			#if defined(CONFIG_CHECK_LEAVE_LPS) && defined(CONFIG_LPS_CHK_BY_TP)
			if (adapter_to_pwrctl(padapter)->lps_chk_by_tp)
				traffic_check_for_leave_lps_by_tp(padapter, _TRUE, psta);
			#endif /* CONFIG_LPS */
		}

#ifdef CONFIG_CHECK_LEAVE_LPS
		/* traffic_check_for_leave_lps(padapter, _TRUE); */
#endif /* CONFIG_CHECK_LEAVE_LPS */

	}
}

static struct xmit_buf *__rtw_alloc_cmd_xmitbuf(struct xmit_priv *pxmitpriv,
		enum cmdbuf_type buf_type)
{
	struct xmit_buf *pxmitbuf =  NULL;


	pxmitbuf = &pxmitpriv->pcmd_xmitbuf[buf_type];
	if (pxmitbuf !=  NULL) {
		pxmitbuf->priv_data = NULL;

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
		pxmitbuf->len = 0;
		pxmitbuf->pdata = pxmitbuf->ptail = pxmitbuf->phead;
		pxmitbuf->agg_num = 0;
		pxmitbuf->pg_num = 0;
#endif
#ifdef CONFIG_PCI_HCI
		pxmitbuf->len = 0;
#ifdef CONFIG_TRX_BD_ARCH
		/*pxmitbuf->buf_desc = NULL;*/
#else
		pxmitbuf->desc = NULL;
#endif
#endif

		if (pxmitbuf->sctx) {
			RTW_INFO("%s pxmitbuf->sctx is not NULL\n", __func__);
			rtw_sctx_done_err(&pxmitbuf->sctx, RTW_SCTX_DONE_BUF_ALLOC);
		}
	} else
		RTW_INFO("%s fail, no xmitbuf available !!!\n", __func__);

	return pxmitbuf;
}

struct xmit_frame *__rtw_alloc_cmdxmitframe(struct xmit_priv *pxmitpriv,
		enum cmdbuf_type buf_type)
{
	struct xmit_frame		*pcmdframe;
	struct xmit_buf		*pxmitbuf;

	pcmdframe = rtw_alloc_xmitframe(pxmitpriv);
	if (pcmdframe == NULL) {
		RTW_INFO("%s, alloc xmitframe fail\n", __FUNCTION__);
		return NULL;
	}

	pxmitbuf = __rtw_alloc_cmd_xmitbuf(pxmitpriv, buf_type);
	if (pxmitbuf == NULL) {
		RTW_INFO("%s, alloc xmitbuf fail\n", __FUNCTION__);
		rtw_free_xmitframe(pxmitpriv, pcmdframe);
		return NULL;
	}

	pcmdframe->frame_tag = MGNT_FRAMETAG;

	pcmdframe->pxmitbuf = pxmitbuf;

	pcmdframe->buf_addr = pxmitbuf->pbuf;

	/* initial memory to zero */
	_rtw_memset(pcmdframe->buf_addr, 0, MAX_CMDBUF_SZ);

	pxmitbuf->priv_data = pcmdframe;

	return pcmdframe;

}

struct xmit_buf *rtw_alloc_xmitbuf_ext(struct xmit_priv *pxmitpriv)
{
	_irqL irqL;
	struct xmit_buf *pxmitbuf =  NULL;
	_list *plist, *phead;
	_queue *pfree_queue = &pxmitpriv->free_xmit_extbuf_queue;


	_enter_critical(&pfree_queue->lock, &irqL);

	if (_rtw_queue_empty(pfree_queue) == _TRUE)
		pxmitbuf = NULL;
	else {

		phead = get_list_head(pfree_queue);

		plist = get_next(phead);

		pxmitbuf = LIST_CONTAINOR(plist, struct xmit_buf, list);

		rtw_list_delete(&(pxmitbuf->list));
	}

	if (pxmitbuf !=  NULL) {
		/* read without the queue lock by the injection entry and the shared transfer */
		WRITE_ONCE(pxmitpriv->free_xmit_extbuf_cnt, pxmitpriv->free_xmit_extbuf_cnt - 1);
#ifdef DBG_XMIT_BUF_EXT
		RTW_INFO("DBG_XMIT_BUF_EXT ALLOC no=%d,  free_xmit_extbuf_cnt=%d\n", pxmitbuf->no, pxmitpriv->free_xmit_extbuf_cnt);
#endif


		pxmitbuf->priv_data = NULL;

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
		pxmitbuf->len = 0;
		pxmitbuf->pdata = pxmitbuf->ptail = pxmitbuf->phead;
		pxmitbuf->agg_num = 1;
#endif
#ifdef CONFIG_PCI_HCI
		pxmitbuf->len = 0;
#ifdef CONFIG_TRX_BD_ARCH
		/*pxmitbuf->buf_desc = NULL;*/
#else
		pxmitbuf->desc = NULL;
#endif
#endif

		if (pxmitbuf->sctx) {
			RTW_INFO("%s pxmitbuf->sctx is not NULL\n", __func__);
			rtw_sctx_done_err(&pxmitbuf->sctx, RTW_SCTX_DONE_BUF_ALLOC);
		}

	}

	_exit_critical(&pfree_queue->lock, &irqL);


	return pxmitbuf;
}

/* enough room in the backlog, and enough free frames, to wake a stopped monitor queue */
static bool rtw_mon_txq_room(struct xmit_priv *pxmitpriv)
{
	return rtw_mgnt_agg_backlog_room(READ_ONCE(pxmitpriv->free_xmit_extbuf_cnt),
					 ATOMIC_READ(&pxmitpriv->mon_agg_over),
					 XMIT_EXTBUF_ALLOC_SZ, RTW_MON_TXQ_WAKE_FREE) &&
	       pxmitpriv->free_xframe_ext_cnt >= RTW_MON_TXQ_WAKE_FREE;
}

/*
 * The backlog of injected frames is at its bound, or a pool is empty: the
 * monitor queue stops (rtw_mgnt_agg_backlog_full()).
 */
static bool rtw_mon_txq_full(struct xmit_priv *pxmitpriv)
{
	return rtw_mgnt_agg_backlog_full(READ_ONCE(pxmitpriv->free_xmit_extbuf_cnt),
					 ATOMIC_READ(&pxmitpriv->mon_agg_over),
					 XMIT_EXTBUF_ALLOC_SZ) ||
	       pxmitpriv->free_xframe_ext_cnt == 0;
}

/*
 * The injected frames that wait are taken again: with room, or, when no
 * management transfer is on the bus to bring a buffer back, with any room at
 * all (rtw_mgnt_agg_backlog_take()).
 */
static bool rtw_mon_txq_take(struct xmit_priv *pxmitpriv)
{
	return rtw_mgnt_agg_backlog_take(rtw_mon_txq_room(pxmitpriv), rtw_mon_txq_full(pxmitpriv),
					 ATOMIC_READ(&pxmitpriv->mon_ext_inflight));
}

#ifdef PLATFORM_LINUX
/* RTW_MON_PEND_SNDBUFS send buffers of the default size (the kernel's own default for wmem_default) */
#ifdef SK_WMEM_MAX
#define RTW_MON_PEND_MAX_BYTES	(RTW_MON_PEND_SNDBUFS * SK_WMEM_MAX)
#else
#define RTW_MON_PEND_MAX_BYTES	(RTW_MON_PEND_SNDBUFS * 212992)
#endif

/*
 * What an injected frame that waits adds to xmit_priv.mon_pend_bytes: its
 * truesize when it joined the queue, kept in its control block so that the
 * same number comes off when it leaves, whatever was done to the skb in
 * between (the tasklet may put back a frame it has pulled the header of).
 * The control block is the driver's from the transmit entry on.
 */
static u32 *rtw_mon_pend_charge(struct sk_buff *skb)
{
	return (u32 *)skb->cb;
}

/* the frames that wait are down to half of their bounds: a netdev queue stopped at them runs again */
static bool rtw_mon_pend_low(struct xmit_priv *pxmitpriv)
{
	return rtw_mgnt_agg_pend_wake(skb_queue_len(&pxmitpriv->mon_pend), RTW_MON_PEND_MAX,
				      READ_ONCE(pxmitpriv->mon_pend_bytes), RTW_MON_PEND_MAX_BYTES);
}
#endif

/*
 * The primary netdev queue, stopped because the injected frames that wait
 * were at a bound (rtw_mon_pend_add()), runs again when they are down to
 * half of both. Called when frames leave mon_pend. The monitor vif has no
 * qdisc and is never stopped.
 *
 * When the interface has left monitor mode meanwhile, the queue runs again
 * at once. The frames that waited are dropped then (rtw_mon_pend_drain()),
 * and nothing else would undo the stop: the data path wakes a queue only
 * for a data frame of its own that completes (rtw_os_pkt_complete()), and a
 * stopped queue sends none. If the data path is short of xmit frames it
 * stops the queue again with the next frame (rtw_check_xmit_resource()).
 */
static void rtw_mon_txq_wake(struct xmit_priv *pxmitpriv)
{
#ifdef PLATFORM_LINUX
	_adapter *adapter = pxmitpriv->adapter;

	smp_mb();
	if (!pxmitpriv->mon_txq_stopped || !adapter || !adapter->pnetdev)
		return;

	if (!MLME_IS_MONITOR(adapter) || rtw_mon_pend_low(pxmitpriv)) {
		pxmitpriv->mon_txq_stopped = 0;
		rtw_netif_wake_queue(adapter->pnetdev);
	}
#endif /* PLATFORM_LINUX */
}

/*
 * A management buffer or frame came back, or a frame joined the ones that
 * wait: start the xmit tasklet for them (rtw_mon_pend_drain()) when the pool
 * has room for a batch (rtw_mon_txq_take()), or to drop them with
 * transmission off. Not while the tasklet is at them: it takes what there
 * is room for, and looks again before it returns. One byte read when no
 * frame waits.
 *
 * The caller puts a full barrier between what it changed (a count of the
 * pool, the frames that wait, mon_draining) and this call. The barriers
 * pair: the free that makes room sees the frame, or the frame's entry sees
 * the room; a caller that finds the tasklet at the frames is seen by the
 * tasklet's last look.
 */
static void rtw_mon_pend_kick(struct xmit_priv *pxmitpriv)
{
#ifdef PLATFORM_LINUX
	if (!READ_ONCE(pxmitpriv->mon_pend_active))
		return;
	if (rtw_mgnt_agg_pend_kick(_TRUE, READ_ONCE(pxmitpriv->mon_draining), rtw_mon_txq_take(pxmitpriv),
				   !RTW_CANNOT_TX(pxmitpriv->adapter)))
		tasklet_hi_schedule(&pxmitpriv->xmit_tasklet);
#endif
}

s32 rtw_free_xmitbuf_ext(struct xmit_priv *pxmitpriv, struct xmit_buf *pxmitbuf)
{
	_irqL irqL;
	_queue *pfree_queue = &pxmitpriv->free_xmit_extbuf_queue;


	if (pxmitbuf == NULL)
		return _FAIL;

	/* a shared transfer came back: its frames leave the backlog */
	if (pxmitbuf->share_over) {
		ATOMIC_SUB(&pxmitpriv->mon_agg_over, pxmitbuf->share_over);
		pxmitbuf->share_over = 0;
	}

	/* injected frames it still holds leave the driver without a submit: unstamped */
	rtw_inject_tstamp_drop(rtw_inject_tstamp_take(&pxmitbuf->inject_tstamp));

	_enter_critical(&pfree_queue->lock, &irqL);

	rtw_list_delete(&pxmitbuf->list);

	rtw_list_insert_tail(&(pxmitbuf->list), get_list_head(pfree_queue));
	WRITE_ONCE(pxmitpriv->free_xmit_extbuf_cnt, pxmitpriv->free_xmit_extbuf_cnt + 1);
#ifdef DBG_XMIT_BUF_EXT
	RTW_INFO("DBG_XMIT_BUF_EXT FREE no=%d, free_xmit_extbuf_cnt=%d\n", pxmitbuf->no , pxmitpriv->free_xmit_extbuf_cnt);
#endif

	_exit_critical(&pfree_queue->lock, &irqL);

#ifdef PLATFORM_LINUX
	/*
	 * One barrier behind the count, for the two things a buffer that
	 * comes back may start. The injected frames that wait in the driver
	 * (rtw_mon_pend_kick()); it pairs with the barrier behind
	 * mon_pend_active. And the injected frames collected behind the
	 * transfer this buffer came back from (hal_ops.mgnt_agg_*), which the
	 * xmit tasklet sends; it pairs with the barrier after mon_agg_open is
	 * set. Frames that are kept for company (RTW_MON_AGG_HELD) wait for
	 * their timer instead (rtw_mgnt_agg_return_sends()).
	 */
	smp_mb();
	rtw_mon_pend_kick(pxmitpriv);
	if (rtw_mgnt_agg_return_sends(READ_ONCE(pxmitpriv->mon_agg_open)))
		tasklet_hi_schedule(&pxmitpriv->xmit_tasklet);
#endif


	return _SUCCESS;
}

struct xmit_buf *rtw_alloc_xmitbuf(struct xmit_priv *pxmitpriv)
{
	_irqL irqL;
	struct xmit_buf *pxmitbuf =  NULL;
	_list *plist, *phead;
	_queue *pfree_xmitbuf_queue = &pxmitpriv->free_xmitbuf_queue;


	/* RTW_INFO("+rtw_alloc_xmitbuf\n"); */

	_enter_critical(&pfree_xmitbuf_queue->lock, &irqL);

	if (_rtw_queue_empty(pfree_xmitbuf_queue) == _TRUE)
		pxmitbuf = NULL;
	else {

		phead = get_list_head(pfree_xmitbuf_queue);

		plist = get_next(phead);

		pxmitbuf = LIST_CONTAINOR(plist, struct xmit_buf, list);

		rtw_list_delete(&(pxmitbuf->list));
	}

	if (pxmitbuf !=  NULL) {
		WRITE_ONCE(pxmitpriv->free_xmitbuf_cnt, pxmitpriv->free_xmitbuf_cnt - 1);
#ifdef DBG_XMIT_BUF
		RTW_INFO("DBG_XMIT_BUF ALLOC no=%d,  free_xmitbuf_cnt=%d\n", pxmitbuf->no, pxmitpriv->free_xmitbuf_cnt);
#endif
		/* RTW_INFO("alloc, free_xmitbuf_cnt=%d\n", pxmitpriv->free_xmitbuf_cnt); */

		pxmitbuf->priv_data = NULL;

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
		pxmitbuf->len = 0;
		pxmitbuf->pdata = pxmitbuf->ptail = pxmitbuf->phead;
		pxmitbuf->agg_num = 0;
		pxmitbuf->pg_num = 0;
#endif
#ifdef CONFIG_PCI_HCI
		pxmitbuf->len = 0;
#ifdef CONFIG_TRX_BD_ARCH
		/*pxmitbuf->buf_desc = NULL;*/
#else
		pxmitbuf->desc = NULL;
#endif
#endif

		if (pxmitbuf->sctx) {
			RTW_INFO("%s pxmitbuf->sctx is not NULL\n", __func__);
			rtw_sctx_done_err(&pxmitbuf->sctx, RTW_SCTX_DONE_BUF_ALLOC);
		}
	}
#ifdef DBG_XMIT_BUF
	else
		RTW_INFO("DBG_XMIT_BUF rtw_alloc_xmitbuf return NULL\n");
#endif

	_exit_critical(&pfree_xmitbuf_queue->lock, &irqL);


	return pxmitbuf;
}

s32 rtw_free_xmitbuf(struct xmit_priv *pxmitpriv, struct xmit_buf *pxmitbuf)
{
	_irqL irqL;
	_queue *pfree_xmitbuf_queue = &pxmitpriv->free_xmitbuf_queue;


	/* RTW_INFO("+rtw_free_xmitbuf\n"); */

	if (pxmitbuf == NULL)
		return _FAIL;

	if (pxmitbuf->sctx) {
		RTW_INFO("%s pxmitbuf->sctx is not NULL\n", __func__);
		rtw_sctx_done_err(&pxmitbuf->sctx, RTW_SCTX_DONE_BUF_FREE);
	}

	if (pxmitbuf->buf_tag == XMITBUF_CMD) {
	} else if (pxmitbuf->buf_tag == XMITBUF_MGNT)
		rtw_free_xmitbuf_ext(pxmitpriv, pxmitbuf);
	else {
		_enter_critical(&pfree_xmitbuf_queue->lock, &irqL);

		rtw_list_delete(&pxmitbuf->list);

		rtw_list_insert_tail(&(pxmitbuf->list), get_list_head(pfree_xmitbuf_queue));

		WRITE_ONCE(pxmitpriv->free_xmitbuf_cnt, pxmitpriv->free_xmitbuf_cnt + 1);
		/* RTW_INFO("FREE, free_xmitbuf_cnt=%d\n", pxmitpriv->free_xmitbuf_cnt); */
#ifdef DBG_XMIT_BUF
		RTW_INFO("DBG_XMIT_BUF FREE no=%d, free_xmitbuf_cnt=%d\n", pxmitbuf->no , pxmitpriv->free_xmitbuf_cnt);
#endif
		_exit_critical(&pfree_xmitbuf_queue->lock, &irqL);

#ifdef CONFIG_USB_HCI
		/*
		 * Data frames queued for want of a data xmit buffer wait for this
		 * one. Every free starts the xmit tasklet for them, so that no
		 * free path relies on another holder to do it. A sender that
		 * queues a frame after failing to get a buffer tests the count
		 * once the frame is in the queue (pre_xmitframe()); with a full
		 * barrier on both sides, one of the two sees the other.
		 */
		smp_mb();
		if (rtw_txframes_pending(pxmitpriv->adapter))
			tasklet_hi_schedule(&pxmitpriv->xmit_tasklet);
#endif
	}


	return _SUCCESS;
}

void rtw_init_xmitframe(struct xmit_frame *pxframe)
{
	if (pxframe !=  NULL) { /* default value setting */
		pxframe->buf_addr = NULL;
		pxframe->pxmitbuf = NULL;

		_rtw_memset(&pxframe->attrib, 0, sizeof(struct pkt_attrib));
		/* pxframe->attrib.psta = NULL; */

		pxframe->frame_tag = DATA_FRAMETAG;

#ifdef CONFIG_USB_HCI
		pxframe->pkt = NULL;
#ifdef USB_PACKET_OFFSET_SZ
		pxframe->pkt_offset = (PACKET_OFFSET_SZ / 8);
#else
		pxframe->pkt_offset = 1;/* default use pkt_offset to fill tx desc */
#endif

#ifdef CONFIG_USB_TX_AGGREGATION
		pxframe->agg_num = 1;
#endif

#endif /* #ifdef CONFIG_USB_HCI */

#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
		pxframe->pg_num = 1;
		pxframe->agg_num = 1;
#endif

#ifdef CONFIG_XMIT_ACK
		pxframe->ack_report = 0;
#endif

	}
}

/*
Calling context:
1. OS_TXENTRY
2. RXENTRY (rx_thread or RX_ISR/RX_CallBack)

If we turn on USE_RXTHREAD, then, no need for critical section.
Otherwise, we must use _enter/_exit critical to protect free_xmit_queue...

Must be very very cautious...

*/
struct xmit_frame *rtw_alloc_xmitframe(struct xmit_priv *pxmitpriv)/* (_queue *pfree_xmit_queue) */
{
	/*
		Please remember to use all the osdep_service api,
		and lock/unlock or _enter/_exit critical to protect
		pfree_xmit_queue
	*/

	_irqL irqL;
	struct xmit_frame *pxframe = NULL;
	_list *plist, *phead;
	_queue *pfree_xmit_queue = &pxmitpriv->free_xmit_queue;


	_enter_critical_bh(&pfree_xmit_queue->lock, &irqL);

	if (_rtw_queue_empty(pfree_xmit_queue) == _TRUE) {
		pxframe =  NULL;
	} else {
		phead = get_list_head(pfree_xmit_queue);

		plist = get_next(phead);

		pxframe = LIST_CONTAINOR(plist, struct xmit_frame, list);

		rtw_list_delete(&(pxframe->list));
		pxmitpriv->free_xmitframe_cnt--;
	}

	_exit_critical_bh(&pfree_xmit_queue->lock, &irqL);

	rtw_init_xmitframe(pxframe);


	return pxframe;
}

struct xmit_frame *rtw_alloc_xmitframe_ext(struct xmit_priv *pxmitpriv)
{
	_irqL irqL;
	struct xmit_frame *pxframe = NULL;
	_list *plist, *phead;
	_queue *queue = &pxmitpriv->free_xframe_ext_queue;


	_enter_critical_bh(&queue->lock, &irqL);

	if (_rtw_queue_empty(queue) == _TRUE) {
		pxframe =  NULL;
	} else {
		phead = get_list_head(queue);
		plist = get_next(phead);
		pxframe = LIST_CONTAINOR(plist, struct xmit_frame, list);

		rtw_list_delete(&(pxframe->list));
		pxmitpriv->free_xframe_ext_cnt--;
	}

	_exit_critical_bh(&queue->lock, &irqL);

	rtw_init_xmitframe(pxframe);


	return pxframe;
}

struct xmit_frame *rtw_alloc_xmitframe_once(struct xmit_priv *pxmitpriv)
{
	struct xmit_frame *pxframe = NULL;
	u8 *alloc_addr;

	alloc_addr = rtw_zmalloc(sizeof(struct xmit_frame) + 4);

	if (alloc_addr == NULL)
		goto exit;

	pxframe = (struct xmit_frame *)N_BYTE_ALIGMENT((SIZE_PTR)(alloc_addr), 4);
	pxframe->alloc_addr = alloc_addr;

	pxframe->padapter = pxmitpriv->adapter;
	pxframe->frame_tag = NULL_FRAMETAG;

	pxframe->pkt = NULL;

	pxframe->buf_addr = NULL;
	pxframe->pxmitbuf = NULL;

	rtw_init_xmitframe(pxframe);

	RTW_INFO("################## %s ##################\n", __func__);

exit:
	return pxframe;
}

s32 rtw_free_xmitframe(struct xmit_priv *pxmitpriv, struct xmit_frame *pxmitframe)
{
	_irqL irqL;
	_queue *queue = NULL;
	_adapter *padapter = pxmitpriv->adapter;
	_pkt *pndis_pkt = NULL;


	if (pxmitframe == NULL) {
		goto exit;
	}

	if (pxmitframe->pkt) {
		pndis_pkt = pxmitframe->pkt;
		pxmitframe->pkt = NULL;
	}

	if (pxmitframe->alloc_addr) {
		RTW_INFO("################## %s with alloc_addr ##################\n", __func__);
		rtw_mfree(pxmitframe->alloc_addr, sizeof(struct xmit_frame) + 4);
		goto check_pkt_complete;
	}

	if (pxmitframe->ext_tag == 0)
		queue = &pxmitpriv->free_xmit_queue;
	else if (pxmitframe->ext_tag == 1)
		queue = &pxmitpriv->free_xframe_ext_queue;
	else
		rtw_warn_on(1);

	_enter_critical_bh(&queue->lock, &irqL);

	rtw_list_delete(&pxmitframe->list);
	rtw_list_insert_tail(&pxmitframe->list, get_list_head(queue));
	if (pxmitframe->ext_tag == 0) {
		pxmitpriv->free_xmitframe_cnt++;
	} else if (pxmitframe->ext_tag == 1) {
		pxmitpriv->free_xframe_ext_cnt++;
	} else {
	}

	_exit_critical_bh(&queue->lock, &irqL);

#ifdef PLATFORM_LINUX
	if (pxmitframe->ext_tag == 1) {
		smp_mb();
		rtw_mon_pend_kick(pxmitpriv);
	}
#endif

check_pkt_complete:

	if (pndis_pkt)
		rtw_os_pkt_complete(padapter, pndis_pkt);

exit:


	return _SUCCESS;
}

void rtw_free_xmitframe_queue(struct xmit_priv *pxmitpriv, _queue *pframequeue)
{
	_irqL irqL;
	_list	*plist, *phead;
	struct	xmit_frame	*pxmitframe;


	_enter_critical_bh(&(pframequeue->lock), &irqL);

	phead = get_list_head(pframequeue);
	plist = get_next(phead);

	while (rtw_end_of_queue_search(phead, plist) == _FALSE) {

		pxmitframe = LIST_CONTAINOR(plist, struct xmit_frame, list);

		plist = get_next(plist);

		rtw_free_xmitframe(pxmitpriv, pxmitframe);

	}
	_exit_critical_bh(&(pframequeue->lock), &irqL);

}

s32 rtw_xmitframe_enqueue(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	DBG_COUNTER(padapter->tx_logs.core_tx_enqueue);
	if (rtw_xmit_classifier(padapter, pxmitframe) == _FAIL) {
		/*		pxmitframe->pkt = NULL; */
		return _FAIL;
	}

	return _SUCCESS;
}

static struct xmit_frame *dequeue_one_xmitframe(struct xmit_priv *pxmitpriv, struct hw_xmit *phwxmit, struct tx_servq *ptxservq, _queue *pframe_queue)
{
	_list	*xmitframe_plist, *xmitframe_phead;
	struct	xmit_frame	*pxmitframe = NULL;

	xmitframe_phead = get_list_head(pframe_queue);
	xmitframe_plist = get_next(xmitframe_phead);

	while ((rtw_end_of_queue_search(xmitframe_phead, xmitframe_plist)) == _FALSE) {
		pxmitframe = LIST_CONTAINOR(xmitframe_plist, struct xmit_frame, list);

		/* xmitframe_plist = get_next(xmitframe_plist); */

		/*#ifdef RTK_DMP_PLATFORM
		#ifdef CONFIG_USB_TX_AGGREGATION
				if((ptxservq->qcnt>0) && (ptxservq->qcnt<=2))
				{
					pxmitframe = NULL;

					tasklet_schedule(&pxmitpriv->xmit_tasklet);

					break;
				}
		#endif
		#endif*/
		rtw_list_delete(&pxmitframe->list);

		ptxservq->qcnt--;

		/* rtw_list_insert_tail(&pxmitframe->list, &phwxmit->pending); */

		/* ptxservq->qcnt--; */

		break;

		/* pxmitframe = NULL; */

	}

	return pxmitframe;
}

static struct xmit_frame *get_one_xmitframe(struct xmit_priv *pxmitpriv, struct hw_xmit *phwxmit, struct tx_servq *ptxservq, _queue *pframe_queue)
{
	_list	*xmitframe_plist, *xmitframe_phead;
	struct	xmit_frame	*pxmitframe = NULL;

	xmitframe_phead = get_list_head(pframe_queue);
	xmitframe_plist = get_next(xmitframe_phead);

	while ((rtw_end_of_queue_search(xmitframe_phead, xmitframe_plist)) == _FALSE) {
		pxmitframe = LIST_CONTAINOR(xmitframe_plist, struct xmit_frame, list);
		break;
	}

	return pxmitframe;
}

struct xmit_frame *rtw_get_xframe(struct xmit_priv *pxmitpriv, int *num_frame)
{
	_irqL irqL0;
	_list *sta_plist, *sta_phead;
	struct hw_xmit *phwxmit_i = pxmitpriv->hwxmits;
	sint entry =  pxmitpriv->hwxmit_entry;

	struct hw_xmit *phwxmit;
	struct tx_servq *ptxservq = NULL;
	_queue *pframe_queue = NULL;
	struct xmit_frame *pxmitframe = NULL;
	_adapter *padapter = pxmitpriv->adapter;
	struct registry_priv	*pregpriv = &padapter->registrypriv;
	int i, inx[4];

	inx[0] = 0;
	inx[1] = 1;
	inx[2] = 2;
	inx[3] = 3;

	*num_frame = 0;

	/*No amsdu when wifi_spec on*/
	if (pregpriv->wifi_spec == 1) {
		return NULL;
	}

	_enter_critical_bh(&pxmitpriv->lock, &irqL0);

	for (i = 0; i < entry; i++) {
		phwxmit = phwxmit_i + inx[i];

		sta_phead = get_list_head(phwxmit->sta_queue);
		sta_plist = get_next(sta_phead);

		while ((rtw_end_of_queue_search(sta_phead, sta_plist)) == _FALSE) {

			ptxservq = LIST_CONTAINOR(sta_plist, struct tx_servq, tx_pending);
			pframe_queue = &ptxservq->sta_pending;

			if(ptxservq->qcnt)
			{
				*num_frame = ptxservq->qcnt;
				pxmitframe = get_one_xmitframe(pxmitpriv, phwxmit, ptxservq, pframe_queue);
				goto exit;
			}
			sta_plist = get_next(sta_plist);
		}
	}

exit:

	_exit_critical_bh(&pxmitpriv->lock, &irqL0);

	return pxmitframe;
}


struct xmit_frame *rtw_dequeue_xframe(struct xmit_priv *pxmitpriv, struct hw_xmit *phwxmit_i, sint entry)
{
	_irqL irqL0;
	_list *sta_plist, *sta_phead;
	struct hw_xmit *phwxmit;
	struct tx_servq *ptxservq = NULL;
	_queue *pframe_queue = NULL;
	struct xmit_frame *pxmitframe = NULL;
	_adapter *padapter = pxmitpriv->adapter;
	struct registry_priv	*pregpriv = &padapter->registrypriv;
	int i, inx[4];

	inx[0] = 0;
	inx[1] = 1;
	inx[2] = 2;
	inx[3] = 3;

	if (pregpriv->wifi_spec == 1) {
		int j;
#if 0
		if (flags < XMIT_QUEUE_ENTRY) {
			/* priority exchange according to the completed xmitbuf flags. */
			inx[flags] = 0;
			inx[0] = flags;
		}
#endif

#if defined(CONFIG_USB_HCI) || defined(CONFIG_SDIO_HCI) || defined(CONFIG_PCI_HCI)
		for (j = 0; j < 4; j++)
			inx[j] = pxmitpriv->wmm_para_seq[j];
#endif
	}

	_enter_critical_bh(&pxmitpriv->lock, &irqL0);

	for (i = 0; i < entry; i++) {
		phwxmit = phwxmit_i + inx[i];

		/* _enter_critical_ex(&phwxmit->sta_queue->lock, &irqL0); */

		sta_phead = get_list_head(phwxmit->sta_queue);
		sta_plist = get_next(sta_phead);

		while ((rtw_end_of_queue_search(sta_phead, sta_plist)) == _FALSE) {

			ptxservq = LIST_CONTAINOR(sta_plist, struct tx_servq, tx_pending);

			pframe_queue = &ptxservq->sta_pending;

			pxmitframe = dequeue_one_xmitframe(pxmitpriv, phwxmit, ptxservq, pframe_queue);

			if (pxmitframe) {
				phwxmit->accnt--;

				/* Remove sta node when there is no pending packets. */
				if (_rtw_queue_empty(pframe_queue)) /* must be done after get_next and before break */
					rtw_list_delete(&ptxservq->tx_pending);

				/* _exit_critical_ex(&phwxmit->sta_queue->lock, &irqL0); */

				goto exit;
			}

			sta_plist = get_next(sta_plist);

		}

		/* _exit_critical_ex(&phwxmit->sta_queue->lock, &irqL0); */

	}

exit:

	_exit_critical_bh(&pxmitpriv->lock, &irqL0);

	return pxmitframe;
}

#if 1
struct tx_servq *rtw_get_sta_pending(_adapter *padapter, struct sta_info *psta, sint up, u8 *ac)
{
	struct tx_servq *ptxservq = NULL;


	switch (up) {
	case 1:
	case 2:
		ptxservq = &(psta->sta_xmitpriv.bk_q);
		*(ac) = 3;
		break;

	case 4:
	case 5:
		ptxservq = &(psta->sta_xmitpriv.vi_q);
		*(ac) = 1;
		break;

	case 6:
	case 7:
		ptxservq = &(psta->sta_xmitpriv.vo_q);
		*(ac) = 0;
		break;

	case 0:
	case 3:
	default:
		ptxservq = &(psta->sta_xmitpriv.be_q);
		*(ac) = 2;
		break;

	}


	return ptxservq;
}
#else
__inline static struct tx_servq *rtw_get_sta_pending
(_adapter *padapter, _queue **ppstapending, struct sta_info *psta, sint up)
{
	struct tx_servq *ptxservq;
	struct hw_xmit *phwxmits =  padapter->xmitpriv.hwxmits;


#ifdef CONFIG_RTL8711

	if (IS_MCAST(psta->cmn.mac_addr)) {
		ptxservq = &(psta->sta_xmitpriv.be_q); /* we will use be_q to queue bc/mc frames in BCMC_stainfo */
		*ppstapending = &padapter->xmitpriv.bm_pending;
	} else
#endif
	{
		switch (up) {
		case 1:
		case 2:
			ptxservq = &(psta->sta_xmitpriv.bk_q);
			*ppstapending = &padapter->xmitpriv.bk_pending;
			(phwxmits + 3)->accnt++;
			break;

		case 4:
		case 5:
			ptxservq = &(psta->sta_xmitpriv.vi_q);
			*ppstapending = &padapter->xmitpriv.vi_pending;
			(phwxmits + 1)->accnt++;
			break;

		case 6:
		case 7:
			ptxservq = &(psta->sta_xmitpriv.vo_q);
			*ppstapending = &padapter->xmitpriv.vo_pending;
			(phwxmits + 0)->accnt++;
			break;

		case 0:
		case 3:
		default:
			ptxservq = &(psta->sta_xmitpriv.be_q);
			*ppstapending = &padapter->xmitpriv.be_pending;
			(phwxmits + 2)->accnt++;
			break;

		}

	}


	return ptxservq;
}
#endif

/*
 * Will enqueue pxmitframe to the proper queue,
 * and indicate it to xx_pending list.....
 */
s32 rtw_xmit_classifier(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	/* _irqL irqL0; */
	u8	ac_index;
	struct sta_info	*psta;
	struct tx_servq	*ptxservq;
	struct pkt_attrib	*pattrib = &pxmitframe->attrib;
	struct hw_xmit	*phwxmits =  padapter->xmitpriv.hwxmits;
	sint res = _SUCCESS;


	DBG_COUNTER(padapter->tx_logs.core_tx_enqueue_class);

	/*
		if (pattrib->psta) {
			psta = pattrib->psta;
		} else {
			RTW_INFO("%s, call rtw_get_stainfo()\n", __func__);
			psta = rtw_get_stainfo(pstapriv, pattrib->ra);
		}
	*/

	psta = rtw_get_stainfo(&padapter->stapriv, pattrib->ra);
	if (pattrib->psta != psta) {
		DBG_COUNTER(padapter->tx_logs.core_tx_enqueue_class_err_sta);
		RTW_INFO("%s, pattrib->psta(%p) != psta(%p)\n", __func__, pattrib->psta, psta);
		return _FAIL;
	}

	if (psta == NULL) {
		DBG_COUNTER(padapter->tx_logs.core_tx_enqueue_class_err_nosta);
		res = _FAIL;
		RTW_INFO("rtw_xmit_classifier: psta == NULL\n");
		goto exit;
	}

	if (!(psta->state & _FW_LINKED)) {
		DBG_COUNTER(padapter->tx_logs.core_tx_enqueue_class_err_fwlink);
		RTW_INFO("%s, psta->state(0x%x) != _FW_LINKED\n", __func__, psta->state);
		return _FAIL;
	}

	/* a retired entry takes no frame on its access categories (rtw_sta_drain_xmit(), under this lock) */
	if (psta->xmit_retired)
		return _FAIL;

	ptxservq = rtw_get_sta_pending(padapter, psta, pattrib->priority, (u8 *)(&ac_index));

	/* _enter_critical(&pstapending->lock, &irqL0); */

	if (rtw_is_list_empty(&ptxservq->tx_pending))
		rtw_list_insert_tail(&ptxservq->tx_pending, get_list_head(phwxmits[ac_index].sta_queue));

	/* _enter_critical(&ptxservq->sta_pending.lock, &irqL1); */

	rtw_list_insert_tail(&pxmitframe->list, get_list_head(&ptxservq->sta_pending));
	ptxservq->qcnt++;
	phwxmits[ac_index].accnt++;

	/* _exit_critical(&ptxservq->sta_pending.lock, &irqL1); */

	/* _exit_critical(&pstapending->lock, &irqL0); */

exit:


	return res;
}

void rtw_alloc_hwxmits(_adapter *padapter)
{
	struct hw_xmit *hwxmits;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

	pxmitpriv->hwxmit_entry = HWXMIT_ENTRY;

	pxmitpriv->hwxmits = NULL;

	pxmitpriv->hwxmits = (struct hw_xmit *)rtw_zmalloc(sizeof(struct hw_xmit) * pxmitpriv->hwxmit_entry);

	if (pxmitpriv->hwxmits == NULL) {
		RTW_INFO("alloc hwxmits fail!...\n");
		return;
	}

	hwxmits = pxmitpriv->hwxmits;

	if (pxmitpriv->hwxmit_entry == 5) {
		/* pxmitpriv->bmc_txqueue.head = 0; */
		/* hwxmits[0] .phwtxqueue = &pxmitpriv->bmc_txqueue; */
		hwxmits[0] .sta_queue = &pxmitpriv->bm_pending;

		/* pxmitpriv->vo_txqueue.head = 0; */
		/* hwxmits[1] .phwtxqueue = &pxmitpriv->vo_txqueue; */
		hwxmits[1] .sta_queue = &pxmitpriv->vo_pending;

		/* pxmitpriv->vi_txqueue.head = 0; */
		/* hwxmits[2] .phwtxqueue = &pxmitpriv->vi_txqueue; */
		hwxmits[2] .sta_queue = &pxmitpriv->vi_pending;

		/* pxmitpriv->bk_txqueue.head = 0; */
		/* hwxmits[3] .phwtxqueue = &pxmitpriv->bk_txqueue; */
		hwxmits[3] .sta_queue = &pxmitpriv->bk_pending;

		/* pxmitpriv->be_txqueue.head = 0; */
		/* hwxmits[4] .phwtxqueue = &pxmitpriv->be_txqueue; */
		hwxmits[4] .sta_queue = &pxmitpriv->be_pending;

	} else if (pxmitpriv->hwxmit_entry == 4) {

		/* pxmitpriv->vo_txqueue.head = 0; */
		/* hwxmits[0] .phwtxqueue = &pxmitpriv->vo_txqueue; */
		hwxmits[0] .sta_queue = &pxmitpriv->vo_pending;

		/* pxmitpriv->vi_txqueue.head = 0; */
		/* hwxmits[1] .phwtxqueue = &pxmitpriv->vi_txqueue; */
		hwxmits[1] .sta_queue = &pxmitpriv->vi_pending;

		/* pxmitpriv->be_txqueue.head = 0; */
		/* hwxmits[2] .phwtxqueue = &pxmitpriv->be_txqueue; */
		hwxmits[2] .sta_queue = &pxmitpriv->be_pending;

		/* pxmitpriv->bk_txqueue.head = 0; */
		/* hwxmits[3] .phwtxqueue = &pxmitpriv->bk_txqueue; */
		hwxmits[3] .sta_queue = &pxmitpriv->bk_pending;
	} else {


	}


}

void rtw_free_hwxmits(_adapter *padapter)
{
	struct hw_xmit *hwxmits;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

	hwxmits = pxmitpriv->hwxmits;
	if (hwxmits)
		rtw_mfree((u8 *)hwxmits, (sizeof(struct hw_xmit) * pxmitpriv->hwxmit_entry));
}

void rtw_init_hwxmits(struct hw_xmit *phwxmit, sint entry)
{
	sint i;
	for (i = 0; i < entry; i++, phwxmit++) {
		/* _rtw_spinlock_init(&phwxmit->xmit_lock); */
		/* _rtw_init_listhead(&phwxmit->pending);		 */
		/* phwxmit->txcmdcnt = 0; */
		phwxmit->accnt = 0;
	}
}

#ifdef CONFIG_BR_EXT
int rtw_br_client_tx(_adapter *padapter, struct sk_buff **pskb)
{
	struct sk_buff *skb = *pskb;
	_irqL irqL;
	/* if(check_fwstate(pmlmepriv, WIFI_STATION_STATE|WIFI_ADHOC_STATE) == _TRUE) */
	{
		void dhcp_flag_bcast(_adapter *priv, struct sk_buff *skb);
		int res, is_vlan_tag = 0, i, do_nat25 = 1;
		unsigned short vlan_hdr = 0;
		void *br_port = NULL;

		/* mac_clone_handle_frame(priv, skb); */

		/*
		 * The frame is another host's or a local socket's, and it is
		 * read below at fixed offsets before it is made linear: the
		 * part skb->data holds has to contain the Ethernet header, a
		 * VLAN tag before the tag is taken off (and put back), and an
		 * IPv4 header before its address is read. A frame without its
		 * own header or tag is sent as it is.
		 */
		if (!rtw_br_frame_has(skb, 0) ||
		    (*((unsigned short *)(skb->data + MACADDRLEN * 2)) == __constant_htons(ETH_P_8021Q) &&
		     !rtw_br_frame_has(skb, RTW_BR_VLAN_TAG_LEN)))
			return 0;

#if (LINUX_VERSION_CODE <= KERNEL_VERSION(2, 6, 35))
		br_port = padapter->pnetdev->br_port;
#else   /* (LINUX_VERSION_CODE <= KERNEL_VERSION(2, 6, 35)) */
		rcu_read_lock();
		br_port = rcu_dereference(padapter->pnetdev->rx_handler_data);
		rcu_read_unlock();
#endif /* (LINUX_VERSION_CODE <= KERNEL_VERSION(2, 6, 35)) */
		_enter_critical_bh(&padapter->br_ext_lock, &irqL);
		if (!(skb->data[0] & 1) &&
		    br_port &&
		    memcmp(skb->data + MACADDRLEN, padapter->br_mac, MACADDRLEN) &&
		    *((unsigned short *)(skb->data + MACADDRLEN * 2)) != __constant_htons(ETH_P_8021Q) &&
		    *((unsigned short *)(skb->data + MACADDRLEN * 2)) == __constant_htons(ETH_P_IP) &&
		    !memcmp(padapter->scdb_mac, skb->data + MACADDRLEN, MACADDRLEN) && padapter->scdb_entry) {
			memcpy(skb->data + MACADDRLEN, GET_MY_HWADDR(padapter), MACADDRLEN);
			padapter->scdb_entry->ageing_timer = jiffies;
			_exit_critical_bh(&padapter->br_ext_lock, &irqL);
		} else
			/* if (!priv->pmib->ethBrExtInfo.nat25_disable)		 */
		{
			/*			if (priv->dev->br_port &&
			 *				 !memcmp(skb->data+MACADDRLEN, priv->br_mac, MACADDRLEN)) { */
#if 1
			if (*((unsigned short *)(skb->data + MACADDRLEN * 2)) == __constant_htons(ETH_P_8021Q)) {
				is_vlan_tag = 1;
				vlan_hdr = *((unsigned short *)(skb->data + MACADDRLEN * 2 + 2));
				for (i = 0; i < 6; i++)
					*((unsigned short *)(skb->data + MACADDRLEN * 2 + 2 - i * 2)) = *((unsigned short *)(skb->data + MACADDRLEN * 2 - 2 - i * 2));
				skb_pull(skb, 4);
			}
			/* if SA == br_mac && skb== IP  => copy SIP to br_ip ?? why */
			if (!memcmp(skb->data + MACADDRLEN, padapter->br_mac, MACADDRLEN) &&
			    (*((unsigned short *)(skb->data + MACADDRLEN * 2)) == __constant_htons(ETH_P_IP)) &&
			    rtw_br_frame_has(skb, RTW_IPV4_HDR_MIN_LEN))
				memcpy(padapter->br_ip, skb->data + WLAN_ETHHDR_LEN + 12, 4);

			if (*((unsigned short *)(skb->data + MACADDRLEN * 2)) == __constant_htons(ETH_P_IP) &&
			    rtw_br_frame_has(skb, RTW_IPV4_HDR_MIN_LEN)) {
				if (memcmp(padapter->scdb_mac, skb->data + MACADDRLEN, MACADDRLEN)) {
					void *scdb_findEntry(_adapter *priv, unsigned char *macAddr, unsigned char *ipAddr);

					padapter->scdb_entry = (struct nat25_network_db_entry *)scdb_findEntry(padapter,
						skb->data + MACADDRLEN, skb->data + WLAN_ETHHDR_LEN + 12);
					if (padapter->scdb_entry != NULL) {
						memcpy(padapter->scdb_mac, skb->data + MACADDRLEN, MACADDRLEN);
						memcpy(padapter->scdb_ip, skb->data + WLAN_ETHHDR_LEN + 12, 4);
						padapter->scdb_entry->ageing_timer = jiffies;
						do_nat25 = 0;
					}
				} else {
					if (padapter->scdb_entry) {
						padapter->scdb_entry->ageing_timer = jiffies;
						do_nat25 = 0;
					} else {
						memset(padapter->scdb_mac, 0, MACADDRLEN);
						memset(padapter->scdb_ip, 0, 4);
					}
				}
			}
			_exit_critical_bh(&padapter->br_ext_lock, &irqL);
#endif /* 1 */
			if (do_nat25) {
				int nat25_db_handle(_adapter *priv, struct sk_buff *skb, int method);

				/*
				 * Linear before the first look, not only before
				 * the second: nat25_db_handle() goes by skb->len
				 * from skb->data, and NAT25_CHECK has to see the
				 * frame NAT25_INSERT will see, or a frame it took
				 * no copy of could be rewritten.
				 */
				if (skb_is_nonlinear(skb))
					DEBUG_ERR("%s(): skb_is_nonlinear!!\n", __FUNCTION__);

#if (LINUX_VERSION_CODE < KERNEL_VERSION(2, 6, 18))
				res = skb_linearize(skb, GFP_ATOMIC);
#else	/* (LINUX_VERSION_CODE < KERNEL_VERSION(2, 6, 18)) */
				res = skb_linearize(skb);
#endif /* (LINUX_VERSION_CODE < KERNEL_VERSION(2, 6, 18)) */
				if (res < 0) {
					DEBUG_ERR("TX DROP: skb_linearize fail!\n");
					/* goto free_and_stop; */
					return -1;
				}

				if (nat25_db_handle(padapter, skb, NAT25_CHECK) == 0) {
					struct sk_buff *newskb;

					if (is_vlan_tag) {
						skb_push(skb, 4);
						for (i = 0; i < 6; i++)
							*((unsigned short *)(skb->data + i * 2)) = *((unsigned short *)(skb->data + 4 + i * 2));
						*((unsigned short *)(skb->data + MACADDRLEN * 2)) = __constant_htons(ETH_P_8021Q);
						*((unsigned short *)(skb->data + MACADDRLEN * 2 + 2)) = vlan_hdr;
					}

					newskb = rtw_skb_copy(skb);
					if (newskb == NULL) {
						/* priv->ext_stats.tx_drops++; */
						DEBUG_ERR("TX DROP: rtw_skb_copy fail!\n");
						/* goto stop_proc; */
						return -1;
					}
					rtw_skb_free(skb);

					*pskb = skb = newskb;
					if (is_vlan_tag) {
						vlan_hdr = *((unsigned short *)(skb->data + MACADDRLEN * 2 + 2));
						for (i = 0; i < 6; i++)
							*((unsigned short *)(skb->data + MACADDRLEN * 2 + 2 - i * 2)) = *((unsigned short *)(skb->data + MACADDRLEN * 2 - 2 - i * 2));
						skb_pull(skb, 4);
					}
				}

				res = nat25_db_handle(padapter, skb, NAT25_INSERT);
				if (res < 0) {
					if (res == -2) {
						/* priv->ext_stats.tx_drops++; */
						DEBUG_ERR("TX DROP: nat25_db_handle fail!\n");
						/* goto free_and_stop; */
						return -1;

					}
					/* we just print warning message and let it go */
					/* DEBUG_WARN("%s()-%d: nat25_db_handle INSERT Warning!\n", __FUNCTION__, __LINE__); */
					/* return -1; */ /* return -1 will cause system crash on 2011/08/30! */
					return 0;
				}
			}

			memcpy(skb->data + MACADDRLEN, GET_MY_HWADDR(padapter), MACADDRLEN);

			dhcp_flag_bcast(padapter, skb);

			if (is_vlan_tag) {
				skb_push(skb, 4);
				for (i = 0; i < 6; i++)
					*((unsigned short *)(skb->data + i * 2)) = *((unsigned short *)(skb->data + 4 + i * 2));
				*((unsigned short *)(skb->data + MACADDRLEN * 2)) = __constant_htons(ETH_P_8021Q);
				*((unsigned short *)(skb->data + MACADDRLEN * 2 + 2)) = vlan_hdr;
			}
		}
#if 0
		else {
			if (*((unsigned short *)(skb->data + MACADDRLEN * 2)) == __constant_htons(ETH_P_8021Q))
				is_vlan_tag = 1;

			if (is_vlan_tag) {
				if (ICMPV6_MCAST_MAC(skb->data) && ICMPV6_PROTO1A_VALN(skb->data))
					memcpy(skb->data + MACADDRLEN, GET_MY_HWADDR(padapter), MACADDRLEN);
			} else {
				if (ICMPV6_MCAST_MAC(skb->data) && ICMPV6_PROTO1A(skb->data))
					memcpy(skb->data + MACADDRLEN, GET_MY_HWADDR(padapter), MACADDRLEN);
			}
		}
#endif /* 0 */

		/* check if SA is equal to our MAC */
		if (memcmp(skb->data + MACADDRLEN, GET_MY_HWADDR(padapter), MACADDRLEN)) {
			/* priv->ext_stats.tx_drops++; */
			DEBUG_ERR("TX DROP: untransformed frame SA:%02X%02X%02X%02X%02X%02X!\n",
				skb->data[6], skb->data[7], skb->data[8], skb->data[9], skb->data[10], skb->data[11]);
			/* goto free_and_stop; */
			return -1;
		}
	}
	return 0;
}
#endif /* CONFIG_BR_EXT */

u32 rtw_get_ff_hwaddr(struct xmit_frame *pxmitframe)
{
	u32 addr;
	struct pkt_attrib *pattrib = &pxmitframe->attrib;

	switch (pattrib->qsel) {
	case 0:
	case 3:
		addr = BE_QUEUE_INX;
		break;
	case 1:
	case 2:
		addr = BK_QUEUE_INX;
		break;
	case 4:
	case 5:
		addr = VI_QUEUE_INX;
		break;
	case 6:
	case 7:
		addr = VO_QUEUE_INX;
		break;
	case 0x10:
		addr = BCN_QUEUE_INX;
		break;
	case 0x11: /* BC/MC in PS (HIQ) */
		addr = HIGH_QUEUE_INX;
		break;
	case 0x13:
		addr = TXCMD_QUEUE_INX;
		break;
	case 0x12:
	default:
		addr = MGT_QUEUE_INX;
		break;

	}

	return addr;

}

static void do_queue_select(_adapter	*padapter, struct pkt_attrib *pattrib)
{
	u8 qsel;

	qsel = pattrib->priority;

#ifdef CONFIG_MCC_MODE
	if (MCC_EN(padapter)) {
		/* Under MCC */
		if (rtw_hal_check_mcc_status(padapter, MCC_STATUS_NEED_MCC)) {
			if (padapter->mcc_adapterpriv.role == MCC_ROLE_GO
			    || padapter->mcc_adapterpriv.role == MCC_ROLE_AP) {
				pattrib->qsel = QSLT_VO; /* AP interface VO queue */
				pattrib->priority  = QSLT_VO;
			} else {
				pattrib->qsel = QSLT_BE; /* STA interface BE queue */
				pattrib->priority  = QSLT_BE;
			}
		} else
			/* Not Under MCC */
			pattrib->qsel = qsel;
	} else
		/* Not enable MCC */
		pattrib->qsel = qsel;
#else /* !CONFIG_MCC_MODE */
	pattrib->qsel = qsel;
#endif /* CONFIG_MCC_MODE */

	/* high priority packet */
	if (pattrib->hipriority_pkt) {
		pattrib->qsel = QSLT_VO;
		pattrib->priority  = QSLT_VO;
	}
}

 #if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 24))
/* frame control through sequence control */
#define RTW_INJECT_SEQ_END		24
/* the FCS a sender may leave on the frame (radiotap FLAGS F_FCS) */
#define RTW_INJECT_FCS_LEN		4

/* the descriptor's DATA_RETRY_LIMIT field is 6 bits wide */
#define RTW_INJECT_RETRY_LIMIT_MAX	63
/* retries when the sender expects an ACK but names no count: the management default */
#define RTW_INJECT_RETRY_LIMIT_ACK	12

/*
 * What a radiotap header can ask for that the driver accepts and does not
 * carry out: the frame goes out as it would without it, and the frame is
 * counted once (ethtool tx_inject_req_ignored). api/radiotap.json lists them
 * (tx.ignored): the fields of rtw_inject_ignored_field() and the sites that
 * set the other bits.
 */
#define RTW_INJECT_IGN_TX_POWER		0x01	/* the radio-wide transmit power applies */
#define RTW_INJECT_IGN_RTS_RETRIES	0x02	/* the MAC's own RTS retry limit applies */
#define RTW_INJECT_IGN_ANTENNA		0x04	/* the TX chains in force apply */
#define RTW_INJECT_IGN_SHORT_PREAMBLE	0x08	/* CCK goes out with the long preamble */
#define RTW_INJECT_IGN_HT_GREENFIELD	0x10	/* HT goes out in the mixed format */
#define RTW_INJECT_IGN_SUBCHANNEL	0x20	/* HT 20L or 20U while not tuned to 40 MHz: the primary channel */
#define RTW_INJECT_IGN_VHT_GROUP	0x40	/* a group id or partial AID the frame cannot carry: zero */
#define RTW_INJECT_IGN_RTS		0x80	/* an RTS no station would answer: the frame goes without it */

/* the widest values the descriptor has room for (SET_TX_DESC_GID_8814A, SET_TX_DESC_PAID_8814A) */
#define RTW_INJECT_GROUP_ID_MAX		63
#define RTW_INJECT_PARTIAL_AID_MAX	511

enum rtw_inject_rate_kind {
	RTW_INJECT_RATE_DEFAULT = 0,	/* no rate field: the band's management rate */
	RTW_INJECT_RATE_LEGACY,		/* RATE */
	RTW_INJECT_RATE_HT,		/* MCS */
	RTW_INJECT_RATE_VHT,		/* VHT */
};

/* what the radiotap header of an injected frame asks for */
struct rtw_inject_req {
	u8 has_fcs;
	u8 has_tx_flags;
	u8 has_retries;
	u16 tx_flags;
	u8 retries;
	/* the last rate field in the header decides, as in mac80211 */
	u8 rate_kind;
	u8 legacy;		/* 500 kb/s units, the same values as MGN_* */
	u8 mcs_known;
	u8 mcs_flags;
	u8 mcs;
	u8 vht_flags;
	u16 vht_known;
	u8 vht_bw;
	u8 vht_mcs_nss;		/* user 0 */
	u8 vht_coding;
	u8 vht_group_id;
	u16 vht_partial_aid;
	/* RTW_INJECT_IGN_* of the fields read */
	u8 ignored;
};

/* a requested rate the 8814 can send on the current channel */
struct rtw_inject_rate {
	u8 rate;	/* MGN_* */
	u8 bw;		/* CHANNEL_WIDTH_* */
	u8 nss;
	u8 sgi;
	u8 ldpc;
	u8 stbc;
	/* the descriptor's data sub-channel (VHT_DATA_SC_*); 0: where a frame of its width goes by default */
	u8 sc;
	/* the VHT group id and partial AID to send in the preamble, zero when none is taken */
	u8 group_id;
	u16 partial_aid;
	/* RTW_INJECT_IGN_* of the rate rules */
	u8 ignored;
};

/*
 * The fields of the radiotap namespace that the driver reads and does not
 * carry out: RTW_INJECT_IGN_* for the field @index, 0 for every other one
 * (a field with no transmit meaning is passed over as it always was). The
 * antenna field is one every received header carries as well: it counts
 * only in a header written for transmit (rtw_inject_req_done()).
 */
static u8 rtw_inject_ignored_field(unsigned int index)
{
	switch (index) {
	case IEEE80211_RADIOTAP_TX_ATTENUATION:
	case IEEE80211_RADIOTAP_DB_TX_ATTENUATION:
	case IEEE80211_RADIOTAP_DBM_TX_POWER:
		return RTW_INJECT_IGN_TX_POWER;
	case IEEE80211_RADIOTAP_RTS_RETRIES:
		return RTW_INJECT_IGN_RTS_RETRIES;
	case IEEE80211_RADIOTAP_ANTENNA:
		return RTW_INJECT_IGN_ANTENNA;
	default:
		return 0;
	}
}

/*
 * One field of the radiotap namespace, @index, its bytes at @arg: the
 * iterator has checked that the field's whole size is in the header.
 */
static void rtw_inject_req_field(struct rtw_inject_req *req, unsigned int index, const u8 *arg)
{
	switch (index) {
	case IEEE80211_RADIOTAP_FLAGS:
		req->has_fcs = !!(*arg & IEEE80211_RADIOTAP_F_FCS);
		if (*arg & IEEE80211_RADIOTAP_F_SHORTPRE)
			req->ignored |= RTW_INJECT_IGN_SHORT_PREAMBLE;
		break;
	case IEEE80211_RADIOTAP_TX_FLAGS:
		req->has_tx_flags = 1;
		req->tx_flags = get_unaligned_le16(arg);
		break;
	case IEEE80211_RADIOTAP_DATA_RETRIES:
		req->has_retries = 1;
		req->retries = *arg;
		break;
	case IEEE80211_RADIOTAP_RATE:
		req->rate_kind = RTW_INJECT_RATE_LEGACY;
		req->legacy = *arg;
		break;
	case IEEE80211_RADIOTAP_MCS:
		/* no known MCS index: not a rate request, skipped as mac80211 does */
		if (!(arg[0] & IEEE80211_RADIOTAP_MCS_HAVE_MCS))
			break;
		req->rate_kind = RTW_INJECT_RATE_HT;
		req->mcs_known = arg[0];
		req->mcs_flags = arg[1];
		req->mcs = arg[2];
		if ((arg[0] & IEEE80211_RADIOTAP_MCS_HAVE_FMT) && (arg[1] & IEEE80211_RADIOTAP_MCS_FMT_GF))
			req->ignored |= RTW_INJECT_IGN_HT_GREENFIELD;
		break;
	case IEEE80211_RADIOTAP_VHT:
		req->rate_kind = RTW_INJECT_RATE_VHT;
		req->vht_known = get_unaligned_le16(arg);
		req->vht_flags = arg[2];
		req->vht_bw = arg[3];
		req->vht_mcs_nss = arg[4];
		req->vht_coding = arg[8];
		req->vht_group_id = arg[9];
		req->vht_partial_aid = get_unaligned_le16(arg + 10);
		break;
	default:
		req->ignored |= rtw_inject_ignored_field(index);
		break;
	}
}

/*
 * After the last field: the antenna field and the short-preamble flag are
 * in every header a received frame carries, so a replayed capture always
 * has them. They count as asked for and not done only in a header that
 * also has the TX flags field (a header written by a sender); in any
 * other one they are passed over, as before they were read.
 */
static void rtw_inject_req_done(struct rtw_inject_req *req)
{
	if (!req->has_tx_flags)
		req->ignored &= ~(RTW_INJECT_IGN_ANTENNA | RTW_INJECT_IGN_SHORT_PREAMBLE);
}

/*
 * Walk the radiotap header with the kernel's bounds-checked iterator. The
 * header must be linear and rtap_len already checked against the frame.
 * Any malformed header (a field or presence word past it_len) is rejected,
 * as mac80211 does.
 */
static int rtw_inject_parse_radiotap(u8 *rtap, unsigned int rtap_len, struct rtw_inject_req *req)
{
	struct ieee80211_radiotap_iterator it;
	int ret;

	ret = ieee80211_radiotap_iterator_init(&it, (struct ieee80211_radiotap_header *)rtap, rtap_len, NULL);
	if (ret)
		return ret;

	while (!(ret = ieee80211_radiotap_iterator_next(&it))) {
		if (!it.is_radiotap_ns)
			continue;
		rtw_inject_req_field(req, it.this_arg_index, it.this_arg);
	}
	if (ret != -ENOENT)
		return ret;

	rtw_inject_req_done(req);
	return 0;
}

/*
 * Where a radiotap VHT bandwidth code places a frame inside the wider
 * channel the radio is tuned to (2 and 3: a half of 40 MHz; 5 and 6: a half
 * of 80 MHz; 7 to 10: a quarter of 80 MHz, lowest first), as the
 * descriptor's data sub-channel: the positions SCMapping_8814() names the
 * primary channel by. 0 for every other code.
 */
static u8 rtw_inject_sc(u8 code)
{
	switch (code) {
	case 2:
		return VHT_DATA_SC_20_LOWER_OF_80MHZ;
	case 3:
		return VHT_DATA_SC_20_UPPER_OF_80MHZ;
	case 5:
		return VHT_DATA_SC_40_LOWER_OF_80MHZ;
	case 6:
		return VHT_DATA_SC_40_UPPER_OF_80MHZ;
	case 7:
		return VHT_DATA_SC_20_LOWEST_OF_80MHZ;
	case 8:
		return VHT_DATA_SC_20_LOWER_OF_80MHZ;
	case 9:
		return VHT_DATA_SC_20_UPPER_OF_80MHZ;
	case 10:
		return VHT_DATA_SC_20_UPPERST_OF_80MHZ;
	default:
		return 0;
	}
}

/*
 * May the VHT group id and partial AID the header gives go into the frame's
 * preamble? A VHT rate, each value that is known no wider than the
 * descriptor's field, and a build that writes the fields (CONFIG_BEAMFORMING).
 */
static bool rtw_inject_group_ok(const struct rtw_inject_req *req)
{
#ifdef CONFIG_BEAMFORMING
	if (req->rate_kind != RTW_INJECT_RATE_VHT)
		return _FALSE;
	if ((req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_GROUP_ID) && req->vht_group_id > RTW_INJECT_GROUP_ID_MAX)
		return _FALSE;
	if ((req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_PARTIAL_AID) &&
	    req->vht_partial_aid > RTW_INJECT_PARTIAL_AID_MAX)
		return _FALSE;
	return _TRUE;
#else
	return _FALSE;
#endif
}

static bool rtw_inject_legacy_rate(u8 rate)
{
	switch (rate) {
	case MGN_1M:
	case MGN_2M:
	case MGN_5_5M:
	case MGN_11M:
	case MGN_6M:
	case MGN_9M:
	case MGN_12M:
	case MGN_18M:
	case MGN_24M:
	case MGN_36M:
	case MGN_48M:
	case MGN_54M:
		return _TRUE;
	default:
		return _FALSE;
	}
}

/*
 * Check the requested rate against the band, the tuned width and the TX
 * chains. A request the 8814 cannot send exactly is refused: sending it at
 * another rate would misreport what went on air. raw is the module
 * parameter as the entry read it for the frame (rtw_inject_raw.h): each of
 * its bits for rates lifts one refusal of a rate the standard does not
 * define and the descriptor can still name.
 */
static int rtw_inject_resolve_rate(_adapter *padapter, const struct rtw_inject_req *req,
				   struct rtw_inject_rate *r, unsigned int raw)
{
	HAL_DATA_TYPE *hal = GET_HAL_DATA(padapter);
	bool band_5g = hal->current_band_type == BAND_ON_5G;
	u8 mcs, stbc, nsts;

	r->bw = CHANNEL_WIDTH_20;
	r->nss = 1;

	/*
	 * A group id and a partial AID are VHT preamble fields: taken only for
	 * a VHT rate, each under its known bit, at the width the descriptor
	 * has, in a build that writes them (CONFIG_BEAMFORMING: the descriptor
	 * fill writes both for every frame there). Anything else asked for is
	 * sent as zero, as before.
	 */
	if (req->vht_known & (IEEE80211_RADIOTAP_VHT_KNOWN_GROUP_ID | IEEE80211_RADIOTAP_VHT_KNOWN_PARTIAL_AID)) {
		if (!rtw_inject_group_ok(req)) {
			r->ignored |= RTW_INJECT_IGN_VHT_GROUP;
		} else {
			if (req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_GROUP_ID)
				r->group_id = req->vht_group_id;
			if (req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_PARTIAL_AID)
				r->partial_aid = req->vht_partial_aid;
		}
	}

	switch (req->rate_kind) {
	case RTW_INJECT_RATE_LEGACY:
		/* no CCK on 5 GHz */
		if (!rtw_inject_legacy_rate(req->legacy) || (band_5g && IS_CCK_RATE(req->legacy)))
			return -EINVAL;
		r->rate = req->legacy;
		return 0;

	case RTW_INJECT_RATE_HT:
		/* MCS 32 (duplicate 40 MHz) is not supported */
		if (req->mcs > 31)
			return -EINVAL;
		r->rate = MGN_MCS0 + req->mcs;
		r->nss = req->mcs / 8 + 1;
		/*
		 * 20L and 20U are 20 MHz frames in the lower or upper half of a
		 * 40 MHz channel: placed there while the radio is tuned to 40 MHz,
		 * on the primary channel otherwise, as they always were
		 */
		if (req->mcs_known & IEEE80211_RADIOTAP_MCS_HAVE_BW) {
			switch (req->mcs_flags & IEEE80211_RADIOTAP_MCS_BW_MASK) {
			case IEEE80211_RADIOTAP_MCS_BW_40:
				r->bw = CHANNEL_WIDTH_40;
				break;
			case IEEE80211_RADIOTAP_MCS_BW_20L:
			case IEEE80211_RADIOTAP_MCS_BW_20U:
				if (hal->current_channel_bw != CHANNEL_WIDTH_40)
					r->ignored |= RTW_INJECT_IGN_SUBCHANNEL;
				else
					r->sc = rtw_inject_sc((req->mcs_flags & IEEE80211_RADIOTAP_MCS_BW_MASK) ==
							      IEEE80211_RADIOTAP_MCS_BW_20L ? 2 : 3);
				break;
			default:
				break;
			}
		}
		r->sgi = (req->mcs_known & IEEE80211_RADIOTAP_MCS_HAVE_GI) &&
			 (req->mcs_flags & IEEE80211_RADIOTAP_MCS_SGI);
		r->ldpc = (req->mcs_known & IEEE80211_RADIOTAP_MCS_HAVE_FEC) &&
			  (req->mcs_flags & IEEE80211_RADIOTAP_MCS_FEC_LDPC);
		if (req->mcs_known & IEEE80211_RADIOTAP_MCS_HAVE_STBC) {
			stbc = (req->mcs_flags & IEEE80211_RADIOTAP_MCS_STBC_MASK) >>
			       IEEE80211_RADIOTAP_MCS_STBC_SHIFT;
			/* the descriptor's STBC doubles the streams, nothing else */
			if (stbc && stbc != r->nss)
				return -EINVAL;
			r->stbc = !!stbc;
		}
		break;

	case RTW_INJECT_RATE_VHT:
		mcs = req->vht_mcs_nss >> 4;
		r->nss = req->vht_mcs_nss & 0x0f;
		/* no VHT on 2.4 GHz, unless the parameter asks for it */
		if (!band_5g && !(raw & RTW_INJECT_RAW_VHT_2G))
			return -EINVAL;
		/* what the rate code and the rate identifier tables are indexed by: never relaxed */
		if (!r->nss || r->nss > 4 || mcs > 9)
			return -EINVAL;
		r->rate = MGN_VHT1SS_MCS0 + (r->nss - 1) * 10 + mcs;
		if (req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_BANDWIDTH) {
			switch (req->vht_bw) {
			case 0:
				break;
			case 1:
				r->bw = CHANNEL_WIDTH_40;
				break;
			case 4:
				r->bw = CHANNEL_WIDTH_80;
				break;
			/* a 20 MHz frame in one half of a 40 MHz channel */
			case 2:
			case 3:
				if (hal->current_channel_bw != CHANNEL_WIDTH_40)
					return -EINVAL;
				r->sc = rtw_inject_sc(req->vht_bw);
				break;
			/* a 40 MHz frame in one half of an 80 MHz channel */
			case 5:
			case 6:
				if (hal->current_channel_bw != CHANNEL_WIDTH_80)
					return -EINVAL;
				r->bw = CHANNEL_WIDTH_40;
				r->sc = rtw_inject_sc(req->vht_bw);
				break;
			/* a 20 MHz frame in one quarter of an 80 MHz channel */
			case 7:
			case 8:
			case 9:
			case 10:
				if (hal->current_channel_bw != CHANNEL_WIDTH_80)
					return -EINVAL;
				r->sc = rtw_inject_sc(req->vht_bw);
				break;
			default:
				/* 160 MHz and its sidebands */
				return -EINVAL;
			}
		}
		/*
		 * VHT leaves MCS 9 undefined at 20 MHz for 1, 2 and 4 streams,
		 * MCS 6 at 80 MHz for 3: refused, unless the parameter asks for
		 * them
		 */
		if (!(raw & RTW_INJECT_RAW_VHT_MCS) &&
		    ((mcs == 9 && r->bw == CHANNEL_WIDTH_20 && r->nss != 3) ||
		     (mcs == 6 && r->bw == CHANNEL_WIDTH_80 && r->nss == 3)))
			return -EINVAL;
		r->sgi = (req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_GI) &&
			 (req->vht_flags & IEEE80211_RADIOTAP_VHT_FLAG_SGI);
		r->stbc = (req->vht_known & IEEE80211_RADIOTAP_VHT_KNOWN_STBC) &&
			  (req->vht_flags & IEEE80211_RADIOTAP_VHT_FLAG_STBC);
		r->ldpc = !!(req->vht_coding & IEEE80211_RADIOTAP_CODING_LDPC_USER0);
		break;

	default:
		return 0;
	}

	nsts = r->stbc ? 2 * r->nss : r->nss;
	if (nsts > GET_HAL_TX_NSS(padapter))
		return -EINVAL;
	/* no wider than the channel the radio is tuned to */
	if (r->bw != CHANNEL_WIDTH_20 &&
	    (r->bw > hal->current_channel_bw || hal->current_channel_bw > CHANNEL_WIDTH_80))
		return -EINVAL;

	return 0;
}

static void rtw_inject_set_rate(_adapter *padapter, const struct rtw_inject_rate *r,
				struct pkt_attrib *pattrib)
{
	static const u8 ht_raid[] = {
		RATEID_IDX_GN_N1SS, RATEID_IDX_GN_N2SS, RATEID_IDX_BGN_3SS, RATEID_IDX_BGN_4SS
	};
	static const u8 vht_raid[] = {
		RATEID_IDX_VHT_1SS, RATEID_IDX_VHT_2SS, RATEID_IDX_VHT_3SS, RATEID_IDX_VHT_4SS
	};

	pattrib->rate = r->rate;
	if (IS_HT_RATE(r->rate) || IS_VHT_RATE(r->rate)) {
		pattrib->raid = IS_HT_RATE(r->rate) ? ht_raid[r->nss - 1] : vht_raid[r->nss - 1];
		pattrib->ht_en = _TRUE;
		pattrib->bwmode = r->bw;
		pattrib->sgi = r->sgi;
		pattrib->ldpc = r->ldpc;
		pattrib->stbc = r->stbc;
	} else
		pattrib->raid = rtw_get_mgntframe_raid(padapter,
				IS_CCK_RATE(r->rate) ? WIRELESS_11B : WIRELESS_11G);
}

/*
 * The attributes of an injected frame: management defaults, then what its
 * radiotap header asked for. pframe is the 802.11 header, len bytes long.
 */
/*
 * Would a station answer an RTS sent ahead of this frame with a CTS? Only
 * the receiver of a unicast frame that waits for its ACK: a frame to a
 * group address, one sent with NOACK, or one too short to name its
 * receiver gets none, and the MAC could hold the frame back waiting.
 */
static bool rtw_inject_rts_answered(const struct rtw_inject_req *req, const u8 *pframe, unsigned int len)
{
	if (req->has_tx_flags && (req->tx_flags & IEEE80211_RADIOTAP_F_TX_NOACK))
		return _FALSE;
	return len >= 4 + ETH_ALEN && !IS_MCAST(GetAddr1Ptr(pframe));
}

static void rtw_inject_fill_attrib(_adapter *padapter, struct pkt_attrib *pattrib, u8 *pframe,
				   unsigned int len, struct rtw_inject_req *req,
				   const struct rtw_inject_rate *rate)
{
	struct rtw_ieee80211_hdr *pwlanhdr = (struct rtw_ieee80211_hdr *)pframe;
	bool rts;
	u16 frame_ctl;

	/* each header field below is read only when the frame is long enough to carry it */
	frame_ctl = le16_to_cpu(pwlanhdr->frame_ctl);
	update_monitor_frame_attrib(padapter, pattrib);
	if (req->rate_kind != RTW_INJECT_RATE_DEFAULT)
		rtw_inject_set_rate(padapter, rate, pattrib);

	/*
	 * Set for every frame, whatever it asked for: the frame of a shared
	 * transfer is the same xmit_frame each time, and the management
	 * defaults above do not touch these. rate holds zero for what the
	 * header did not ask for.
	 */
	pattrib->inject.sc = rate->sc;
#ifdef CONFIG_BEAMFORMING
	pattrib->txbf_g_id = rate->group_id;
	pattrib->txbf_p_aid = rate->partial_aid;
#endif
	/*
	 * Protection the header asks for, RTS/CTS over CTS-to-self when it
	 * asks for both: the MAC sends the RTS or the CTS ahead of the frame,
	 * through the same channel access as the frame itself. An RTS that no
	 * station answers could keep the frame from going out at all: such a
	 * frame goes without it, and the request counts as not done.
	 * CTS-to-self needs no answer and is sent for every frame that asks.
	 */
	rts = req->has_tx_flags && (req->tx_flags & IEEE80211_RADIOTAP_F_TX_RTS);
	if (rts && !rtw_inject_rts_answered(req, pframe, len)) {
		req->ignored |= RTW_INJECT_IGN_RTS;
		rts = _FALSE;
	}
	if (rts)
		pattrib->vcs_mode = RTS_CTS;
	else if (req->has_tx_flags && (req->tx_flags & IEEE80211_RADIOTAP_F_TX_CTS))
		pattrib->vcs_mode = CTS_TO_SELF;
	else
		pattrib->vcs_mode = NONE_VCS;

	pattrib->retry_ctrl = _FALSE;
	pattrib->pktlen = len;
	pattrib->inject.injected = 1;

	/*
	 * One transmission unless the radiotap header asks for more: NOACK
	 * means none, DATA_RETRIES gives the count, and TX_FLAGS without NOACK
	 * means the sender waits for an ACK, so the management default applies.
	 */
	if (req->has_tx_flags && (req->tx_flags & IEEE80211_RADIOTAP_F_TX_NOACK))
		pattrib->inject.retry_limit = 0;
	else if (req->has_retries)
		pattrib->inject.retry_limit = rtw_min(req->retries, RTW_INJECT_RETRY_LIMIT_MAX);
	else if (req->has_tx_flags)
		pattrib->inject.retry_limit = RTW_INJECT_RETRY_LIMIT_ACK;
	else
		pattrib->inject.retry_limit = 0;

	/*
	 * Injected frames go out with the sequence number they carry, not one
	 * the MAC assigns, and leave the driver's own management counter
	 * alone. Control frames carry no sequence control field.
	 */
	pattrib->inject.keep_seq = 1;
	if (len >= RTW_INJECT_SEQ_END &&
	    (frame_ctl & RTW_IEEE80211_FCTL_FTYPE) != RTW_IEEE80211_FTYPE_CTL)
		pattrib->seqnum = GetSequence(pwlanhdr);
	else
		pattrib->seqnum = 0;
	pattrib->last_txcmdsz = pattrib->pktlen;
}

/*
 * Add an injected frame to the bus transfer that is collecting frames, if
 * one is open and the frame fits behind the others. Returns _TRUE when the
 * frame was taken: it goes out with that transfer.
 */
static bool rtw_mon_agg_append(_adapter *padapter, struct sk_buff *skb, unsigned int rtap_len,
			       unsigned int len, struct rtw_inject_req *req,
			       const struct rtw_inject_rate *rate)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct xmit_frame *frame = &pxmitpriv->mon_agg_frame;
	struct xmit_buf *pxmitbuf;
	bool taken = _FALSE, full;
	u32 over;
	u8 *pframe;
	_irqL irqL;

	/* nothing open, as always at low rates; a frame refused for TX state takes the counted path */
	if (!READ_ONCE(pxmitpriv->mon_agg_open) || RTW_CANNOT_TX(padapter))
		return _FALSE;

	_enter_critical_bh(&pxmitpriv->mon_agg_lock, &irqL);
	if (pxmitpriv->mon_agg_open) {
		pframe = rtw_hal_mgnt_agg_reserve(padapter, len);
		if (pframe == NULL) {
			/* no room: what collected goes out, this frame starts over */
			rtw_hal_mgnt_agg_xmit(padapter);
		} else {
			/* header fields a short frame does not carry read as zero */
			if (len < WLAN_HDR_A3_LEN)
				_rtw_memset(pframe, 0, WLAN_HDR_A3_LEN);
			skb_copy_bits(skb, rtap_len, pframe, len);

			frame->padapter = padapter;
			rtw_init_xmitframe(frame);
			frame->frame_tag = MGNT_FRAMETAG;
			frame->buf_addr = pframe - TXDESC_OFFSET;
			rtw_inject_fill_attrib(padapter, &frame->attrib, pframe, len, req, rate);
			update_mgntframe_attrib_addr(padapter, frame);

			full = rtw_hal_mgnt_agg_commit(padapter, frame, len);

			/* what the buffer now holds beyond one frame's room counts as backlog */
			over = rtw_mgnt_agg_over(pxmitpriv->mon_agg_layout.tail, XMIT_EXTBUF_ALLOC_SZ);
			pxmitbuf = pxmitpriv->mon_agg_first->pxmitbuf;
			/* behind the frames placed before it, until the transfer is submitted */
			rtw_inject_tstamp_hold(&pxmitbuf->inject_tstamp, skb);
			if (over != pxmitbuf->share_over) {
				ATOMIC_ADD(&pxmitpriv->mon_agg_over, over - pxmitbuf->share_over);
				pxmitbuf->share_over = over;
			}

			if (full)
				rtw_hal_mgnt_agg_xmit(padapter);
			taken = _TRUE;
		}
	}
	_exit_critical_bh(&pxmitpriv->mon_agg_lock, &irqL);

	return taken;
}

/*
 * An injected frame in a management buffer of its own, with mon_agg_lock
 * held: keep it as the first of a transfer that collects the frames behind
 * it, or send it now. With hold_ns, a frame that nothing in flight would
 * send may be kept for company for that long: the timer started here sends
 * it then.
 */
static s32 rtw_mon_agg_first(_adapter *padapter, struct xmit_frame *pmgntframe, u32 hold_ns)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

	if (rtw_hal_mgnt_agg_open(padapter, pmgntframe, hold_ns != 0)) {
#ifdef RTW_MON_AGG_HOLD
		/*
		 * Under the lock, so that the transfer never waits without its
		 * timer. A timer still set for a kept transfer that left full
		 * is moved to this one; a timer function that already waits
		 * for the lock is not, and ends this hold at once.
		 */
		if (pxmitpriv->mon_agg_open == RTW_MON_AGG_HELD)
			hrtimer_start(&pxmitpriv->mon_agg_hold_timer, ns_to_ktime(hold_ns),
				      HRTIMER_MODE_REL_SOFT);
#endif
		return _SUCCESS;
	}

	/*
	 * Not kept. If a transfer is collecting all the same (the other
	 * interface opened it, or this frame was not added because TX was
	 * off for a moment), it holds earlier frames: they go first.
	 */
	if (pxmitpriv->mon_agg_open)
		rtw_hal_mgnt_agg_xmit(padapter);

	return rtw_hal_mgnt_xmit(padapter, pmgntframe);
}

/* an injected frame that is not sent: it shows up in the netdev's tx_dropped counter */
static void rtw_mon_xmit_drop(_adapter *padapter, struct sk_buff *skb, struct net_device *ndev)
{
	/* called from the transmit entry, the xmit tasklet and the stops: the vif's count is atomic */
	if (ndev != padapter->pnetdev)
		rtw_mon_vif_tx_drop_inc(&padapter->xmitpriv);
	else
		padapter->xmitpriv.tx_drop++;
	rtw_skb_free(skb);
}

#define RTW_MON_XMIT_DONE	0	/* the skb is consumed: the frame was sent or dropped */
#define RTW_MON_XMIT_NOBUF	1	/* no management buffer or frame: the skb is the caller's still */

/*
 * Place one injected frame: in the transfer that is collecting, or in a
 * management buffer of its own. Called by the transmit entry of the frame's
 * netdev, and by the xmit tasklet for a frame that waited.
 */
static int rtw_monitor_xmit_one(struct sk_buff *skb, struct net_device *ndev)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct xmit_frame		*pmgntframe;
	struct xmit_priv	*pxmitpriv = &(padapter->xmitpriv);
	unsigned char	*pframe;
	unsigned int len, rtap_len = 0;
	/*
	 * The module parameter, read once for the frame, as it is placed: a
	 * frame that waited for a buffer (mon_pend) is judged by the value at
	 * the time it leaves the queue, not at the time it was handed over.
	 */
	unsigned int raw = READ_ONCE(rtw_inject_raw);
	struct rtw_inject_req req = { 0 };
	struct rtw_inject_rate rate = { 0 };
	bool inflight;
	u32 hold_ns = 0;
	s32 res;
	_irqL irqL;
	/* a monitor vif (iw interface add) injects through its own netdev */
	bool vif = ndev != padapter->pnetdev;

	/*
	 * A monitor vif can transmit while the primary interface is down, or
	 * idle with the hardware powered off by inactive power save.
	 */
	if (unlikely(!padapter->bup || !rtw_is_hw_init_completed(padapter)))
		goto fail;

	/*
	 * nothing is sent on a channel the plan in force lacks; receive stays up (drv_types.h, oper_ch_in_set).
	 * No bit of the raw-injection parameter lifts this (rtw_inject_raw.h): raw is used below it only.
	 */
	if (unlikely(!READ_ONCE(adapter_to_rfctl(padapter)->oper_ch_in_set)))
		goto fail;

#ifndef CONFIG_CUSTOMER_ALIBABA_GENERAL
	if (unlikely(!pskb_may_pull(skb, sizeof(struct ieee80211_radiotap_header))))
		goto fail;
	if (unlikely(((struct ieee80211_radiotap_header *)skb->data)->it_version))
		goto fail;

	/*
	 * it_len counts the 8-byte fixed header: a smaller value made the skip
	 * over the header run through the whole int range
	 */
	rtap_len = ieee80211_get_radiotap_len(skb->data);
	if (unlikely(rtap_len < sizeof(struct ieee80211_radiotap_header) || skb->len < rtap_len))
		goto fail;

	if (unlikely(!pskb_may_pull(skb, rtap_len)))
		goto fail;
	if (unlikely(rtw_inject_parse_radiotap(skb->data, rtap_len, &req)))
		goto fail;
	if (unlikely(rtw_inject_resolve_rate(padapter, &req, &rate, raw)))
		goto fail;
#endif /* CONFIG_CUSTOMER_ALIBABA_GENERAL */
	len = skb->len - rtap_len;

	/* the hardware appends its own FCS: leave the sender's off, as mac80211 does */
	if (req.has_fcs) {
		if (unlikely(len < RTW_INJECT_FCS_LEN))
			goto fail;
		len -= RTW_INJECT_FCS_LEN;
	}

	/*
	 * The frame is copied after the TX descriptor into a management xmit
	 * buffer, where one frame has XMIT_EXTBUF_ALLOC_SZ bytes. Anything
	 * shorter than an ACK is not a valid 802.11 frame: refused, unless the
	 * module parameter asks for such frames (rtw_inject_raw.h). A shorter
	 * frame is safe to place: nothing below reads the skb beyond len, and
	 * the header fields the frame does not carry are read from buffer
	 * room that is cleared first, on both ways it is placed.
	 */
	if (unlikely(!rtw_inject_len_ok(len, XMIT_EXTBUF_ALLOC_SZ - TXDESC_OFFSET, raw)))
		goto fail;

#ifdef RTW_MON_AGG_HOLD
	/*
	 * Should this frame, if it would go out alone, be kept for company
	 * (rtw_mgnt_agg_hold())? The module parameter is read here, for every
	 * frame as it is placed, so a write to it applies to the frames placed
	 * after it, a frame that waited on mon_pend included. Only where
	 * frames share transfers at all, and only with high-resolution timers:
	 * one that fires on the tick would end the hold up to a tick late. The
	 * primary interface and a monitor vif may get here at the same time:
	 * the arrival time is a hint, a lost update of it costs one decision.
	 */
	hold_ns = READ_ONCE(rtw_inject_hold_us);
	if (hold_ns && pxmitpriv->mon_agg_inflight) {
		s64 now = ktime_to_ns(ktime_get());

		hold_ns = rtw_min(hold_ns, (u32)RTW_INJECT_HOLD_US_MAX) * NSEC_PER_USEC;
		if (!rtw_mgnt_agg_hold(now - READ_ONCE(pxmitpriv->mon_agg_last), hold_ns) ||
		    hrtimer_resolution >= NSEC_PER_USEC)
			hold_ns = 0;
		WRITE_ONCE(pxmitpriv->mon_agg_last, now);
	} else {
		hold_ns = 0;
	}
#endif

	/* behind the frames that wait for a transfer in flight or are kept for company, if any do */
	if (rtw_mon_agg_append(padapter, skb, rtap_len, len, &req, &rate))
		goto sent;

	/*
	 * Out of management xmit buffers or frames: the frame waits in the
	 * driver (rtw_mon_pend_add()) until one comes back. Busy-waiting here
	 * and dropping the frame burned the CPU while reporting success to the
	 * sender.
	 */
	pmgntframe = alloc_mgtxmitframe(pxmitpriv);
	if (pmgntframe == NULL)
		return RTW_MON_XMIT_NOBUF;

	_rtw_memset(pmgntframe->buf_addr, 0, WLANHDR_OFFSET + TXDESC_OFFSET);
	pframe = (u8 *)(pmgntframe->buf_addr) + TXDESC_OFFSET;
	skb_copy_bits(skb, rtap_len, pframe, len);

	rtw_inject_fill_attrib(padapter, &pmgntframe->attrib, pframe, len, &req, &rate);

	/*
	 * dump_mgntframe() with its result. TX state is read once, here: a
	 * frame refused now is counted as dropped, a frame already handed to
	 * USB is never counted as dropped. Testing RTW_CANNOT_TX (not only
	 * RTW_CANNOT_RUN) matters because usb_write_port() frees the buffer
	 * on DF_TX_BIT and rtw_dump_xframe() does not report the result of a
	 * single-fragment write. A usb_submit_urb() failure after this point
	 * is still counted as sent. So is a frame kept for, or added to, a
	 * shared transfer: it reaches usb_submit_urb() one transfer later, or
	 * when its hold ends, and a TX state change in between drops it.
	 */
	if (RTW_CANNOT_TX(padapter)) {
		rtw_free_xmitbuf(pxmitpriv, pmgntframe->pxmitbuf);
		rtw_free_xmitframe(pxmitpriv, pmgntframe);
		goto fail;
	}
	/* a frame that wants a transmit stamp waits on its buffer for the transfer's submit */
	rtw_inject_tstamp_hold(&pmgntframe->pxmitbuf->inject_tstamp, skb);
	/*
	 * With enough management buffers in flight besides this one, the HAL
	 * keeps the frame as the first of a transfer that collects the frames
	 * behind it; the lock orders that transfer against the ones of this
	 * path. With too few in flight, a frame that follows the one before it
	 * closely is kept all the same if the hold is on, until the timer that
	 * is started here fires. Otherwise, and always at low rates, the frame
	 * goes out now: nothing of this interface is waiting that it could
	 * overtake.
	 */
	inflight = pxmitpriv->mon_agg_inflight &&
		   (NR_XMIT_EXTBUFF - READ_ONCE(pxmitpriv->free_xmit_extbuf_cnt) >
		    pxmitpriv->mon_agg_inflight || READ_ONCE(pxmitpriv->mon_agg_open));
	if (inflight || hold_ns) {
		_enter_critical_bh(&pxmitpriv->mon_agg_lock, &irqL);
		res = rtw_mon_agg_first(padapter, pmgntframe, hold_ns);
		_exit_critical_bh(&pxmitpriv->mon_agg_lock, &irqL);
		if (res != _SUCCESS)
			goto fail;
	} else if (rtw_hal_mgnt_xmit(padapter, pmgntframe) != _SUCCESS)
		goto fail;

sent:
	/* once for a frame placed, however long it waited (a frame that waited on mon_pend was parsed again) */
	if (unlikely(req.ignored | rate.ignored))
		ATOMIC_INC(&pxmitpriv->tx_inject_req_ignored);

	/* injected frames bypass rtw_count_tx_stats(): count them for the netdev */
	if (vif) {
		/*
		 * The vif's own counters are the netdev's. The transmit entry
		 * and the xmit tasklet both get here, never at once for one
		 * netdev: the entry places a frame only while no frame waits
		 * and the tasklet holds none (rtw_monitor_xmit_entry()).
		 */
		ndev->stats.tx_packets++;
		ndev->stats.tx_bytes += len;
	} else {
		pxmitpriv->tx_pkts++;
		pxmitpriv->tx_bytes += len;
	}

	/* the frame was copied into the management buffer */
	rtw_skb_free(skb);
	return RTW_MON_XMIT_DONE;

fail:
	rtw_mon_xmit_drop(padapter, skb, ndev);
	return RTW_MON_XMIT_DONE;
}

/*
 * An injected frame the pool has no room for, or that arrived behind such
 * frames, waits in the driver: on mon_pend, still charged to its socket,
 * which is what holds its sender back (rtw_mgnt_agg.h). At the bounds of
 * mon_pend (frames, and the memory they hold) the primary netdev's queue
 * stops and its qdisc keeps the frame.
 * The monitor vif has no qdisc to keep it (a stopped queue or a frame handed
 * back makes the stack drop the frame with ENETDOWN and log an error): its
 * frame is dropped here and the sender told, NET_XMIT_DROP being ENOBUFS to
 * it.
 *
 * No frame waits for a netdev that is closing (rtw_mgnt_agg_pend_wait()):
 * the stop function has dropped the netdev's frames, or is about to, and the
 * netdev may be freed after it. The stack is not relied on to keep a
 * transmit from overlapping the stop function: older kernels skip that wait
 * for a netdev they close in order to unregister it. Under the queue's lock,
 * which the stop function's walk takes, the frame is either on the queue for
 * the walk or sees the netdev closing.
 */
static netdev_tx_t rtw_mon_pend_add(_adapter *padapter, struct sk_buff *skb, struct net_device *ndev)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct sk_buff_head *q = &pxmitpriv->mon_pend;
	unsigned long flags;
	bool wait, over = false;

	spin_lock_irqsave(&q->lock, flags);
	wait = rtw_mgnt_agg_pend_wait(netif_running(ndev));
	if (wait)
		over = rtw_mgnt_agg_pend_over(skb_queue_len(q), RTW_MON_PEND_MAX, pxmitpriv->mon_pend_bytes,
					      skb->truesize, RTW_MON_PEND_MAX_BYTES);
	if (wait && !over) {
		*rtw_mon_pend_charge(skb) = skb->truesize;
		WRITE_ONCE(pxmitpriv->mon_pend_bytes, pxmitpriv->mon_pend_bytes + skb->truesize);
		__skb_queue_tail(q, skb);
		WRITE_ONCE(pxmitpriv->mon_pend_active, 1);
	}
	spin_unlock_irqrestore(&q->lock, flags);

	if (!wait) {
		rtw_mon_xmit_drop(padapter, skb, ndev);
		return NETDEV_TX_OK;
	}

	if (!over) {
		/* room may have come back before the frame could be seen waiting */
		smp_mb();
		rtw_mon_pend_kick(pxmitpriv);
		return NETDEV_TX_OK;
	}

	if (ndev != padapter->pnetdev) {
		rtw_mon_xmit_drop(padapter, skb, ndev);
		return NET_XMIT_DROP;
	}

	/* the test after the barrier covers the frames that left before the queue was seen stopped */
	pxmitpriv->mon_txq_stopped = 1;
	rtw_netif_stop_queue(ndev);
	smp_mb();
	if (rtw_mon_pend_low(pxmitpriv)) {
		pxmitpriv->mon_txq_stopped = 0;
		rtw_netif_wake_queue(ndev);
	}
	/* the stack keeps the skb and calls us again: undo the count */
	rtw_mstat_update(MSTAT_TYPE_SKB, MSTAT_FREE, skb->truesize);
	return NETDEV_TX_BUSY;
}

/*
 * Transmit entry of a monitor interface (ndo_start_xmit semantics): the skb
 * is consumed and NETDEV_TX_OK returned, whether the frame was sent, dropped
 * or kept to be sent when there is room; NETDEV_TX_BUSY leaves the skb to
 * the stack with the queue stopped (the primary netdev only), NET_XMIT_DROP
 * tells the sender of a frame dropped for want of room (the monitor vif only).
 *
 * A frame is placed from here only when none waits and the tasklet holds
 * none (mon_pend_active), so it cannot get ahead of one that was taken
 * before it, and only below the bound of the backlog. The flag is set under
 * the queue's lock by the entry that makes a frame wait and stays set until
 * the tasklet has placed the last one it took off, so the next frame of the
 * same sender sees it.
 */
netdev_tx_t rtw_monitor_xmit_entry(struct sk_buff *skb, struct net_device *ndev)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

	rtw_mstat_update(MSTAT_TYPE_SKB, MSTAT_ALLOC_SUCCESS, skb->truesize);

	if (!rtw_mgnt_agg_pend(READ_ONCE(pxmitpriv->mon_pend_active), rtw_mon_txq_full(pxmitpriv)) &&
	    rtw_monitor_xmit_one(skb, ndev) == RTW_MON_XMIT_DONE)
		return NETDEV_TX_OK;

	return rtw_mon_pend_add(padapter, skb, ndev);
}

/*
 * From the xmit tasklet: place the injected frames that wait, oldest first,
 * while the backlog has room, at most RTW_MON_PEND_BUDGET in one run. With
 * transmission off they are dropped instead: a frame that waited for a
 * device that stopped would keep its sender blocked. One byte read when none
 * waits, which is all a station's tasklet run pays.
 */
void rtw_mon_pend_drain(_adapter *padapter)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct sk_buff_head *q = &pxmitpriv->mon_pend;
	unsigned int budget = RTW_MON_PEND_BUDGET;
	struct net_device *ndev;
	struct sk_buff *skb;
	unsigned long flags;
	bool can_tx;

	if (!READ_ONCE(pxmitpriv->mon_pend_active))
		return;

	/*
	 * A frame is off the queue while it is placed, and goes back to it
	 * when the pool has emptied meanwhile. Its netdev cannot go away in
	 * between: the stop function of a netdev waits for this run before it
	 * walks the queue (rtw_mon_pend_purge()).
	 *
	 * Each frame placed gives its xmit frame back at once, and each of
	 * those frees would start the tasklet again for the frames that still
	 * wait: one more run for every run, through the data queues, to find
	 * what this loop has just seen. While mon_draining is set no free and
	 * no arrival starts the tasklet (rtw_mon_pend_kick()).
	 */
	WRITE_ONCE(pxmitpriv->mon_draining, 1);
	for (;;) {
		can_tx = !RTW_CANNOT_TX(padapter) && padapter->bup && rtw_is_hw_init_completed(padapter);
		if (can_tx && !skb_queue_empty(q)) {
			if (rtw_mon_txq_full(pxmitpriv))
				break;
			if (!budget--) {
				tasklet_hi_schedule(&pxmitpriv->xmit_tasklet);
				break;
			}
		}

		spin_lock_irqsave(&q->lock, flags);
		skb = __skb_dequeue(q);
		if (skb)
			WRITE_ONCE(pxmitpriv->mon_pend_bytes,
				   pxmitpriv->mon_pend_bytes - *rtw_mon_pend_charge(skb));
		else
			WRITE_ONCE(pxmitpriv->mon_pend_active, 0);
		spin_unlock_irqrestore(&q->lock, flags);
		if (!skb)
			break;

		ndev = skb->dev;
		/* transmission is off, or the primary interface left monitor mode while the frame waited */
		if (!can_tx ||
		    (ndev == padapter->pnetdev && !check_fwstate(&padapter->mlmepriv, WIFI_MONITOR_STATE))) {
			rtw_mon_xmit_drop(padapter, skb, ndev);
			continue;
		}
		if (rtw_monitor_xmit_one(skb, ndev) == RTW_MON_XMIT_NOBUF) {
			/* the pool emptied under the test above: the frame stays the oldest */
			spin_lock_irqsave(&q->lock, flags);
			WRITE_ONCE(pxmitpriv->mon_pend_bytes,
				   pxmitpriv->mon_pend_bytes + *rtw_mon_pend_charge(skb));
			__skb_queue_head(q, skb);
			spin_unlock_irqrestore(&q->lock, flags);
			break;
		}
	}

	/*
	 * The last look: for the buffers that came back and the frames that
	 * arrived while the flag kept them from starting the tasklet. They
	 * read the flag behind a barrier of their own, so each of them either
	 * saw it clear or is seen here.
	 */
	WRITE_ONCE(pxmitpriv->mon_draining, 0);
	smp_mb();
	rtw_mon_pend_kick(pxmitpriv);

	rtw_mon_txq_wake(pxmitpriv);
}

/*
 * Drop the injected frames that wait: those of @ndev, or all of them with
 * NULL. For every stop after which they would not be sent: the netdev
 * closes, the bus side stops, the xmit_priv is freed.
 *
 * The xmit tasklet takes a frame off the queue to place it and puts it back
 * when the pool has emptied meanwhile (rtw_mon_pend_drain()). A walk during
 * that would not see the frame: it would be back on the queue behind the
 * stop, and for a monitor vif that is being deleted it would point to a
 * netdev that is freed. So the tasklet is kept out of the walk: a run that
 * is under way is waited for, one that is due starts afterwards. With no
 * frame in its hands, an empty queue means that none waits.
 *
 * Sleeps while it waits for the tasklet: process context, no spinlock held,
 * never from the tasklet itself. A tasklet that was killed, or never set up
 * in an adapter that was allocated zeroed, is not waited for.
 */
void rtw_mon_pend_purge(_adapter *padapter, struct net_device *ndev)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct sk_buff_head *q = &pxmitpriv->mon_pend;
	struct sk_buff_head drop;
	struct sk_buff *skb, *tmp;
	unsigned long flags;

	might_sleep();
	__skb_queue_head_init(&drop);
	tasklet_disable(&pxmitpriv->xmit_tasklet);
	spin_lock_irqsave(&q->lock, flags);
	skb_queue_walk_safe(q, skb, tmp) {
		if (ndev && skb->dev != ndev)
			continue;
		WRITE_ONCE(pxmitpriv->mon_pend_bytes, pxmitpriv->mon_pend_bytes - *rtw_mon_pend_charge(skb));
		__skb_unlink(skb, q);
		__skb_queue_tail(&drop, skb);
	}
	if (skb_queue_empty(q))
		WRITE_ONCE(pxmitpriv->mon_pend_active, 0);
	spin_unlock_irqrestore(&q->lock, flags);
	tasklet_enable(&pxmitpriv->xmit_tasklet);

	while ((skb = __skb_dequeue(&drop)) != NULL)
		rtw_mon_xmit_drop(padapter, skb, skb->dev);

	/* a netdev queue that stopped at their bound has nothing left to wait for */
	rtw_mon_txq_wake(pxmitpriv);
}
#endif

/*
 *
 * Return _TRUE when frame has been put to queue, otherwise return _FALSE.
 */
static u8 xmit_enqueue(struct _ADAPTER *a, struct xmit_frame *frame)
{
	struct sta_info *sta = NULL;
	struct pkt_attrib *attrib = NULL;
	_irqL irqL;
	_list *head;
	u8 ret = _TRUE;


	attrib = &frame->attrib;
	sta = attrib->psta;
	if (!sta)
		return _FALSE;

	_enter_critical_bh(&sta->tx_queue.lock, &irqL);

	head = get_list_head(&sta->tx_queue);

	/* a retired entry holds no frame back (rtw_sta_drain_tx_queue()): as a queue that is off and empty */
	if (sta->tx_queue_retired || ((rtw_is_list_empty(head) == _TRUE) && (!sta->tx_q_enable))) {
		ret = _FALSE;
		goto exit;
	}

	rtw_list_insert_tail(&frame->list, head);
	RTW_INFO(FUNC_ADPT_FMT ": en-queue tx pkt for macid=%d\n",
		 FUNC_ADPT_ARG(a), sta->cmn.mac_id);

exit:
	_exit_critical_bh(&sta->tx_queue.lock, &irqL);

	return ret;
}

static void xmit_dequeue(struct sta_info *sta)
{
	struct _ADAPTER *a;
	_irqL irqL;
	_list *head, *list;
	struct xmit_frame *frame;


	a = sta->padapter;

	_enter_critical_bh(&sta->tx_queue.lock, &irqL);

	head = get_list_head(&sta->tx_queue);

	do {
		if (rtw_is_list_empty(head) == _TRUE)
			break;

		list = get_next(head);
		rtw_list_delete(list);
		frame = LIST_CONTAINOR(list, struct xmit_frame, list);
		RTW_INFO(FUNC_ADPT_FMT ": de-queue tx frame of macid=%d\n",
			 FUNC_ADPT_ARG(a), sta->cmn.mac_id);

		rtw_hal_xmit(a, frame);
	} while (1);

	_exit_critical_bh(&sta->tx_queue.lock, &irqL);
}

void rtw_xmit_dequeue_callback(_workitem *work)
{
	struct sta_info *sta;


	sta = container_of(work, struct sta_info, tx_q_work);
	xmit_dequeue(sta);
}

void rtw_xmit_queue_set(struct sta_info *sta)
{
	_irqL irqL;

	_enter_critical_bh(&sta->tx_queue.lock, &irqL);

	/* a retired entry's queue stays as its retire left it (rtw_sta_drain_tx_queue()) */
	if (sta->tx_queue_retired)
		goto exit;

	if (sta->tx_q_enable) {
		RTW_WARN(FUNC_ADPT_FMT ": duplicated set!\n",
			 FUNC_ADPT_ARG(sta->padapter));
		goto exit;
	}
	sta->tx_q_enable = 1;
	RTW_INFO(FUNC_ADPT_FMT ": enable queue TX for macid=%d\n",
		 FUNC_ADPT_ARG(sta->padapter), sta->cmn.mac_id);

exit:
	_exit_critical_bh(&sta->tx_queue.lock, &irqL);
}

void rtw_xmit_queue_clear(struct sta_info *sta)
{
	_irqL irqL;

	_enter_critical_bh(&sta->tx_queue.lock, &irqL);

	/* a retired entry's queue work is not scheduled again (rtw_sta_drain_tx_queue()) */
	if (sta->tx_queue_retired)
		goto exit;

	if (!sta->tx_q_enable) {
		RTW_WARN(FUNC_ADPT_FMT ": tx queue for macid=%d "
			 "not be enabled!\n",
			 FUNC_ADPT_ARG(sta->padapter), sta->cmn.mac_id);
		goto exit;
	}

	sta->tx_q_enable = 0;
	RTW_INFO(FUNC_ADPT_FMT ": disable queue TX for macid=%d\n",
		 FUNC_ADPT_ARG(sta->padapter), sta->cmn.mac_id);

	_set_workitem(&sta->tx_q_work);

exit:
	_exit_critical_bh(&sta->tx_queue.lock, &irqL);
}

/*
 * The main transmit(tx) entry post handle
 *
 * Return
 *	1	enqueue
 *	0	success, hardware will handle this xmit frame(packet)
 *	<0	fail
 */
s32 rtw_xmit_posthandle(_adapter *padapter, struct xmit_frame *pxmitframe, _pkt *pkt)
{
#ifdef CONFIG_AP_MODE
	_irqL irqL0;
#endif
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	s32 res;

	res = update_attrib(padapter, pkt, &pxmitframe->attrib);

#ifdef CONFIG_MCC_MODE
	/* record data kernel TX to driver to check MCC concurrent TX */
	rtw_hal_mcc_calc_tx_bytes_from_kernel(padapter, pxmitframe->attrib.pktlen);
#endif /* CONFIG_MCC_MODE */

#ifdef CONFIG_WAPI_SUPPORT
	if (pxmitframe->attrib.ether_type != 0x88B4) {
		if (rtw_wapi_drop_for_key_absent(padapter, pxmitframe->attrib.ra)) {
			WAPI_TRACE(WAPI_RX, "drop for key absend when tx\n");
			res = _FAIL;
		}
	}
#endif
	if (res == _FAIL) {
		/*RTW_INFO("%s-"ADPT_FMT" update attrib fail\n", __func__, ADPT_ARG(padapter));*/
#ifdef DBG_TX_DROP_FRAME
		RTW_INFO("DBG_TX_DROP_FRAME %s update attrib fail\n", __FUNCTION__);
#endif
		rtw_free_xmitframe(pxmitpriv, pxmitframe);
		return -1;
	}
	pxmitframe->pkt = pkt;

	rtw_led_tx_control(padapter, pxmitframe->attrib.dst);

	do_queue_select(padapter, &pxmitframe->attrib);

#ifdef CONFIG_AP_MODE
	_enter_critical_bh(&pxmitpriv->lock, &irqL0);
	if (xmitframe_enqueue_for_sleeping_sta(padapter, pxmitframe) == _TRUE) {
		_exit_critical_bh(&pxmitpriv->lock, &irqL0);
		DBG_COUNTER(padapter->tx_logs.core_tx_ap_enqueue);
		return 1;
	}
	_exit_critical_bh(&pxmitpriv->lock, &irqL0);
#endif

	if (xmit_enqueue(padapter, pxmitframe) == _TRUE)
		return 1;

	/* pre_xmitframe */
	if (rtw_hal_xmit(padapter, pxmitframe) == _FALSE)
		return 1;

	return 0;
}

/*
 * The main transmit(tx) entry
 *
 * Return
 *	1	enqueue
 *	0	success, hardware will handle this xmit frame(packet)
 *	<0	fail
 */
s32 rtw_xmit(_adapter *padapter, _pkt **ppkt)
{
	static systime start = 0;
	static u32 drop_cnt = 0;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct xmit_frame *pxmitframe = NULL;
	s32 res;

	DBG_COUNTER(padapter->tx_logs.core_tx);

	if (IS_CH_WAITING(adapter_to_rfctl(padapter)))
		return -1;

	if (rtw_linked_check(padapter) == _FALSE)
		return -1;

	if (start == 0)
		start = rtw_get_current_time();

	pxmitframe = rtw_alloc_xmitframe(pxmitpriv);

	if (rtw_get_passing_time_ms(start) > 2000) {
		if (drop_cnt)
			RTW_INFO("DBG_TX_DROP_FRAME %s no more pxmitframe, drop_cnt:%u\n", __FUNCTION__, drop_cnt);
		start = rtw_get_current_time();
		drop_cnt = 0;
	}

	if (pxmitframe == NULL) {
		drop_cnt++;
		/*RTW_INFO("%s-"ADPT_FMT" no more xmitframe\n", __func__, ADPT_ARG(padapter));*/
		DBG_COUNTER(padapter->tx_logs.core_tx_err_pxmitframe);
		return -1;
	}

#ifdef CONFIG_BR_EXT
	if (check_fwstate(&padapter->mlmepriv, WIFI_STATION_STATE | WIFI_ADHOC_STATE) == _TRUE) {
		void *br_port = NULL;

		#if (LINUX_VERSION_CODE <= KERNEL_VERSION(2, 6, 35))
		br_port = padapter->pnetdev->br_port;
		#else
		rcu_read_lock();
		br_port = rcu_dereference(padapter->pnetdev->rx_handler_data);
		rcu_read_unlock();
		#endif

		if (br_port) {
			res = rtw_br_client_tx(padapter, ppkt);
			if (res == -1) {
				rtw_free_xmitframe(pxmitpriv, pxmitframe);
				DBG_COUNTER(padapter->tx_logs.core_tx_err_brtx);
				return -1;
			}
		}
	}
#endif /* CONFIG_BR_EXT */

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(padapter)) {
		_list b2u_list;

		res = rtw_mesh_addr_resolve(padapter, pxmitframe, *ppkt, &b2u_list);
		if (res == RTW_RA_RESOLVING)
			return 1;
		if (res == _FAIL)
			return -1;

		#if CONFIG_RTW_MESH_DATA_BMC_TO_UC
		if (!rtw_is_list_empty(&b2u_list)) {
			_list *list = get_next(&b2u_list);
			struct xmit_frame *b2uframe;

			while ((rtw_end_of_queue_search(&b2u_list, list)) == _FALSE) {
				b2uframe = LIST_CONTAINOR(list, struct xmit_frame, list);
				list = get_next(list);
				rtw_list_delete(&b2uframe->list);

				b2uframe->pkt = rtw_os_pkt_copy(*ppkt);
				if (!b2uframe->pkt) {
					if (res == RTW_BMC_NO_NEED)
						res = _SUCCESS;
					rtw_free_xmitframe(pxmitpriv, b2uframe);
					continue;
				}

				rtw_xmit_posthandle(padapter, b2uframe, b2uframe->pkt);
			}
		}
		#endif /* CONFIG_RTW_MESH_DATA_BMC_TO_UC */

		if (res == RTW_BMC_NO_NEED) {
			rtw_free_xmitframe(&padapter->xmitpriv, pxmitframe);
			return 0;
		}
	}
#endif /* CONFIG_RTW_MESH */

	pxmitframe->pkt = NULL; /* let rtw_xmit_posthandle not to free pkt inside */
	res = rtw_xmit_posthandle(padapter, pxmitframe, *ppkt);

	return res;
}

#ifdef CONFIG_TDLS
sint xmitframe_enqueue_for_tdls_sleeping_sta(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	sint ret = _FALSE;

	_irqL irqL;
	struct sta_info *ptdls_sta = NULL;
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct pkt_attrib *pattrib = &pxmitframe->attrib;
	struct mlme_ext_priv	*pmlmeext = &(padapter->mlmeextpriv);
	int i;

	ptdls_sta = rtw_get_stainfo(pstapriv, pattrib->dst);
	if (ptdls_sta == NULL)
		return ret;
	else if (ptdls_sta->tdls_sta_state & TDLS_LINKED_STATE) {

		if (pattrib->triggered == 1) {
			ret = _TRUE;
			return ret;
		}

		_enter_critical_bh(&ptdls_sta->sleep_q.lock, &irqL);

		if (ptdls_sta->state & WIFI_SLEEP_STATE) {
			rtw_list_delete(&pxmitframe->list);

			/* _enter_critical_bh(&psta->sleep_q.lock, &irqL);	 */

			rtw_list_insert_tail(&pxmitframe->list, get_list_head(&ptdls_sta->sleep_q));

			ptdls_sta->sleepq_len++;
			ptdls_sta->sleepq_ac_len++;

			/* indicate 4-AC queue bit in TDLS peer traffic indication */
			switch (pattrib->priority) {
			case 1:
			case 2:
				ptdls_sta->uapsd_bk |= BIT(1);
				break;
			case 4:
			case 5:
				ptdls_sta->uapsd_vi |= BIT(1);
				break;
			case 6:
			case 7:
				ptdls_sta->uapsd_vo |= BIT(1);
				break;
			case 0:
			case 3:
			default:
				ptdls_sta->uapsd_be |= BIT(1);
				break;
			}

			/* Transmit TDLS PTI via AP */
			if (ptdls_sta->sleepq_len == 1)
				rtw_tdls_cmd(padapter, ptdls_sta->cmn.mac_addr, TDLS_ISSUE_PTI);

			ret = _TRUE;
		}

		_exit_critical_bh(&ptdls_sta->sleep_q.lock, &irqL);
	}

	return ret;

}
#endif /* CONFIG_TDLS */

#define RTW_HIQ_FILTER_ALLOW_ALL 0
#define RTW_HIQ_FILTER_ALLOW_SPECIAL 1
#define RTW_HIQ_FILTER_DENY_ALL 2

inline bool xmitframe_hiq_filter(struct xmit_frame *xmitframe)
{
	bool allow = _FALSE;
	_adapter *adapter = xmitframe->padapter;
	struct registry_priv *registry = &adapter->registrypriv;

	if (adapter->registrypriv.wifi_spec == 1)
		allow = _TRUE;
	else if (registry->hiq_filter == RTW_HIQ_FILTER_ALLOW_SPECIAL) {

		struct pkt_attrib *attrib = &xmitframe->attrib;

		if (attrib->ether_type == 0x0806
		    || attrib->ether_type == 0x888e
#ifdef CONFIG_WAPI_SUPPORT
		    || attrib->ether_type == 0x88B4
#endif
		    || attrib->dhcp_pkt
		   ) {
			if (0)
				RTW_INFO(FUNC_ADPT_FMT" ether_type:0x%04x%s\n", FUNC_ADPT_ARG(xmitframe->padapter)
					, attrib->ether_type, attrib->dhcp_pkt ? " DHCP" : "");
			allow = _TRUE;
		}
	} else if (registry->hiq_filter == RTW_HIQ_FILTER_ALLOW_ALL)
		allow = _TRUE;
	else if (registry->hiq_filter == RTW_HIQ_FILTER_DENY_ALL)
		allow = _FALSE;
	else
		/* a value the module parameter rtw_hiq_filter does not define: denied, and said once, not per frame */
		rtw_warn_on_once(1);

	return allow;
}

#if defined(CONFIG_AP_MODE) || defined(CONFIG_TDLS)

/*
 * What an AP parks for stations in power save comes out of the one pool of
 * transmit frames that every station shares (NR_XMITFRAME), and a station is
 * taken to be asleep on a bit of a frame header that nothing authenticates.
 * Parked frames used to have no bound: frames for one station that stayed
 * asleep took the whole pool, and the AP sent nothing to anybody. Two bounds
 * now:
 *
 * - One station's sleep queue holds RTW_SLEEPQ_STA_MAX frames, half the pool.
 *   At the bound the oldest parked frame goes back to the pool and the new
 *   one is parked.
 * - The sleep queues of all stations together hold RTW_SLEEPQ_ALL_MAX frames:
 *   RTW_SLEEPQ_RESERVE frames, a quarter of the pool, are left to the
 *   stations that are awake whatever is parked. At that point a station's
 *   new frame takes the place of its own oldest one, or is dropped when the
 *   station has none parked.
 *
 * A station that stays asleep while more than its bound of traffic arrives
 * for it loses the oldest of it: where the AP used to stop, a delay for that
 * station, it now drops. The frames for group addresses, on the queue of the
 * broadcast entry, are not counted and not bounded here: every one of them
 * asks for the queue's release.
 *
 * No queue, list, timer or work is added. The bounds are kept where a frame
 * is parked, under pxmitpriv->lock and the queue's lock: the two locks
 * rtw_free_stainfo() empties a sleep queue under, and pxmitpriv->lock is the
 * one every site that parks or releases a frame holds.
 */
#define RTW_SLEEPQ_RESERVE	(NR_XMITFRAME / 4)
#define RTW_SLEEPQ_STA_MAX	(NR_XMITFRAME / 2)
#define RTW_SLEEPQ_ALL_MAX	(NR_XMITFRAME - RTW_SLEEPQ_RESERVE)

/* Is the access category of a frame of this priority trigger-enabled for the station: what sleepq_ac_len counts. */
static u8 rtw_sleepq_wmmps_ac(struct sta_info *psta, u8 priority)
{
	switch (priority) {
	case 1:
	case 2:
		return psta->uapsd_bk & BIT(0);
	case 4:
	case 5:
		return psta->uapsd_vi & BIT(0);
	case 6:
	case 7:
		return psta->uapsd_vo & BIT(0);
	case 0:
	case 3:
	default:
		return psta->uapsd_be & BIT(0);
	}
}

/*
 * _TRUE when the sleep queues of all stations hold what they may. Parked
 * frames are counted, not free ones: the pool also runs low on traffic to
 * stations that are awake, and that is no reason to drop the frames of one in
 * power save. They are counted over the adapter's station entries (a fixed
 * array; an entry that is not in use holds none, rtw_free_stainfo() sees to
 * it), and only when fewer frames than the reserve are free: a parked frame is
 * not a free one, so with the reserve free the queues cannot be full. The
 * sites that park and release frames step sleepq_len under pxmitpriv->lock,
 * which the caller holds; the PS-Poll handling in rtw_recv.c also sets to
 * zero a count it finds above zero over an empty queue, without that lock.
 */
static bool rtw_sleepq_all_full(_adapter *padapter)
{
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	u32 parked = 0;
	int i;

	if (pxmitpriv->free_xmitframe_cnt >= RTW_SLEEPQ_RESERVE)
		return _FALSE;

	for (i = 0; i < NUM_STA; i++) {
		struct sta_info *psta = rtw_get_stainfo_by_offset(pstapriv, i);

		if (psta != pstapriv->bcmc_entry)
			parked += psta->sleepq_len;
	}

	return parked >= RTW_SLEEPQ_ALL_MAX;
}

/*
 * Gives the oldest frame of a station's sleep queue back to the pool, with
 * its packet. A parked frame holds no transmit buffer yet (the bus code
 * attaches one when it sends). _FALSE when the queue holds no frame.
 */
static bool rtw_sleepq_drop_oldest(_adapter *padapter, struct sta_info *psta)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	_list *phead = get_list_head(&psta->sleep_q);
	_list *plist = get_next(phead);
	struct xmit_frame *poldest;

	if (rtw_end_of_queue_search(phead, plist) == _TRUE)
		return _FALSE;

	poldest = LIST_CONTAINOR(plist, struct xmit_frame, list);
	rtw_list_delete(&poldest->list);
	psta->sleepq_len--;
	/*
	 * The category is taken by the station's flags as they are now, and
	 * they can have changed since the frame was counted: the count is
	 * stepped back only while it is above zero.
	 */
	if (rtw_sleepq_wmmps_ac(psta, poldest->attrib.priority) && psta->sleepq_ac_len > 0)
		psta->sleepq_ac_len--;
	rtw_free_xmitframe(pxmitpriv, poldest);
	pxmitpriv->tx_drop++;

	return _TRUE;
}

/*
 * Room for one more frame on the sleep queue of a station that is asleep:
 * there is room, or the station's oldest parked frame makes it. _FALSE when
 * the frame cannot be parked (the queues of all stations are full and this
 * one holds nothing to give back).
 */
static bool rtw_sleepq_make_room(_adapter *padapter, struct sta_info *psta)
{
	if (psta->sleepq_len < RTW_SLEEPQ_STA_MAX && !rtw_sleepq_all_full(padapter))
		return _TRUE;

	return rtw_sleepq_drop_oldest(padapter, psta);
}

sint xmitframe_enqueue_for_sleeping_sta(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	_irqL irqL;
	sint ret = _FALSE;
	struct sta_info *psta = NULL;
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct pkt_attrib *pattrib = &pxmitframe->attrib;
	sint bmcst = IS_MCAST(pattrib->ra);
	bool update_tim = _FALSE;
#ifdef CONFIG_TDLS

	if (padapter->tdlsinfo.link_established == _TRUE)
		ret = xmitframe_enqueue_for_tdls_sleeping_sta(padapter, pxmitframe);
#endif /* CONFIG_TDLS */

	if (!MLME_IS_AP(padapter) && !MLME_IS_MESH(padapter)) {
		DBG_COUNTER(padapter->tx_logs.core_tx_ap_enqueue_warn_fwstate);
		return ret;
	}
	/*
		if(pattrib->psta)
		{
			psta = pattrib->psta;
		}
		else
		{
			RTW_INFO("%s, call rtw_get_stainfo()\n", __func__);
			psta=rtw_get_stainfo(pstapriv, pattrib->ra);
		}
	*/
	psta = rtw_get_stainfo(&padapter->stapriv, pattrib->ra);
	if (pattrib->psta != psta) {
		DBG_COUNTER(padapter->tx_logs.core_tx_ap_enqueue_warn_sta);
		RTW_INFO("%s, pattrib->psta(%p) != psta(%p)\n", __func__, pattrib->psta, psta);
		return _FALSE;
	}

	if (psta == NULL) {
		DBG_COUNTER(padapter->tx_logs.core_tx_ap_enqueue_warn_nosta);
		RTW_INFO("%s, psta==NUL\n", __func__);
		return _FALSE;
	}

	if (!(psta->state & _FW_LINKED)) {
		DBG_COUNTER(padapter->tx_logs.core_tx_ap_enqueue_warn_link);
		RTW_INFO("%s, psta->state(0x%x) != _FW_LINKED\n", __func__, psta->state);
		return _FALSE;
	}

	/* a retired entry takes no frame on its sleep queue (rtw_sta_drain_xmit(), under the transmit lock) */
	if (psta->xmit_retired)
		return _FALSE;

	if (pattrib->triggered == 1) {
		DBG_COUNTER(padapter->tx_logs.core_tx_ap_enqueue_warn_trigger);
		/* RTW_INFO("directly xmit pspoll_triggered packet\n"); */

		/* pattrib->triggered=0; */
		if (bmcst && xmitframe_hiq_filter(pxmitframe) == _TRUE)
			pattrib->qsel = QSLT_HIGH;/* HIQ */

		return ret;
	}


	if (bmcst) {
		_enter_critical_bh(&psta->sleep_q.lock, &irqL);

		if (rtw_tim_map_anyone_be_set(padapter, pstapriv->sta_dz_bitmap)) { /* if anyone sta is in ps mode */
			/* pattrib->qsel = QSLT_HIGH; */ /* HIQ */

			rtw_list_delete(&pxmitframe->list);

			/*_enter_critical_bh(&psta->sleep_q.lock, &irqL);*/

			rtw_list_insert_tail(&pxmitframe->list, get_list_head(&psta->sleep_q));

			psta->sleepq_len++;

			if (!(rtw_tim_map_is_set(padapter, pstapriv->tim_bitmap, 0)))
				update_tim = _TRUE;

			rtw_tim_map_set(padapter, pstapriv->tim_bitmap, 0);
			rtw_tim_map_set(padapter, pstapriv->sta_dz_bitmap, 0);

			/* RTW_INFO("enqueue, sq_len=%d\n", psta->sleepq_len); */
			/* RTW_INFO_DUMP("enqueue, tim=", pstapriv->tim_bitmap, pstapriv->aid_bmp_len); */
			if (update_tim == _TRUE) {
				if (is_broadcast_mac_addr(pattrib->ra))
					_update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0, "buffer BC");
				else
					_update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0, "buffer MC");
			} else
				chk_bmc_sleepq_cmd(padapter);

			/*_exit_critical_bh(&psta->sleep_q.lock, &irqL);*/

			ret = _TRUE;

			DBG_COUNTER(padapter->tx_logs.core_tx_ap_enqueue_mcast);
		}

		_exit_critical_bh(&psta->sleep_q.lock, &irqL);

		return ret;

	}


	_enter_critical_bh(&psta->sleep_q.lock, &irqL);

	if (psta->state & WIFI_SLEEP_STATE) {
		u8 wmmps_ac = 0;

		if (rtw_tim_map_is_set(padapter, pstapriv->sta_dz_bitmap, psta->cmn.aid)) {
			/*
			 * The bounds of the sleep queues (RTW_SLEEPQ_STA_MAX
			 * above). A frame that cannot be parked is dropped
			 * here, and taken as far as the caller goes: the
			 * station is asleep, it is not sent.
			 */
			if (!rtw_sleepq_make_room(padapter, psta)) {
				rtw_free_xmitframe(&padapter->xmitpriv, pxmitframe);
				padapter->xmitpriv.tx_drop++;
				ret = _TRUE;
				goto exit;
			}

			rtw_list_delete(&pxmitframe->list);

			/* _enter_critical_bh(&psta->sleep_q.lock, &irqL);	 */

			rtw_list_insert_tail(&pxmitframe->list, get_list_head(&psta->sleep_q));

			psta->sleepq_len++;

			wmmps_ac = rtw_sleepq_wmmps_ac(psta, pattrib->priority);

			if (wmmps_ac)
				psta->sleepq_ac_len++;

			if (((psta->has_legacy_ac) && (!wmmps_ac)) || ((!psta->has_legacy_ac) && (wmmps_ac))) {
				if (!(rtw_tim_map_is_set(padapter, pstapriv->tim_bitmap, psta->cmn.aid)))
					update_tim = _TRUE;

				rtw_tim_map_set(padapter, pstapriv->tim_bitmap, psta->cmn.aid);

				/* RTW_INFO("enqueue, sq_len=%d\n", psta->sleepq_len); */
				/* RTW_INFO_DUMP("enqueue, tim=", pstapriv->tim_bitmap, pstapriv->aid_bmp_len); */

				if (update_tim == _TRUE) {
					/* RTW_INFO("sleepq_len==1, update BCNTIM\n"); */
					/* upate BCN for TIM IE */
					_update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0, "buffer UC");
				}
			}

			/* _exit_critical_bh(&psta->sleep_q.lock, &irqL);			 */

			/* if(psta->sleepq_len > (NR_XMITFRAME>>3)) */
			/* { */
			/*	wakeup_sta_to_xmit(padapter, psta); */
			/* }	 */

			ret = _TRUE;

			DBG_COUNTER(padapter->tx_logs.core_tx_ap_enqueue_ucast);
		}

	}

exit:
	_exit_critical_bh(&psta->sleep_q.lock, &irqL);

	return ret;

}

static void dequeue_xmitframes_to_sleeping_queue(_adapter *padapter, struct sta_info *psta, _queue *pframequeue)
{
	sint ret;
	_list	*plist, *phead;
	u8	ac_index;
	u8	priority;
	struct tx_servq	*ptxservq;
	struct pkt_attrib	*pattrib;
	struct xmit_frame	*pxmitframe;
	struct hw_xmit *phwxmits =  padapter->xmitpriv.hwxmits;

	phead = get_list_head(pframequeue);
	plist = get_next(phead);

	while (rtw_end_of_queue_search(phead, plist) == _FALSE) {
		pxmitframe = LIST_CONTAINOR(plist, struct xmit_frame, list);

		plist = get_next(plist);

		pattrib = &pxmitframe->attrib;

		pattrib->triggered = 0;

		/*
		 * Read ahead of the call: a frame that finds no room on the
		 * sleep queue goes back to the pool in there, and can be
		 * another sender's by the time the call returns.
		 */
		priority = pattrib->priority;

		ret = xmitframe_enqueue_for_sleeping_sta(padapter, pxmitframe);

		if (_TRUE == ret) {
			ptxservq = rtw_get_sta_pending(padapter, psta, priority, (u8 *)(&ac_index));

			ptxservq->qcnt--;
			phwxmits[ac_index].accnt--;
		} else {
			/* RTW_INFO("xmitframe_enqueue_for_sleeping_sta return _FALSE\n"); */
		}

	}

}

void stop_sta_xmit(_adapter *padapter, struct sta_info *psta)
{
	_irqL irqL0;
	struct sta_info *psta_bmc;
	struct sta_xmit_priv *pstaxmitpriv;
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

	pstaxmitpriv = &psta->sta_xmitpriv;

	/* for BC/MC Frames */
	psta_bmc = rtw_get_bcmc_stainfo(padapter);


	_enter_critical_bh(&pxmitpriv->lock, &irqL0);

	psta->state |= WIFI_SLEEP_STATE;

#ifdef CONFIG_TDLS
	if (!(psta->tdls_sta_state & TDLS_LINKED_STATE))
#endif /* CONFIG_TDLS */
		rtw_tim_map_set(padapter, pstapriv->sta_dz_bitmap, psta->cmn.aid);

	dequeue_xmitframes_to_sleeping_queue(padapter, psta, &pstaxmitpriv->vo_q.sta_pending);
	rtw_list_delete(&(pstaxmitpriv->vo_q.tx_pending));
	dequeue_xmitframes_to_sleeping_queue(padapter, psta, &pstaxmitpriv->vi_q.sta_pending);
	rtw_list_delete(&(pstaxmitpriv->vi_q.tx_pending));
	dequeue_xmitframes_to_sleeping_queue(padapter, psta, &pstaxmitpriv->be_q.sta_pending);
	rtw_list_delete(&(pstaxmitpriv->be_q.tx_pending));
	dequeue_xmitframes_to_sleeping_queue(padapter, psta, &pstaxmitpriv->bk_q.sta_pending);
	rtw_list_delete(&(pstaxmitpriv->bk_q.tx_pending));

#ifdef CONFIG_TDLS
	if (!(psta->tdls_sta_state & TDLS_LINKED_STATE) && (psta_bmc != NULL)) {
#endif /* CONFIG_TDLS */

		/* for BC/MC Frames */
		pstaxmitpriv = &psta_bmc->sta_xmitpriv;
		dequeue_xmitframes_to_sleeping_queue(padapter, psta_bmc, &pstaxmitpriv->vo_q.sta_pending);
		rtw_list_delete(&(pstaxmitpriv->vo_q.tx_pending));
		dequeue_xmitframes_to_sleeping_queue(padapter, psta_bmc, &pstaxmitpriv->vi_q.sta_pending);
		rtw_list_delete(&(pstaxmitpriv->vi_q.tx_pending));
		dequeue_xmitframes_to_sleeping_queue(padapter, psta_bmc, &pstaxmitpriv->be_q.sta_pending);
		rtw_list_delete(&(pstaxmitpriv->be_q.tx_pending));
		dequeue_xmitframes_to_sleeping_queue(padapter, psta_bmc, &pstaxmitpriv->bk_q.sta_pending);
		rtw_list_delete(&(pstaxmitpriv->bk_q.tx_pending));

#ifdef CONFIG_TDLS
	}
#endif /* CONFIG_TDLS	 */
	_exit_critical_bh(&pxmitpriv->lock, &irqL0);


}

void wakeup_sta_to_xmit(_adapter *padapter, struct sta_info *psta)
{
	_irqL irqL;
	u8 update_mask = 0, wmmps_ac = 0;
	struct sta_info *psta_bmc;
	_list	*xmitframe_plist, *xmitframe_phead;
	struct xmit_frame *pxmitframe = NULL;
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

	psta_bmc = rtw_get_bcmc_stainfo(padapter);


	/* _enter_critical_bh(&psta->sleep_q.lock, &irqL); */
	_enter_critical_bh(&pxmitpriv->lock, &irqL);

	xmitframe_phead = get_list_head(&psta->sleep_q);
	xmitframe_plist = get_next(xmitframe_phead);

	while ((rtw_end_of_queue_search(xmitframe_phead, xmitframe_plist)) == _FALSE) {
		pxmitframe = LIST_CONTAINOR(xmitframe_plist, struct xmit_frame, list);

		xmitframe_plist = get_next(xmitframe_plist);

		rtw_list_delete(&pxmitframe->list);

		switch (pxmitframe->attrib.priority) {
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

		psta->sleepq_len--;
		if (psta->sleepq_len > 0)
			pxmitframe->attrib.mdata = 1;
		else
			pxmitframe->attrib.mdata = 0;

		if (wmmps_ac) {
			psta->sleepq_ac_len--;
			if (psta->sleepq_ac_len > 0) {
				pxmitframe->attrib.mdata = 1;
				pxmitframe->attrib.eosp = 0;
			} else {
				pxmitframe->attrib.mdata = 0;
				pxmitframe->attrib.eosp = 1;
			}
		}

		pxmitframe->attrib.triggered = 1;

		/*
				_exit_critical_bh(&psta->sleep_q.lock, &irqL);
				if(rtw_hal_xmit(padapter, pxmitframe) == _TRUE)
				{
					rtw_os_xmit_complete(padapter, pxmitframe);
				}
				_enter_critical_bh(&psta->sleep_q.lock, &irqL);
		*/
		rtw_hal_xmitframe_enqueue(padapter, pxmitframe);


	}

	if (psta->sleepq_len == 0) {
#ifdef CONFIG_TDLS
		if (psta->tdls_sta_state & TDLS_LINKED_STATE) {
			if (psta->state & WIFI_SLEEP_STATE)
				psta->state ^= WIFI_SLEEP_STATE;

			_exit_critical_bh(&pxmitpriv->lock, &irqL);
			return;
		}
#endif /* CONFIG_TDLS */

		if (rtw_tim_map_is_set(padapter, pstapriv->tim_bitmap, psta->cmn.aid)) {
			/* RTW_INFO("wakeup to xmit, qlen==0\n"); */
			/* RTW_INFO_DUMP("update_BCNTIM, tim=", pstapriv->tim_bitmap, pstapriv->aid_bmp_len); */
			/* upate BCN for TIM IE */
			/* update_BCNTIM(padapter); */
			update_mask = BIT(0);
		}

		rtw_tim_map_clear(padapter, pstapriv->tim_bitmap, psta->cmn.aid);

		if (psta->state & WIFI_SLEEP_STATE)
			psta->state ^= WIFI_SLEEP_STATE;

		if (psta->state & WIFI_STA_ALIVE_CHK_STATE) {
			RTW_INFO("%s alive check\n", __func__);
			psta->expire_to = pstapriv->expire_to;
			psta->state ^= WIFI_STA_ALIVE_CHK_STATE;
		}

		rtw_tim_map_clear(padapter, pstapriv->sta_dz_bitmap, psta->cmn.aid);
	}

	/* for BC/MC Frames */
	if (!psta_bmc)
		goto _exit;

	if (!(rtw_tim_map_anyone_be_set_exclude_aid0(padapter, pstapriv->sta_dz_bitmap))) { /* no any sta in ps mode */
		xmitframe_phead = get_list_head(&psta_bmc->sleep_q);
		xmitframe_plist = get_next(xmitframe_phead);

		while ((rtw_end_of_queue_search(xmitframe_phead, xmitframe_plist)) == _FALSE) {
			pxmitframe = LIST_CONTAINOR(xmitframe_plist, struct xmit_frame, list);

			xmitframe_plist = get_next(xmitframe_plist);

			rtw_list_delete(&pxmitframe->list);

			psta_bmc->sleepq_len--;
			if (psta_bmc->sleepq_len > 0)
				pxmitframe->attrib.mdata = 1;
			else
				pxmitframe->attrib.mdata = 0;


			pxmitframe->attrib.triggered = 1;
			/*
						_exit_critical_bh(&psta_bmc->sleep_q.lock, &irqL);
						if(rtw_hal_xmit(padapter, pxmitframe) == _TRUE)
						{
							rtw_os_xmit_complete(padapter, pxmitframe);
						}
						_enter_critical_bh(&psta_bmc->sleep_q.lock, &irqL);

			*/
			rtw_hal_xmitframe_enqueue(padapter, pxmitframe);

		}

		if (psta_bmc->sleepq_len == 0) {
			if (rtw_tim_map_is_set(padapter, pstapriv->tim_bitmap, 0)) {
				/* RTW_INFO("wakeup to xmit, qlen==0\n"); */
				/* RTW_INFO_DUMP("update_BCNTIM, tim=", pstapriv->tim_bitmap, pstapriv->aid_bmp_len); */
				/* upate BCN for TIM IE */
				/* update_BCNTIM(padapter); */
				update_mask |= BIT(1);
			}
			rtw_tim_map_clear(padapter, pstapriv->tim_bitmap, 0);
			rtw_tim_map_clear(padapter, pstapriv->sta_dz_bitmap, 0);
		}

	}

_exit:

	/* _exit_critical_bh(&psta_bmc->sleep_q.lock, &irqL);	 */
	_exit_critical_bh(&pxmitpriv->lock, &irqL);

	if (update_mask) {
		/* update_BCNTIM(padapter); */
		if ((update_mask & (BIT(0) | BIT(1))) == (BIT(0) | BIT(1)))
			_update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0, "clear UC&BMC");
		else if ((update_mask & BIT(1)) == BIT(1))
			_update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0, "clear BMC");
		else
			_update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0, "clear UC");
	}

}

void xmit_delivery_enabled_frames(_adapter *padapter, struct sta_info *psta)
{
	_irqL irqL;
	u8 wmmps_ac = 0;
	_list	*xmitframe_plist, *xmitframe_phead;
	struct xmit_frame *pxmitframe = NULL;
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;


	/* _enter_critical_bh(&psta->sleep_q.lock, &irqL); */
	_enter_critical_bh(&pxmitpriv->lock, &irqL);

	xmitframe_phead = get_list_head(&psta->sleep_q);
	xmitframe_plist = get_next(xmitframe_phead);

	while ((rtw_end_of_queue_search(xmitframe_phead, xmitframe_plist)) == _FALSE) {
		pxmitframe = LIST_CONTAINOR(xmitframe_plist, struct xmit_frame, list);

		xmitframe_plist = get_next(xmitframe_plist);

		switch (pxmitframe->attrib.priority) {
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

		if (!wmmps_ac)
			continue;

		rtw_list_delete(&pxmitframe->list);

		psta->sleepq_len--;
		psta->sleepq_ac_len--;

		if (psta->sleepq_ac_len > 0) {
			pxmitframe->attrib.mdata = 1;
			pxmitframe->attrib.eosp = 0;
		} else {
			pxmitframe->attrib.mdata = 0;
			pxmitframe->attrib.eosp = 1;
		}

		pxmitframe->attrib.triggered = 1;
		rtw_hal_xmitframe_enqueue(padapter, pxmitframe);

		if ((psta->sleepq_ac_len == 0) && (!psta->has_legacy_ac) && (wmmps_ac)) {
#ifdef CONFIG_TDLS
			if (psta->tdls_sta_state & TDLS_LINKED_STATE) {
				/* _exit_critical_bh(&psta->sleep_q.lock, &irqL); */
				goto exit;
			}
#endif /* CONFIG_TDLS */
			/*
			 * a request owed that the trigger could not send stays owed
			 * (rtw_sa_query_release()): the station stays told, and its
			 * next trigger takes it
			 */
			if (!rtw_sa_query_owes(psta)) {
				rtw_tim_map_clear(padapter, pstapriv->tim_bitmap, psta->cmn.aid);

				/* RTW_INFO("wakeup to xmit, qlen==0\n"); */
				/* RTW_INFO_DUMP("update_BCNTIM, tim=", pstapriv->tim_bitmap, pstapriv->aid_bmp_len); */
				/* upate BCN for TIM IE */
				/* update_BCNTIM(padapter); */
				update_beacon(padapter, _TIM_IE_, NULL, _TRUE, 0);
				/* update_mask = BIT(0); */
			}
		}

	}

#ifdef CONFIG_TDLS
exit:
#endif
	/* _exit_critical_bh(&psta->sleep_q.lock, &irqL);	 */
	_exit_critical_bh(&pxmitpriv->lock, &irqL);

	return;
}

#endif /* defined(CONFIG_AP_MODE) || defined(CONFIG_TDLS) */

#ifdef CONFIG_XMIT_THREAD_MODE
void enqueue_pending_xmitbuf(
	struct xmit_priv *pxmitpriv,
	struct xmit_buf *pxmitbuf)
{
	_irqL irql;
	_queue *pqueue;
	_adapter *pri_adapter = pxmitpriv->adapter;

	pqueue = &pxmitpriv->pending_xmitbuf_queue;

	_enter_critical_bh(&pqueue->lock, &irql);
	rtw_list_delete(&pxmitbuf->list);
	rtw_list_insert_tail(&pxmitbuf->list, get_list_head(pqueue));
	_exit_critical_bh(&pqueue->lock, &irql);

#if defined(CONFIG_SDIO_HCI) && defined(CONFIG_CONCURRENT_MODE)
	pri_adapter = GET_PRIMARY_ADAPTER(pri_adapter);
#endif /*SDIO_HCI + CONCURRENT*/
	_rtw_up_sema(&(pri_adapter->xmitpriv.xmit_sema));
}

void enqueue_pending_xmitbuf_to_head(
	struct xmit_priv *pxmitpriv,
	struct xmit_buf *pxmitbuf)
{
	_irqL irql;
	_queue *pqueue = &pxmitpriv->pending_xmitbuf_queue;

	_enter_critical_bh(&pqueue->lock, &irql);
	rtw_list_delete(&pxmitbuf->list);
	rtw_list_insert_head(&pxmitbuf->list, get_list_head(pqueue));
	_exit_critical_bh(&pqueue->lock, &irql);
}

struct xmit_buf *dequeue_pending_xmitbuf(
	struct xmit_priv *pxmitpriv)
{
	_irqL irql;
	struct xmit_buf *pxmitbuf;
	_queue *pqueue;


	pxmitbuf = NULL;
	pqueue = &pxmitpriv->pending_xmitbuf_queue;

	_enter_critical_bh(&pqueue->lock, &irql);

	if (_rtw_queue_empty(pqueue) == _FALSE) {
		_list *plist, *phead;

		phead = get_list_head(pqueue);
		plist = get_next(phead);
		pxmitbuf = LIST_CONTAINOR(plist, struct xmit_buf, list);
		rtw_list_delete(&pxmitbuf->list);
	}

	_exit_critical_bh(&pqueue->lock, &irql);

	return pxmitbuf;
}

static struct xmit_buf *dequeue_pending_xmitbuf_ext(
	struct xmit_priv *pxmitpriv)
{
	_irqL irql;
	struct xmit_buf *pxmitbuf;
	_queue *pqueue;

	pxmitbuf = NULL;
	pqueue = &pxmitpriv->pending_xmitbuf_queue;

	_enter_critical_bh(&pqueue->lock, &irql);

	if (_rtw_queue_empty(pqueue) == _FALSE) {
		_list *plist, *phead;

		phead = get_list_head(pqueue);
		plist = phead;
		do {
			plist = get_next(plist);
			if (plist == phead)
				break;

			pxmitbuf = LIST_CONTAINOR(plist, struct xmit_buf, list);

			if (pxmitbuf->buf_tag == XMITBUF_MGNT) {
				rtw_list_delete(&pxmitbuf->list);
				break;
			}
			pxmitbuf = NULL;
		} while (1);
	}

	_exit_critical_bh(&pqueue->lock, &irql);

	return pxmitbuf;
}

struct xmit_buf *select_and_dequeue_pending_xmitbuf(_adapter *padapter)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct xmit_buf *pxmitbuf = NULL;

	if (_TRUE == rtw_is_xmit_blocked(padapter))
		return pxmitbuf;

	pxmitbuf = dequeue_pending_xmitbuf_ext(pxmitpriv);
	if (pxmitbuf == NULL && rtw_xmit_ac_blocked(padapter) != _TRUE)
		pxmitbuf = dequeue_pending_xmitbuf(pxmitpriv);

	return pxmitbuf;
}

sint check_pending_xmitbuf(
	struct xmit_priv *pxmitpriv)
{
	_irqL irql;
	_queue *pqueue;
	sint	ret = _FALSE;

	pqueue = &pxmitpriv->pending_xmitbuf_queue;

	_enter_critical_bh(&pqueue->lock, &irql);

	if (_rtw_queue_empty(pqueue) == _FALSE)
		ret = _TRUE;

	_exit_critical_bh(&pqueue->lock, &irql);

	return ret;
}

thread_return rtw_xmit_thread(thread_context context)
{
	s32 err;
	PADAPTER padapter;
#ifdef RTW_XMIT_THREAD_HIGH_PRIORITY
#ifdef PLATFORM_LINUX
	struct sched_param param = { .sched_priority = 1 };

	sched_setscheduler(current, SCHED_FIFO, &param);
#endif /* PLATFORM_LINUX */
#endif /* RTW_XMIT_THREAD_HIGH_PRIORITY */

	err = _SUCCESS;
	padapter = (PADAPTER)context;

	thread_enter("RTW_XMIT_THREAD");

	do {
		err = rtw_hal_xmit_thread_handler(padapter);
		flush_signals_thread();
	} while (_SUCCESS == err);

	RTW_INFO(FUNC_ADPT_FMT " Exit\n", FUNC_ADPT_ARG(padapter));

	rtw_thread_wait_stop();

	return 0;
}
#endif

#ifdef DBG_XMIT_BLOCK
void dump_xmit_block(void *sel, _adapter *padapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);

	RTW_PRINT_SEL(sel, "[XMIT-BLOCK] xmit_block :0x%02x\n", dvobj->xmit_block);
	if (dvobj->xmit_block & XMIT_BLOCK_REDLMEM)
		RTW_PRINT_SEL(sel, "Reason:%s\n", "XMIT_BLOCK_REDLMEM");
	if (dvobj->xmit_block & XMIT_BLOCK_SUSPEND)
		RTW_PRINT_SEL(sel, "Reason:%s\n", "XMIT_BLOCK_SUSPEND");
	if (dvobj->xmit_block == XMIT_BLOCK_NONE)
		RTW_PRINT_SEL(sel, "Reason:%s\n", "XMIT_BLOCK_NONE");
}
void dump_xmit_block_info(void *sel, const char *fun_name, _adapter *padapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);

	RTW_INFO("\n"ADPT_FMT" call %s\n", ADPT_ARG(padapter), fun_name);
	dump_xmit_block(sel, padapter);
}
#define DBG_XMIT_BLOCK_DUMP(adapter)	dump_xmit_block_info(RTW_DBGDUMP, __func__, adapter)
#endif

void rtw_set_xmit_block(_adapter *padapter, enum XMIT_BLOCK_REASON reason)
{
	_irqL irqL;
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);

	_enter_critical_bh(&dvobj->xmit_block_lock, &irqL);
	dvobj->xmit_block |= reason;
	_exit_critical_bh(&dvobj->xmit_block_lock, &irqL);

	#ifdef DBG_XMIT_BLOCK
	DBG_XMIT_BLOCK_DUMP(padapter);
	#endif
}

void rtw_clr_xmit_block(_adapter *padapter, enum XMIT_BLOCK_REASON reason)
{
	_irqL irqL;
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);

	_enter_critical_bh(&dvobj->xmit_block_lock, &irqL);
	dvobj->xmit_block &= ~reason;
	_exit_critical_bh(&dvobj->xmit_block_lock, &irqL);

	#ifdef DBG_XMIT_BLOCK
	DBG_XMIT_BLOCK_DUMP(padapter);
	#endif
}
bool rtw_is_xmit_blocked(_adapter *padapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);

	#ifdef DBG_XMIT_BLOCK
	DBG_XMIT_BLOCK_DUMP(padapter);
	#endif
	return ((dvobj->xmit_block) ? _TRUE : _FALSE);
}

/*
 * A pairwise key hand-over, transmit side (the rules: rtw_tx_key.h).
 *
 * A frame the MAC encrypts was numbered for the key the security CAM held
 * when the frame was bound. Before a key that is in the CAM is replaced or
 * removed, the caller of the hand-over (process context) lets those frames
 * out: new data frames of the station are refused (the hold), the station's
 * queues empty themselves, its count moves (with the hold, for a removal),
 * and then, once a look finds a data transfer in flight or a frame in the
 * chip's AC queues, every dequeue is blocked until there is none. From the
 * move on, what the station still has queued for the MAC is dropped where
 * it would be serialized. The wait has a bound; at the bound the hand-over
 * goes on, and frames still in a transfer or the chip leave under whatever
 * key the CAM holds when the MAC sends them. Then the caller writes the key
 * and the number under tx_key_lock and rtw_tx_key_handover_end() takes the
 * key from the MAC, moves the count again and releases the hold: TX is
 * software-encrypted with the new key until the set-key command wrote the
 * CAM and found its count still current (rtw_tx_key_in_hw()).
 */

/* frames in the station's own queues; the power-save queue is not waited for. Read without the queue locks */
static unsigned int rtw_tx_key_sta_queued(struct sta_info *sta)
{
	struct sta_xmit_priv *sx = &sta->sta_xmitpriv;

	return READ_ONCE(sx->be_q.qcnt) + READ_ONCE(sx->bk_q.qcnt) + READ_ONCE(sx->vi_q.qcnt) + READ_ONCE(sx->vo_q.qcnt);
}

/* data transmit buffers of the device that are being filled or are in a bulk-out transfer */
static unsigned int rtw_tx_key_bufs_out(struct dvobj_priv *dvobj)
{
	unsigned int n = 0;
	int i;

	for (i = 0; i < dvobj->iface_nums; i++)
		if (dvobj->padapters[i])
			n += NR_XMITBUFF - READ_ONCE(dvobj->padapters[i]->xmitpriv.free_xmitbuf_cnt);
	return n;
}

/*
 * Frames are bound and handed to a queue or a transfer in one stretch with
 * BH off, and serialized with BH off: after this every frame bound or found
 * current before the caller's hold or count change is where a wait can see
 * it, in a queue, a transfer or the chip. Not TDLS setup frames
 * (CONFIG_TDLS): they draw a second number after the binding and leave as
 * management transfers, which no wait looks at.
 *
 * The wait is the grace period of those stretches, and which one it is the
 * target's headers decide, not the version: synchronize_sched() where they
 * still declare it (the split-flavor kernels, whose sched flavor waits for
 * critical sections that do not reschedule), synchronize_rcu() where the
 * flavors are consolidated into the one synchronize_rcu() waits for, as
 * mainline did in 4.20 and RHEL 8.10 backported to its 4.18 headers. What
 * RTW_RCUPDATE_HAS_SYNCHRONIZE_SCHED says was read from the target's
 * rcupdate.h (tools/kernel-api-probe.sh).
 */
static void rtw_tx_key_sync(void)
{
#if RTW_RCUPDATE_HAS_SYNCHRONIZE_SCHED
	synchronize_sched();
#else
	synchronize_rcu();
#endif
}

/*
 * Moves the station's count while it is still the station of addr in the
 * association the hand-over began in (session), under sta_hash_lock: the
 * lock under which a station leaves the hash, a pool entry is handed out
 * again and an entry's session moves on. Returns whether it was. The
 * address and the pointer alone do not say so: the same peer can be back in
 * the same entry, zeroed, as a new association that has no key yet.
 */
static bool rtw_tx_key_move(_adapter *adapter, struct sta_info *sta, const u8 *addr, u32 session)
{
	struct sta_priv *stapriv = &adapter->stapriv;
	struct sta_xmit_priv *sx = &sta->sta_xmitpriv;
	_irqL irqL;
	bool there;

	_enter_critical_bh(&stapriv->sta_hash_lock, &irqL);
	there = rtw_get_stainfo_locked(stapriv, addr) == sta
		&& rtw_sta_session_same(sta->session, session);
	if (there) {
		spin_lock(&sx->tx_key_lock);
		WRITE_ONCE(sx->tx_key_gen, rtw_tx_key_bump(sx->tx_key_gen));
		spin_unlock(&sx->tx_key_lock);
	}
	_exit_critical_bh(&stapriv->sta_hash_lock, &irqL);
	return there;
}

/*
 * Waits until the frames the MAC may encrypt with a key that is about to go
 * have left (the rules: rtw_tx_key_drain_step()), from phase: QUEUES with
 * the station whose queues are waited for, its address and its session,
 * whose count the wait moves when it leaves QUEUES; AIR (sta may be NULL) when only
 * transfers and the chip are, after the caller moved the count. Every
 * dequeue is blocked once an AIR look finds work; returns whether the
 * block is still set, for the caller to lift it with rtw_tx_key_unblock().
 * A timeout is counted. May sleep; no spinlock held.
 */
static bool rtw_tx_key_drain(_adapter *adapter, struct sta_info *sta, const u8 *addr, u32 session,
			     enum rtw_tx_drain phase)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct rf_ctl_t *rfctl = adapter_to_rfctl(adapter);
	enum rtw_tx_drain next;
	bool blocked = _FALSE;
	systime start;

	rtw_tx_key_sync();

	start = rtw_get_current_time();
	for (;;) {
		bool stop = RTW_CANNOT_RUN(adapter);
		unsigned int queued = sta ? rtw_tx_key_sta_queued(sta) : 0;
		unsigned int out = stop ? 0 : rtw_tx_key_bufs_out(dvobj);
		/* the chip is asked only when all else is out: four register reads */
		unsigned int chip = 1;

		if (!stop && !out && (phase == RTW_TX_DRAIN_AIR || !queued))
			chip = rtl8814a_tx_ac_queued(adapter);

		next = rtw_tx_key_drain_step(phase, queued, out, chip, rtw_get_passing_time_ms(start), stop);
		if (sta && rtw_tx_key_drain_moves_count(phase, next)) {
			/*
			 * The station's queues are out, or the bound or a stop
			 * came: what it still has queued and what a power-save
			 * poll releases later were numbered for the key that goes
			 * and are stale from here, whether or not the dequeue is
			 * ever blocked. A frame serialized between the look and
			 * the move is in a transfer or the chip after the grace
			 * period, and only a look after it may end the wait.
			 */
			if (!rtw_tx_key_move(adapter, sta, addr, session))
				break;
			rtw_tx_key_sync();
			phase = rtw_tx_key_drain_after_move(next);
			if (phase == RTW_TX_DRAIN_AIR)
				continue;
		} else {
			phase = next;
		}
		if (rtw_tx_key_drain_over(phase))
			break;
		if (phase == RTW_TX_DRAIN_AIR && !blocked) {
			/* nothing more is dequeued, of any station: what is out comes back */
			ATOMIC_INC(&rfctl->tx_key_drain);
			blocked = _TRUE;
		}
		usleep_range(1000, 2000);
	}
	if (phase == RTW_TX_DRAIN_TIMEOUT)
		ATOMIC_INC(&adapter->xmitpriv.tx_key_drain_timeout);
	return blocked;
}

/* lifts a block rtw_tx_key_drain() left set; not under tx_key_lock: the schedule takes xmitpriv->lock */
static void rtw_tx_key_unblock(_adapter *adapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	int i;

	ATOMIC_DEC(&adapter_to_rfctl(adapter)->tx_key_drain);
	for (i = 0; i < dvobj->iface_nums; i++)
		if (dvobj->padapters[i])
			rtw_os_xmit_schedule(dvobj->padapters[i]);
}

/*
 * A key left the MAC for TX already (its queued frames are stale): what is
 * in a transfer or the chip leaves first. Before a per-station clear
 * (rtw_tx_key_clear_prepare()) and before the table is wiped at a
 * disconnect (flush_all_cam_entry()). May sleep.
 */
void rtw_tx_key_drain_air(_adapter *adapter)
{
	if (rtw_tx_key_drain(adapter, NULL, NULL, 0, RTW_TX_DRAIN_AIR))
		rtw_tx_key_unblock(adapter);
}

/*
 * Looks whether the pool entry is still the station of the association a
 * hand-over is for, hashed under its address and in the same session, and
 * if so returns it with sta_hash_lock and, inside it, tx_key_lock held;
 * NULL with no lock otherwise. Station entries come from a pool: the memory
 * is there, the station may not be, and a station that is back in the same
 * entry as a new association has left too, as far as this key goes. The
 * session tells; the address and the pointer do not.
 *
 * Both locks, because a session begins and ends under sta_hash_lock
 * (rtw_alloc_stainfo(), rtw_free_stainfo(), rtw_sta_session_restart()) and
 * under nothing else: while the caller holds it, the association it looked
 * at cannot end, so what it writes under the two locks is written to that
 * association and to no other. tx_key_lock is the leaf it always was
 * (rtw_tx_key_move() takes it inside sta_hash_lock too).
 */
static struct sta_info *rtw_tx_key_lock_sta(_adapter *adapter, struct sta_info *sta, const u8 *addr, u32 session)
{
	struct sta_priv *stapriv = &adapter->stapriv;

	spin_lock_bh(&stapriv->sta_hash_lock);
	if (rtw_get_stainfo_locked(stapriv, addr) != sta
	    || !rtw_sta_session_same(sta->session, session)) {
		spin_unlock_bh(&stapriv->sta_hash_lock);
		return NULL;
	}
	spin_lock(&sta->sta_xmitpriv.tx_key_lock);
	return sta;
}

/*
 * session is what the caller's lookup of sta returned
 * (rtw_get_stainfo_session()): the association the key is handed over for.
 * Returns the station with sta_hash_lock and tx_key_lock held, for the
 * caller to write the key and the number and call
 * rtw_tx_key_handover_end(); or NULL, with no lock taken, when that
 * association is over: the station left, before the call or during the
 * wait, or associated again in its entry. May sleep; what the caller does
 * between the return and rtw_tx_key_handover_end() must not, and must take
 * no lock.
 *
 * The last look and the caller's writes are one hold of sta_hash_lock
 * (rtw_tx_key_lock_sta()): the association cannot end between them, so
 * everything the caller stores into the entry it stores there (the key,
 * the two numbers, the port, the mark that the key is installed). It can
 * end after rtw_tx_key_handover_end(). What the caller still has to do
 * then sleeps and cannot be under these locks, so it takes the session
 * and looks again where it acts: the receive replay state
 * (rtw_rx_key_install_sta()) and the set-key command
 * (rtw_setstakey_cmd_session(), rtw_ap_set_pairwise_key_session(), and
 * the command's handler through rtw_tx_key_in_hw()).
 */
struct sta_info *rtw_tx_key_handover_begin(_adapter *adapter, struct sta_info *sta, u32 session, bool has_key)
{
	struct sta_xmit_priv *sx = &sta->sta_xmitpriv;
	enum rtw_key_handover kind;
	enum rtw_tx_drain start;
	bool blocked;
	u8 addr[ETH_ALEN];

	/*
	 * The address is read from the entry, which may have changed hands
	 * since the caller's lookup: then it is another station's address,
	 * and the session under it is not the caller's.
	 */
	_rtw_memcpy(addr, sta->cmn.mac_addr, ETH_ALEN);
	if (!rtw_tx_key_lock_sta(adapter, sta, addr, session))
		return NULL;

	kind = !has_key ? RTW_KEY_REMOVE :
		sta->bpairwise_key_installed == _TRUE ? RTW_KEY_REPLACE : RTW_KEY_FIRST;
	start = rtw_tx_key_drain_start(kind);

	if (!rtw_tx_key_drain_wanted(kind, sta->pairwise_key_in_hw))
		return sta;
	/* a removal owes its queued frames nothing: its count moves with the hold */
	WRITE_ONCE(sx->tx_key_gen, rtw_tx_key_hold_for(sx->tx_key_gen, start));
	spin_unlock(&sx->tx_key_lock);
	spin_unlock_bh(&adapter->stapriv.sta_hash_lock);

	blocked = rtw_tx_key_drain(adapter, sta, addr, session, start);

	/* the schedule it asks for takes xmitpriv->lock: before the locks below */
	if (blocked)
		rtw_tx_key_unblock(adapter);

	/*
	 * Looked up again, with the locks taken in the same hold. A station
	 * whose association ended during the wait keeps its hold and its
	 * entry is not touched again: rtw_alloc_stainfo() may be
	 * initializing it for another station, and that zeroes the byte.
	 */
	return rtw_tx_key_lock_sta(adapter, sta, addr, session);
}

/*
 * The key and the number are written: the MAC does not have this key, frames
 * are taken again. Releases what rtw_tx_key_handover_begin() returned with.
 *
 * On an AP that stops, the port the caller stored inside the hand-over is
 * closed again before the locks go. The stop closes every port and clears
 * the settings after it (rtw_ap_close_all_ports()); it does not wait for a
 * key install, which can run beside it where the stop was asked for under
 * another lock than the one the install's caller holds. The port such an
 * install opens for a station with a key would stand open behind the
 * stop's close, and that station's frames would leave without a cipher
 * once the settings are cleared. Under tx_key_lock, the lock the stop's
 * close takes for each entry behind its mark: the hand-over is either
 * ahead of that close, or it finds the mark (rtw_ap_stopping()).
 */
void rtw_tx_key_handover_end(_adapter *adapter, struct sta_info *sta)
{
	struct sta_xmit_priv *sx = &sta->sta_xmitpriv;

	sta->pairwise_key_in_hw = _FALSE;
	if (rtw_ap_stopping(adapter))
		sta->ieee8021x_blocked = _TRUE;
	WRITE_ONCE(sx->tx_key_gen, rtw_tx_key_switch(sx->tx_key_gen));
	spin_unlock(&sx->tx_key_lock);
	spin_unlock_bh(&adapter->stapriv.sta_hash_lock);
}

/*
 * The station's pairwise key leaves the MAC for TX: its entry is about to
 * be cleared or the table is wiped. Owner flag and count change in one
 * step, so a frame still queued under the MAC's key is dropped where it
 * would be serialized instead of asking the MAC for an empty slot
 * (rtw_tx_key_out_of_hw()). Returns whether the key was in the MAC.
 * Callers run in process, softirq or IRQ-off context: the lock is taken
 * with IRQs saved.
 */
bool rtw_tx_key_leave_hw(struct sta_info *sta)
{
	struct sta_xmit_priv *sx = &sta->sta_xmitpriv;
	unsigned long flags;
	bool was_in_hw;

	spin_lock_irqsave(&sx->tx_key_lock, flags);
	was_in_hw = sta->pairwise_key_in_hw == _TRUE;
	WRITE_ONCE(sx->tx_key_gen, rtw_tx_key_out_of_hw(sx->tx_key_gen, was_in_hw));
	sta->pairwise_key_in_hw = _FALSE;
	spin_unlock_irqrestore(&sx->tx_key_lock, flags);
	return was_in_hw;
}

/*
 * Before the pairwise CAM entry of addr is cleared, by the set-key handler
 * or directly (sta: the station when the caller has it, else looked up):
 * the key leaves the MAC for TX, and frames the MAC may still encrypt with
 * it leave first, with the entry still in place
 * (rtw_tx_key_clear_drain_wanted()). Queued frames marked for the MAC are
 * dropped by the count change, so the wait starts at AIR. May sleep: both
 * callers clear the CAM through USB register requests.
 */
void rtw_tx_key_clear_prepare(_adapter *adapter, struct sta_info *sta, u8 *addr)
{
	bool was_in_hw;

	if (!sta)
		sta = rtw_get_stainfo(&adapter->stapriv, addr);
	was_in_hw = sta ? rtw_tx_key_leave_hw(sta) : _FALSE;

	if (rtw_tx_key_clear_drain_wanted(rtw_camid_search(adapter, addr, -1, 0) >= 0, sta != NULL, was_in_hw))
		rtw_tx_key_drain_air(adapter);
}

/*
 * The interface's group key leaves the MAC for TX. Group-addressed frames
 * are bound through the broadcast station, so its count moves, as a
 * station's does when its pairwise key leaves: what is still queued and
 * marked for the MAC is dropped where it would be serialized, instead of
 * meeting an empty or rewritten slot. Frames bound from here on are
 * encrypted in software (the caller cleared the owner flag).
 */
void rtw_tx_key_group_leave_hw(struct sta_info *bcmc_sta)
{
	struct sta_xmit_priv *sx = &bcmc_sta->sta_xmitpriv;
	unsigned long flags;

	spin_lock_irqsave(&sx->tx_key_lock, flags);
	WRITE_ONCE(sx->tx_key_gen, rtw_tx_key_bump(sx->tx_key_gen));
	spin_unlock_irqrestore(&sx->tx_key_lock, flags);
}

/*
 * The interface's group transmit number is set, for a group key that is not
 * the one in place (a key handed over again is answered before, by
 * rtw_group_key_reinstall(), and leaves the number alone). Group-addressed
 * frames draw their number from the broadcast station's entry under that
 * entry's tx_key_lock (update_attrib_sec_info()), so the number is written
 * under the same lock: a draw never sees half of a 64-bit store, which is two
 * stores on a 32-bit build, and never finds the number between the two.
 * The number is the caller's, as before. Process context: the lock is taken
 * with IRQs saved, as its other writers take it.
 */
void rtw_tx_key_group_pn_set(struct sta_info *bcmc_sta, u64 pn)
{
	struct sta_xmit_priv *sx = &bcmc_sta->sta_xmitpriv;
	unsigned long flags;

	spin_lock_irqsave(&sx->tx_key_lock, flags);
	bcmc_sta->dot11txpn.val = pn;
	spin_unlock_irqrestore(&sx->tx_key_lock, flags);
}

/*
 * The station's entry is given back. From here no frame of it draws a
 * number: the binding refuses a held station, and the hold stays until the
 * entry's next allocation zeroes the byte. Returns the number the entry
 * reached, for the interface's floor (rtw_tx_key_pn_floor()). Under
 * tx_key_lock, as every draw is; callers hold sta_hash_lock.
 */
u64 rtw_tx_key_sta_end(struct sta_info *sta)
{
	struct sta_xmit_priv *sx = &sta->sta_xmitpriv;
	unsigned long flags;
	u64 pn;

	spin_lock_irqsave(&sx->tx_key_lock, flags);
	WRITE_ONCE(sx->tx_key_gen, rtw_tx_key_hold(sx->tx_key_gen));
	pn = sta->dot11txpn.val;
	spin_unlock_irqrestore(&sx->tx_key_lock, flags);
	return pn;
}

/* for a set-key command: read this before the key bytes are copied */
u8 rtw_tx_key_cmd_gen(struct sta_info *sta)
{
	return READ_ONCE(sta->sta_xmitpriv.tx_key_gen);
}

/*
 * A set-key command wrote the station's pairwise key to the CAM. The MAC
 * gets it for TX only if no hand-over started since the command was made:
 * otherwise the CAM holds a key the software side has left. And, for a
 * command that says which association it was made for, only if the entry is
 * still in that association: the entry's count starts over with each one,
 * so a command of the association before can find its own count again
 * (rtw_tx_key_cmd_takes()). Under sta_hash_lock, where a session ends, and
 * tx_key_lock inside it.
 */
void rtw_tx_key_in_hw(_adapter *adapter, struct sta_info *sta, u8 cmd_gen, bool has_session, u32 session)
{
	struct sta_priv *stapriv = &adapter->stapriv;
	struct sta_xmit_priv *sx = &sta->sta_xmitpriv;

	spin_lock_bh(&stapriv->sta_hash_lock);
	spin_lock(&sx->tx_key_lock);
	if (rtw_tx_key_cmd_takes(sx->tx_key_gen, cmd_gen, has_session, rtw_sta_session_same(sta->session, session)))
		sta->pairwise_key_in_hw = _TRUE;
	spin_unlock(&sx->tx_key_lock);
	spin_unlock_bh(&stapriv->sta_hash_lock);
}

/*
 * The radio is not the operating channel's to transmit on: a scan of some
 * interface has it (leaving the channel, away, coming back, or back with
 * transmission not handed back yet), a radar was detected, or a channel
 * switch is pending. Data waits for the end of this (rtw_xmit_ac_blocked());
 * an answer to a received frame is not sent at all, and the SA Query retry
 * timer waits (rtw_rx_may_answer()).
 * One reading of the state for both.
 */
static bool rtw_xmit_radio_held(_adapter *adapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct rf_ctl_t *rfctl = adapter_to_rfctl(adapter);
	struct mlme_ext_priv *mlmeext;
	int i;

	if (rfctl->offch_state != OFFCHS_NONE
		#ifdef CONFIG_DFS
		|| IS_RADAR_DETECTED(rfctl) || rfctl->csa_ch
		#endif
	)
		return _TRUE;

	for (i = 0; i < dvobj->iface_nums; i++) {
		mlmeext = &dvobj->padapters[i]->mlmeextpriv;

		/* check scan state */
		if (mlmeext_scan_state(mlmeext) != SCAN_DISABLE
			&& mlmeext_scan_state(mlmeext) != SCAN_BACK_OP
		)
			return _TRUE;

		if (mlmeext_scan_state(mlmeext) == SCAN_BACK_OP
			&& !mlmeext_chk_scan_backop_flags(mlmeext, SS_BACKOP_TX_RESUME)
		)
			return _TRUE;
	}

	return _FALSE;
}

/*
 * May the radio send now a frame of the driver's own that belongs to the
 * interface's link: an SA Query, an AP's answer to its own client, the end
 * of an association. Yes when nothing holds the radio. While something
 * does (rtw_xmit_radio_held()), only for an interface with an operating
 * channel (a link, a running AP) whose channel the radio is tuned to: the
 * operating channel's own turn in a scan, the return between scan steps.
 * Not while a scan dwells on any other channel, one the channel plan in
 * force marks listen-only included: the peer is not there to hear it, and
 * the frame would be ours on a channel we only listen on. A radar or a
 * pending channel switch holds the radio on the operating channel itself;
 * this says yes then, as nothing asked before. Unlike rtw_rx_may_answer(),
 * which keeps a stranger's answer off the whole scan, a frame of the link
 * may go out on the link's own channel. What a scan sends by its own
 * decision, what user space asks to have sent and what a monitor interface
 * injects do not come through here.
 */
bool rtw_radio_on_oper_ch(_adapter *adapter)
{
	if (rtw_xmit_radio_held(adapter) != _TRUE)
		return _TRUE;

	return MLME_IS_ASOC(adapter) && rtw_get_oper_ch(adapter) == adapter->mlmeextpriv.cur_channel;
}

bool rtw_xmit_ac_blocked(_adapter *adapter)
{
	struct rf_ctl_t *rfctl = adapter_to_rfctl(adapter);
	bool blocked = _FALSE;
#ifdef DBG_CONFIG_ERROR_DETECT
#ifdef DBG_CONFIG_ERROR_RESET
#ifdef CONFIG_USB_HCI
	if (rtw_hal_sreset_inprogress(adapter) == _TRUE) {
		blocked = _TRUE;
		goto exit;
	}
#endif/* #ifdef CONFIG_USB_HCI */
#endif/* #ifdef DBG_CONFIG_ERROR_RESET */
#endif/* #ifdef DBG_CONFIG_ERROR_DETECT */

	/* atomic_read(), not the out-of-line ATOMIC_READ(): one load on every dequeue */
	if (atomic_read(&rfctl->tx_key_drain) || rtw_xmit_radio_held(adapter) == _TRUE) {
		blocked = _TRUE;
		goto exit;
	}

#ifdef CONFIG_MCC_MODE
	if (MCC_EN(adapter)) {
		if (rtw_hal_check_mcc_status(adapter, MCC_STATUS_DOING_MCC)) {
			if (MCC_STOP(adapter)) {
				blocked = _TRUE;
				goto exit;
			}
		}
	}
#endif /*  CONFIG_MCC_MODE */

exit:
	return blocked;
}

/*
 * May a received frame be answered with a frame of the driver's own now.
 * Whoever sends the frame picks the moment, so the answer goes out wherever
 * the radio is tuned at that moment. Not while the radio is held: during a
 * scan that is the channel the scan dwells on, one the channel plan in force
 * marks listen-only included. Not on an interface that is not in the linked
 * state (MLME_IS_ASOC(): a station with a link, an AP that was started):
 * nothing says it may transmit where its radio happens to sit. The linked
 * state is all that is read of the interface: stop_ap_mode() does not take
 * it away, so an AP that was stopped answers as a running one until that
 * state is cleared. What a scan sends by its own decision, what user space
 * asks to have sent, what a monitor interface injects and the frames of a
 * join do not come through here.
 */
bool rtw_rx_may_answer(_adapter *adapter)
{
	if (!MLME_IS_ASOC(adapter))
		return _FALSE;

	return rtw_xmit_radio_held(adapter) == _TRUE ? _FALSE : _TRUE;
}

#ifdef CONFIG_TX_AMSDU
void rtw_amsdu_vo_timeout_handler(void *FunctionContext)
{
	_adapter *adapter = (_adapter *)FunctionContext;

	adapter->xmitpriv.amsdu_vo_timeout = RTW_AMSDU_TIMER_TIMEOUT;

	tasklet_hi_schedule(&adapter->xmitpriv.xmit_tasklet);
}

void rtw_amsdu_vi_timeout_handler(void *FunctionContext)
{
	_adapter *adapter = (_adapter *)FunctionContext;

	adapter->xmitpriv.amsdu_vi_timeout = RTW_AMSDU_TIMER_TIMEOUT;

	tasklet_hi_schedule(&adapter->xmitpriv.xmit_tasklet);
}

void rtw_amsdu_be_timeout_handler(void *FunctionContext)
{
	_adapter *adapter = (_adapter *)FunctionContext;

	adapter->xmitpriv.amsdu_be_timeout = RTW_AMSDU_TIMER_TIMEOUT;

	if (printk_ratelimit())
		RTW_INFO("%s Timeout!\n",__FUNCTION__);

	tasklet_hi_schedule(&adapter->xmitpriv.xmit_tasklet);
}

void rtw_amsdu_bk_timeout_handler(void *FunctionContext)
{
	_adapter *adapter = (_adapter *)FunctionContext;

	adapter->xmitpriv.amsdu_bk_timeout = RTW_AMSDU_TIMER_TIMEOUT;

	tasklet_hi_schedule(&adapter->xmitpriv.xmit_tasklet);
}

u8 rtw_amsdu_get_timer_status(_adapter *padapter, u8 priority)
{
	struct xmit_priv        *pxmitpriv = &padapter->xmitpriv;

	u8 status =  RTW_AMSDU_TIMER_UNSET;

	switch(priority)
	{
		case 1:
		case 2:
			status = pxmitpriv->amsdu_bk_timeout;
			break;
		case 4:
		case 5:
			status = pxmitpriv->amsdu_vi_timeout;
			break;
		case 6:
		case 7:
			status = pxmitpriv->amsdu_vo_timeout;
			break;
		case 0:
		case 3:
		default:
			status = pxmitpriv->amsdu_be_timeout;
			break;
	}
	return status;
}

void rtw_amsdu_set_timer_status(_adapter *padapter, u8 priority, u8 status)
{
	struct xmit_priv        *pxmitpriv = &padapter->xmitpriv;

	switch(priority)
	{
		case 1:
		case 2:
			pxmitpriv->amsdu_bk_timeout = status;
			break;
		case 4:
		case 5:
			pxmitpriv->amsdu_vi_timeout = status;
			break;
		case 6:
		case 7:
			pxmitpriv->amsdu_vo_timeout = status;
			break;
		case 0:
		case 3:
		default:
			pxmitpriv->amsdu_be_timeout = status;
			break;
	}
}

void rtw_amsdu_set_timer(_adapter *padapter, u8 priority)
{
	struct xmit_priv        *pxmitpriv = &padapter->xmitpriv;

	_timer* amsdu_timer = NULL;

	switch(priority)
	{
		case 1:
		case 2:
			amsdu_timer = &pxmitpriv->amsdu_bk_timer;
			break;
		case 4:
		case 5:
			amsdu_timer = &pxmitpriv->amsdu_vi_timer;
			break;
		case 6:
		case 7:
			amsdu_timer = &pxmitpriv->amsdu_vo_timer;
			break;
		case 0:
		case 3:
		default:
			amsdu_timer = &pxmitpriv->amsdu_be_timer;
			break;
	}
	_set_timer(amsdu_timer, 1);
}

void rtw_amsdu_cancel_timer(_adapter *padapter, u8 priority)
{
	struct xmit_priv        *pxmitpriv = &padapter->xmitpriv;
	_timer* amsdu_timer = NULL;

	switch(priority)
	{
		case 1:
		case 2:
			amsdu_timer = &pxmitpriv->amsdu_bk_timer;
			break;
		case 4:
		case 5:
			amsdu_timer = &pxmitpriv->amsdu_vi_timer;
			break;
		case 6:
		case 7:
			amsdu_timer = &pxmitpriv->amsdu_vo_timer;
			break;
		case 0:
		case 3:
		default:
			amsdu_timer = &pxmitpriv->amsdu_be_timer;
			break;
	}
	_cancel_timer_ex(amsdu_timer);
}
#endif /* CONFIG_TX_AMSDU */

#ifdef DBG_TXBD_DESC_DUMP
static struct rtw_tx_desc_backup tx_backup[HW_QUEUE_ENTRY][TX_BAK_FRMAE_CNT];
static u8 backup_idx[HW_QUEUE_ENTRY];

void rtw_tx_desc_backup(_adapter *padapter, struct xmit_frame *pxmitframe, u8 desc_size, u8 hwq)
{
	u32 tmp32;
	u8 *pxmit_buf;

	if (rtw_get_hw_init_completed(padapter) == _FALSE)
		return;

	pxmit_buf = pxmitframe->pxmitbuf->pbuf;

	_rtw_memcpy(tx_backup[hwq][backup_idx[hwq]].tx_bak_desc, pxmit_buf, desc_size);
	_rtw_memcpy(tx_backup[hwq][backup_idx[hwq]].tx_bak_data_hdr, pxmit_buf+desc_size, TX_BAK_DATA_LEN);

	tmp32 = rtw_read32(padapter, get_txbd_rw_reg(hwq));

	tx_backup[hwq][backup_idx[hwq]].tx_bak_rp = (tmp32>>16)&0xfff;
	tx_backup[hwq][backup_idx[hwq]].tx_bak_wp = tmp32&0xfff;

	tx_backup[hwq][backup_idx[hwq]].tx_desc_size = desc_size;

	backup_idx[hwq] = (backup_idx[hwq] + 1) % TX_BAK_FRMAE_CNT;
}

void rtw_tx_desc_backup_reset(void)
{
	int i, j;

	for (i = 0; i < HW_QUEUE_ENTRY; i++) {
		for (j = 0; j < TX_BAK_FRMAE_CNT; j++)
			_rtw_memset(&tx_backup[i][j], 0, sizeof(struct rtw_tx_desc_backup));

		backup_idx[i] = 0;
	}
}

u8 rtw_get_tx_desc_backup(_adapter *padapter, u8 hwq, struct rtw_tx_desc_backup **pbak)
{
	*pbak = &tx_backup[hwq][0];

	return backup_idx[hwq];
}
#endif

#ifdef CONFIG_PCI_TX_POLLING
void rtw_tx_poll_init(_adapter *padapter)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	_timer* timer = &pxmitpriv->tx_poll_timer;

	if (!is_primary_adapter(padapter))
		return;

	if (timer->function != NULL) {
		RTW_INFO("tx polling timer has been init.\n");
		return;
	}

	rtw_init_timer(timer, padapter, rtw_tx_poll_timeout_handler, padapter);
	rtw_tx_poll_timer_set(padapter, 1);
	RTW_INFO("Tx poll timer init!\n");
}

void rtw_tx_poll_timeout_handler(void *FunctionContext)
{
	_adapter *adapter = (_adapter *)FunctionContext;

	rtw_tx_poll_timer_set(adapter, 1);

	if (adapter->hal_func.tx_poll_handler)
		adapter->hal_func.tx_poll_handler(adapter);
	else
		RTW_WARN("hal ops: tx_poll_handler is NULL\n");
}

void rtw_tx_poll_timer_set(_adapter *padapter, u32 delay)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	_timer* timer = NULL;

	timer = &pxmitpriv->tx_poll_timer;
	_set_timer(timer, delay);
}

void rtw_tx_poll_timer_cancel(_adapter *padapter)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	_timer* timer = NULL;

	if (!is_primary_adapter(padapter))
		return;

	timer = &pxmitpriv->tx_poll_timer;
	_cancel_timer_ex(timer);
	timer->function = NULL;
	RTW_INFO("Tx poll timer cancel !\n");
}
#endif /* CONFIG_PCI_TX_POLLING */

void rtw_sctx_init(struct submit_ctx *sctx, int timeout_ms)
{
	sctx->timeout_ms = timeout_ms;
	sctx->submit_time = rtw_get_current_time();
#ifdef PLATFORM_LINUX /* TODO: add condition wating interface for other os */
	init_completion(&sctx->done);
#endif
	sctx->status = RTW_SCTX_SUBMITTED;
}

int rtw_sctx_wait(struct submit_ctx *sctx, const char *msg)
{
	int ret = _FAIL;
	unsigned long expire;
	int status = 0;

#ifdef PLATFORM_LINUX
	expire = sctx->timeout_ms ? msecs_to_jiffies(sctx->timeout_ms) : MAX_SCHEDULE_TIMEOUT;
	if (!wait_for_completion_timeout(&sctx->done, expire)) {
		/* timeout, do something?? */
		status = RTW_SCTX_DONE_TIMEOUT;
		RTW_INFO("%s timeout: %s\n", __func__, msg);
	} else
		status = sctx->status;
#endif

	if (status == RTW_SCTX_DONE_SUCCESS)
		ret = _SUCCESS;

	return ret;
}

bool rtw_sctx_chk_waring_status(int status)
{
	switch (status) {
	case RTW_SCTX_DONE_UNKNOWN:
	case RTW_SCTX_DONE_BUF_ALLOC:
	case RTW_SCTX_DONE_BUF_FREE:

	case RTW_SCTX_DONE_DRV_STOP:
	case RTW_SCTX_DONE_DEV_REMOVE:
		return _TRUE;
	default:
		return _FALSE;
	}
}

void rtw_sctx_done_err(struct submit_ctx **sctx, int status)
{
	if (*sctx) {
		if (rtw_sctx_chk_waring_status(status))
			RTW_INFO("%s status:%d\n", __func__, status);
		(*sctx)->status = status;
#ifdef PLATFORM_LINUX
		complete(&((*sctx)->done));
#endif
		*sctx = NULL;
	}
}

void rtw_sctx_done(struct submit_ctx **sctx)
{
	rtw_sctx_done_err(sctx, RTW_SCTX_DONE_SUCCESS);
}

#ifdef CONFIG_XMIT_ACK
int rtw_ack_tx_wait(struct xmit_priv *pxmitpriv, u32 timeout_ms)
{
	struct submit_ctx *pack_tx_ops = &pxmitpriv->ack_tx_ops;

	pack_tx_ops->submit_time = rtw_get_current_time();
	pack_tx_ops->timeout_ms = timeout_ms;
	pack_tx_ops->status = RTW_SCTX_SUBMITTED;

	return rtw_sctx_wait(pack_tx_ops, __func__);
}

void rtw_ack_tx_done(struct xmit_priv *pxmitpriv, int status)
{
	struct submit_ctx *pack_tx_ops = &pxmitpriv->ack_tx_ops;

	if (pxmitpriv->ack_tx)
		rtw_sctx_done_err(&pack_tx_ops, status);
	else
		RTW_INFO("%s ack_tx not set\n", __func__);
}
#endif /* CONFIG_XMIT_ACK */
