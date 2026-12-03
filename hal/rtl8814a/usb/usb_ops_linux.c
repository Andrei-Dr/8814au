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
	/* a firmware report is not a dropped frame */
	if (is_c2h)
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
	case RTL8814A_RX_RUNT:
	default:
		return RTW_RX_DROP_RUNT;
	}
}

/*
 * Hand the packets of one bulk-in transfer to the stack. Every length and
 * pointer used here comes from the aggregate parser (rtl8814a_rxparse.h).
 */
int recvbuf2recvframe(PADAPTER padapter, void *ptr)
{
	u8	*pbuf;
	u8	pkt_cnt = 0;
	u8	monitor, fcs_len = 0;
	u32	transfer_len;
	union recv_frame	*precvframe = NULL;
	struct recv_priv	*precvpriv = &padapter->recvpriv;
	_queue			*pfree_recv_queue = &precvpriv->free_recv_queue;
	struct rtl8814a_rx_agg	agg;
	struct rtl8814a_rx_pkt	pkt;
	enum rtl8814a_rx_res	res;
	_pkt *pskb;

	BUILD_BUG_ON(RTL8814A_RXD_SIZE != RXDESC_SIZE);
	BUILD_BUG_ON(RTL8814A_RX_PHYST_SIZE != DRVINFO_SZ * 8);
	BUILD_BUG_ON(RTL8814A_RX_RATE_MAX != DESC_RATEVHTSS4MCS9);
	BUILD_BUG_ON(RTL8814A_RX_FCS_LEN != IEEE80211_FCS_LEN);

#ifdef CONFIG_USE_USB_BUFFER_ALLOC_RX
	pskb = NULL;
	transfer_len = ((struct recv_buf *)ptr)->transfer_len;
	pbuf = ((struct recv_buf *)ptr)->pbuf;
#else
	pskb = (_pkt *)ptr;
	transfer_len = pskb->len;
	pbuf = pskb->data;
#endif/* CONFIG_USE_USB_BUFFER_ALLOC_RX */

#ifdef CONFIG_USB_RX_AGGREGATION
	if (transfer_len > RXDESC_SIZE)
		pkt_cnt = GET_RX_STATUS_DESC_DMA_AGG_NUM_8814A(pbuf);
#endif

#ifdef CONFIG_RX_PACKET_APPEND_FCS
	if (rtw_hal_rcr_check(padapter, RCR_APPFCS))
		fcs_len = IEEE80211_FCS_LEN;
#endif
	/*
	 * Monitor mode asks the MAC for CRC/ICV-error frames (RCR_ACRC32/AICV)
	 * and flags them through radiotap; it also keeps the FCS for radiotap.
	 */
	monitor = MLME_IS_MONITOR(padapter) ? 1 : 0;
	rtl8814a_rx_agg_init(&agg, pbuf, transfer_len, fcs_len, monitor,
		monitor || padapter->registrypriv.mp_mode != 0);

	while ((res = rtl8814a_rx_agg_next(&agg, &pkt)) != RTL8814A_RX_END) {
		switch (res) {
		case RTL8814A_RX_FRAME:
		case RTL8814A_RX_C2H:
			break;
		case RTL8814A_RX_BAD_CHAIN:
			RTW_INFO("%s()-%d: RX Warning!,pkt_len<=0 or pkt_offset> transfer_len\n", __FUNCTION__, __LINE__);
			/* lengths no longer trusted: the rest of the aggregate is lost */
			rtw_rx_drop_n(precvpriv, RTW_RX_DROP_AGG_CHAIN, pkt_cnt ? pkt_cnt : 1);
			continue;
		default:
			/* a field out of range condemns this packet alone */
			rtw_rx_drop(precvpriv, rx_drop_reason(res, pkt.is_c2h));
			goto _next_frame;
		}

		precvframe = rtw_alloc_recvframe(pfree_recv_queue);
		if (precvframe == NULL) {
			/*
			 * No recv_frame left for the rest of this USB aggregate:
			 * count what is lost so it shows up in rx_dropped.
			 */
			rtw_rx_drop_n(precvpriv, RTW_RX_DROP_NO_RECVFRAME, pkt_cnt ? pkt_cnt : 1);
			RTW_INFO("%s()-%d: rtw_alloc_recvframe() failed! RX Drop!\n", __FUNCTION__, __LINE__);
			break;
		}

		_rtw_init_listhead(&precvframe->u.hdr.list);
		precvframe->u.hdr.precvbuf = NULL;	/* can't access the precvbuf for new arch. */
		precvframe->u.hdr.len = 0;

		rtl8814a_rx_fill_attrib(&precvframe->u.hdr.attrib, &pkt);

		if (rtw_os_alloc_recvframe(padapter, precvframe, (u8 *)pkt.data) == _FAIL) {
			/* no skb for this packet: drop it alone */
			rtw_free_recvframe(precvframe, pfree_recv_queue);
			rtw_rx_drop(precvpriv, RTW_RX_DROP_NO_SKB);
			goto _next_frame;
		}

		recvframe_put(precvframe, pkt.len);

		if (res == RTL8814A_RX_FRAME) {
			/* phydm takes the PHY status through a non-const pointer */
			pre_recv_entry(precvframe, (u8 *)pkt.phy_status);
		} else {
			rtw_hal_c2h_pkt_pre_hdl(padapter, precvframe->u.hdr.rx_data, pkt.len);
			rtw_free_recvframe(precvframe, pfree_recv_queue);
		}

_next_frame:
		if (pkt_cnt)
			pkt_cnt--;
	}

	return _SUCCESS;
}


void rtl8814au_xmit_tasklet(void *priv)
{
	int ret = _FALSE;
	_adapter *padapter = (_adapter *)priv;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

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

}

void rtl8814au_set_hw_type(struct dvobj_priv *pdvobj)
{
	pdvobj->HardwareType = HARDWARE_TYPE_RTL8814AU;
	RTW_INFO("CHIP TYPE: RTL8814\n");
}
