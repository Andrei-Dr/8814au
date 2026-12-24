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
#define _RTL8814AU_XMIT_C_

/* #include <drv_types.h> */
#include <rtl8814a_hal.h>


/*
 * Injected frames that share a USB transfer (rtl8814au_mgnt_agg_open() and
 * the functions after it). One transfer per frame costs the host a URB and
 * its interrupt for each frame. While this many management buffers are in
 * flight, the next frame is kept as the first of a transfer that collects
 * the frames behind it; with fewer in flight every frame goes out alone and
 * at once, exactly as before, unless the hold is on (module parameter
 * rtw_inject_hold_us): then a frame that follows the one before it closely
 * is kept for that long at most, whatever is in flight.
 */
#define RTL8814AU_MGNT_AGG_INFLIGHT	2

s32	rtl8814au_init_xmit_priv(_adapter *padapter)
{
	struct xmit_priv	*pxmitpriv = &padapter->xmitpriv;
	HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(padapter);

#ifdef PLATFORM_LINUX
	tasklet_init(&pxmitpriv->xmit_tasklet,
		     rtl8814au_xmit_tasklet,
		     (unsigned long)padapter);
#endif
#ifdef CONFIG_USB_TX_AGGREGATION
	/* injected frames share a transfer from this many in flight (rtl8814au_mgnt_agg_open()) */
	pxmitpriv->mon_agg_inflight = RTL8814AU_MGNT_AGG_INFLIGHT;
#endif
#ifdef CONFIG_TX_EARLY_MODE
	pHalData->bEarlyModeEnable = padapter->registrypriv.early_mode;
#endif

	return _SUCCESS;
}

/*
 * Called by _rtw_free_xmit_priv() first, after only the injection hold timer
 * (RTW_MON_AGG_HOLD) is canceled; it then frees the locks, the frames and the
 * buffers the xmit tasklet and the bulk-out completions work on. Neither may
 * run or be pending past this point.
 *
 * The first kill waits out a tasklet run that started before the driver was
 * stopped and may still submit a transfer. Poisoning the URBs then waits out
 * every completion and makes the USB core refuse any later submit, so no
 * transfer can complete into freed buffers. A completion starts the tasklet
 * when frames are queued, and so does the buffer free on its way: the second
 * kill waits out that run, which can send nothing. Nothing starts the tasklet
 * after that: the callers' teardown has stopped the senders (net devices
 * unregistered, command thread stopped, rtw_cancel_all_timer(), the hold
 * timer canceled, receive stopped).
 */
void	rtl8814au_free_xmit_priv(_adapter *padapter)
{
#ifdef PLATFORM_LINUX
	struct xmit_priv	*pxmitpriv = &padapter->xmitpriv;

	tasklet_kill(&pxmitpriv->xmit_tasklet);
	usb_write_port_kill(padapter, true);
	tasklet_kill(&pxmitpriv->xmit_tasklet);
#endif
}

/*
 * Descriptor settings an injected frame takes from its radiotap header
 * instead of the management defaults (rtw_monitor_xmit_entry).
 */
static void rtl8814au_fill_txdesc_inject(PADAPTER padapter, struct pkt_attrib *pattrib, u8 *ptxdesc)
{
	/* the requested rate on every attempt: no fallback below it */
	SET_TX_DESC_DISABLE_FB_8814A(ptxdesc, 1);

	/*
	 * 20 MHz frames keep the descriptor's primary-channel default, unless
	 * the frame asked for a sub-channel of the tuned channel; a wider one
	 * goes on the primary channel's part of it unless it asked likewise
	 */
	if (pattrib->bwmode != CHANNEL_WIDTH_20 || pattrib->inject.sc) {
		SET_TX_DESC_DATA_BW_8814A(ptxdesc, BWMapping_8814(padapter, pattrib));
		SET_TX_DESC_DATA_SC_8814A(ptxdesc, pattrib->inject.sc ? pattrib->inject.sc :
					  SCMapping_8814(padapter, pattrib));
	}

	/*
	 * RTS/CTS or CTS-to-self ahead of the frame, as the radiotap header
	 * asked: the rates the driver's own protected frames use (24 Mb/s,
	 * falling back to 6 Mb/s on 5 GHz and to 1 Mb/s on 2.4 GHz), by the
	 * band the radio is on.
	 */
	if (pattrib->vcs_mode == RTS_CTS || pattrib->vcs_mode == CTS_TO_SELF) {
		if (pattrib->vcs_mode == RTS_CTS)
			SET_TX_DESC_RTS_ENABLE_8814A(ptxdesc, 1);
		else
			SET_TX_DESC_CTS2SELF_8814A(ptxdesc, 1);
		SET_TX_DESC_RTS_RATE_8814A(ptxdesc, DESC_RATE24M);
		SET_TX_DESC_RTS_RATE_FB_LIMIT_8814A(ptxdesc,
			GET_HAL_DATA(padapter)->current_band_type == BAND_ON_5G ? 4 : 0);
	}
	/* DATA_SHORT is the short guard interval for HT and VHT rates */
	if (pattrib->sgi)
		SET_TX_DESC_DATA_SHORT_8814A(ptxdesc, 1);
	if (pattrib->ldpc)
		SET_TX_DESC_DATA_LDPC_8814A(ptxdesc, 1);
	if (pattrib->stbc)
		SET_TX_DESC_DATA_STBC_8814A(ptxdesc, 1);

	SET_TX_DESC_RETRY_LIMIT_ENABLE_8814A(ptxdesc, 1);
	SET_TX_DESC_DATA_RETRY_LIMIT_8814A(ptxdesc, pattrib->inject.retry_limit);
}

static s32 update_txdesc(struct xmit_frame *pxmitframe, u8 *pmem, s32 sz , u8 bagg_pkt)
{
	int	pull = 0;
	uint	qsel;
	u8 data_rate, pwr_status, offset;
	_adapter			*padapter = pxmitframe->padapter;
	struct mlme_priv	*pmlmepriv = &padapter->mlmepriv;
	struct pkt_attrib	*pattrib = &pxmitframe->attrib;
	HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(padapter);
	u8	*ptxdesc =  pmem;
	struct mlme_ext_priv	*pmlmeext = &padapter->mlmeextpriv;
	struct mlme_ext_info	*pmlmeinfo = &(pmlmeext->mlmext_info);
	sint	bmcst = IS_MCAST(pattrib->ra);
	u16				SWDefineContent = 0x0;
	u8				DriverFixedRate = 0x0;

#ifndef CONFIG_USE_USB_BUFFER_ALLOC_TX
	if (padapter->registrypriv.mp_mode == 0) {
		if ((PACKET_OFFSET_SZ != 0) && (!bagg_pkt) && (rtw_usb_bulk_size_boundary(padapter, TXDESC_SIZE + sz) == _FALSE)) {
			ptxdesc = (pmem + PACKET_OFFSET_SZ);
			/* RTW_INFO("==> non-agg-pkt,shift pointer...\n"); */
			pull = 1;
		}
	}
#endif /* CONFIG_USE_USB_BUFFER_ALLOC_TX */

	_rtw_memset(ptxdesc, 0, TXDESC_SIZE);

	/* 4 offset 0 */
	/* SET_TX_DESC_FIRST_SEG_8812(ptxdesc, 1); */
	SET_TX_DESC_LAST_SEG_8814A(ptxdesc, 1);
	/* SET_TX_DESC_OWN_8812(ptxdesc, 1); */

	/* RTW_INFO("%s==> pkt_len=%d,bagg_pkt=%02x\n",__FUNCTION__,sz,bagg_pkt); */
	SET_TX_DESC_PKT_SIZE_8814A(ptxdesc, sz);

	offset = TXDESC_SIZE + OFFSET_SZ;

#ifdef CONFIG_TX_EARLY_MODE
	if (bagg_pkt) {
		offset += EARLY_MODE_INFO_SIZE ;/* 0x28			 */
	}
#endif
	/* RTW_INFO("%s==>offset(0x%02x)\n",__FUNCTION__,offset); */
	SET_TX_DESC_OFFSET_8814A(ptxdesc, offset);

	if (bmcst)
		SET_TX_DESC_BMC_8814A(ptxdesc, 1);

#ifndef CONFIG_USE_USB_BUFFER_ALLOC_TX
	if (padapter->registrypriv.mp_mode == 0) {
		if ((PACKET_OFFSET_SZ != 0) && (!bagg_pkt)) {
			if ((pull) && (pxmitframe->pkt_offset > 0))
				pxmitframe->pkt_offset = pxmitframe->pkt_offset - 1;
		}
	}
#endif

	/* RTW_INFO("%s, pkt_offset=0x%02x\n",__FUNCTION__,pxmitframe->pkt_offset); */
	/* pkt_offset, unit:8 bytes padding */
	if (pxmitframe->pkt_offset > 0)
		SET_TX_DESC_PKT_OFFSET_8814A(ptxdesc, pxmitframe->pkt_offset);

	SET_TX_DESC_MACID_8814A(ptxdesc, pattrib->mac_id);
	SET_TX_DESC_RATE_ID_8814A(ptxdesc, pattrib->raid);

	SET_TX_DESC_QUEUE_SEL_8814A(ptxdesc,  pattrib->qsel);

	/* offset 12 */

	/* injected frames keep the sequence number they carry */
	if (!pattrib->qos_en && !pattrib->inject.keep_seq) {
		/* HW sequence, to fix to use 0 queue. todo: 4AC packets to use auto queue select */
		SET_TX_DESC_HWSEQ_EN_8814A(ptxdesc, 1); /* Hw set sequence number */
		SET_TX_DESC_EN_HWEXSEQ_8814A(ptxdesc, 0);
		SET_TX_DESC_DISQSELSEQ_8814A(ptxdesc, 1);
		SET_TX_DESC_HW_SSN_SEL_8814A(ptxdesc, 0);
	} else {
		SET_TX_DESC_SEQ_8814A(ptxdesc, pattrib->seqnum);
	}
	if ((pxmitframe->frame_tag & 0x0f) == DATA_FRAMETAG) {
		/* RTW_INFO("pxmitframe->frame_tag == DATA_FRAMETAG\n");		 */

		rtl8814a_fill_txdesc_sectype(pattrib, ptxdesc);
#if defined(CONFIG_CONCURRENT_MODE)
		if (bmcst)
			fill_txdesc_force_bmc_camid(pattrib, ptxdesc);
#endif

		/* offset 20 */
#ifdef CONFIG_USB_TX_AGGREGATION
		if (pxmitframe->agg_num > 1) {
			/* RTW_INFO("%s agg_num:%d\n",__FUNCTION__,pxmitframe->agg_num ); */
			SET_TX_DESC_USB_TXAGG_NUM_8814A(ptxdesc, pxmitframe->agg_num);
		}
#endif /* CONFIG_USB_TX_AGGREGATION */

		rtl8814a_fill_txdesc_vcs(padapter, pattrib, ptxdesc);

		if ((pattrib->ether_type != 0x888e) &&
		    (pattrib->ether_type != 0x0806) &&
		    (pattrib->ether_type != 0x88b4) &&
		    (pattrib->dhcp_pkt != 1)
#ifdef CONFIG_AUTO_AP_MODE
		    && (pattrib->pctrl != _TRUE)
#endif
		   ) {
			/* Non EAP & ARP & DHCP type data packet */

			if (pattrib->ampdu_en == _TRUE) {
				SET_TX_DESC_AGG_ENABLE_8814A(ptxdesc, 1);
				SET_TX_DESC_MAX_AGG_NUM_8814A(ptxdesc, 0x1f);
				/* Set A-MPDU aggregation. */
				SET_TX_DESC_AMPDU_DENSITY_8814A(ptxdesc, pattrib->ampdu_spacing);
			} else
				SET_TX_DESC_BK_8814A(ptxdesc, 1);

			rtl8814a_fill_txdesc_phy(padapter, pattrib, ptxdesc);

			/* compatibility for MCC consideration, use pmlmeext->cur_channel */
			if (pmlmeext->cur_channel > 14)
				/* for 5G. OFMD 6M */
				SET_TX_DESC_DATA_RATE_FB_LIMIT_8814A(ptxdesc, 4);
			else
				/* for 2.4G CCK 1M */
				SET_TX_DESC_DATA_RATE_FB_LIMIT_8814A(ptxdesc, 0);

			if (pHalData->fw_ractrl == _FALSE) {
				/*
				 * an id without a row in the table (macid_ctl->num,
				 * of an entry that has no id of its own) sends as a
				 * row that no station registered does
				 */
				u8 ini_rate = pattrib->mac_id < MACID_NUM_SW_LIMIT ? pHalData->INIDATA_RATE[pattrib->mac_id] : 0;

				SET_TX_DESC_USE_RATE_8814A(ptxdesc, 1);
				DriverFixedRate = 0x01;

				if (ini_rate & BIT(7))
					SET_TX_DESC_DATA_SHORT_8814A(ptxdesc,	1);

				SET_TX_DESC_TX_RATE_8814A(ptxdesc, (ini_rate & 0x7F));
			}
			if (bmcst) {
				DriverFixedRate = 0x01;
				fill_txdesc_bmc_tx_rate(pattrib, ptxdesc);
			}

			if (padapter->fix_rate != 0xFF) { /* modify data rate by iwpriv */
				SET_TX_DESC_USE_RATE_8814A(ptxdesc, 1);
				DriverFixedRate = 0x01;
				if (padapter->fix_rate & BIT(7))
					SET_TX_DESC_DATA_SHORT_8814A(ptxdesc,	1);

				SET_TX_DESC_TX_RATE_8814A(ptxdesc, (padapter->fix_rate & 0x7F));
				if (!padapter->data_fb)
					SET_TX_DESC_DISABLE_FB_8814A(ptxdesc, 1);
			}

			if (pattrib->ldpc)
				SET_TX_DESC_DATA_LDPC_8814A(ptxdesc, 1);
			if (pattrib->stbc)
				SET_TX_DESC_DATA_STBC_8814A(ptxdesc, 1);

			/* work arond before fixing RA */
			/* SET_TX_DESC_USE_RATE_8814A(ptxdesc, 1); */
			/* SET_TX_DESC_TX_RATE_8814A(ptxdesc, 0x10); */
		} else {
			/* EAP data packet and ARP packet and DHCP. */
			/* Use the 1M data rate to send the EAP/ARP packet. */
			/* This will maybe make the handshake smooth. */

			SET_TX_DESC_USE_RATE_8814A(ptxdesc, 1);
			DriverFixedRate = 0x01;
			SET_TX_DESC_BK_8814A(ptxdesc, 1);

			/* HW will ignore this setting if the transmission rate is legacy OFDM. */
			if (pmlmeinfo->preamble_mode == PREAMBLE_SHORT)
				SET_TX_DESC_DATA_SHORT_8814A(ptxdesc, 1);
#ifdef CONFIG_IP_R_MONITOR
			if((pattrib->ether_type == ETH_P_ARP) &&
				(IsSupportedTxOFDM(padapter->registrypriv.wireless_mode))) {
				SET_TX_DESC_TX_RATE_8814A(ptxdesc, MRateToHwRate(IEEE80211_OFDM_RATE_6MB));
				#ifdef DBG_IP_R_MONITOR
				RTW_INFO(FUNC_ADPT_FMT ": SP Packet(0x%04X) rate=0x%x SeqNum = %d\n",
					FUNC_ADPT_ARG(padapter), pattrib->ether_type, MRateToHwRate(pmlmeext->tx_rate), pattrib->seqnum);
				#endif/*DBG_IP_R_MONITOR*/
			 } else
#endif/*CONFIG_IP_R_MONITOR*/
				SET_TX_DESC_TX_RATE_8814A(ptxdesc, MRateToHwRate(pmlmeext->tx_rate));
		}

	} else if ((pxmitframe->frame_tag & 0x0f) == MGNT_FRAMETAG) {
		/* RTW_INFO("pxmitframe->frame_tag == MGNT_FRAMETAG\n");	 */

		SET_TX_DESC_USE_RATE_8814A(ptxdesc, 1);
		DriverFixedRate = 0x01;

		SET_TX_DESC_TX_RATE_8814A(ptxdesc, MRateToHwRate(pattrib->rate));

#ifdef CONFIG_USB_TX_AGGREGATION
		/* injected frames that share a transfer: the first descriptor says how many */
		if (pxmitframe->agg_num > 1)
			SET_TX_DESC_USB_TXAGG_NUM_8814A(ptxdesc, pxmitframe->agg_num);
#endif

		if (pattrib->inject.injected)
			rtl8814au_fill_txdesc_inject(padapter, pattrib, ptxdesc);
		else
#ifdef CONFIG_BEAMFORMING
		/* VHT NDPA or HT NDPA Packet for Beamformer. */
		if ((pattrib->subtype == WIFI_NDPA) ||
		    ((pattrib->subtype == WIFI_ACTION_NOACK) && (pattrib->order == 1))) {
			SET_TX_DESC_NAV_USE_HDR_8814A(ptxdesc, 1);

			SET_TX_DESC_DATA_BW_8814A(ptxdesc, BWMapping_8814(padapter, pattrib));
			SET_TX_DESC_RTS_SC_8814A(ptxdesc, SCMapping_8814(padapter, pattrib));

			SET_TX_DESC_RETRY_LIMIT_ENABLE_8814A(ptxdesc, 1);
			SET_TX_DESC_DATA_RETRY_LIMIT_8814A(ptxdesc, 5);
			SET_TX_DESC_DISABLE_FB_8814A(ptxdesc, 1);

			/* if(pattrib->rts_cca) */
			/* { */
			/*	SET_TX_DESC_NDPA_8812(ptxdesc, 2); */
			/* }	 */
			/* else */
			{
				SET_TX_DESC_NDPA_8814A(ptxdesc, 1);
			}
		} else
#endif
		{
			SET_TX_DESC_RETRY_LIMIT_ENABLE_8814A(ptxdesc, 1);
			if (pattrib->retry_ctrl == _TRUE)
				SET_TX_DESC_DATA_RETRY_LIMIT_8814A(ptxdesc, 6);
			else
				SET_TX_DESC_DATA_RETRY_LIMIT_8814A(ptxdesc, 12);
		}

#ifdef CONFIG_XMIT_ACK
		/* CCX-TXRPT ack for xmit mgmt frames. */
		if (pxmitframe->ack_report) {
			SET_TX_DESC_SPE_RPT_8814A(ptxdesc, 1);
#ifdef DBG_CCX
			RTW_INFO("%s set tx report\n", __func__);
#endif
		}
#endif /* CONFIG_XMIT_ACK */
	} else if ((pxmitframe->frame_tag & 0x0f) == TXAGG_FRAMETAG)
		RTW_INFO("pxmitframe->frame_tag == TXAGG_FRAMETAG\n");
#ifdef CONFIG_MP_INCLUDED
	else if (((pxmitframe->frame_tag & 0x0f) == MP_FRAMETAG) &&
		 (padapter->registrypriv.mp_mode == 1))
		fill_txdesc_for_mp(padapter, ptxdesc);
#endif
	else {
		RTW_INFO("pxmitframe->frame_tag = %d\n", pxmitframe->frame_tag);

		SET_TX_DESC_USE_RATE_8814A(ptxdesc, 1);
		DriverFixedRate = 0x01;
		SET_TX_DESC_TX_RATE_8814A(ptxdesc, MRateToHwRate(pmlmeext->tx_rate));
	}
	if (DriverFixedRate)
		SWDefineContent |= 0x01;
	SET_TX_DESC_SW_DEFINE_8814A(ptxdesc,  SWDefineContent);

#ifdef CONFIG_ANTENNA_DIVERSITY
	if (!bmcst && pattrib->psta)
		odm_set_tx_ant_by_tx_info(adapter_to_phydm(padapter), ptxdesc, pattrib->psta->cmn.mac_id);
#endif

#ifdef CONFIG_BEAMFORMING
	SET_TX_DESC_GID_8814A(ptxdesc, pattrib->txbf_g_id);
	SET_TX_DESC_PAID_8814A(ptxdesc, pattrib->txbf_p_aid);
#endif
	rtl8814a_cal_txdesc_chksum(ptxdesc);
	_dbg_dump_tx_info(padapter, pxmitframe->frame_tag, ptxdesc);
	return pull;
}


#ifdef CONFIG_XMIT_THREAD_MODE
/*
 * Description
 *	Transmit xmitbuf to hardware tx fifo
 *
 * Return
 *	_SUCCESS	ok
 *	_FAIL		something error
 */
s32 rtl8814au_xmit_buf_handler(PADAPTER padapter)
{
	PHAL_DATA_TYPE phal;
	struct xmit_priv *pxmitpriv;
	struct xmit_buf *pxmitbuf;
	struct xmit_frame *pxmitframe;
	s32 ret;


	phal = GET_HAL_DATA(padapter);
	pxmitpriv = &padapter->xmitpriv;

	ret = _rtw_down_sema(&pxmitpriv->xmit_sema);
	if (_FAIL == ret) {
		return _FAIL;
	}

	if (RTW_CANNOT_RUN(padapter)) {
			 return _FAIL;
	}

	if (rtw_mi_check_pending_xmitbuf(padapter) == 0)
		return _SUCCESS;

#ifdef CONFIG_LPS_LCLK
	ret = rtw_register_tx_alive(padapter);
	if (ret != _SUCCESS) {
		return _SUCCESS;
	}
#endif /* CONFIG_LPS_LCLK */

	do {
		pxmitbuf = dequeue_pending_xmitbuf(pxmitpriv);
		if (pxmitbuf == NULL)
			break;

		pxmitframe = (struct xmit_frame *) pxmitbuf->priv_data;
		rtw_write_port(padapter, pxmitbuf->ff_hwaddr, pxmitbuf->len, (unsigned char *)pxmitbuf);
		rtw_free_xmitframe(pxmitpriv, pxmitframe);

	} while (1);

#ifdef CONFIG_LPS_LCLK
	rtw_unregister_tx_alive(padapter);
#endif /* CONFIG_LPS_LCLK */

	return _SUCCESS;
}
#endif /* CONFIG_XMIT_THREAD_MODE */


/*
 * A frame rtw_dump_xframe() drops for coming in more than one fragment. The
 * test runs for every frame, in softirq context, so the log gets the first
 * such frame of each adapter as a backtrace and every later one as a line,
 * as many as the rate limit of this site lets through. Each line has the
 * fragment count and the adapter's total (xmit_priv.tx_frag_drop): a later
 * frame of another cause, or of another adapter, still shows.
 */
static void rtw_dump_xframe_frag_drop(_adapter *padapter, unsigned int nr_frags)
{
	int n = ATOMIC_INC_RETURN(&padapter->xmitpriv.tx_frag_drop);
#ifdef PLATFORM_LINUX
	static DEFINE_RATELIMIT_STATE(rs, 5 * HZ, 10);

	if (WARN(n == 1, DRIVER_PREFIX FUNC_ADPT_FMT " drop a frame of %u fragments\n",
		 FUNC_ADPT_ARG(padapter), nr_frags))
		return;
	if (__ratelimit(&rs))
		pr_warn(DRIVER_PREFIX FUNC_ADPT_FMT " drop a frame of %u fragments, %d on this interface\n",
			FUNC_ADPT_ARG(padapter), nr_frags, n);
#else
	(void)n;
	(void)nr_frags;
#endif
}

/*
 * For a data frame sent alone or a management frame: one MPDU, one transfer.
 *
 * An xmit buffer has one URB in use (usb_write_port() takes pxmit_urb[0]) and
 * is freed by that URB's completion, or by usb_write_port() when it could not
 * submit. It can carry one transfer at a time, so a frame coalesced into more
 * than one fragment cannot be sent from here: a second write on the buffer
 * would refill a URB in flight and free the buffer twice. No sender builds
 * such a frame (rtw_xmitframe_coalesce() refuses it); one that did would be
 * dropped here with its buffer.
 *
 * The result of the write is not reported: rtw_write_port() has freed the
 * buffer on failure, and callers that count a refused frame test the TX state
 * themselves before the call (rtw_monitor_xmit_entry()).
 */
static s32 rtw_dump_xframe(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	int sz, w_sz, pull = 0;
	u8 *mem_addr;
	u32 ff_hwaddr;
	struct xmit_buf *pxmitbuf = pxmitframe->pxmitbuf;
	struct pkt_attrib *pattrib = &pxmitframe->attrib;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

	if (pattrib->nr_frags != 1) {
		/* counted per adapter and logged so that a later one still shows; each counts in tx_drop too */
		rtw_dump_xframe_frag_drop(padapter, pattrib->nr_frags);
		rtw_free_xmitbuf(pxmitpriv, pxmitbuf);
		rtw_free_xmitframe(pxmitpriv, pxmitframe);
		pxmitpriv->tx_drop++;
		return _FAIL;
	}

#ifdef CONFIG_80211N_HT
	if ((pxmitframe->frame_tag == DATA_FRAMETAG) &&
	    (pxmitframe->attrib.ether_type != 0x0806) &&
	    (pxmitframe->attrib.ether_type != 0x888e) &&
	    (pxmitframe->attrib.ether_type != 0x88b4) &&
	    (pxmitframe->attrib.dhcp_pkt != 1))
		rtw_issue_addbareq_cmd(padapter, pxmitframe);
#endif /* CONFIG_80211N_HT */
	mem_addr = pxmitframe->buf_addr;

	sz = pattrib->last_txcmdsz;

	pull = update_txdesc(pxmitframe, mem_addr, sz, _FALSE);

	if (pull) {
		mem_addr += PACKET_OFFSET_SZ; /* pull txdesc head */

		pxmitframe->buf_addr = mem_addr;

		w_sz = sz + TXDESC_SIZE;
	} else
		w_sz = sz + TXDESC_SIZE + PACKET_OFFSET_SZ;

	ff_hwaddr = rtw_get_ff_hwaddr(pxmitframe);

#ifdef CONFIG_XMIT_THREAD_MODE
	pxmitbuf->len = w_sz;
	pxmitbuf->ff_hwaddr = ff_hwaddr;

	if (pxmitframe->attrib.qsel == QSLT_BEACON)
		/* download rsvd page*/
		rtw_write_port(padapter, ff_hwaddr, w_sz, (u8 *)pxmitbuf);
	else
		enqueue_pending_xmitbuf(pxmitpriv, pxmitbuf);
#else
	rtw_write_port(padapter, ff_hwaddr, w_sz, (unsigned char *)pxmitbuf);
#endif
	rtw_count_tx_stats(padapter, pxmitframe, sz);

#ifdef CONFIG_XMIT_THREAD_MODE
	if (pxmitframe->attrib.qsel == QSLT_BEACON)
#endif
	rtw_free_xmitframe(pxmitpriv, pxmitframe);

	return _SUCCESS;
}

#ifdef CONFIG_USB_TX_AGGREGATION
#define IDEA_CONDITION 1	/* check all packets before enqueue */
s32 rtl8814au_xmitframe_complete(_adapter *padapter, struct xmit_priv *pxmitpriv, struct xmit_buf *pxmitbuf)
{
	HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(padapter);
	struct xmit_frame *pxmitframe = NULL;
	struct xmit_frame *pfirstframe = NULL;

	/* aggregate variable */
	struct hw_xmit *phwxmit;
	struct sta_info *psta = NULL;
	struct tx_servq *ptxservq = NULL;

	_irqL irqL;
	_list *xmitframe_plist = NULL, *xmitframe_phead = NULL;

	u32	pbuf;	/* next pkt address */
	u32	pbuf_tail;	/* last pkt tail */
	u32	len;	/* packet length, except TXDESC_SIZE and PKT_OFFSET */

	u32	bulkSize = pHalData->UsbBulkOutSize;
	u8	descCount;
	u32	bulkPtr;

	/* dump frame variable */
	u32 ff_hwaddr;

	_list *sta_plist, *sta_phead;
	u8 single_sta_in_queue = _FALSE;

#ifndef IDEA_CONDITION
	int res = _SUCCESS;
#endif



	/* check xmitbuffer is ok */
	if (pxmitbuf == NULL) {
		pxmitbuf = rtw_alloc_xmitbuf(pxmitpriv);
		if (pxmitbuf == NULL) {
			/* RTW_INFO("%s #1, connot alloc xmitbuf!!!!\n",__FUNCTION__); */
			return _FALSE;
		}
	}

	/* RTW_INFO("%s =====================================\n",__FUNCTION__); */
	/* 3 1. pick up first frame */
	do {
		rtw_free_xmitframe(pxmitpriv, pxmitframe);

		pxmitframe = rtw_dequeue_xframe(pxmitpriv, pxmitpriv->hwxmits, pxmitpriv->hwxmit_entry);
		if (pxmitframe == NULL) {
			/* no more xmit frame, release xmit buffer */
			/* RTW_INFO("no more xmit frame ,return\n"); */
			rtw_free_xmitbuf(pxmitpriv, pxmitbuf);
			return _FALSE;
		}

#ifndef IDEA_CONDITION
		if (pxmitframe->frame_tag != DATA_FRAMETAG) {
			/*			rtw_free_xmitframe(pxmitpriv, pxmitframe); */
			continue;
		}

		/* TID 0~15 */
		if ((pxmitframe->attrib.priority < 0) ||
		    (pxmitframe->attrib.priority > 15)) {
			/*			rtw_free_xmitframe(pxmitpriv, pxmitframe); */
			continue;
		}
#endif
		/* RTW_INFO("==> pxmitframe->attrib.priority:%d\n",pxmitframe->attrib.priority); */
		pxmitframe->pxmitbuf = pxmitbuf;
		pxmitframe->buf_addr = pxmitbuf->pbuf;
		pxmitbuf->priv_data = pxmitframe;

		pxmitframe->agg_num = 1; /* alloc xmitframe should assign to 1. */
#ifdef CONFIG_TX_EARLY_MODE
		pxmitframe->pkt_offset = (PACKET_OFFSET_SZ / 8) + 1; /* 2; */ /* first frame of aggregation, reserve one offset for EM info ,another for usb bulk-out block check */
#else
		pxmitframe->pkt_offset = (PACKET_OFFSET_SZ / 8); /* 1; */ /* first frame of aggregation, reserve offset */
#endif

		if (rtw_xmitframe_coalesce(padapter, pxmitframe->pkt, pxmitframe) == _FALSE) {
			RTW_INFO("%s coalesce 1st xmitframe failed\n", __FUNCTION__);
			continue;
		}


		/* always return ndis_packet after rtw_xmitframe_coalesce */
		rtw_os_xmit_complete(padapter, pxmitframe);

		break;
	} while (1);

	/* 3 2. aggregate same priority and same DA(AP or STA) frames */
	pfirstframe = pxmitframe;
	len = rtw_wlan_pkt_size(pfirstframe) + TXDESC_SIZE + (pfirstframe->pkt_offset * PACKET_OFFSET_SZ);
	pbuf_tail = len;
	pbuf = _RND8(pbuf_tail);

	/* check pkt amount in one bulk */
	descCount = 0;
	bulkPtr = bulkSize;
	if (pbuf < bulkPtr)
		descCount++;
	if (descCount == pHalData->UsbTxAggDescNum)
		goto agg_end;
	else {
		descCount = 0;
		bulkPtr = ((pbuf / bulkSize) + 1) * bulkSize; /* round to next bulkSize */
	}

	/* dequeue same priority packet from station tx queue */
	psta = pfirstframe->attrib.psta;
	switch (pfirstframe->attrib.priority) {
	case 1:
	case 2:
		ptxservq = &(psta->sta_xmitpriv.bk_q);
		phwxmit = pxmitpriv->hwxmits + 3;
		break;

	case 4:
	case 5:
		ptxservq = &(psta->sta_xmitpriv.vi_q);
		phwxmit = pxmitpriv->hwxmits + 1;
		break;

	case 6:
	case 7:
		ptxservq = &(psta->sta_xmitpriv.vo_q);
		phwxmit = pxmitpriv->hwxmits;
		break;

	case 0:
	case 3:
	default:
		ptxservq = &(psta->sta_xmitpriv.be_q);
		phwxmit = pxmitpriv->hwxmits + 2;
		break;
	}
	/* RTW_INFO("==> pkt_no=%d,pkt_len=%d,len=%d,RND8_LEN=%d,pkt_offset=0x%02x\n", */
	/* pxmitframe->agg_num,pxmitframe->attrib.last_txcmdsz,len,pbuf,pxmitframe->pkt_offset ); */


	_enter_critical_bh(&pxmitpriv->lock, &irqL);

	sta_phead = get_list_head(phwxmit->sta_queue);
	sta_plist = get_next(sta_phead);
	single_sta_in_queue = rtw_end_of_queue_search(sta_phead, get_next(sta_plist));

	xmitframe_phead = get_list_head(&ptxservq->sta_pending);
	xmitframe_plist = get_next(xmitframe_phead);

	while (rtw_end_of_queue_search(xmitframe_phead, xmitframe_plist) == _FALSE) {
		pxmitframe = LIST_CONTAINOR(xmitframe_plist, struct xmit_frame, list);
		xmitframe_plist = get_next(xmitframe_plist);

		if (_FAIL == rtw_hal_busagg_qsel_check(padapter, pfirstframe->attrib.qsel, pxmitframe->attrib.qsel))
			break;

		pxmitframe->agg_num = 0; /* not first frame of aggregation */
#ifdef CONFIG_TX_EARLY_MODE
		pxmitframe->pkt_offset = 1;/* not first frame of aggregation,reserve offset for EM Info */
#else
		pxmitframe->pkt_offset = 0; /* not first frame of aggregation, no need to reserve offset */
#endif

		len = rtw_wlan_pkt_size(pxmitframe) + TXDESC_SIZE + (pxmitframe->pkt_offset * PACKET_OFFSET_SZ);

		if (_RND8(pbuf + len) > MAX_XMITBUF_SZ) {
			/* RTW_INFO("%s....len> MAX_XMITBUF_SZ\n",__FUNCTION__); */
			pxmitframe->agg_num = 1;
			pxmitframe->pkt_offset = 1;
			break;
		}
		rtw_list_delete(&pxmitframe->list);
		ptxservq->qcnt--;
		phwxmit->accnt--;

#ifndef IDEA_CONDITION
		/* suppose only data frames would be in queue */
		if (pxmitframe->frame_tag != DATA_FRAMETAG) {
			rtw_free_xmitframe(pxmitpriv, pxmitframe);
			continue;
		}

		/* TID 0~15 */
		if ((pxmitframe->attrib.priority < 0) ||
		    (pxmitframe->attrib.priority > 15)) {
			rtw_free_xmitframe(pxmitpriv, pxmitframe);
			continue;
		}
#endif

		/*		pxmitframe->pxmitbuf = pxmitbuf; */
		pxmitframe->buf_addr = pxmitbuf->pbuf + pbuf;

		if (rtw_xmitframe_coalesce(padapter, pxmitframe->pkt, pxmitframe) == _FALSE) {
			RTW_INFO("%s coalesce failed\n", __FUNCTION__);
			rtw_free_xmitframe(pxmitpriv, pxmitframe);
			continue;
		}

		/* RTW_INFO("==> pxmitframe->attrib.priority:%d\n",pxmitframe->attrib.priority); */
		/* always return ndis_packet after rtw_xmitframe_coalesce */
		rtw_os_xmit_complete(padapter, pxmitframe);

		/* (len - TXDESC_SIZE) == pxmitframe->attrib.last_txcmdsz */
		update_txdesc(pxmitframe, pxmitframe->buf_addr, pxmitframe->attrib.last_txcmdsz, _TRUE);

		/* don't need xmitframe any more */
		rtw_free_xmitframe(pxmitpriv, pxmitframe);

		/* handle pointer and stop condition */
		pbuf_tail = pbuf + len;
		pbuf = _RND8(pbuf_tail);


		pfirstframe->agg_num++;
#ifdef CONFIG_TX_EARLY_MODE
		pxmitpriv->agg_pkt[pfirstframe->agg_num - 1].offset = _RND8(len);
		pxmitpriv->agg_pkt[pfirstframe->agg_num - 1].pkt_len = pxmitframe->attrib.last_txcmdsz;
#endif
		if (MAX_TX_AGG_PACKET_NUMBER == pfirstframe->agg_num)
			break;

		if (pbuf < bulkPtr) {
			descCount++;
			if (descCount == pHalData->UsbTxAggDescNum)
				break;
		} else {
			descCount = 0;
			bulkPtr = ((pbuf / bulkSize) + 1) * bulkSize;
		}
	} /* end while( aggregate same priority and same DA(AP or STA) frames) */
	if (_rtw_queue_empty(&ptxservq->sta_pending) == _TRUE)
		rtw_list_delete(&ptxservq->tx_pending);
	else if (single_sta_in_queue == _FALSE) {
		/* Re-arrange the order of stations in this ac queue to balance the service for these stations */
		rtw_list_delete(&ptxservq->tx_pending);
		rtw_list_insert_tail(&ptxservq->tx_pending, get_list_head(phwxmit->sta_queue));
	}

	_exit_critical_bh(&pxmitpriv->lock, &irqL);
agg_end:
#ifdef CONFIG_80211N_HT
	if ((pfirstframe->attrib.ether_type != 0x0806) &&
	    (pfirstframe->attrib.ether_type != 0x888e) &&
	    (pfirstframe->attrib.ether_type != 0x88b4) &&
	    (pfirstframe->attrib.dhcp_pkt != 1))
		rtw_issue_addbareq_cmd(padapter, pfirstframe);
#endif /* CONFIG_80211N_HT */
#ifndef CONFIG_USE_USB_BUFFER_ALLOC_TX
	/* 3 3. update first frame txdesc */
	if ((PACKET_OFFSET_SZ != 0) && ((pbuf_tail % bulkSize) == 0)) {
		/* remove pkt_offset */
		pbuf_tail -= PACKET_OFFSET_SZ;
		pfirstframe->buf_addr += PACKET_OFFSET_SZ;
		pfirstframe->pkt_offset--;
		/* RTW_INFO("$$$$$ buf size equal to USB block size $$$$$$\n"); */
	}
#endif /* CONFIG_USE_USB_BUFFER_ALLOC_TX */

	update_txdesc(pfirstframe, pfirstframe->buf_addr, pfirstframe->attrib.last_txcmdsz, _TRUE);

#ifdef CONFIG_TX_EARLY_MODE
	/* prepare EM info for first frame, agg_num value start from 1 */
	pxmitpriv->agg_pkt[0].offset = _RND8(pfirstframe->attrib.last_txcmdsz + TXDESC_SIZE + (pfirstframe->pkt_offset * PACKET_OFFSET_SZ));
	pxmitpriv->agg_pkt[0].pkt_len = pfirstframe->attrib.last_txcmdsz;/* get from rtw_xmitframe_coalesce			 */

	UpdateEarlyModeInfo8812(pxmitpriv, pxmitbuf);
#endif

	/* 3 4. write xmit buffer to USB FIFO */
	ff_hwaddr = rtw_get_ff_hwaddr(pfirstframe);
	/* RTW_INFO("%s ===================================== write port,buf_size(%d)\n",__FUNCTION__,pbuf_tail); */
	/* xmit address == ((xmit_frame*)pxmitbuf->priv_data)->buf_addr */

#ifdef CONFIG_XMIT_THREAD_MODE
	pxmitbuf->len = pbuf_tail;
	pxmitbuf->ff_hwaddr = ff_hwaddr;

	if (pfirstframe->attrib.qsel == QSLT_BEACON)
		/* download rsvd page*/
		rtw_write_port(padapter, ff_hwaddr, pbuf_tail, (u8 *)pxmitbuf);
	else
		enqueue_pending_xmitbuf(pxmitpriv, pxmitbuf);
#else
	rtw_write_port(padapter, ff_hwaddr, pbuf_tail, (u8 *)pxmitbuf);
#endif


	/* 3 5. update statisitc */
	pbuf_tail -= (pfirstframe->agg_num * TXDESC_SIZE);
	pbuf_tail -= (pfirstframe->pkt_offset * PACKET_OFFSET_SZ);


	rtw_count_tx_stats(padapter, pfirstframe, pbuf_tail);

#ifdef CONFIG_XMIT_THREAD_MODE
	if (pfirstframe->attrib.qsel == QSLT_BEACON)
#endif
	rtw_free_xmitframe(pxmitpriv, pfirstframe);

	return _TRUE;
}

#else /* CONFIG_USB_TX_AGGREGATION */

s32 rtl8814au_xmitframe_complete(_adapter *padapter, struct xmit_priv *pxmitpriv, struct xmit_buf *pxmitbuf)
{

	struct hw_xmit *phwxmits;
	sint hwentry;
	struct xmit_frame *pxmitframe = NULL;
	int res = _SUCCESS, xcnt = 0;

	phwxmits = pxmitpriv->hwxmits;
	hwentry = pxmitpriv->hwxmit_entry;


	if (pxmitbuf == NULL) {
		pxmitbuf = rtw_alloc_xmitbuf(pxmitpriv);
		if (!pxmitbuf)
			return _FALSE;
	}


	do {
		pxmitframe =  rtw_dequeue_xframe(pxmitpriv, phwxmits, hwentry);

		if (pxmitframe) {
			pxmitframe->pxmitbuf = pxmitbuf;

			pxmitframe->buf_addr = pxmitbuf->pbuf;

			pxmitbuf->priv_data = pxmitframe;

			if ((pxmitframe->frame_tag & 0x0f) == DATA_FRAMETAG) {
				if (pxmitframe->attrib.priority <= 15) /* TID0~15 */
					res = rtw_xmitframe_coalesce(padapter, pxmitframe->pkt, pxmitframe);
				/* RTW_INFO("==> pxmitframe->attrib.priority:%d\n",pxmitframe->attrib.priority); */
				rtw_os_xmit_complete(padapter, pxmitframe);/* always return ndis_packet after rtw_xmitframe_coalesce			 */
			}




			if (res == _SUCCESS)
				rtw_dump_xframe(padapter, pxmitframe);
			else {
				rtw_free_xmitbuf(pxmitpriv, pxmitbuf);
				rtw_free_xmitframe(pxmitpriv, pxmitframe);
			}

			xcnt++;

		} else {
			rtw_free_xmitbuf(pxmitpriv, pxmitbuf);
			return _FALSE;
		}

		break;

	} while (0/*xcnt < (NR_XMITFRAME >> 3)*/);

	return _TRUE;

}
#endif



static s32 xmitframe_direct(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	s32 res = _SUCCESS;
	/* RTW_INFO("==> %s\n",__FUNCTION__); */

	res = rtw_xmitframe_coalesce(padapter, pxmitframe->pkt, pxmitframe);
	if (res == _SUCCESS)
		rtw_dump_xframe(padapter, pxmitframe);
	else
		RTW_INFO("==> %s xmitframe_coalsece failed\n", __FUNCTION__);

	return res;
}

#ifdef CONFIG_USB_TX_AGGREGATION
/*
 * The stack hands over another frame right after this one: the segments of
 * one TCP send arrive as a chain, each but the last marked this way. The
 * mark is only a hint: outside the stack's transmit call it is stale.
 */
static bool xmitframe_more(struct xmit_frame *pxmitframe)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 2, 0))
	return netdev_xmit_more();
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 18, 0)) && !defined(RHEL_RELEASE_CODE)
	/* a distribution kernel of that age may have either form of the mark */
	return pxmitframe->pkt && pxmitframe->pkt->xmit_more;
#else
	return _FALSE;
#endif
}
#endif

/*
 * Return
 *	_TRUE	dump packet directly
 *	_FALSE	enqueue packet
 */
static s32 pre_xmitframe(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	_irqL irqL;
	s32 res;
	struct xmit_buf *pxmitbuf = NULL;
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct pkt_attrib *pattrib = &pxmitframe->attrib;
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	/* the frame is queued because no xmit buffer was free */
	bool no_buf = _FALSE;
	/* the frame is queued for the xmit tasklet, which is started for it */
	bool start = _FALSE;

	_enter_critical_bh(&pxmitpriv->lock, &irqL);

	if (rtw_txframes_sta_ac_pending(padapter, pattrib) > 0) {
		/* RTW_INFO("enqueue AC(%d)\n",pattrib->priority); */
		goto enqueue;
	}

	if (rtw_xmit_ac_blocked(padapter) == _TRUE)
		goto enqueue;

	if (DEV_STA_LG_NUM(padapter->dvobj))
		goto enqueue;

	/*
	 * The xmit tasklet is sending queued frames on another CPU, and those
	 * it took off the queues may not have their sequence numbers yet: a
	 * frame sent from here could be numbered before them (see
	 * rtl8814au_xmit_tasklet()). It is queued behind them instead.
	 */
	if (smp_load_acquire(&pxmitpriv->xmit_draining)) {
		start = _TRUE;
		goto enqueue;
	}

#ifdef CONFIG_USB_TX_AGGREGATION
	/*
	 * In softirq context a frame is rarely alone: a received ACK releases
	 * several TCP segments, a receive poll forwards frame after frame.
	 * Sent from here each is a bus transfer of its own, because a transfer
	 * gives its buffer back before the next frame arrives and
	 * rtl8814au_xmitframe_complete() never finds two frames queued. The
	 * frame is queued instead, and the xmit tasklet sends what has
	 * collected in as few transfers as the aggregator allows. The tasklet
	 * is a HI softirq: it runs when the handler that queued the frame
	 * returns, or from ksoftirqd once the softirq restart budget is spent.
	 *
	 * A frame the stack marks as followed by more is queued the same way.
	 * The stack calls with softirqs off, so the tasklet runs when its
	 * chain of frames is through (or from ksoftirqd, as above); the last
	 * of them carries no mark and joins the queue behind the others. A
	 * held frame never depends on the one after it: each starts the
	 * tasklet itself.
	 *
	 * Any other frame from process context comes alone and goes out at
	 * once. With wifi_spec a transfer takes one descriptor per bus packet
	 * (usb_AggSettingTxUpdate_8814A()), which leaves nothing to collect
	 * for.
	 */
	if ((in_serving_softirq() || xmitframe_more(pxmitframe)) &&
	    !padapter->registrypriv.wifi_spec) {
		start = _TRUE;
		goto enqueue;
	}
#endif

	pxmitbuf = rtw_alloc_xmitbuf(pxmitpriv);
	if (pxmitbuf == NULL) {
		no_buf = _TRUE;
		goto enqueue;
	}

	_exit_critical_bh(&pxmitpriv->lock, &irqL);

	pxmitframe->pxmitbuf = pxmitbuf;
	pxmitframe->buf_addr = pxmitbuf->pbuf;
	pxmitbuf->priv_data = pxmitframe;

	/*
	 * attrib.psta is read past the transmit lock: the station entry stays
	 * this station's because every caller of the direct send is in a
	 * section a free's second half waits for (the stack's transmit call
	 * and the receive walk mark one; the queue work runs with bottom
	 * halves off and is waited for by the second half), not by this lock.
	 */
	if (xmitframe_direct(padapter, pxmitframe) != _SUCCESS) {
		rtw_free_xmitbuf(pxmitpriv, pxmitbuf);
		rtw_free_xmitframe(pxmitpriv, pxmitframe);
	}

	return _TRUE;

enqueue:
	res = rtw_xmitframe_enqueue(padapter, pxmitframe);
	_exit_critical_bh(&pxmitpriv->lock, &irqL);

	if (res != _SUCCESS) {
		rtw_free_xmitframe(pxmitpriv, pxmitframe);

		pxmitpriv->tx_drop++;
		return _TRUE;
	}

	/* a run that is over by now did not see the frame: one more */
	if (start)
		tasklet_hi_schedule(&pxmitpriv->xmit_tasklet);

	/*
	 * Every free of a data xmit buffer starts the xmit tasklet when frames
	 * are queued (rtw_free_xmitbuf()). A buffer freed after the failed
	 * allocation above and before this frame was in the queue was freed
	 * without seeing it; the count shows that free here, and the tasklet
	 * is started from here. The barrier pairs with the one after the free.
	 */
	if (no_buf) {
		smp_mb();
		if (READ_ONCE(pxmitpriv->free_xmitbuf_cnt) > 0)
			tasklet_hi_schedule(&pxmitpriv->xmit_tasklet);
	}

	return _FALSE;
}

s32 rtl8814au_mgnt_xmit(_adapter *padapter, struct xmit_frame *pmgntframe)
{
	return rtw_dump_xframe(padapter, pmgntframe);
}

#ifdef CONFIG_USB_TX_AGGREGATION
/*
 * hal_ops.mgnt_agg_*, all called with xmit_priv.mon_agg_lock held. The
 * transfer has the layout the data path builds (rtl8814au_xmitframe_
 * complete()): first frame = descriptor, PACKET_OFFSET_SZ, frame; each
 * later one = descriptor, frame, on an 8-byte boundary; and the same limit
 * on the descriptors that start in one USB packet (rtw_mgnt_agg.h). The
 * frames collect in the first frame's management buffer, which has
 * XMIT_EXTBUF_SHARE_SZ bytes for them.
 */
bool rtl8814au_mgnt_agg_open(_adapter *padapter, struct xmit_frame *first, bool hold)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	HAL_DATA_TYPE *pHalData = GET_HAL_DATA(padapter);
	u32 len = first->attrib.last_txcmdsz;
	u32 kind;

#if defined(CONFIG_TX_EARLY_MODE) || defined(CONFIG_XMIT_THREAD_MODE)
	/*
	 * Not with early mode (no early-mode info is reserved here) or the xmit
	 * thread (the port is written here, not by the thread).
	 */
	return _FALSE;
#endif

	/*
	 * The frame's own buffer is one of those out of the pool. With one
	 * descriptor per bus packet (wifi_spec, usb_AggSettingTxUpdate_8814A())
	 * a second frame would start in the first one's packet: nothing to
	 * collect for, as in pre_xmitframe(). With too few in flight the frame
	 * is kept only for company, if the caller allows it.
	 */
	kind = rtw_mgnt_agg_first_kind(pxmitpriv->mon_agg_open,
				       NR_XMIT_EXTBUFF - READ_ONCE(pxmitpriv->free_xmit_extbuf_cnt),
				       RTL8814AU_MGNT_AGG_INFLIGHT, hold);
	if (kind == RTW_MON_AGG_CLOSED || !pHalData->UsbTxAggMode ||
	    pHalData->UsbTxAggDescNum <= 1 || padapter->registrypriv.mp_mode)
		return _FALSE;

	/* a frame that one of its own size could not join gains nothing from waiting */
	if (!rtw_mgnt_agg_can_share(TXDESC_OFFSET, TXDESC_SIZE, len, XMIT_EXTBUF_SHARE_SZ))
		return _FALSE;

	/* rtw_hal_mgnt_xmit() does this for a frame sent alone */
	update_mgntframe_attrib_addr(padapter, first);

	rtw_mgnt_agg_layout_open(&pxmitpriv->mon_agg_layout, TXDESC_OFFSET, len,
				 pHalData->UsbBulkOutSize);
	pxmitpriv->mon_agg_first = first;

	WRITE_ONCE(pxmitpriv->mon_agg_open, kind);

	/*
	 * Behind transfers in flight: the buffers counted above may all have
	 * come back before the frame was visible to them, or be out of the
	 * pool without being on the bus, and then nothing is left to send it.
	 * Only a transfer on the bus is sure to come back and flush
	 * (xmit_priv.mon_ext_inflight; it is counted down before its buffer
	 * is freed). Pairs with the barrier in rtw_free_xmitbuf_ext(). A
	 * frame that is kept for company waits for the caller's timer; no
	 * buffer that comes back sends it.
	 */
	smp_mb();
	if (rtw_mgnt_agg_stranded(kind, ATOMIC_READ(&pxmitpriv->mon_ext_inflight)))
		rtl8814au_mgnt_agg_xmit(padapter);

	return _TRUE;
}

u8 *rtl8814au_mgnt_agg_reserve(_adapter *padapter, u32 len)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct rtw_mgnt_agg_layout *layout = &pxmitpriv->mon_agg_layout;

	/* a frame shorter than a header still has its header room cleared */
	if (len < WLAN_HDR_A3_LEN)
		len = WLAN_HDR_A3_LEN;
	if (!rtw_mgnt_agg_layout_fits(layout, TXDESC_SIZE, len, XMIT_EXTBUF_SHARE_SZ))
		return NULL;

	return pxmitpriv->mon_agg_first->pxmitbuf->pbuf + rtw_mgnt_agg_layout_next(layout) +
	       TXDESC_SIZE;
}

bool rtl8814au_mgnt_agg_commit(_adapter *padapter, struct xmit_frame *frame, u32 len)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	HAL_DATA_TYPE *pHalData = GET_HAL_DATA(padapter);
	struct rtw_mgnt_agg_layout *layout = &pxmitpriv->mon_agg_layout;
	struct xmit_frame *first = pxmitpriv->mon_agg_first;

	/* not the first frame of the transfer: no packet offset, no frame count */
	frame->agg_num = 0;
	frame->pkt_offset = 0;
	update_txdesc(frame, first->pxmitbuf->pbuf + rtw_mgnt_agg_layout_next(layout), len, _TRUE);

	first->agg_num++;

	return rtw_mgnt_agg_layout_add(layout, TXDESC_SIZE, len, pHalData->UsbBulkOutSize,
				       pHalData->UsbTxAggDescNum, first->agg_num,
				       MAX_TX_AGG_PACKET_NUMBER);
}

void rtl8814au_mgnt_agg_xmit(_adapter *padapter)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	struct xmit_frame *first = pxmitpriv->mon_agg_first;
	u32 tail = pxmitpriv->mon_agg_layout.tail;

	if (!pxmitpriv->mon_agg_open)
		return;

	if (first->agg_num == 1) {
		/* no frame joined it: the transfer of a frame sent alone */
		rtw_dump_xframe(padapter, first);
	} else {
#ifndef CONFIG_USE_USB_BUFFER_ALLOC_TX
		u32 bulk = GET_HAL_DATA(padapter)->UsbBulkOutSize;

		/*
		 * A transfer that ends on a USB packet boundary gives up the packet
		 * offset instead, as in rtl8814au_xmitframe_complete(). Not with a
		 * coherent TX buffer: its DMA starts at the buffer, not at buf_addr.
		 */
		if ((PACKET_OFFSET_SZ != 0) && ((tail % bulk) == 0)) {
			tail -= PACKET_OFFSET_SZ;
			first->buf_addr += PACKET_OFFSET_SZ;
			first->pkt_offset--;
		}
#endif
		update_txdesc(first, first->buf_addr, first->attrib.last_txcmdsz, _TRUE);

		rtw_write_port(padapter, rtw_get_ff_hwaddr(first), tail, (u8 *)first->pxmitbuf);
		rtw_free_xmitframe(pxmitpriv, first);
	}

	/*
	 * Only now: a frame that finds nothing open may go out without the
	 * lock, and must not get ahead of this transfer.
	 */
	pxmitpriv->mon_agg_first = NULL;
	WRITE_ONCE(pxmitpriv->mon_agg_open, RTW_MON_AGG_CLOSED);
}

/*
 * The xmit tasklet, after a transfer completed: send the injected frames
 * that collected behind it. Not the ones that are kept for company: their
 * timer sends them.
 */
void rtl8814au_mgnt_agg_flush(_adapter *padapter)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;
	_irqL irqL;

	if (!rtw_mgnt_agg_return_sends(READ_ONCE(pxmitpriv->mon_agg_open)))
		return;

	_enter_critical_bh(&pxmitpriv->mon_agg_lock, &irqL);
	if (rtw_mgnt_agg_return_sends(pxmitpriv->mon_agg_open))
		rtl8814au_mgnt_agg_xmit(padapter);
	_exit_critical_bh(&pxmitpriv->mon_agg_lock, &irqL);
}
#endif /* CONFIG_USB_TX_AGGREGATION */

/*
 * Return
 *	_TRUE	dump packet directly ok
 *	_FALSE	temporary can't transmit packets to hardware
 */
s32 rtl8814au_hal_xmit(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	return pre_xmitframe(padapter, pxmitframe);
}

s32	 rtl8814au_hal_xmitframe_enqueue(_adapter *padapter, struct xmit_frame *pxmitframe)
{
	struct xmit_priv	*pxmitpriv = &padapter->xmitpriv;
	s32 err;

	err = rtw_xmitframe_enqueue(padapter, pxmitframe);
	if (err != _SUCCESS) {
		rtw_free_xmitframe(pxmitpriv, pxmitframe);

		pxmitpriv->tx_drop++;
	} else {
#ifdef PLATFORM_LINUX
		tasklet_hi_schedule(&pxmitpriv->xmit_tasklet);
#endif
	}

	return err;

}


#ifdef CONFIG_HOSTAPD_MLME

static void rtl8814au_hostap_mgnt_xmit_cb(struct urb *urb)
{
#ifdef PLATFORM_LINUX
	struct sk_buff *skb = (struct sk_buff *)urb->context;

	/* RTW_INFO("%s\n", __FUNCTION__); */

	rtw_skb_free(skb);
#endif
}

s32 rtl8814au_hostap_mgnt_xmit_entry(_adapter *padapter, _pkt *pkt)
{
#ifdef PLATFORM_LINUX
	u16 fc;
	int rc, len, pipe;
	unsigned int bmcst, tid, qsel;
	struct sk_buff *skb, *pxmit_skb;
	struct urb *urb;
	unsigned char *pxmitbuf;
	struct tx_desc *ptxdesc;
	struct rtw_ieee80211_hdr *tx_hdr;
	struct hostapd_priv *phostapdpriv = padapter->phostapdpriv;
	struct net_device *pnetdev = padapter->pnetdev;
	HAL_DATA_TYPE *pHalData = GET_HAL_DATA(padapter);
	struct dvobj_priv *pdvobj = adapter_to_dvobj(padapter);


	/* RTW_INFO("%s\n", __FUNCTION__); */

	skb = pkt;

	len = skb->len;
	tx_hdr = (struct rtw_ieee80211_hdr *)(skb->data);
	fc = le16_to_cpu(tx_hdr->frame_ctl);
	bmcst = IS_MCAST(tx_hdr->addr1);

	if ((fc & RTW_IEEE80211_FCTL_FTYPE) != RTW_IEEE80211_FTYPE_MGMT)
		goto _exit;

	pxmit_skb = rtw_skb_alloc(len + TXDESC_SIZE);

	if (!pxmit_skb)
		goto _exit;

	pxmitbuf = pxmit_skb->data;

	urb = usb_alloc_urb(0, GFP_ATOMIC);
	if (!urb)
		goto _exit;

	/* ----- fill tx desc -----	 */
	ptxdesc = (struct tx_desc *)pxmitbuf;
	_rtw_memset(ptxdesc, 0, sizeof(*ptxdesc));

	/* offset 0	 */
	ptxdesc->txdw0 |= cpu_to_le32(len & 0x0000ffff);
	ptxdesc->txdw0 |= cpu_to_le32(((TXDESC_SIZE + OFFSET_SZ) << OFFSET_SHT) & 0x00ff0000); /* default = 32 bytes for TX Desc */
	ptxdesc->txdw0 |= cpu_to_le32(OWN | FSG | LSG);

	if (bmcst)
		ptxdesc->txdw0 |= cpu_to_le32(BIT(24));

	/* offset 4	 */
	ptxdesc->txdw1 |= cpu_to_le32(0x00);/* MAC_ID */

	ptxdesc->txdw1 |= cpu_to_le32((0x12 << QSEL_SHT) & 0x00001f00);

	ptxdesc->txdw1 |= cpu_to_le32((0x06 << 16) & 0x000f0000); /* b mode */

	/* offset 8			 */

	/* offset 12		 */
	ptxdesc->txdw3 |= cpu_to_le32((le16_to_cpu(tx_hdr->seq_ctl) << 16) & 0xffff0000);

	/* offset 16		 */
	ptxdesc->txdw4 |= cpu_to_le32(BIT(8));/* driver uses rate */

	/* offset 20 */


	/* HW append seq */
	ptxdesc->txdw4 |= cpu_to_le32(BIT(7)); /* Hw set sequence number */
	ptxdesc->txdw3 |= cpu_to_le32((8 << 28)); /* set bit3 to 1. Suugested by TimChen. 2009.12.29. */


	rtl8188eu_cal_txdesc_chksum(ptxdesc);
	/* ----- end of fill tx desc ----- */

	/*  */
	skb_put(pxmit_skb, len + TXDESC_SIZE);
	pxmitbuf = pxmitbuf + TXDESC_SIZE;
	_rtw_memcpy(pxmitbuf, skb->data, len);

	/* RTW_INFO("mgnt_xmit, len=%x\n", pxmit_skb->len); */


	/* ----- prepare urb for submit ----- */

	/* translate DMA FIFO addr to pipehandle */
	/* pipe = ffaddr2pipehdl(pdvobj, MGT_QUEUE_INX); */
	pipe = usb_sndbulkpipe(pdvobj->pusbdev, pHalData->Queue2EPNum[(u8)MGT_QUEUE_INX] & 0x0f);

	usb_fill_bulk_urb(urb, pdvobj->pusbdev, pipe,
		pxmit_skb->data, pxmit_skb->len, rtl8192cu_hostap_mgnt_xmit_cb, pxmit_skb);

	urb->transfer_flags |= URB_ZERO_PACKET;
	usb_anchor_urb(urb, &phostapdpriv->anchored);
	rc = usb_submit_urb(urb, GFP_ATOMIC);
	if (rc < 0) {
		usb_unanchor_urb(urb);
		kfree_skb(skb);
	}
	usb_free_urb(urb);


_exit:

	rtw_skb_free(skb);

#endif

	return 0;

}
#endif
