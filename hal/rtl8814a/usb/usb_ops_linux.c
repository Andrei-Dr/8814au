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
#define _HCI_OPS_OS_C_

/* #include <drv_types.h> */
#include <rtl8814a_hal.h>

#ifdef CONFIG_SUPPORT_USB_INT
void interrupt_handler_8814au(_adapter *padapter, u16 pkt_len, u8 *pbuf)
{
	HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(padapter);
	struct reportpwrstate_parm pwr_rpt;

	if (pkt_len != INTERRUPT_MSG_FORMAT_LEN) {
		RTW_INFO("%s Invalid interrupt content length (%d)!\n", __FUNCTION__, pkt_len);
		return ;
	}

	/* HISR */
	_rtw_memcpy(&(pHalData->IntArray[0]), &(pbuf[USB_INTR_CONTENT_HISR_OFFSET]), 4);
	_rtw_memcpy(&(pHalData->IntArray[1]), &(pbuf[USB_INTR_CONTENT_HISRE_OFFSET]), 4);

#if 0 /* DBG */
	{
		u32 hisr = 0 , hisr_ex = 0;
		_rtw_memcpy(&hisr, &(pHalData->IntArray[0]), 4);
		hisr = le32_to_cpu(hisr);

		_rtw_memcpy(&hisr_ex, &(pHalData->IntArray[1]), 4);
		hisr_ex = le32_to_cpu(hisr_ex);

		if ((hisr != 0) || (hisr_ex != 0))
			RTW_INFO("===> %s hisr:0x%08x ,hisr_ex:0x%08x\n", __FUNCTION__, hisr, hisr_ex);
	}
#endif


#ifdef CONFIG_LPS_LCLK
	if (pHalData->IntArray[0]  & IMR_CPWM_88E) {
		_rtw_memcpy(&pwr_rpt.state, &(pbuf[USB_INTR_CONTENT_CPWM1_OFFSET]), 1);
		/* _rtw_memcpy(&pwr_rpt.state2, &(pbuf[USB_INTR_CONTENT_CPWM2_OFFSET]), 1); */

		/* 88e's cpwm value only change BIT0, so driver need to add PS_STATE_S2 for LPS flow.		 */
		pwr_rpt.state |= PS_STATE_S2;
		_set_workitem(&(adapter_to_pwrctl(padapter)->cpwm_event));
	}
#endif/* CONFIG_LPS_LCLK */

#ifdef CONFIG_INTERRUPT_BASED_TXBCN

#ifdef CONFIG_INTERRUPT_BASED_TXBCN_EARLY_INT
	if (pHalData->IntArray[0] & IMR_BCNDMAINT0_8814A)/*only for BCN_0*/
#endif
#ifdef CONFIG_INTERRUPT_BASED_TXBCN_BCN_OK_ERR
		if (pHalData->IntArray[0] & (IMR_TBDER_88E | IMR_TBDOK_88E))
#endif
		{
#if 0
			if (pHalData->IntArray[0] & IMR_BCNDMAINT0_88E)
				RTW_INFO("%s: HISR_BCNERLY_INT\n", __func__);
			if (pHalData->IntArray[0] & IMR_TBDOK_88E)
				RTW_INFO("%s: HISR_TXBCNOK\n", __func__);
			if (pHalData->IntArray[0] & IMR_TBDER_88E)
				RTW_INFO("%s: HISR_TXBCNERR\n", __func__);
#endif
			rtw_mi_set_tx_beacon_cmd(padapter);
		}
#endif /* CONFIG_INTERRUPT_BASED_TXBCN */




#ifdef DBG_CONFIG_ERROR_DETECT_INT
	if (pHalData->IntArray[1]  & IMR_TXERR_88E)
		RTW_INFO("===> %s Tx Error Flag Interrupt Status\n", __FUNCTION__);
	if (pHalData->IntArray[1]  & IMR_RXERR_88E)
		RTW_INFO("===> %s Rx Error Flag INT Status\n", __FUNCTION__);
	if (pHalData->IntArray[1]  & IMR_TXFOVW_88E)
		RTW_INFO("===> %s Transmit FIFO Overflow\n", __FUNCTION__);
	if (pHalData->IntArray[1]  & IMR_RXFOVW_88E)
		RTW_INFO("===> %s Receive FIFO Overflow\n", __FUNCTION__);
#endif/* DBG_CONFIG_ERROR_DETECT_INT */

#ifdef CONFIG_FW_C2H_REG
	/* C2H Event */
	if (pbuf[0] != 0)
		usb_c2h_hisr_hdl(padapter, pbuf);
#endif
}
#endif /* CONFIG_SUPPORT_USB_INT */


/* the counter for a packet the aggregate parser skipped */
static enum rtw_rx_drop_reason rx_drop_reason(enum rtl8814a_rx_res res, u8 is_c2h)
{
	/*
	 * A firmware report is not a dropped frame. With the length chain
	 * broken the packet kind is as doubtful as the lengths: frames lost.
	 */
	if (is_c2h && res != RTL8814A_RX_BAD_CHAIN)
		return RTW_RX_SKIP_C2H_DESC;

	switch (res) {
	case RTL8814A_RX_BAD_DRVINFO:
		return RTW_RX_DROP_DESC_DRVINFO;
	case RTL8814A_RX_BAD_LEN:
		return RTW_RX_DROP_DESC_LEN;
	case RTL8814A_RX_BAD_RATE:
		return RTW_RX_DROP_DESC_RATE;
	case RTL8814A_RX_BAD_PHYST:
		return RTW_RX_DROP_DESC_PHYST;
	case RTL8814A_RX_CRC_ERR:
		return RTW_RX_SKIP_CRC_ERR;
	case RTL8814A_RX_ICV_ERR:
		return RTW_RX_SKIP_ICV_ERR;
	case RTL8814A_RX_BAD_CHAIN:
		return RTW_RX_DROP_AGG_CHAIN;
	case RTL8814A_RX_RUNT:
	default:
		return RTW_RX_DROP_RUNT;
	}
}

/* the URB counters exist where the skb-based RX path does (CONFIG_RTW_RX_URB_RECOVERY) */
#ifdef CONFIG_RTW_RX_URB_RECOVERY
#define rx_count_bad_head(precvpriv)	ATOMIC_INC(&(precvpriv)->rx_urb_stats.bad_head)
#else
#define rx_count_bad_head(precvpriv)	do { } while (0)
#endif

/* frames by PHY status and shift, counted in a debug build only (rtl8814a_rxparse.h) */
#ifdef CONFIG_PROC_DEBUG
#define rx_count_physt(precvpriv, pkt)	rtl8814a_rx_physt_count(&(precvpriv)->rx_physt_stat, pkt)
#else
#define rx_count_physt(precvpriv, pkt)	do { } while (0)
#endif

/*
 * Hand the packets of one bulk-in transfer to the stack. Every length and
 * pointer used here comes from the aggregate parser (rtl8814a_rxparse.h).
 * A packet that is given up is counted once, by its reason, and costs only
 * itself; what lies behind a broken length chain cannot be counted, so that
 * is one count per transfer.
 */
int recvbuf2recvframe(PADAPTER padapter, void *ptr)
{
	u8	*pbuf;
	u8	monitor, fcs_len = 0;
	u32	transfer_len;
	union recv_frame	*precvframe = NULL;
	struct recv_priv	*precvpriv = &padapter->recvpriv;
	_queue			*pfree_recv_queue = &precvpriv->free_recv_queue;
	struct rtl8814a_rx_agg	agg;
	struct rtl8814a_rx_pkt	pkt;
	enum rtl8814a_rx_res	res;
	_pkt *pskb;
	bool head = true;

	BUILD_BUG_ON(RTL8814A_RXD_SIZE != RXDESC_SIZE);
	BUILD_BUG_ON(RTL8814A_RX_PHYST_SIZE != DRVINFO_SZ * 8);
	BUILD_BUG_ON(RTL8814A_RX_RATE_MAX != DESC_RATEVHTSS4MCS9);
	BUILD_BUG_ON(RTL8814A_RX_FCS_LEN != IEEE80211_FCS_LEN);
	/* the PHY status parser reads this struct out of the driver-info span */
	BUILD_BUG_ON(sizeof(struct phy_status_rpt_8812) > RTL8814A_RX_PHYST_SIZE);
	/* rtw_rx_quality.h reads its values at the places of that struct's fields */
	BUILD_BUG_ON(RTW_RX_QUAL_PHYST_LEN > RTL8814A_RX_PHYST_SIZE);
	BUILD_BUG_ON(offsetof(struct phy_status_rpt_8812, cfosho) != RTW_RX_QUAL_OFF_CFO_SHORT);
	BUILD_BUG_ON(offsetof(struct phy_status_rpt_8812, cfotail) != RTW_RX_QUAL_OFF_CFO_TAIL);
	BUILD_BUG_ON(offsetof(struct phy_status_rpt_8812, rxevm) != RTW_RX_QUAL_OFF_EVM_AB);
	BUILD_BUG_ON(offsetof(struct phy_status_rpt_8812, rxsnr) != RTW_RX_QUAL_OFF_SNR_AB);
	BUILD_BUG_ON(offsetof(struct phy_status_rpt_8812, rxevm_cd) != RTW_RX_QUAL_OFF_EVM_CD);
	BUILD_BUG_ON(offsetof(struct phy_status_rpt_8812, csi_current) != RTW_RX_QUAL_OFF_SNR_CD);
	BUILD_BUG_ON(offsetof(struct phy_status_rpt_8812, sigevm) != RTW_RX_QUAL_OFF_SIG_EVM);
	BUILD_BUG_ON(offsetof(struct phy_status_rpt_8812, sigevm) >= RTW_RX_QUAL_PHYST_LEN);

#ifdef CONFIG_USE_USB_BUFFER_ALLOC_RX
	pskb = NULL;
	transfer_len = ((struct recv_buf *)ptr)->transfer_len;
	pbuf = ((struct recv_buf *)ptr)->pbuf;
#else
	pskb = (_pkt *)ptr;
	transfer_len = pskb->len;
	pbuf = pskb->data;
#endif/* CONFIG_USE_USB_BUFFER_ALLOC_RX */

	/* the time its completion handler dated this transfer with, none included (rtw_rx_stamp.h) */
	precvpriv->rx_walk_stamp = pskb ? pskb->tstamp : 0;

#ifdef CONFIG_RX_PACKET_APPEND_FCS
	if (rtw_hal_rcr_check(padapter, RCR_APPFCS))
		fcs_len = IEEE80211_FCS_LEN;
#endif
	/*
	 * Whether its frames get their quality values (rtw_rx_quality.h): only
	 * where the user asked and an interface takes monitor frames. Read
	 * once, so the frames of a transfer are treated alike; the parameter
	 * first, so that off, this is one test.
	 */
	precvpriv->rx_walk_qual_on = unlikely(READ_ONCE(rtw_mon_phy_quality)) && rtw_rx_qual_wanted(true, MLME_IS_MONITOR(padapter), rtw_mon_vif_takes(padapter));
	/*
	 * Monitor mode asks the MAC for ICV-error frames (RCR_AICV) and, while
	 * a monitor interface wants them, for FCS-error frames (RCR_ACRC32); it
	 * flags the latter through radiotap and keeps the FCS for radiotap.
	 */
	monitor = MLME_IS_MONITOR(padapter) ? 1 : 0;
	rtl8814a_rx_agg_init(&agg, pbuf, transfer_len, fcs_len, monitor,
		monitor || padapter->registrypriv.mp_mode != 0);
	/* the channel this transfer completed on, none for a buffer no completion handler filled (rtw_mon_rx_ch()) */
	precvpriv->rx_walk_ch = pskb ? RTW_RX_XFER_CH(pskb) : 0;

	while ((res = rtl8814a_rx_agg_next(&agg, &pkt)) != RTL8814A_RX_END) {
		/*
		 * A transfer that does not start with a packet. One that goes
		 * on from a transfer that filled its buffer never gets here
		 * (rx_urb_after_full), so this is a cause not known yet. Its
		 * packets are still counted by their reasons below.
		 */
		if (head && rtl8814a_rx_res_not_desc(res))
			rx_count_bad_head(precvpriv);
		head = false;
		if (res == RTL8814A_RX_C2H) {
			/* a firmware report is handled where it lies, or copied by its handler */
			rtw_hal_c2h_pkt_pre_hdl(padapter, (u8 *)pkt.data, pkt.len);
			continue;
		}
		if (res != RTL8814A_RX_FRAME) {
			rtw_rx_drop(precvpriv, rx_drop_reason(res, pkt.is_c2h));
			continue;
		}
		rx_count_physt(precvpriv, &pkt);

		precvframe = rtw_alloc_recvframe_rx(precvpriv);
		if (precvframe == NULL) {
			rtw_rx_drop(precvpriv, RTW_RX_DROP_NO_RECVFRAME);
			continue;
		}

		_rtw_init_listhead(&precvframe->u.hdr.list);
		precvframe->u.hdr.precvbuf = NULL;	/* can't access the precvbuf for new arch. */
		precvframe->u.hdr.len = 0;

		rtl8814a_rx_fill_attrib(&precvframe->u.hdr.attrib, &pkt);

		if (rtw_os_alloc_recvframe(padapter, precvframe, (u8 *)pkt.data) == _FAIL) {
			rtw_free_recvframe(precvframe, pfree_recv_queue);
			rtw_rx_drop(precvpriv, RTW_RX_DROP_NO_SKB);
			continue;
		}

		recvframe_put(precvframe, pkt.len);

		/* off, this test is all a frame pays; on, every frame's values are written, none for one without a PHY status */
		if (unlikely(precvpriv->rx_walk_qual_on))
			rtw_rx_qual_decode(pkt.phy_status, precvframe->u.hdr.attrib.data_rate,
					   GET_HAL_DATA(padapter)->odmpriv.rx_ant_status, &precvpriv->rx_walk_qual);

		/* phydm takes the PHY status through a non-const pointer */
		pre_recv_entry(precvframe, (u8 *)pkt.phy_status);
	}

	return _SUCCESS;
}


void rtl8814au_xmit_tasklet(unsigned long priv)
{
	int ret = _FALSE;
	_adapter *padapter = (_adapter *)priv;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	_irqL irqL;
	s32 pending;

#ifdef CONFIG_USB_TX_AGGREGATION
	rtl8814au_mgnt_agg_flush(padapter);
#endif
	/* then the injected frames that waited for a management buffer: behind the ones that collected */
	rtw_mon_pend_drain(padapter);

	/*
	 * The rest is for data frames. A run that was started for injected
	 * frames alone (a management buffer came back: rtw_free_xmitbuf_ext())
	 * finds none on an interface that only injects, and the loop below
	 * would take a data xmit buffer, find no frame and give the buffer
	 * back, once per run. The loop takes its frames from the four queues
	 * this test reads and nowhere else (rtw_dequeue_xframe()).
	 *
	 * A frame that is queued behind this test is where a frame queued
	 * just behind the loop's last pass has always been. It is sent by the
	 * run its queuing starts: pre_xmitframe() starts one for a frame it
	 * holds for the tasklet or queues behind a run in progress, and tests
	 * the count of free buffers for one it queues for want of a buffer.
	 * Or by the run that is owed to what it was queued behind: frames of
	 * its station that already wait, a pending channel switch, a station
	 * that is linking.
	 *
	 * Those runs are started without a look at the queues
	 * (rtw_mi_linking_done_xmit()), after the change of state that ends the
	 * wait, and pre_xmitframe() reads that state and queues its frame under
	 * the xmit lock. So the queues are tested here under that lock: a frame
	 * queued in a critical section ahead of this test is seen, and a sender
	 * whose critical section comes after it reads the state the run was
	 * started for and does not queue behind it. Read without the lock, the
	 * test could run ahead of a frame queued by a sender that had read the
	 * old state, and the frame stayed in its queue until something else
	 * started the tasklet.
	 */
	_enter_critical_bh(&pxmitpriv->lock, &irqL);
	pending = rtw_txframes_pending(padapter);
	_exit_critical_bh(&pxmitpriv->lock, &irqL);
	if (!pending)
		return;

	/*
	 * A data frame got its PN at the transmit entry; it gets its sequence
	 * number when it is copied into the xmit buffer. A frame sent from the
	 * transmit entry on another CPU while this run holds frames it took
	 * off the queues would be numbered before them: a lower sequence
	 * number with a higher PN, and the receiver drops the frame numbered
	 * after it as a replay, with or without a block-ack session.
	 * pre_xmitframe() queues behind this run instead. The mark is set
	 * before the first frame is taken, which needs the lock
	 * pre_xmitframe() tests it under.
	 */
	WRITE_ONCE(pxmitpriv->xmit_draining, 1);

	/* the read section a free's grace period waits for (rtw_sta_reap_work()), over the run */
	rtw_rcu_read_lock();
	while (1) {
		if (RTW_CANNOT_TX(padapter)) {
			RTW_INFO("xmit_tasklet => bDriverStopped or bSurpriseRemoved or bWritePortCancel\n");
			break;
		}

		if (rtw_xmit_ac_blocked(padapter) == _TRUE)
			break;

		ret = rtl8814au_xmitframe_complete(padapter, pxmitpriv, NULL);

		if (ret == _FALSE)
			break;

	}
	rtw_rcu_read_unlock();

	/*
	 * Every frame of this run is numbered by now. A frame queued behind
	 * the run has started the tasklet again.
	 */
	smp_store_release(&pxmitpriv->xmit_draining, 0);

}

void rtl8814au_set_hw_type(struct dvobj_priv *pdvobj)
{
	pdvobj->HardwareType = HARDWARE_TYPE_RTL8814AU;
	RTW_INFO("CHIP TYPE: RTL8814\n");
}
