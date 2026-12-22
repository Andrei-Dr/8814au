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


#define _MLME_OSDEP_C_

#include <drv_types.h>
#include <rtw_zero_keep.h>


#ifdef RTK_DMP_PLATFORM
void Linkup_workitem_callback(struct work_struct *work)
{
	struct mlme_priv *pmlmepriv = container_of(work, struct mlme_priv, Linkup_workitem);
	_adapter *padapter = container_of(pmlmepriv, _adapter, mlmepriv);



#if (LINUX_VERSION_CODE > KERNEL_VERSION(2, 6, 12))
	kobject_uevent(&padapter->pnetdev->dev.kobj, KOBJ_LINKUP);
#else
	kobject_hotplug(&padapter->pnetdev->class_dev.kobj, KOBJ_LINKUP);
#endif

}

void Linkdown_workitem_callback(struct work_struct *work)
{
	struct mlme_priv *pmlmepriv = container_of(work, struct mlme_priv, Linkdown_workitem);
	_adapter *padapter = container_of(pmlmepriv, _adapter, mlmepriv);



#if (LINUX_VERSION_CODE > KERNEL_VERSION(2, 6, 12))
	kobject_uevent(&padapter->pnetdev->dev.kobj, KOBJ_LINKDOWN);
#else
	kobject_hotplug(&padapter->pnetdev->class_dev.kobj, KOBJ_LINKDOWN);
#endif

}
#endif

extern void rtw_indicate_wx_assoc_event(_adapter *padapter);
extern void rtw_indicate_wx_disassoc_event(_adapter *padapter);

void rtw_os_indicate_connect(_adapter *adapter)
{
	struct mlme_priv *pmlmepriv = &(adapter->mlmepriv);

#ifdef CONFIG_IOCTL_CFG80211
	if ((check_fwstate(pmlmepriv, WIFI_ADHOC_MASTER_STATE) == _TRUE) ||
	    (check_fwstate(pmlmepriv, WIFI_ADHOC_STATE) == _TRUE))
		rtw_cfg80211_ibss_indicate_connect(adapter);
	else
		rtw_cfg80211_indicate_connect(adapter);
#endif /* CONFIG_IOCTL_CFG80211 */

	rtw_indicate_wx_assoc_event(adapter);

#ifdef CONFIG_RTW_MESH
#if CONFIG_RTW_MESH_CTO_MGATE_CARRIER
	if (!rtw_mesh_cto_mgate_required(adapter))
#endif
#endif
		rtw_netif_carrier_on(adapter->pnetdev);

	if (adapter->pid[2] != 0)
		rtw_signal_process(adapter->pid[2], SIGALRM);

#ifdef RTK_DMP_PLATFORM
	_set_workitem(&adapter->mlmepriv.Linkup_workitem);
#endif


}

extern void indicate_wx_scan_complete_event(_adapter *padapter);
void rtw_os_indicate_scan_done(_adapter *padapter, bool aborted)
{
#ifdef CONFIG_IOCTL_CFG80211
	rtw_cfg80211_indicate_scan_done(padapter, aborted);
#endif
	indicate_wx_scan_complete_event(padapter);
}

/*
 * Clears the security state of an association that is over. The caller holds
 * security_key_mutex, in any context: the command thread for a queued reset,
 * the caller of a connect or join request for one that runs at its start.
 *
 * Kept, of an 802.1X association: the PMK cache (for PMK caching) and the
 * TKIP countermeasure state (the station has to stay away for 60 s). Two
 * more members are not this function's to write at all, because their
 * writers do not take security_key_mutex and may run at the same time:
 *
 * - group_key_in_hw says what the key table holds, not what the association
 *   was. The set-key handlers and the table wipe write it, and the wipe
 *   looks at it to know whether frames the MAC encrypts are still on their
 *   way. Saved and written back here, a wipe in between was lost.
 * - grp_rx_key[], the replay state of the group keys: a key install writes
 *   an entry with the RX walk held under the key mutex (rtw_rx_pn.h, struct
 *   rtw_rx_key), a sleeping lock that cannot be taken here, so zeroing it
 *   here could fall into the middle of an install. Nothing is lost by
 *   leaving it: the next association zeroes it when it joins
 *   (rtw_joinbss_update_stainfo(), as it always has, without that lock),
 *   and the next key starts its entry over (rtw_rx_key_install()).
 *
 * Not an association's at all, and kept for that reason
 * (RTW_SEC_KEEP_ALWAYS, rtw_security.h): sw_encrypt and sw_decrypt, which
 * are the module's software-crypto options; zeroed here, the first 802.1X
 * association that ended turned an option that was on off for the rest of
 * the interface's life. And the software-crypto counters, which the reset
 * of any other association leaves alone (below).
 *
 * So nothing that is kept is read and stored again: the state is zeroed
 * around those members (rtw_zero_keep.h).
 */

static void rtw_sec_state_reset(_adapter *adapter)
{
	struct security_priv *sec = &adapter->securitypriv;

	/*
	 * A frame bound to a WEP key or the group key may still be in a queue,
	 * and software encrypts it with the key as it is when the frame is
	 * sent: "no key" first, the bytes behind a barrier
	 * (xmitframe_swencrypt()).
	 */
	sec->binstallGrpkey = _FALSE;
	_rtw_memset(sec->dot11DefKeylen, 0, sizeof(sec->dot11DefKeylen));
	smp_wmb();

	if (sec->dot11AuthAlgrthm == dot11AuthAlgrthm_8021X) { /* 802.1x */
		struct rtw_zero_keep keep[] = {
			RTW_SEC_KEEP(grp_rx_key),
			RTW_SEC_KEEP(group_key_in_hw),
			RTW_SEC_KEEP(btkip_countermeasure),
			RTW_SEC_KEEP(btkip_countermeasure_time),
			RTW_SEC_KEEP(PMKIDList),
			RTW_SEC_KEEP(pmksa_clock),
			RTW_SEC_KEEP_ALWAYS
		};

		BUILD_BUG_ON(offsetof(struct security_priv, sw_encrypt) > offsetof(struct security_priv, sw_decrypt));
#ifdef DBG_SW_SEC_CNT
		/* 18 counters, wep_sw_enc_cnt_bc first and aes_sw_dec_cnt_uc last, nothing else between them */
		BUILD_BUG_ON(offsetof(struct security_priv, aes_sw_dec_cnt_uc)
			     - offsetof(struct security_priv, wep_sw_enc_cnt_bc) != 17 * sizeof(u64));
#endif

		rtw_zero_keep(sec, sizeof(*sec), keep, ARRAY_SIZE(keep));

		sec->ndisauthtype = Ndis802_11AuthModeOpen;
		sec->ndisencryptstatus = Ndis802_11WEPDisabled;

		sec->extauth_status = WLAN_STATUS_UNSPECIFIED_FAILURE;

	} else { /* reset values in securitypriv */
		sec->dot11AuthAlgrthm = dot11AuthAlgrthm_Open; /* open system */
		sec->dot11PrivacyAlgrthm = _NO_PRIVACY_;
		sec->dot11PrivacyKeyIndex = 0;
		/* the WEP keys of that association; their lengths went first (above) */
		_rtw_memset(sec->dot11DefKey, 0, sizeof(sec->dot11DefKey));

		sec->dot118021XGrpPrivacy = _NO_PRIVACY_;
		sec->dot118021XGrpKeyid = 1;

		sec->ndisauthtype = Ndis802_11AuthModeOpen;
		sec->ndisencryptstatus = Ndis802_11WEPDisabled;

		sec->extauth_status = WLAN_STATUS_UNSPECIFIED_FAILURE;
	}
}

/*
 * The queued reset of a link that ended (reset_securitypriv_hdl()). stamp is
 * what rtw_sec_reset_stamp() returned when it was queued: a connect that has
 * begun to write since, or a join asked for on the settings in place, keeps
 * its settings, and so does a connect that was already writing when the
 * reset was queued (rtw_sec_epoch.h).
 */
void rtw_reset_securitypriv(_adapter *adapter, u32 stamp)
{
	_irqL irqL;
	int due;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	due = rtw_sec_reset_due(&adapter->sec_epoch, stamp);
	if (due)
		rtw_sec_state_reset(adapter);
	else
		adapter->sec_reset_stale++;
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);

	RTW_INFO(FUNC_ADPT_FMT" - End to Disconnect%s\n", FUNC_ADPT_ARG(adapter),
		 due ? "" : " (newer settings in place: kept)");
}

/* a reset is about to be queued: the number its command carries. Any context. */
u32 rtw_sec_reset_stamp(_adapter *adapter)
{
	_irqL irqL;
	u32 stamp;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	stamp = rtw_sec_reset_queued(&adapter->sec_epoch);
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
	return stamp;
}

/*
 * The caller is about to write the settings of a next association or BSS (a
 * connect, an IBSS join). A reset still queued for the last one would clear
 * them: it runs here instead, before the first write, and the queued one
 * finds its number moved. Any context.
 */
void rtw_sec_next_assoc(_adapter *adapter)
{
	_irqL irqL;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	if (rtw_sec_connect_begin(&adapter->sec_epoch))
		rtw_sec_state_reset(adapter);
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
}

/*
 * The caller is about to write one setting of a next association by a
 * request of its own (a WEXT handler: a key, an element, an authentication
 * mode), or of a BSS about to start (hostapd: its static WEP keys, then the
 * start itself, by either interface). The first such write since the last
 * join begins the connect, as rtw_sec_next_assoc() does; the ones after it
 * are the same connect's and run no reset, or they would clear what the
 * first ones wrote. On a live link (a WEP key a dynamic WEP rekey or the
 * user sets on it), a reset owed is not that link's and is void: it would
 * clear the keys the link is using. Any context.
 */
void rtw_sec_next_setting(_adapter *adapter)
{
	_irqL irqL;
	int live = check_fwstate(&adapter->mlmepriv, _FW_LINKED) == _TRUE;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	if (rtw_sec_setting_begin(&adapter->sec_epoch, live))
		rtw_sec_state_reset(adapter);
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
}

/*
 * The user asks for a join on another network while a link is up, and the
 * request is about to end that link itself: the settings written on it are
 * the join's, not the link's, and the reset its end queues is void. Without
 * this, they are the link's and go with it (rtw_sec_setting_begin()). Any
 * context.
 */
void rtw_sec_leave_link(_adapter *adapter)
{
	_irqL irqL;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	rtw_sec_link_left(&adapter->sec_epoch);
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
}

/* the settings in place are protected: a cipher or WEP is set */
static int rtw_sec_prot(_adapter *adapter)
{
	return adapter->securitypriv.ndisencryptstatus != Ndis802_11EncryptionDisabled;
}

/*
 * A join is asked for (issued: its command is being built) on the settings
 * in place. A reset queued before this is void: where the station was still
 * linked, the disconnect inside the join queued it after the settings were
 * written. Any context.
 */
void rtw_sec_join_begin(_adapter *adapter, bool issued)
{
	_irqL irqL;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	if (issued)
		rtw_sec_join_issued(&adapter->sec_epoch);
	else {
		rtw_sec_join_asked(&adapter->sec_epoch, 0);
		rtw_sec_join_prot_asked(&adapter->sec_epoch, 0, rtw_sec_prot(adapter));
	}
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
}

/*
 * The user asks for a join (a set-SSID, set-BSSID or connect request) on the
 * settings in place. After a connect's writes those are the connect's, and
 * a reset queued since is void, as for any join. With no connect before it,
 * a reset still owed is of a link that ended with nothing written since:
 * the settings in place are the old link's, and the reset runs here instead
 * of never. Any context.
 */
void rtw_sec_join_by_user(_adapter *adapter)
{
	_irqL irqL;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	if (rtw_sec_join_asked(&adapter->sec_epoch, 1))
		rtw_sec_state_reset(adapter);
	/* what is in place now, after the reset: what the join is asked for on */
	rtw_sec_join_prot_asked(&adapter->sec_epoch, 1, rtw_sec_prot(adapter));
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
}

/*
 * The scan of a join asked for has ended and the join is about to be made:
 * whether the settings in place are less than what it was asked for on
 * (rtw_sec_join_lesser()). Any context; the scan's end calls it with
 * pmlmepriv->lock held, which is taken before security_key_mutex.
 */
bool rtw_sec_join_lesser_now(_adapter *adapter)
{
	_irqL irqL;
	bool lesser;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	lesser = rtw_sec_join_lesser(&adapter->sec_epoch, rtw_sec_prot(adapter));
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
	return lesser;
}

/*
 * The command of a join asked for (a join, or the ad-hoc network an ad-hoc
 * join starts when it finds none) is about to be built on the settings in
 * place: it is issued, as rtw_sec_join_begin() issues one, unless they are
 * less than what it was asked for on. The BSS was chosen just before, and
 * never an open one while encryption was set (rtw_is_desired_network()): a
 * request that turned encryption off is either seen by this look, or it
 * came after a BSS with privacy was chosen. One hold of the mutex for the
 * look and the issue. Returns whether the join is issued. Any context; the
 * scan's end calls it with pmlmepriv->lock held.
 */
bool rtw_sec_join_issue_now(_adapter *adapter)
{
	_irqL irqL;
	bool issued;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	issued = rtw_sec_join_issue(&adapter->sec_epoch, rtw_sec_prot(adapter));
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
	return issued;
}

/*
 * The request whose settings wait for their join (a connect, an IBSS join,
 * an AP start) returns an error after it began to write, or the user takes
 * a connect back before its join: no join will follow. What it wrote goes
 * now, and a join asked for later with nothing written does not go out on
 * it. Nothing happens when no such settings wait. Any context but one
 * holding pmlmepriv->lock.
 *
 * The join they waited for is called off first, whether or not they were
 * written: a scan of an earlier request still running would join on what
 * the reset leaves, no security at all (rtw_join_call_off()).
 */
void rtw_sec_assoc_abandoned(_adapter *adapter)
{
	_irqL irqL;

	rtw_join_call_off(adapter, false);

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	if (rtw_sec_connect_abandoned(&adapter->sec_epoch))
		rtw_sec_state_reset(adapter);
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
}

/*
 * The join that was asked for found no BSS and will not be issued. If the
 * settings in place waited for it, their connect is over and they go; the
 * disconnect the caller reports next queues a reset that is due again. If a
 * newer connect is writing, nothing is touched. Any context.
 */
void rtw_sec_join_no_bss(_adapter *adapter)
{
	_irqL irqL;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	if (rtw_sec_join_dropped(&adapter->sec_epoch))
		rtw_sec_state_reset(adapter);
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
}

/* the join that was issued could not start: its settings go, unless newer ones are in place */
void rtw_sec_join_failed(_adapter *adapter)
{
	_irqL irqL;

	_enter_critical_bh(&adapter->security_key_mutex, &irqL);
	if (rtw_sec_join_failed_due(&adapter->sec_epoch))
		rtw_sec_state_reset(adapter);
	else
		adapter->sec_reset_stale++;
	_exit_critical_bh(&adapter->security_key_mutex, &irqL);
}

void rtw_os_indicate_disconnect(_adapter *adapter,  u16 reason, u8 locally_generated)
{
	/* RT_PMKID_LIST   backupPMKIDList[NUM_PMKID_CACHE]; */


	rtw_netif_carrier_off(adapter->pnetdev); /* Do it first for tx broadcast pkt after disconnection issue! */

#ifdef CONFIG_IOCTL_CFG80211
	rtw_cfg80211_indicate_disconnect(adapter,  reason, locally_generated);
#endif /* CONFIG_IOCTL_CFG80211 */

	rtw_indicate_wx_disassoc_event(adapter);

#ifdef RTK_DMP_PLATFORM
	_set_workitem(&adapter->mlmepriv.Linkdown_workitem);
#endif
	/* modify for CONFIG_IEEE80211W, none 11w also can use the same command */
	rtw_reset_securitypriv_cmd(adapter);


}

void rtw_report_sec_ie(_adapter *adapter, u8 authmode, u8 *sec_ie)
{
	static const char head[] = "ASSOCINFO(ReqIEs=";
	uint	len, i;
	u8	*buff, *p;
	union iwreq_data wrqu;



	buff = NULL;
	if (authmode == _WPA_IE_ID_) {
		/*
		 * The event is the head, two hex digits for each byte of the
		 * element, ")" and the end of the string. An element that does
		 * not fit whole is not reported in part.
		 */
		len = sec_ie[1] + 2;
		if (sizeof(head) + 2 * len + 1 > IW_CUSTOM_MAX)
			return;

		buff = rtw_zmalloc(IW_CUSTOM_MAX);
		if (NULL == buff) {
			RTW_INFO(FUNC_ADPT_FMT ": alloc memory FAIL!!\n",
				 FUNC_ADPT_ARG(adapter));
			return;
		}
		p = buff;

		p += sprintf(p, "%s", head);

		for (i = 0; i < len; i++)
			p += sprintf(p, "%02x", sec_ie[i]);

		p += sprintf(p, ")");

		_rtw_memset(&wrqu, 0, sizeof(wrqu));

		wrqu.data.length = p - buff;

		wrqu.data.length = (wrqu.data.length < IW_CUSTOM_MAX) ? wrqu.data.length : IW_CUSTOM_MAX;

#ifndef CONFIG_IOCTL_CFG80211
		wireless_send_event(adapter->pnetdev, IWEVCUSTOM, &wrqu, buff);
#endif

		rtw_mfree(buff, IW_CUSTOM_MAX);
	}


}

#ifdef CONFIG_AP_MODE

void rtw_indicate_sta_assoc_event(_adapter *padapter, struct sta_info *psta)
{
	union iwreq_data wrqu;
	struct sta_priv *pstapriv = &padapter->stapriv;

	if (psta == NULL)
		return;

	/* the row of an association id is at the id minus one: none for 0 */
	if (psta->cmn.aid == 0 || psta->cmn.aid > pstapriv->max_aid)
		return;

	if (pstapriv->sta_aid[psta->cmn.aid - 1] != psta)
		return;


	wrqu.addr.sa_family = ARPHRD_ETHER;

	_rtw_memcpy(wrqu.addr.sa_data, psta->cmn.mac_addr, ETH_ALEN);

	RTW_INFO("+rtw_indicate_sta_assoc_event\n");

#ifndef CONFIG_IOCTL_CFG80211
	wireless_send_event(padapter->pnetdev, IWEVREGISTERED, &wrqu, NULL);
#endif

}

void rtw_indicate_sta_disassoc_event(_adapter *padapter, struct sta_info *psta)
{
	union iwreq_data wrqu;
	struct sta_priv *pstapriv = &padapter->stapriv;

	if (psta == NULL)
		return;

	/* the row of an association id is at the id minus one: none for 0 */
	if (psta->cmn.aid == 0 || psta->cmn.aid > pstapriv->max_aid)
		return;

	if (pstapriv->sta_aid[psta->cmn.aid - 1] != psta)
		return;


	wrqu.addr.sa_family = ARPHRD_ETHER;

	_rtw_memcpy(wrqu.addr.sa_data, psta->cmn.mac_addr, ETH_ALEN);

	RTW_INFO("+rtw_indicate_sta_disassoc_event\n");

#ifndef CONFIG_IOCTL_CFG80211
	wireless_send_event(padapter->pnetdev, IWEVEXPIRED, &wrqu, NULL);
#endif

}


#ifdef CONFIG_HOSTAPD_MLME

static int mgnt_xmit_entry(struct sk_buff *skb, struct net_device *pnetdev)
{
	struct hostapd_priv *phostapdpriv = rtw_netdev_priv(pnetdev);
	_adapter *padapter = (_adapter *)phostapdpriv->padapter;

	/* RTW_INFO("%s\n", __FUNCTION__); */

	return rtw_hal_hostap_mgnt_xmit_entry(padapter, skb);
}

static int mgnt_netdev_open(struct net_device *pnetdev)
{
	struct hostapd_priv *phostapdpriv = rtw_netdev_priv(pnetdev);

	RTW_INFO("mgnt_netdev_open: MAC Address:" MAC_FMT "\n", MAC_ARG(pnetdev->dev_addr));


	init_usb_anchor(&phostapdpriv->anchored);

	rtw_netif_wake_queue(pnetdev);

	rtw_netif_carrier_on(pnetdev);

	/* rtw_write16(phostapdpriv->padapter, 0x0116, 0x0100); */ /* only excluding beacon */

	return 0;
}
static int mgnt_netdev_close(struct net_device *pnetdev)
{
	struct hostapd_priv *phostapdpriv = rtw_netdev_priv(pnetdev);

	RTW_INFO("%s\n", __FUNCTION__);

	usb_kill_anchored_urbs(&phostapdpriv->anchored);

	rtw_netif_carrier_off(pnetdev);

	rtw_netif_stop_queue(pnetdev);

	/* rtw_write16(phostapdpriv->padapter, 0x0116, 0x3f3f); */

	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29))
static const struct net_device_ops rtl871x_mgnt_netdev_ops = {
	.ndo_open = mgnt_netdev_open,
	.ndo_stop = mgnt_netdev_close,
	.ndo_start_xmit = mgnt_xmit_entry,
	#if 0
	.ndo_set_mac_address = r871x_net_set_mac_address,
	.ndo_get_stats = r871x_net_get_stats,
	.ndo_do_ioctl = r871x_mp_ioctl,
	#endif
};
#endif

int hostapd_mode_init(_adapter *padapter)
{
	unsigned char mac[ETH_ALEN];
	struct hostapd_priv *phostapdpriv;
	struct net_device *pnetdev;

	pnetdev = rtw_alloc_etherdev(sizeof(struct hostapd_priv));
	if (!pnetdev)
		return -ENOMEM;

	/* SET_MODULE_OWNER(pnetdev); */
	ether_setup(pnetdev);

	/* pnetdev->type = ARPHRD_IEEE80211; */

	phostapdpriv = rtw_netdev_priv(pnetdev);
	phostapdpriv->pmgnt_netdev = pnetdev;
	phostapdpriv->padapter = padapter;
	padapter->phostapdpriv = phostapdpriv;

	/* pnetdev->init = NULL; */

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29))

	RTW_INFO("register rtl871x_mgnt_netdev_ops to netdev_ops\n");

	pnetdev->netdev_ops = &rtl871x_mgnt_netdev_ops;

#else

	pnetdev->open = mgnt_netdev_open;

	pnetdev->stop = mgnt_netdev_close;

	pnetdev->hard_start_xmit = mgnt_xmit_entry;

	/* pnetdev->set_mac_address = r871x_net_set_mac_address; */

	/* pnetdev->get_stats = r871x_net_get_stats; */

	/* pnetdev->do_ioctl = r871x_mp_ioctl; */

#endif

	pnetdev->watchdog_timeo = HZ; /* 1 second timeout */

	/* pnetdev->wireless_handlers = NULL; */




	if (dev_alloc_name(pnetdev, "mgnt.wlan%d") < 0)
		RTW_INFO("hostapd_mode_init(): dev_alloc_name, fail!\n");


	/* SET_NETDEV_DEV(pnetdev, pintfpriv->udev); */


	mac[0] = 0x00;
	mac[1] = 0xe0;
	mac[2] = 0x4c;
	mac[3] = 0x87;
	mac[4] = 0x11;
	mac[5] = 0x12;

	_rtw_memcpy(pnetdev->dev_addr, mac, ETH_ALEN);


	rtw_netif_carrier_off(pnetdev);


	/* Tell the network stack we exist */
	if (register_netdev(pnetdev) != 0) {
		RTW_INFO("hostapd_mode_init(): register_netdev fail!\n");

		if (pnetdev)
			rtw_free_netdev(pnetdev);
	}

	return 0;

}

void hostapd_mode_unload(_adapter *padapter)
{
	struct hostapd_priv *phostapdpriv = padapter->phostapdpriv;
	struct net_device *pnetdev = phostapdpriv->pmgnt_netdev;

	unregister_netdev(pnetdev);
	rtw_free_netdev(pnetdev);

}

#endif
#endif
