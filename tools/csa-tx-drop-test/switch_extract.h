static u8 rtw_dfs_ch_switch_fallback_ch(struct dvobj_priv *dvobj)
{
	struct rf_ctl_t *rfctl = dvobj_to_rfctl(dvobj);
	bool has_2g = IsSupported24G(dvobj_to_regsty(dvobj)->wireless_mode);
	u8 d_flags = RTW_CHF_DFS | RTW_CHF_NON_OCP | RTW_CHF_NO_IR | (has_2g ? 0 : RTW_CHF_2G);
	u8 pref = 1;
	u8 ch = 0, bw, offset;

	if (!has_2g
		#ifdef CONFIG_DFS_MASTER
		|| rfctl->radar_detected
		#endif
	)
		pref = 36;

	if (rtw_choose_shortest_waiting_ch(rfctl, pref, CHANNEL_WIDTH_20, &ch, &bw, &offset, d_flags, pref, 1, 0)
		&& rtw_rfctl_chset_can_beacon(rfctl, ch, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE))
		return ch;
	if (rtw_choose_shortest_waiting_ch(rfctl, 0, CHANNEL_WIDTH_20, &ch, &bw, &offset, d_flags, pref, 1, 0)
		&& rtw_rfctl_chset_can_beacon(rfctl, ch, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE))
		return ch;
	return 0;
}
static _adapter *rtw_csa_tx_drop_other(struct dvobj_priv *dvobj, u8 switched_ifbmp)
{
	int i;

	for (i = 0; i < dvobj->iface_nums; i++) {
		_adapter *iface = dvobj->padapters[i];

		if (!iface)
			continue;

		/*
		 * The monitor vif sets no fwstate on the adapter it sends through,
		 * and it is another interface than the station it hangs off: it
		 * holds here even on an interface the switch ends, so a monitor is
		 * never held off injection by the cycle.
		 */
#ifdef CONFIG_IOCTL_CFG80211
		if (rtw_cfg80211_mon_vif_running(iface))
			return iface;
#endif

		if (switched_ifbmp & BIT(iface->iface_id))
			continue;

		if (CHK_MLME_STATE(iface, WIFI_ASOC_STATE | WIFI_UNDER_LINKING |
				   WIFI_UNDER_WPS | WIFI_SITE_MONITOR | WIFI_MONITOR_STATE |
				   WIFI_ADHOC_STATE | WIFI_ADHOC_MASTER_STATE |
				   WIFI_AP_STATE | WIFI_MESH_STATE))
			return iface;
	}

	return NULL;
}
static void rtw_csa_tx_drop_run(_adapter *adapter)
{
	_adapter *pri = GET_PRIMARY_ADAPTER(adapter);
	struct pwrctrl_priv *pwrpriv = adapter_to_pwrctl(pri);
	systime start = rtw_get_current_time();
	int up;

	_enter_pwrlock(&pwrpriv->lock);

	if (pwrpriv->bips_processing || pwrpriv->rf_pwrstate == rf_off) {
		_exit_pwrlock(&pwrpriv->lock);
		RTW_INFO("%s chip already powered down or in a power transition: nothing held for it to send\n", __func__);
		return;
	}

	rtw_ips_pwr_down(pri);
	up = rtw_ips_pwr_up(pri);
	if (up != _SUCCESS) {
		pri->net_closed = _TRUE;
		RTW_DISABLE_FUNC(pri, DF_TX_BIT);
	}

	_exit_pwrlock(&pwrpriv->lock);

	if (up == _SUCCESS)
		RTW_INFO("%s dropped what the chip held for the ended links: power cycled in %d ms\n",
			 __func__, rtw_get_passing_time_ms(start));
	else
		RTW_ERR("%s the chip did not come back: it stays powered down, TX off, until the interface goes down and up\n", __func__);
}
static void rtw_csa_tx_drop_stay(_adapter *pri, u8 switched_ifbmp)
{
	_adapter *other = rtw_csa_tx_drop_other(adapter_to_dvobj(pri), switched_ifbmp);

	if (other) {
		RTW_INFO("%s iface %u still uses the chip: what it holds for the ended links leaves on ch%u\n",
			 __func__, other->iface_id, rtw_get_oper_ch(pri));
		return;
	}

	rtw_csa_tx_drop_run(pri);
}
static void rtw_dfs_end_links(_adapter *pri, u8 switched_ifbmp)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(pri);
	int i;

	if (!switched_ifbmp)
		return;

	for (i = 0; i < dvobj->iface_nums; i++) {
		_adapter *iface = dvobj->padapters[i];

		if (!iface || !(switched_ifbmp & BIT(iface->iface_id)))
			continue;
		rtw_disassoc_cmd(iface, 0, RTW_CMDF_DIRECTLY);
		rtw_indicate_disconnect(iface, 0, _FALSE);
		rtw_free_assoc_resources(iface, _TRUE);
		rtw_free_network_queue(iface, _TRUE);
	}
}
void rtw_csa_tx_drop_trigger(_adapter *adapter)
{
	_adapter *pri = GET_PRIMARY_ADAPTER(adapter);
	u8 ifbmp_s = rtw_mi_get_ld_sta_ifbmp(pri);

	rtw_dfs_end_links(pri, ifbmp_s);
	rtw_csa_tx_drop_stay(pri, ifbmp_s);
	rtw_hal_macid_wakeup_all_used(pri);
	rtw_mi_os_xmit_schedule(pri);
}
void rtw_dfs_ch_switch_hdl(struct dvobj_priv *dvobj)
{
	struct rf_ctl_t *rfctl = dvobj_to_rfctl(dvobj);
	_adapter *pri_adapter = dvobj_get_primary_adapter(dvobj);
	u8 ifbmp_m = rtw_mi_get_ap_mesh_ifbmp(pri_adapter);
	u8 ifbmp_s = rtw_mi_get_ld_sta_ifbmp(pri_adapter);
	s16 req_ch;

	rtw_hal_macid_sleep_all_used(pri_adapter);

	if (rtw_rfctl_chset_has_ch(rfctl, rfctl->csa_ch)
		&& !rtw_chset_is_ch_non_ocp(rfctl->channel_set, rfctl->csa_ch)
	) {
		/* CSA channel available and valid */
		req_ch = rfctl->csa_ch;
		RTW_INFO("%s valid CSA ch%u\n", __func__, rfctl->csa_ch);
	} else if (ifbmp_m) {
		/* no available or valid CSA channel, having AP/MESH ifaces */
		req_ch = REQ_CH_NONE;
		RTW_INFO("%s ch sel by AP/MESH ifaces\n", __func__);
	} else {
		/* no available or valid CSA channel and no AP/MESH ifaces */
		req_ch = rtw_dfs_ch_switch_fallback_ch(dvobj);
		if (req_ch == 0)
			RTW_WARN("%s no channel of the plan in force to switch to: the chip stays on ch%u\n"
				, __func__, rtw_get_oper_ch(pri_adapter));
		else
			RTW_INFO("%s switch to ch%d\n", __func__, req_ch);
	}

	/*
	 * The associated stations are switching. No deauthentication goes to
	 * their APs: nothing would make it leave before the retune below (the
	 * MAC IDs sleep from above until the end, and the frame may still be
	 * in a transfer or in the chip), so it went out on the new channel,
	 * where that AP is not. The disconnect below sends none either while
	 * a switch is pending (disconnect_hdl()); the AP that announced it is
	 * leaving the channel. The stations' links end with their queued
	 * frames (rtw_free_assoc_resources()). A frame already in a transfer
	 * or in the chip is not recalled and can leave after the retune, so
	 * every retune here goes to a channel the plan has: the announced one
	 * (checked above), the one an AP interface selects in the plan, or the
	 * fallback (rtw_dfs_ch_switch_fallback_ch()); with no fallback the chip
	 * stays where it is.
	 */
	if (ifbmp_s) {
		_adapter *iface;
		int i;

		for (i = 0; i < dvobj->iface_nums; i++) {
			iface = dvobj->padapters[i];
			if (!iface || !(ifbmp_s & BIT(iface->iface_id)))
				continue;
			set_fwstate(&iface->mlmepriv, WIFI_OP_CH_SWITCHING);
		}
	}

#ifdef CONFIG_AP_MODE
	if (ifbmp_m) {
		/* trigger channel selection without consideraton of asoc STA ifaces */
		rtw_change_bss_chbw_cmd(dvobj_get_primary_adapter(dvobj), RTW_CMDF_DIRECTLY
			, ifbmp_m, ifbmp_s, req_ch, REQ_BW_ORI, REQ_OFFSET_NONE);
	} else
#endif
	{
		/* no AP/MESH iface, switch DFS status and channel directly */
		#ifdef CONFIG_DFS_MASTER
		rtw_dfs_rd_en_decision(pri_adapter, MLME_OPCH_SWITCH, ifbmp_s);
		#endif
		/* no fallback: the plan has no channel to go to, the chip stays */
		if (req_ch > 0)
			set_channel_bwmode(pri_adapter, req_ch, HAL_PRIME_CHNL_OFFSET_DONT_CARE, CHANNEL_WIDTH_20);
	}

	/* make asoc STA ifaces disconnect */
	/* TODO: true op ch switching */
	rtw_dfs_end_links(pri_adapter, ifbmp_s);

	rfctl->csa_ch = 0;

	/*
	 * The chip stayed on the ended links' channel (the fallback had none):
	 * what it still holds for them would leave on that channel the moment
	 * the MAC IDs wake. End it with the links, after the disconnect loop
	 * and before the wake, so nothing wakes a MAC ID between the two. The
	 * choice is read once, here, where it is made (rtw_csa_tx_drop):
	 * 0 = those frames leave as they always did. The tail is in every
	 * build: the power down/up pair it runs does not need power save to
	 * be configured, only to not be mid-transition when it runs.
	 */
	if (req_ch == 0 && READ_ONCE(rtw_csa_tx_drop))
		rtw_csa_tx_drop_stay(pri_adapter, ifbmp_s);

	rtw_hal_macid_wakeup_all_used(pri_adapter);
	rtw_mi_os_xmit_schedule(pri_adapter);
}
