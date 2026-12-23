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
#define _RECV_OSDEP_C_

#include <drv_types.h>
#ifdef CONFIG_TCP_CSUM_OFFLOAD_RX
#include <net/ip.h>
#include <linux/ipv6.h>
#endif

int rtw_os_recvframe_duplicate_skb(_adapter *padapter, union recv_frame *pcloneframe, _pkt *pskb)
{
	int res = _SUCCESS;
	_pkt	*pkt_copy = NULL;

	if (pskb == NULL) {
		RTW_INFO("%s [WARN] skb == NULL, drop frag frame\n", __func__);
		return _FAIL;
	}
#if 1
	pkt_copy = rtw_skb_copy(pskb);

	if (pkt_copy == NULL) {
		RTW_INFO("%s [WARN] rtw_skb_copy fail , drop frag frame\n", __func__);
		return _FAIL;
	}
#else
	pkt_copy = rtw_skb_clone(pskb);

	if (pkt_copy == NULL) {
		RTW_INFO("%s [WARN] rtw_skb_clone fail , drop frag frame\n", __func__);
		return _FAIL;
	}
#endif
	pkt_copy->dev = padapter->pnetdev;

	pcloneframe->u.hdr.pkt = pkt_copy;
	pcloneframe->u.hdr.rx_head = pkt_copy->head;
	pcloneframe->u.hdr.rx_data = pkt_copy->data;
	pcloneframe->u.hdr.rx_end = skb_end_pointer(pkt_copy);
	pcloneframe->u.hdr.rx_tail = skb_tail_pointer(pkt_copy);
	pcloneframe->u.hdr.len = pkt_copy->len;

	return res;
}

int rtw_os_alloc_recvframe(_adapter *padapter, union recv_frame *precvframe, u8 *pdata)
{
	int res = _SUCCESS;
	u8	shift_sz = 0;
	u32	skb_len, alloc_sz, rtap_room;
	_pkt	*pkt_copy = NULL;
	struct rx_pkt_attrib *pattrib = &precvframe->u.hdr.attrib;


	if (pdata == NULL) {
		precvframe->u.hdr.pkt = NULL;
		res = _FAIL;
		return res;
	}


	/*	Modified by Albert 20101213 */
	/*	For 8 bytes IP header alignment. */
	shift_sz = pattrib->qos ? 6 : 0; /*	Qos data, wireless lan header length is 26 */

	skb_len = pattrib->pkt_len;

	/* for first fragment packet, driver need allocate 1536+drvinfo_sz+RXDESC_SIZE to defrag packet. */
	/* modify alloc_sz for recvive crc error packet by thomas 2011-06-02 */
	if ((pattrib->mfrag == 1) && (pattrib->frag_num == 0)) {
		/* alloc_sz = 1664;	 */ /* 1664 is 128 alignment. */
		alloc_sz = (skb_len <= 1650) ? 1664 : (skb_len + 14);
	} else {
		alloc_sz = skb_len;
		/*	6 is for IP header 8 bytes alignment in QoS packet case. */
		/*	8 is for skb->data 4 bytes alignment. */
		alloc_sz += 14;
	}

	/* monitor frames get a radiotap header pushed in front: room for the longest one */
	rtap_room = MLME_IS_MONITOR(padapter) ? RTW_RX_RTAP_MAX_LEN : 0;

#if defined(CONFIG_RTW_NAPI) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 19, 0))
	/*
	 * Inside the poll the skb comes from the NAPI caches: GRO frees the
	 * head of a merged frame right back into them, so the next frame gets
	 * an sk_buff that is still in the data cache.
	 */
	if (rtw_recv_in_napi_poll(&padapter->recvpriv))
		pkt_copy = napi_alloc_skb(&padapter->napi, alloc_sz + rtap_room);
	else
#endif
		pkt_copy = rtw_skb_alloc(alloc_sz + rtap_room);

	if (pkt_copy) {
		skb_reserve(pkt_copy, rtap_room);
		pkt_copy->dev = padapter->pnetdev;
		pkt_copy->len = skb_len;
		precvframe->u.hdr.pkt = pkt_copy;
		precvframe->u.hdr.rx_head = pkt_copy->head;
		precvframe->u.hdr.rx_end = pkt_copy->data + alloc_sz;
		skb_reserve(pkt_copy, 8 - ((SIZE_PTR)(pkt_copy->data) & 7));  /* force pkt_copy->data at 8-byte alignment address */
		skb_reserve(pkt_copy, shift_sz);/* force ip_hdr at 8-byte alignment address according to shift_sz. */
		_rtw_memcpy(pkt_copy->data, pdata, skb_len);
		precvframe->u.hdr.rx_data = precvframe->u.hdr.rx_tail = pkt_copy->data;
	} else {
		/*
		 * No skb: the caller drops this frame alone. A clone of the
		 * USB aggregate is no fallback: the aggregate goes back to its
		 * slot after parsing and the next transfer overwrites the
		 * bytes the clone still hands to the stack (whose TCP/UDP
		 * checksum the hardware already vouched for).
		 */
		precvframe->u.hdr.pkt = NULL;
		res = _FAIL;
	}

	return res;

}

void rtw_os_free_recvframe(union recv_frame *precvframe)
{
	if (precvframe->u.hdr.pkt) {
		rtw_os_pkt_free(precvframe->u.hdr.pkt);
		precvframe->u.hdr.pkt = NULL;
	}
}

/* init os related resource in struct recv_priv */
int rtw_os_recv_resource_init(struct recv_priv *precvpriv, _adapter *padapter)
{
	int	res = _SUCCESS;


#ifdef CONFIG_RTW_NAPI
	skb_queue_head_init(&precvpriv->rx_napi_skb_queue);
	precvpriv->rx_poll_task = NULL;
	__skb_queue_head_init(&precvpriv->rx_poll_skbs);
	precvpriv->rx_poll_frame = NULL;
	precvpriv->rx_poll_sta = NULL;
#endif /* CONFIG_RTW_NAPI */

	return res;
}

/* alloc os related resource in union recv_frame */
int rtw_os_recv_resource_alloc(_adapter *padapter, union recv_frame *precvframe)
{
	int	res = _SUCCESS;

	precvframe->u.hdr.pkt = NULL;

	return res;
}

/* free os related resource in union recv_frame */
void rtw_os_recv_resource_free(struct recv_priv *precvpriv)
{
	sint i;
	union recv_frame *precvframe;
	precvframe = (union recv_frame *) precvpriv->precv_frame_buf;


#ifdef CONFIG_RTW_NAPI
	if (skb_queue_len(&precvpriv->rx_napi_skb_queue))
		RTW_WARN("rx_napi_skb_queue not empty\n");
	rtw_skb_queue_purge(&precvpriv->rx_napi_skb_queue);
#endif /* CONFIG_RTW_NAPI */

	for (i = 0; i < NR_RECVFRAME; i++) {
		rtw_os_free_recvframe(precvframe);
		precvframe++;
	}
}

/* alloc os related resource in struct recv_buf */
int rtw_os_recvbuf_resource_alloc(_adapter *padapter, struct recv_buf *precvbuf)
{
	int res = _SUCCESS;

#ifdef CONFIG_USB_HCI
#ifdef CONFIG_USE_USB_BUFFER_ALLOC_RX
	struct dvobj_priv	*pdvobjpriv = adapter_to_dvobj(padapter);
	struct usb_device	*pusbd = pdvobjpriv->pusbdev;
#endif

	precvbuf->irp_pending = _FALSE;
	precvbuf->purb = usb_alloc_urb(0, GFP_KERNEL);
	if (precvbuf->purb == NULL)
		res = _FAIL;

	precvbuf->pskb = NULL;

	precvbuf->pallocated_buf  = precvbuf->pbuf = NULL;

	precvbuf->pdata = precvbuf->phead = precvbuf->ptail = precvbuf->pend = NULL;

	precvbuf->transfer_len = 0;

	precvbuf->len = 0;

#ifdef CONFIG_USE_USB_BUFFER_ALLOC_RX
	precvbuf->pallocated_buf = rtw_usb_buffer_alloc(pusbd, (size_t)precvbuf->alloc_sz, &precvbuf->dma_transfer_addr);
	precvbuf->pbuf = precvbuf->pallocated_buf;
	if (precvbuf->pallocated_buf == NULL)
		return _FAIL;
#endif /* CONFIG_USE_USB_BUFFER_ALLOC_RX */

#endif /* CONFIG_USB_HCI */

	return res;
}

/* free os related resource in struct recv_buf */
int rtw_os_recvbuf_resource_free(_adapter *padapter, struct recv_buf *precvbuf)
{
	int ret = _SUCCESS;

#ifdef CONFIG_USB_HCI

#ifdef CONFIG_USE_USB_BUFFER_ALLOC_RX

	struct dvobj_priv	*pdvobjpriv = adapter_to_dvobj(padapter);
	struct usb_device	*pusbd = pdvobjpriv->pusbdev;

	rtw_usb_buffer_free(pusbd, (size_t)precvbuf->alloc_sz, precvbuf->pallocated_buf, precvbuf->dma_transfer_addr);
	precvbuf->pallocated_buf =  NULL;
	precvbuf->dma_transfer_addr = 0;

#endif /* CONFIG_USE_USB_BUFFER_ALLOC_RX */

	if (precvbuf->purb) {
		/* usb_kill_urb(precvbuf->purb); */
		usb_free_urb(precvbuf->purb);
	}

#endif /* CONFIG_USB_HCI */


	if (precvbuf->pskb) {
#ifdef CONFIG_PREALLOC_RX_SKB_BUFFER
		if (rtw_free_skb_premem(precvbuf->pskb) != 0)
#endif
			rtw_skb_free(precvbuf->pskb);
	}
	return ret;

}

_pkt *rtw_os_alloc_msdu_pkt(union recv_frame *prframe, const u8 *da, const u8 *sa, u8 *msdu ,u16 msdu_len)
{
	u16	eth_type;
	u8	*data_ptr;
	_pkt *sub_skb;
	struct rx_pkt_attrib *pattrib;

	pattrib = &prframe->u.hdr.attrib;

#ifdef CONFIG_SKB_COPY
	sub_skb = rtw_skb_alloc(msdu_len + 14);
	if (sub_skb) {
		skb_reserve(sub_skb, 14);
		data_ptr = (u8 *)skb_put(sub_skb, msdu_len);
		_rtw_memcpy(data_ptr, msdu, msdu_len);
	} else
#endif /* CONFIG_SKB_COPY */
	{
		sub_skb = rtw_skb_clone(prframe->u.hdr.pkt);
		if (sub_skb) {
			sub_skb->data = msdu;
			sub_skb->len = msdu_len;
			skb_set_tail_pointer(sub_skb, msdu_len);
		} else {
			RTW_INFO("%s(): rtw_skb_clone() Fail!!!\n", __FUNCTION__);
			return NULL;
		}
	}

	/* the EtherType behind an LLC/SNAP header, if the MSDU is long enough to have one */
	eth_type = sub_skb->len >= 8 ? RTW_GET_BE16(&sub_skb->data[6]) : 0;

	if (sub_skb->len >= 8
		&& ((_rtw_memcmp(sub_skb->data, rtw_rfc1042_header, SNAP_SIZE)
				&& eth_type != ETH_P_AARP && eth_type != ETH_P_IPX)
			|| _rtw_memcmp(sub_skb->data, rtw_bridge_tunnel_header, SNAP_SIZE))
	) {
		/* remove RFC1042 or Bridge-Tunnel encapsulation and replace EtherType */
		skb_pull(sub_skb, SNAP_SIZE);
		_rtw_memcpy(skb_push(sub_skb, ETH_ALEN), sa, ETH_ALEN);
		_rtw_memcpy(skb_push(sub_skb, ETH_ALEN), da, ETH_ALEN);
	} else {
		/* Leave Ethernet header part of hdr and full payload */
		u16 len;

		len = htons(sub_skb->len);
		_rtw_memcpy(skb_push(sub_skb, 2), &len, 2);
		_rtw_memcpy(skb_push(sub_skb, ETH_ALEN), sa, ETH_ALEN);
		_rtw_memcpy(skb_push(sub_skb, ETH_ALEN), da, ETH_ALEN);
	}

	return sub_skb;
}

#ifdef CONFIG_RTW_NAPI
/*
 * The Ethernet frame length of a frame queued for the poll:
 * eth_type_trans() has pulled the header. To be read before the frame is
 * handed over, the stack may free it.
 */
static inline u32 napi_skb_frame_len(const _pkt *pskb)
{
	return pskb->len + ETH_HLEN;
}

/*
 * Hands one frame to the stack. Only from the NAPI poll of @padapter.
 *
 * The caller counts the frame as received whatever comes back from here.
 * netif_receive_skb() and napi_gro_receive() run the stack on the frame
 * at once (packet sockets first), so what they return is the verdict of
 * whoever handled it, a protocol that had no use for the frame included,
 * and since Linux 5.12 the GRO path has no drop result at all: GRO_DROP is
 * gone, and what napi_gro_receive() still returns (merged, held, passed
 * up) says nothing about a drop. A frame the core itself gives up there
 * (no handler) it counts in rx_dropped on top of this, as the interface
 * statistics define it: received, then dropped by the host.
 */
static u8 napi_deliver(_adapter *padapter, _pkt *pskb)
{
	u8 rx_ok = _FALSE;

#ifdef CONFIG_RTW_GRO
	if (padapter->registrypriv.en_gro) {
#if (LINUX_VERSION_CODE < KERNEL_VERSION(5, 12, 0))
		if (rtw_napi_gro_receive(&padapter->napi, pskb) != GRO_DROP)
			rx_ok = _TRUE;
#else
		rtw_napi_gro_receive(&padapter->napi, pskb);
		rx_ok = _TRUE;
#endif
		goto out;
	}
#endif /* CONFIG_RTW_GRO */

	if (rtw_netif_receive_skb(padapter->pnetdev, pskb) == NET_RX_SUCCESS)
		rx_ok = _TRUE;

#ifdef CONFIG_RTW_GRO
out:
#endif
	if (rx_ok == _TRUE)
		DBG_COUNTER(padapter->rx_logs.os_netif_ok);
	else
		DBG_COUNTER(padapter->rx_logs.os_netif_err);

	return rx_ok;
}

/*
 * The frames the poll's walk indicated out of one USB aggregate go up
 * together: the parser and the stack each run over a batch, which a small
 * instruction cache handles better than one frame of each in turn.
 */
void rtw_recv_poll_deliver(_adapter *padapter)
{
	_pkt *pskb;
	u32 pkts = 0, bytes = 0;

	while ((pskb = __skb_dequeue(&padapter->recvpriv.rx_poll_skbs)) != NULL) {
		pkts++;
		bytes += napi_skb_frame_len(pskb);
		napi_deliver(padapter, pskb);
	}
	if (pkts)
		rtw_rx_stack_add(&padapter->recvpriv, pkts, bytes);
}

/* the frames other contexts queued for the poll */
static int napi_recv(_adapter *padapter, int budget)
{
	_pkt *pskb;
	struct recv_priv *precvpriv = &padapter->recvpriv;
	int work_done = 0;
	u32 pkts = 0, bytes = 0;

	while ((work_done < budget) &&
	       (!skb_queue_empty(&precvpriv->rx_napi_skb_queue))) {
		pskb = skb_dequeue(&precvpriv->rx_napi_skb_queue);
		if (!pskb)
			break;

		pkts++;
		bytes += napi_skb_frame_len(pskb);
		if (napi_deliver(padapter, pskb) == _TRUE)
			work_done++;
	}
	if (pkts)
		rtw_rx_stack_add(precvpriv, pkts, bytes);

	return work_done;
}

int rtw_recv_napi_poll(struct napi_struct *napi, int budget)
{
	_adapter *padapter = container_of(napi, _adapter, napi);
	int work_done = 0;
	struct recv_priv *precvpriv = &padapter->recvpriv;


	/* the read section a free's grace period waits for (rtw_sta_reap_work()), over both walks */
	rtw_rcu_read_lock();
	work_done = napi_recv(padapter, budget);
#ifdef CONFIG_RTW_USB_RX_NAPI_WALK
	/* then the filled USB buffers, which belong to the primary adapter */
	if (work_done < budget && is_primary_adapter(padapter))
		work_done += usb_recv_poll(padapter, budget - work_done);
#endif
	rtw_rcu_read_unlock();
	if (work_done < budget) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 19, 0))
		/* with the work done: the netdev's gro_flush_timeout then applies */
		napi_complete_done(napi, work_done);
#else
		napi_complete(napi);
#endif
		if (!skb_queue_empty(&precvpriv->rx_napi_skb_queue)
#ifdef CONFIG_RTW_USB_RX_NAPI_WALK
		    || (is_primary_adapter(padapter) && usb_recv_poll_pending(padapter))
#endif
		   )
			napi_schedule(napi);

		return work_done;
	}

	/* the walk stops at an aggregate boundary: more than the budget may have gone up */
	return budget;
}

#ifdef CONFIG_RTW_NAPI_DYNAMIC
void dynamic_napi_th_chk (_adapter *adapter)
{

	if (adapter->registrypriv.en_napi) {
		struct dvobj_priv *dvobj;
		struct registry_priv *registry;
	
		dvobj = adapter_to_dvobj(adapter);
		registry = &adapter->registrypriv;
		if (dvobj->traffic_stat.cur_rx_tp > registry->napi_threshold)
			dvobj->en_napi_dynamic = 1;
		else
			dvobj->en_napi_dynamic = 0;
	}

}
#endif /* CONFIG_RTW_NAPI_DYNAMIC */
#endif /* CONFIG_RTW_NAPI */

#ifdef CONFIG_TCP_CSUM_OFFLOAD_RX
/*
 * Trust the MAC's TCP/UDP checksum verdict only where it can have seen the
 * whole datagram in the clear: one unfragmented MSDU (no A-MSDU subframes,
 * no 802.11 fragments), decrypted by hardware or sent unencrypted, carrying
 * an unfragmented IPv4 packet or an IPv6 packet whose next header is TCP or
 * UDP. Everything else is left to the stack. @pkt->data is the IP header.
 */
static bool rtw_rx_csum_verified(_pkt *pkt, struct rx_pkt_attrib *attrib)
{
	if (!(pkt->dev->features & NETIF_F_RXCSUM))
		return _FALSE;
	if (attrib->csum_valid != 1 || attrib->csum_err)
		return _FALSE;
	if (attrib->amsdu || attrib->mfrag || attrib->frag_num)
		return _FALSE;
	if (attrib->encrypt && !attrib->bdecrypted)
		return _FALSE;

	if (pkt->protocol == htons(ETH_P_IP)) {
		const struct iphdr *iph = (const struct iphdr *)pkt->data;

		if (pkt->len < sizeof(*iph))
			return _FALSE;
		if (iph->frag_off & htons(IP_MF | IP_OFFSET))
			return _FALSE;
		return iph->protocol == IPPROTO_TCP || iph->protocol == IPPROTO_UDP;
	}
	if (pkt->protocol == htons(ETH_P_IPV6)) {
		const struct ipv6hdr *ip6h = (const struct ipv6hdr *)pkt->data;

		if (pkt->len < sizeof(*ip6h))
			return _FALSE;
		return ip6h->nexthdr == IPPROTO_TCP || ip6h->nexthdr == IPPROTO_UDP;
	}
	return _FALSE;
}
#endif /* CONFIG_TCP_CSUM_OFFLOAD_RX */

void rtw_os_recv_indicate_pkt(_adapter *padapter, _pkt *pkt, union recv_frame *rframe)
{
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct recv_priv *precvpriv = &(padapter->recvpriv);
	struct registry_priv	*pregistrypriv = &padapter->registrypriv;
#ifdef CONFIG_BR_EXT
	void *br_port = NULL;
#endif
	int ret;
	u32 len;

	/* Indicat the packets to upper layer */
	if (pkt) {
		struct ethhdr *ehdr = (struct ethhdr *)pkt->data;

		DBG_COUNTER(padapter->rx_logs.os_indicate);

		if (MLME_IS_AP(padapter)) {
			_pkt *pskb2 = NULL;
			struct sta_info *psta = NULL;
			struct sta_priv *pstapriv = &padapter->stapriv;
			int bmcast = IS_MCAST(ehdr->h_dest);

			/* RTW_INFO("bmcast=%d\n", bmcast); */

			/*
			 * What goes back to the air, to its station or to the
			 * BSS, is rtw_rx_ap_may_forward()'s to say, ahead of the
			 * lookup and of the copy made for the BSS. An 802.1X
			 * frame never does, whomever it is addressed to: it goes
			 * up, as a frame for the AP itself, and so does every frame
			 * while the AP's owner asked for isolation (ap_isolate: one
			 * byte, written whole by the request that sets it, the entry
			 * into AP mode and the AP stop; either value is one in force
			 * around this frame's arrival).
			 */
			if (rtw_rx_ap_may_forward(pkt->data, pkt->len, adapter_mac_addr(padapter), READ_ONCE(padapter->mlmeextpriv.ap_isolate))) {
				/* RTW_INFO("not ap psta=%p, addr=%pM\n", psta, ehdr->h_dest); */

				if (bmcast) {
					psta = rtw_get_bcmc_stainfo(padapter);
					/*
					 * The stack's copy of a frame that goes back to the
					 * BSS. Without the broadcast entry (gone while an AP
					 * stops or starts) it does not go back, and goes up
					 * itself: no copy is made for it.
					 */
					if (psta) {
						pskb2 = rtw_skb_clone(pkt);
					}
				} else
					psta = rtw_get_stainfo(pstapriv, ehdr->h_dest);

				if (psta) {
					struct net_device *pnetdev = (struct net_device *)padapter->pnetdev;

					/* RTW_INFO("directly forwarding to the rtw_xmit_entry\n"); */

					/* skb->ip_summed = CHECKSUM_NONE; */
					len = pkt->len;
					pkt->dev = pnetdev;
					#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 35))
					skb_set_queue_mapping(pkt, rtw_recv_select_queue(pkt));
					#endif /* LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 35) */

					_rtw_xmit_entry(pkt, pnetdev);

					if (bmcast && (pskb2 != NULL)) {
						pkt = pskb2;
						DBG_COUNTER(padapter->rx_logs.os_indicate_ap_mcast);
					} else {
						/* received, and sent on to its station: no copy goes up */
						rtw_rx_stack_add(precvpriv, 1, len);
						sta_rx_delivered(rframe->u.hdr.psta);
						DBG_COUNTER(padapter->rx_logs.os_indicate_ap_forward);
						return;
					}
				}
			} else { /* to APself */
				/* RTW_INFO("to APSelf\n"); */
				DBG_COUNTER(padapter->rx_logs.os_indicate_ap_self);
			}
		}

		/*
		 * 802.1X goes to the stack addressed to the interface itself, in
		 * every role, as mainline does: the authenticator or supplicant
		 * reads it all the same, and a bridge the interface is a port of
		 * has no group destination to pass on, for a peer that holds no
		 * key yet. In the access point role only a frame that did not go
		 * back to the air gets here (802.1X never does, above), and the
		 * monitor's copy of it was taken before the receive path had the
		 * frame. The header is made the frame's own first: an A-MSDU
		 * subframe is a copy of its own where the build copies subframes
		 * (CONFIG_SKB_COPY, the default), and a clone of the A-MSDU's
		 * buffer otherwise or when that copy could not be allocated.
		 * Without memory for that, the frame is dropped.
		 */
		if (rtw_rx_pae_to_own(pkt->data, pkt->len, adapter_mac_addr(padapter))) {
			if (skb_cow(pkt, 0)) {
				rtw_rx_drop(precvpriv, RTW_RX_DROP_NO_SKB);
				rtw_skb_free(pkt);
				return;
			}
			_rtw_memcpy(pkt->data, adapter_mac_addr(padapter), ETH_ALEN);
		}

#ifdef CONFIG_BR_EXT
		if (check_fwstate(pmlmepriv, WIFI_STATION_STATE | WIFI_ADHOC_STATE) == _TRUE) {
			/* Insert NAT2.5 RX here! */
			#if (LINUX_VERSION_CODE <= KERNEL_VERSION(2, 6, 35))
			br_port = padapter->pnetdev->br_port;
			#else
			rcu_read_lock();
			br_port = rcu_dereference(padapter->pnetdev->rx_handler_data);
			rcu_read_unlock();
			#endif

			if (br_port) {
				int nat25_handle_frame(_adapter *priv, struct sk_buff *skb);

				if (nat25_handle_frame(padapter, pkt) == -1) {
					/* priv->ext_stats.rx_data_drops++; */
					/* DEBUG_ERR("RX DROP: nat25_handle_frame fail!\n"); */
					/* return FAIL; */

					#if 1
					/* bypass this frame to upper layer!! */
					#else
					rtw_skb_free(sub_skb);
					continue;
					#endif
				}
			}
		}
#endif /* CONFIG_BR_EXT */

		len = pkt->len;	/* the Ethernet frame */
		/* After eth_type_trans process , pkt->data pointer will move from ethrnet header to ip header */
		pkt->protocol = eth_type_trans(pkt, padapter->pnetdev);
		pkt->dev = padapter->pnetdev;
		pkt->ip_summed = CHECKSUM_NONE; /* CONFIG_TCP_CSUM_OFFLOAD_RX */
#ifdef CONFIG_TCP_CSUM_OFFLOAD_RX
		if (rtw_rx_csum_verified(pkt, &rframe->u.hdr.attrib))
			pkt->ip_summed = CHECKSUM_UNNECESSARY;
#endif /* CONFIG_TCP_CSUM_OFFLOAD_RX */

#ifdef CONFIG_RTW_NAPI
#ifdef CONFIG_RTW_NAPI_DYNAMIC
		if (!skb_queue_empty(&precvpriv->rx_napi_skb_queue)
			&& !adapter_to_dvobj(padapter)->en_napi_dynamic			
			)
			napi_recv(padapter, RTL_NAPI_WEIGHT);
#endif

		if (pregistrypriv->en_napi
			#ifdef CONFIG_RTW_NAPI_DYNAMIC
			&& adapter_to_dvobj(padapter)->en_napi_dynamic
			#endif
		) {
			/*
			 * The poll hands it over, here or on its next run: the
			 * station's count is taken now, while the frame still
			 * names its station (the interface's own, per batch,
			 * where the poll delivers).
			 */
			sta_rx_delivered(rframe->u.hdr.psta);
			/*
			 * Indicated by the poll's own walk of a USB aggregate: no
			 * locked queue, no napi_schedule(); the walk delivers it.
			 * Only while no other context has frames waiting for the
			 * poll: a reorder timer on another CPU, or the tasklet's
			 * last walk before NAPI took over, queued older frames
			 * there, and what the walk indicates after them goes
			 * behind them. The timer and the walk indicate under the
			 * reorder lock of the frame's TID, which orders this test
			 * against the timer's queueing; it takes no queue lock.
			 * One load per frame.
			 */
			if (rtw_recv_in_napi_poll(precvpriv)
			    && READ_ONCE(precvpriv->rx_napi_skb_queue.next)
			       == (struct sk_buff *)&precvpriv->rx_napi_skb_queue) {
				__skb_queue_tail(&precvpriv->rx_poll_skbs, pkt);
				return;
			}
			skb_queue_tail(&precvpriv->rx_napi_skb_queue, pkt);
			#ifndef CONFIG_RTW_NAPI_V2
			napi_schedule(&padapter->napi);
			#endif
			return;
		}
#endif /* CONFIG_RTW_NAPI */

		/*
		 * netif_rx() only queues the frame for the stack: what it
		 * refuses is a frame its backlog had no room for, freed and
		 * counted in the interface's rx_dropped by the core. That one
		 * was not received, and is not counted again as a drop here.
		 */
		ret = rtw_netif_rx(padapter->pnetdev, pkt);
		if (ret == NET_RX_SUCCESS) {
			rtw_rx_stack_add(precvpriv, 1, len);
			sta_rx_delivered(rframe->u.hdr.psta);
			DBG_COUNTER(padapter->rx_logs.os_netif_ok);
		} else
			DBG_COUNTER(padapter->rx_logs.os_netif_err);
	}
}

/*
 * A TKIP MIC failure: toward the countermeasures, and to user space with
 * the address of the frame's transmitter (ta). Not the address in its
 * station entry: that is read when the failure is reported, and the entry
 * may be another station's by then.
 */
void rtw_handle_tkip_mic_err(_adapter *padapter, const u8 *ta, u8 bgroup)
{
#ifdef CONFIG_IOCTL_CFG80211
	enum nl80211_key_type key_type = 0;
#endif
	union iwreq_data wrqu;
	struct iw_michaelmicfailure    ev;
	struct security_priv	*psecuritypriv = &padapter->securitypriv;
	systime cur_time = 0;

	if (psecuritypriv->last_mic_err_time == 0)
		psecuritypriv->last_mic_err_time = rtw_get_current_time();
	else {
		cur_time = rtw_get_current_time();

		if (cur_time - psecuritypriv->last_mic_err_time < 60 * HZ) {
			psecuritypriv->btkip_countermeasure = _TRUE;
			psecuritypriv->last_mic_err_time = 0;
			psecuritypriv->btkip_countermeasure_time = cur_time;
		} else
			psecuritypriv->last_mic_err_time = rtw_get_current_time();
	}

#ifdef CONFIG_IOCTL_CFG80211
	if (bgroup)
		key_type |= NL80211_KEYTYPE_GROUP;
	else
		key_type |= NL80211_KEYTYPE_PAIRWISE;

	cfg80211_michael_mic_failure(padapter->pnetdev, ta, key_type, -1, NULL, GFP_ATOMIC);
#endif

	_rtw_memset(&ev, 0x00, sizeof(ev));
	if (bgroup)
		ev.flags |= IW_MICFAILURE_GROUP;
	else
		ev.flags |= IW_MICFAILURE_PAIRWISE;

	ev.src_addr.sa_family = ARPHRD_ETHER;
	_rtw_memcpy(ev.src_addr.sa_data, ta, ETH_ALEN);

	_rtw_memset(&wrqu, 0x00, sizeof(wrqu));
	wrqu.data.length = sizeof(ev);

#ifndef CONFIG_IOCTL_CFG80211
	wireless_send_event(padapter->pnetdev, IWEVMICHAELMICFAILURE, &wrqu, (char *) &ev);
#endif
}

#ifdef CONFIG_HOSTAPD_MLME
void rtw_hostapd_mlme_rx(_adapter *padapter, union recv_frame *precv_frame)
{
	_pkt *skb;
	struct hostapd_priv *phostapdpriv  = padapter->phostapdpriv;
	struct net_device *pmgnt_netdev = phostapdpriv->pmgnt_netdev;


	skb = precv_frame->u.hdr.pkt;

	if (skb == NULL)
		return;

	skb->data = precv_frame->u.hdr.rx_data;
	skb->tail = precv_frame->u.hdr.rx_tail;
	skb->len = precv_frame->u.hdr.len;

	/* pskb_copy = rtw_skb_copy(skb);
	*	if(skb == NULL) goto _exit; */

	skb->dev = pmgnt_netdev;
	skb->ip_summed = CHECKSUM_NONE;
	skb->pkt_type = PACKET_OTHERHOST;
	/* skb->protocol = __constant_htons(0x0019); ETH_P_80211_RAW */
	skb->protocol = __constant_htons(0x0003); /*ETH_P_80211_RAW*/

	/* RTW_INFO("(1)data=0x%x, head=0x%x, tail=0x%x, mac_header=0x%x, len=%d\n", skb->data, skb->head, skb->tail, skb->mac_header, skb->len); */

	/* skb->mac.raw = skb->data; */
	skb_reset_mac_header(skb);

	/* skb_pull(skb, 24); */
	_rtw_memset(skb->cb, 0, sizeof(skb->cb));

	rtw_netif_rx(pmgnt_netdev, skb);

	precv_frame->u.hdr.pkt = NULL; /* set pointer to NULL before rtw_free_recvframe() if call rtw_netif_rx() */
}
#endif /* CONFIG_HOSTAPD_MLME */

#ifdef CONFIG_IOCTL_CFG80211
/*
 * The monitor vif of this adapter (iw phy ... interface add ... type monitor)
 * has no receiver of its own: it gets a clone of each frame the interface
 * receives in monitor mode, radiotap header included. Beside a station it
 * gets a copy of each frame the receive filter, opened for it, lets in
 * (rtw_mon_sniff.h, rtw_mon_vif_rx_copy()). In any other mode of the
 * interface the MAC filters for that mode, nothing comes through here, and
 * the vif only transmits.
 *
 * The vif's netdev is followed under RCU only: both teardown paths clear
 * pmon_ndev before they unregister it, and unregistering waits for the
 * readers (synchronize_net()) before the netdev goes. Its statistics are
 * written here only, in the one receive context of the adapter.
 */

/* Is a vif up to take a copy of the frame? */
static bool rtw_mon_vif_up(_adapter *padapter)
{
	struct net_device *mon;
	bool up;

	/* no vif, the common case: the pointer is tested, not followed */
	if (!rcu_access_pointer(adapter_wdev_data(padapter)->pmon_ndev))
		return false;

	rcu_read_lock();
	mon = rcu_dereference(adapter_wdev_data(padapter)->pmon_ndev);
	up = mon && netif_running(mon);
	rcu_read_unlock();

	return up;
}

/*
 * Hands the vif its frame of @len bytes, or counts the frame as dropped when
 * there was no memory for it (@skb NULL). @drv_skb: @skb is the driver's own
 * (the adapter's skb, where the vif alone takes the frame), counted in the
 * driver's memory statistics until the stack has it; otherwise it is the
 * vif's clone or copy, which is not. Consumes @skb: a vif that went down or
 * away since rtw_mon_vif_up() gets nothing.
 */
static void rtw_mon_vif_rx(_adapter *padapter, struct sk_buff *skb, unsigned int len, bool drv_skb)
{
	struct net_device *mon;
	int rc;

	rcu_read_lock();
	mon = rcu_dereference(adapter_wdev_data(padapter)->pmon_ndev);
	if (mon && netif_running(mon)) {
		if (!skb) {
			mon->stats.rx_dropped++;
		} else {
			if (drv_skb) {
				rc = rtw_netif_rx(mon, skb);
			} else {
				skb->dev = mon;
				rc = netif_rx(skb);
			}
			if (rc == NET_RX_SUCCESS) {
				mon->stats.rx_packets++;
				mon->stats.rx_bytes += len;
			}
			skb = NULL; /* the stack has it, or has freed it */
		}
	}
	rcu_read_unlock();

	if (skb && drv_skb)
		rtw_skb_free(skb);
	else if (skb)
		dev_kfree_skb_any(skb);
}

/*
 * A frame with an FCS error that a vif which is up did not ask for. It is
 * counted in the vif's own statistics, as the frames it gets are:
 * rx_crc_errors, and rx_errors, which includes them. rx_skip_crc_err is the
 * count of the adapter's interface, and that one may have taken this frame.
 */
static void rtw_mon_vif_crc_err(_adapter *padapter)
{
	struct net_device *mon;

	rcu_read_lock();
	mon = rcu_dereference(adapter_wdev_data(padapter)->pmon_ndev);
	if (mon && netif_running(mon)) {
		mon->stats.rx_crc_errors++;
		mon->stats.rx_errors++;
	}
	rcu_read_unlock();
}
#else
static inline bool rtw_mon_vif_up(_adapter *padapter)
{
	return false;
}

/* without a vif, rtw_mon_rx_to() names none; a frame handed here anyway is freed */
static inline void rtw_mon_vif_rx(_adapter *padapter, struct sk_buff *skb, unsigned int len, bool drv_skb)
{
	if (skb && drv_skb)
		rtw_skb_free(skb);
	else if (skb)
		dev_kfree_skb_any(skb);
}

static inline void rtw_mon_vif_crc_err(_adapter *padapter)
{
}
#endif

/* Is the vif up to take a copy of a frame received beside a station? Asked before the copy is made. */
bool rtw_mon_vif_takes(_adapter *padapter)
{
	return rtw_mon_vif_up(padapter);
}

/*
 * The vif's copy of a frame received beside a station (pre_recv_entry()),
 * radiotap header in front; NULL when there was no memory for it, which the
 * vif counts as a drop. The copy is the vif's own from the start, as its
 * clone in monitor mode is. Consumes @skb.
 */
void rtw_mon_vif_rx_copy(_adapter *padapter, struct sk_buff *skb)
{
	unsigned int len = 0;

	if (skb) {
		skb->ip_summed = CHECKSUM_NONE;
		skb->pkt_type = PACKET_OTHERHOST;
		skb->protocol = htons(0x0019); /* ETH_P_80211_RAW */
		skb_reset_mac_header(skb);
		len = skb->len;
	}
	rtw_mon_vif_rx(padapter, skb, len, false);
}

/*
 * The interfaces a monitor frame goes to (RTW_MON_FCSFAIL_IF, _VIF): the
 * adapter's interface, and a vif that is up, each unless the frame has an
 * FCS error it did not ask for (rtw_mon_flags.h). A frame with an FCS error
 * can also arrive when none asks any more, on its way while the flags
 * changed. Asked once per frame: the A-MPDU rule of each interface
 * (fill_radiotap_hdr()) and the delivery (rtw_recv_monitor()) go by the
 * same answer.
 */
u8 rtw_mon_rx_to(_adapter *padapter, bool bad_fcs)
{
	u8 fcsfail = READ_ONCE(padapter->recvpriv.mon_fcsfail);
	u8 to = 0;

	if (rtw_mon_fcs_wanted(fcsfail, RTW_MON_FCSFAIL_IF, bad_fcs))
		to |= RTW_MON_FCSFAIL_IF;
	if (rtw_mon_vif_up(padapter) && rtw_mon_fcs_wanted(fcsfail, RTW_MON_FCSFAIL_VIF, bad_fcs))
		to |= RTW_MON_FCSFAIL_VIF;
	return to;
}

/*
 * Delivers a monitor frame to the interfaces @to names (rtw_mon_rx_to()).
 * Where both take it, @mon_skb is the vif's frame (fill_radiotap_hdr()),
 * taken before the skb is handed over (which may free it); NULL where there
 * was no memory for it. Where the vif alone takes the frame it gets the skb
 * itself, and @mon_skb is NULL. Always consumes precv_frame and @mon_skb. A
 * frame it cannot hand to the stack counts as a drop; one the stack refuses
 * is counted by the core.
 */
int rtw_recv_monitor(_adapter *padapter, union recv_frame *precv_frame, u8 to, struct sk_buff *mon_skb)
{
	int ret = _FAIL;
	unsigned int len, mon_len = 0;
	struct recv_priv *precvpriv;
	_queue	*pfree_recv_queue;
	_pkt *skb;
	bool bad_fcs;
	struct rx_pkt_attrib *pattrib;

	if (NULL == precv_frame)
		goto _recv_drop;

	pattrib = &precv_frame->u.hdr.attrib;
	precvpriv = &(padapter->recvpriv);
	pfree_recv_queue = &(precvpriv->free_recv_queue);

	skb = precv_frame->u.hdr.pkt;
	if (skb == NULL) {
		RTW_INFO("%s :skb==NULL something wrong!!!!\n", __func__);
		rtw_rx_drop(precvpriv, RTW_RX_DROP_NO_SKB);
		goto _recv_drop;
	}

	skb->data = precv_frame->u.hdr.rx_data;
	skb_set_tail_pointer(skb, precv_frame->u.hdr.len);
	skb->len = precv_frame->u.hdr.len;
	skb->ip_summed = CHECKSUM_NONE;
	skb->pkt_type = PACKET_OTHERHOST;
	skb->protocol = htons(0x0019); /* ETH_P_80211_RAW */
	len = skb->len;

	/* pointers to NULL before rtw_free_recvframe(): the stack owns the skb now */
	precv_frame->u.hdr.pkt = NULL;

	/*
	 * The vif's own frame (a clone or a copy) is handed over after the skb:
	 * the interface's frame is ahead of it in the backlog. It belongs to the
	 * stack from the start and is not counted in the driver's memory
	 * statistics; the skb, which the vif gets where it alone takes the
	 * frame, is. An FCS error the vif did not ask for is counted for it
	 * instead.
	 */
	bad_fcs = pattrib->crc_err;
	if (mon_skb) {
		mon_skb->ip_summed = CHECKSUM_NONE;
		mon_skb->pkt_type = PACKET_OTHERHOST;
		mon_skb->protocol = htons(0x0019); /* ETH_P_80211_RAW */
		skb_reset_mac_header(mon_skb);
		mon_len = mon_skb->len;
	}
	if (!(to & RTW_MON_FCSFAIL_VIF) && bad_fcs)
		rtw_mon_vif_crc_err(padapter);

	/*
	 * A full backlog drops (and frees) the skb and the core already counts
	 * it in the netdev rx_dropped, so it is neither received nor counted
	 * again here. Monitor frames bypass count_rx_stats(): the traffic
	 * statistics get their bytes here, and rx_pkts from the caller on
	 * _SUCCESS.
	 */
	if (!(to & RTW_MON_FCSFAIL_IF)) {
		/* an FCS error the interface did not ask for: counted as in the modes that never ask */
		rtw_rx_drop(precvpriv, RTW_RX_SKIP_CRC_ERR);
		if (to & RTW_MON_FCSFAIL_VIF)
			rtw_mon_vif_rx(padapter, skb, len, true);
		else
			rtw_skb_free(skb);
	} else if (rtw_netif_rx(padapter->pnetdev, skb) == NET_RX_SUCCESS) {
		rtw_rx_stack_add(precvpriv, 1, len);
		precvpriv->rx_bytes += len;
		ret = _SUCCESS;
	}

	/* both take it: the vif's frame, after the interface's */
	if ((to & RTW_MON_FCSFAIL_IF) && (to & RTW_MON_FCSFAIL_VIF)) {
		rtw_mon_vif_rx(padapter, mon_skb, mon_len, false);
		mon_skb = NULL;
	}

_recv_drop:
	/* a copy the vif was not handed (no frame, no skb, no vif) */
	if (mon_skb)
		dev_kfree_skb_any(mon_skb);

	/* enqueue back to free_recv_queue */
	if (precv_frame)
		rtw_free_recvframe(precv_frame, pfree_recv_queue);

	return ret;

}

inline void rtw_rframe_set_os_pkt(union recv_frame *rframe)
{
	_pkt *skb = rframe->u.hdr.pkt;

	skb->data = rframe->u.hdr.rx_data;
	skb_set_tail_pointer(skb, rframe->u.hdr.len);
	skb->len = rframe->u.hdr.len;
}

int rtw_recv_indicatepkt(_adapter *padapter, union recv_frame *precv_frame)
{
	struct recv_priv *precvpriv;
	_queue	*pfree_recv_queue;

	precvpriv = &(padapter->recvpriv);
	pfree_recv_queue = &(precvpriv->free_recv_queue);

	if (precv_frame->u.hdr.pkt == NULL)
		goto _recv_indicatepkt_drop;

	rtw_os_recv_indicate_pkt(padapter, precv_frame->u.hdr.pkt, precv_frame);

	precv_frame->u.hdr.pkt = NULL;
	rtw_free_recvframe(precv_frame, pfree_recv_queue);
	return _SUCCESS;

_recv_indicatepkt_drop:
	rtw_free_recvframe(precv_frame, pfree_recv_queue);
	DBG_COUNTER(padapter->rx_logs.os_indicate_err);
	return _FAIL;
}

void rtw_os_read_port(_adapter *padapter, struct recv_buf *precvbuf)
{
#ifdef CONFIG_USB_HCI
	struct recv_priv *precvpriv = &padapter->recvpriv;

	precvbuf->ref_cnt--;

	/* free skb in recv_buf */
	rtw_skb_free(precvbuf->pskb);

	precvbuf->pskb = NULL;

	if (precvbuf->irp_pending == _FALSE)
		rtw_read_port(padapter, precvpriv->ff_hwaddr, 0, (unsigned char *)precvbuf);


#endif
#if defined(CONFIG_SDIO_HCI) || defined(CONFIG_GSPI_HCI)
	precvbuf->pskb = NULL;
#endif

}

