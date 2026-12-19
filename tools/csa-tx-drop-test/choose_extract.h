static bool rtw_chset_chbw_can_beacon(struct dvobj_priv *dvobj, RT_CHANNEL_INFO *chset, u8 ch, u8 bw, u8 offset)
{
	u8 *op_chs;
	u8 op_ch_num;
	int i, idx;

	if (!rtw_get_op_chs_by_cch_bw(rtw_get_center_ch(ch, bw, offset), bw, &op_chs, &op_ch_num) || !op_ch_num)
		return false;

	for (i = 0; i < op_ch_num; i++) {
		idx = rtw_chset_search_ch(chset, op_chs[i]);
		if (idx < 0 || (rtw_chset_ch_rule(dvobj, op_chs[i], true, chset[idx].ScanType == SCAN_PASSIVE)
			& (RTW_REGD_CH_DISABLED | RTW_REGD_CH_NO_IR)))
			return false;
	}

	return true;
}
bool rtw_choose_shortest_waiting_ch(struct rf_ctl_t *rfctl, u8 sel_ch, u8 max_bw
	, u8 *dec_ch, u8 *dec_bw, u8 *dec_offset
	, u8 d_flags, u8 cur_ch, u8 same_band_prefer, u8 mesh_only)
{
#ifndef DBG_CHOOSE_SHORTEST_WAITING_CH
#define DBG_CHOOSE_SHORTEST_WAITING_CH 0
#endif
	struct dvobj_priv *dvobj = rfctl_to_dvobj(rfctl);
	struct registry_priv *regsty = dvobj_to_regsty(dvobj);
	u8 ch, bw, offset;
	u8 ch_c = 0, bw_c = 0, offset_c = 0;
	int i;
	u32 min_waiting_ms = 0;
	RT_CHANNEL_INFO *chset;
	u8 chset_num;

	if (!dec_ch || !dec_bw || !dec_offset) {
		rtw_warn_on(1);
		return _FALSE;
	}

	/*
	 * one generation of the channel set for the whole choice, read outside
	 * its lock: the device's copy, one choice at a time (drv_types.h)
	 */
	_enter_critical_mutex_lock(&rfctl->choose_chset_mutex, NULL);
	chset = rfctl->choose_chset;
	chset_num = rtw_rfctl_chset_snapshot(rfctl, chset);

	/* full search and narrow bw judegement first to avoid potetial judegement timing issue */
	for (bw = CHANNEL_WIDTH_20; bw <= max_bw; bw++) {
		if (!hal_is_bw_support(dvobj_get_primary_adapter(dvobj), bw))
			continue;

		for (i = 0; i < chset_num; i++) {
			u32 non_ocp_ms = 0;
			u32 cac_ms = 0;
			u32 waiting_ms = 0;

			ch = chset[i].ChannelNum;
			if (sel_ch > 0 && ch != sel_ch)
				continue;

			if ((d_flags & RTW_CHF_2G) && ch <= 14)
				continue;

			if ((d_flags & RTW_CHF_5G) && ch > 14)
				continue;

			if (ch > 14) {
				if (bw > REGSTY_BW_5G(regsty))
					continue;
			} else {
				if (bw > REGSTY_BW_2G(regsty))
					continue;
			}

			if (mesh_only && ch >= 5 && ch <= 9 && bw > CHANNEL_WIDTH_20)
				continue;

			if (!rtw_get_offset_by_chbw(ch, bw, &offset))
				continue;

			if (!rtw_chset_is_chbw_valid(chset, ch, bw, offset))
				continue;

			if ((d_flags & RTW_CHF_NON_OCP) && rtw_chset_is_chbw_non_ocp(chset, ch, bw, offset))
				continue;

			if ((d_flags & RTW_CHF_DFS) && rtw_is_dfs_chbw(ch, bw, offset))
				continue;

			if ((d_flags & RTW_CHF_LONG_CAC) && rtw_is_long_cac_ch(ch, bw, offset, rtw_odm_get_dfs_domain(dvobj)))
				continue;

			if ((d_flags & RTW_CHF_NON_DFS) && !rtw_is_dfs_chbw(ch, bw, offset))
				continue;

			if ((d_flags & RTW_CHF_NON_LONG_CAC) && !rtw_is_long_cac_ch(ch, bw, offset, rtw_odm_get_dfs_domain(dvobj)))
				continue;

			if ((d_flags & RTW_CHF_NO_IR) && !rtw_chset_chbw_can_beacon(dvobj, chset, ch, bw, offset))
				continue;

			#ifdef CONFIG_DFS_MASTER
			waiting_ms = rtw_get_ch_waiting_ms(rfctl, ch, bw, offset, &non_ocp_ms, &cac_ms);
			#endif

			if (DBG_CHOOSE_SHORTEST_WAITING_CH)
				RTW_INFO("%s:%u,%u,%u %u(non_ocp:%u, cac:%u)\n"
					, __func__, ch, bw, offset, waiting_ms, non_ocp_ms, cac_ms);

			if (ch_c == 0
				/* first: smaller wating time */
				|| min_waiting_ms > waiting_ms
				/* then: wider bw */
				|| (min_waiting_ms == waiting_ms && bw > bw_c)
				/* then: same band if requested */
				|| (same_band_prefer && min_waiting_ms == waiting_ms && bw == bw_c
					&& !rtw_is_same_band(cur_ch, ch_c) && rtw_is_same_band(cur_ch, ch))
			) {
				ch_c = ch;
				bw_c = bw;
				offset_c = offset;
				min_waiting_ms = waiting_ms;
			}
		}
	}

	_exit_critical_mutex(&rfctl->choose_chset_mutex, NULL);

	if (ch_c != 0) {
		RTW_INFO("%s: d_flags:0x%02x cur_ch:%u sb_prefer:%u%s %u,%u,%u waiting_ms:%u\n"
			, __func__, d_flags, cur_ch, same_band_prefer
			, mesh_only ? " mesh_only" : ""
			, ch_c, bw_c, offset_c, min_waiting_ms);

		*dec_ch = ch_c;
		*dec_bw = bw_c;
		*dec_offset = offset_c;
		return _TRUE;
	}

	if (d_flags == 0) {
		RTW_INFO("%s: sel_ch:%u max_bw:%u d_flags:0x%02x cur_ch:%u sb_prefer:%u%s\n"
			, __func__, sel_ch, max_bw, d_flags, cur_ch, same_band_prefer
			, mesh_only ? " mesh_only" : "");
		rtw_warn_on(1);
	}

	return _FALSE;
}
int rtw_chset_search_ch(RT_CHANNEL_INFO *ch_set, const u32 ch)
{
	int i;

	if (ch == 0)
		return -1;

	for (i = 0; i < MAX_CHANNEL_NUM && ch_set[i].ChannelNum != 0; i++) {
		if (ch == ch_set[i].ChannelNum)
			return i;
	}

	return -1;
}
unsigned int rtw_chset_ch_rule(struct dvobj_priv *dvobj, u8 ch, bool in_set, bool passive)
{
	bool dfs = false;

#ifdef CONFIG_DFS
	dfs = rtw_is_dfs_ch(ch);
#endif
#if defined(CONFIG_DFS_MASTER)
	if (!rtw_odm_dfs_domain_unknown(dvobj))
		passive = dfs = false;
#endif
	return rtw_regd_ch_rule(in_set, passive, dfs);
}
bool rtw_rfctl_chset_can_beacon(struct rf_ctl_t *rfctl, u8 ch, u8 bw, u8 offset)
{
	_irqL irqL;
	bool can;

	_enter_critical_bh(&rfctl->chset_lock, &irqL);
	can = rtw_chset_chbw_can_beacon(rfctl_to_dvobj(rfctl), rfctl->channel_set, ch, bw, offset);
	_exit_critical_bh(&rfctl->chset_lock, &irqL);

	return can;
}
