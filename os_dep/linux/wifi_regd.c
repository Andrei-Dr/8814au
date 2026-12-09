/******************************************************************************
 *
 * Copyright(c) 2009-2010 - 2017 Realtek Corporation.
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

#include <drv_types.h>

#ifdef CONFIG_IOCTL_CFG80211

#include <rtw_wifi_regd.h>
#include <rtw_chplan_rules.h>
#include <rtw_regd_user.h>

/*
 *Only these channels all allow active
 *scan on all world regulatory domains
 */

/* 2G chan 01 - chan 11 */
#define RTW_2GHZ_CH01_11	\
	REG_RULE(2412-10, 2462+10, 40, 0, 20, 0)

/*
 *We enable active scan on these a case
 *by case basis by regulatory domain
 */

/* 2G chan 12 - chan 13, PASSIV SCAN */
#define RTW_2GHZ_CH12_13	\
	REG_RULE(2467-10, 2472+10, 40, 0, 20,	\
		 NL80211_RRF_PASSIVE_SCAN)

/* 5G chan 36 - chan 165 */
#define RTW_5GHZ_5150_5850	\
	REG_RULE(5150-10, 5850+10, 40, 0, 30,	\
		 NL80211_RRF_PASSIVE_SCAN | NL80211_RRF_NO_IBSS)

static const struct ieee80211_regdomain rtw_regdom_rd = {
	.n_reg_rules = 3,
	.alpha2 = "99",
	.reg_rules = {
		RTW_2GHZ_CH01_11,
		RTW_2GHZ_CH12_13,
		RTW_5GHZ_5150_5850,
	}
};

#if 0
/*
 * REG_RULE(freq start, freq end, bandwidth, max gain, eirp, reg_flags)
 */

static struct country_code_to_enum_rd allCountries[] = {
	{COUNTRY_CODE_USER, "RD"},
};

/* 2G chan 14, PASSIVS SCAN, NO OFDM (B only) */
#define RTW_2GHZ_CH14	\
	REG_RULE(2484-10, 2484+10, 40, 0, 20,	\
		 NL80211_RRF_PASSIVE_SCAN | NL80211_RRF_NO_OFDM)

/* 5G chan 36 - chan 64 */
#define RTW_5GHZ_5150_5350	\
	REG_RULE(5150-10, 5350+10, 40, 0, 30,	\
	NL80211_RRF_PASSIVE_SCAN | NL80211_RRF_NO_IBSS)

/* 5G chan 100 - chan 165 */
#define RTW_5GHZ_5470_5850	\
	REG_RULE(5470-10, 5850+10, 40, 0, 30, \
	NL80211_RRF_PASSIVE_SCAN | NL80211_RRF_NO_IBSS)

/* 5G chan 149 - chan 165 */
#define RTW_5GHZ_5725_5850	\
	REG_RULE(5725-10, 5850+10, 40, 0, 30, \
	NL80211_RRF_PASSIVE_SCAN | NL80211_RRF_NO_IBSS)


static const struct ieee80211_regdomain rtw_regdom_11 = {
	.n_reg_rules = 1,
	.alpha2 = "99",
	.reg_rules = {
		RTW_2GHZ_CH01_11,
	}
};

static const struct ieee80211_regdomain rtw_regdom_12_13 = {
	.n_reg_rules = 2,
	.alpha2 = "99",
	.reg_rules = {
		RTW_2GHZ_CH01_11,
		RTW_2GHZ_CH12_13,
	}
};

static const struct ieee80211_regdomain rtw_regdom_no_midband = {
	.n_reg_rules = 3,
	.alpha2 = "99",
	.reg_rules = {
		RTW_2GHZ_CH01_11,
		RTW_5GHZ_5150_5350,
		RTW_5GHZ_5725_5850,
	}
};

static const struct ieee80211_regdomain rtw_regdom_60_64 = {
	.n_reg_rules = 3,
	.alpha2 = "99",
	.reg_rules = {
		RTW_2GHZ_CH01_11,
		RTW_2GHZ_CH12_13,
		RTW_5GHZ_5725_5850,
	}
};

static const struct ieee80211_regdomain rtw_regdom_14_60_64 = {
	.n_reg_rules = 4,
	.alpha2 = "99",
	.reg_rules = {
		RTW_2GHZ_CH01_11,
		RTW_2GHZ_CH12_13,
		RTW_2GHZ_CH14,
		RTW_5GHZ_5725_5850,
	}
};

static const struct ieee80211_regdomain rtw_regdom_14 = {
	.n_reg_rules = 3,
	.alpha2 = "99",
	.reg_rules = {
		RTW_2GHZ_CH01_11,
		RTW_2GHZ_CH12_13,
		RTW_2GHZ_CH14,
	}
};


static struct rtw_regulatory *rtw_regd;
#endif

#if 0 /* not_yet */
static void _rtw_reg_apply_beaconing_flags(struct wiphy *wiphy,
		enum nl80211_reg_initiator initiator)
{
	enum nl80211_band band;
	struct ieee80211_supported_band *sband;
	const struct ieee80211_reg_rule *reg_rule;
	struct ieee80211_channel *ch;
	unsigned int i;
	u32 bandwidth = 0;
	int r;

	for (band = 0; band < NUM_NL80211_BANDS; band++) {

		if (!wiphy->bands[band])
			continue;

		sband = wiphy->bands[band];

		for (i = 0; i < sband->n_channels; i++) {
			ch = &sband->channels[i];
			if (rtw_is_dfs_ch(ch->hw_value) ||
			    (ch->flags & IEEE80211_CHAN_RADAR))
				continue;
			if (initiator == NL80211_REGDOM_SET_BY_COUNTRY_IE) {
				r = freq_reg_info(wiphy, ch->center_freq,
						  bandwidth, &reg_rule);
				if (r)
					continue;

				/*
				 *If 11d had a rule for this channel ensure
				 *we enable adhoc/beaconing if it allows us to
				 *use it. Note that we would have disabled it
				 *by applying our static world regdomain by
				 *default during init, prior to calling our
				 *regulatory_hint().
				 */

				if (!(reg_rule->flags & NL80211_RRF_NO_IBSS))
					ch->flags &= ~IEEE80211_CHAN_NO_IBSS;
				if (!
				    (reg_rule->flags &
				     NL80211_RRF_PASSIVE_SCAN))
					ch->flags &=
						~IEEE80211_CHAN_PASSIVE_SCAN;
			} else {
				if (ch->beacon_found)
					ch->flags &= ~(IEEE80211_CHAN_NO_IBSS |
						IEEE80211_CHAN_PASSIVE_SCAN);
			}
		}
	}
}

/* Allows active scan scan on Ch 12 and 13 */
static void _rtw_reg_apply_active_scan_flags(struct wiphy *wiphy,
		enum nl80211_reg_initiator
		initiator)
{
	struct ieee80211_supported_band *sband;
	struct ieee80211_channel *ch;
	const struct ieee80211_reg_rule *reg_rule;
	u32 bandwidth = 0;
	int r;

	if (!wiphy->bands[NL80211_BAND_2GHZ])
		return;
	sband = wiphy->bands[NL80211_BAND_2GHZ];

	/*
	 * If no country IE has been received always enable active scan
	 * on these channels. This is only done for specific regulatory SKUs
	 */
	if (initiator != NL80211_REGDOM_SET_BY_COUNTRY_IE) {
		ch = &sband->channels[11];	/* CH 12 */
		if (ch->flags & IEEE80211_CHAN_PASSIVE_SCAN)
			ch->flags &= ~IEEE80211_CHAN_PASSIVE_SCAN;
		ch = &sband->channels[12];	/* CH 13 */
		if (ch->flags & IEEE80211_CHAN_PASSIVE_SCAN)
			ch->flags &= ~IEEE80211_CHAN_PASSIVE_SCAN;
		return;
	}

	/*
	 * If a country IE has been received check its rule for this
	 * channel first before enabling active scan. The passive scan
	 * would have been enforced by the initial processing of our
	 * custom regulatory domain.
	 */

	ch = &sband->channels[11];	/* CH 12 */
	r = freq_reg_info(wiphy, ch->center_freq, bandwidth, &reg_rule);
	if (!r) {
		if (!(reg_rule->flags & NL80211_RRF_PASSIVE_SCAN))
			if (ch->flags & IEEE80211_CHAN_PASSIVE_SCAN)
				ch->flags &= ~IEEE80211_CHAN_PASSIVE_SCAN;
	}

	ch = &sband->channels[12];	/* CH 13 */
	r = freq_reg_info(wiphy, ch->center_freq, bandwidth, &reg_rule);
	if (!r) {
		if (!(reg_rule->flags & NL80211_RRF_PASSIVE_SCAN))
			if (ch->flags & IEEE80211_CHAN_PASSIVE_SCAN)
				ch->flags &= ~IEEE80211_CHAN_PASSIVE_SCAN;
	}
}
#endif

/*
 * The wiphy's channel flags say what the driver's channel set says, and they
 * are cfg80211's data. cfg80211 rewrites them under RTNL (for a hint of the
 * user: handle_band() in net/wireless/reg.c, just before it calls the
 * notifier below) and reads them in its request paths one word at a time,
 * under the wiphy mutex and without RTNL. So:
 *
 *   - they are written under RTNL only: by the notifier, and by the work
 *     below for a plan the driver changed by itself (the command thread, which
 *     never takes RTNL). Before the wiphy is registered nobody else sees them;
 *   - each channel's word is written once, with its final value. A request
 *     reads the flags a channel had or the ones it has, never a channel that
 *     is disabled in between.
 *
 * Until the work has run, the wiphy still shows the plan before. A request
 * that names a channel the new set does not have is then refused by the
 * driver against its own set: a scan (rtw_scan_ch_decision()), a remain on
 * channel, a monitor channel, a frame to send on a channel, an IBSS
 * (ioctl_cfg80211.c), the BSS to join (rtw_check_join_candidate()), the
 * channel of an AP (rtw_ap_ch_specific_chk()).
 */
static u32 rtw_regd_ch_flags(unsigned int rule)
{
	u32 flags = 0;

	if (rule & RTW_REGD_CH_DISABLED)
		flags |= IEEE80211_CHAN_DISABLED;
	if (rule & RTW_REGD_CH_NO_IR) {
		#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 14, 0))
		flags |= IEEE80211_CHAN_NO_IBSS | IEEE80211_CHAN_PASSIVE_SCAN;
		#else
		flags |= IEEE80211_CHAN_NO_IR;
		#endif
	}
	if (rule & RTW_REGD_CH_RADAR)
		flags |= IEEE80211_CHAN_RADAR;

	return flags;
}

/* The caller holds RTNL, or the wiphy is not registered yet. */
void rtw_regd_apply_flags(struct wiphy *wiphy)
{
	struct dvobj_priv *dvobj = wiphy_to_dvobj(wiphy);
	struct rf_ctl_t *rfctl = dvobj_to_rfctl(dvobj);
	/* the copy the flags are computed from: the callers run one at a time */
	RT_CHANNEL_INFO *set = rfctl->regd_set;
	struct ieee80211_supported_band *sband;
	struct ieee80211_channel *ch;
	unsigned int i, j, k;
	bool in_set, passive, dfs;
	u32 flags, plan;
	u8 num;

	num = rtw_rfctl_chset_snapshot_plan(rfctl, set, &plan);

	for (i = 0; i < NUM_NL80211_BANDS; i++) {
		sband = wiphy->bands[i];
		if (!sband)
			continue;

		for (j = 0; j < sband->n_channels; j++) {
			ch = &sband->channels[j];

			in_set = passive = dfs = false;
			for (k = 0; k < num; k++) {
				if (rtw_ch2freq(set[k].ChannelNum) != ch->center_freq)
					continue;
				in_set = true;
				passive = set[k].ScanType == SCAN_PASSIVE;
			}
			#ifdef CONFIG_DFS
			dfs = rtw_is_dfs_ch(ch->hw_value);
			#endif
			#if defined(CONFIG_DFS_MASTER)
			if (!rtw_odm_dfs_domain_unknown(dvobj))
				passive = dfs = false;
			#endif

			/* one store per channel, and none for a channel that stays as it is */
			flags = rtw_regd_ch_flags(rtw_regd_ch_rule(in_set, passive, dfs));
			if (ch->flags != flags)
				ch->flags = flags;
		}
	}

	/*
	 * Behind the flags: what ethtool -S reports of the plan (reg_chplan,
	 * reg_country) is the plan of the set they were just made from. The
	 * handler of a change names its plan only when the channel set and
	 * the TX power follow it, so the two rows change last.
	 */
	smp_store_release(&rfctl->reg_applied, plan);
}

/*
 * The driver changed its channel set by itself (set_chplan_hdl()): the
 * wiphy's flags follow from here, under RTNL. Scheduled, never waited for.
 */
static void rtw_regd_flags_work(struct work_struct *work)
{
	struct rf_ctl_t *rfctl = container_of(work, struct rf_ctl_t, regd_flags_work);
	struct wiphy *wiphy = adapter_to_wiphy(dvobj_get_primary_adapter(rfctl_to_dvobj(rfctl)));

	rtnl_lock();
	if (rtw_regd_flags_may_follow(READ_ONCE(rfctl->regd_flags_off) != 0, wiphy->registered))
		rtw_regd_apply_flags(wiphy);
	rtnl_unlock();
}

void rtw_regd_flags_init(struct rf_ctl_t *rfctl)
{
	INIT_WORK(&rfctl->regd_flags_work, rtw_regd_flags_work);
}

void rtw_regd_flags_follow(struct rf_ctl_t *rfctl)
{
	schedule_work(&rfctl->regd_flags_work);
}

/*
 * The wiphy is going away, or the adapter is: the work leaves the wiphy
 * alone from now on, and is not running when this returns. Called before
 * wiphy_unregister() and again when nothing can schedule it any more (the
 * command thread has stopped), never with RTNL held: the work takes it.
 */
void rtw_regd_flags_stop(struct rf_ctl_t *rfctl)
{
	WRITE_ONCE(rfctl->regd_flags_off, 1);
	cancel_work_sync(&rfctl->regd_flags_work);
}

static const struct ieee80211_regdomain *_rtw_regdomain_select(struct
		rtw_regulatory
		*reg)
{
#if 0
	switch (reg->country_code) {
	case COUNTRY_CODE_USER:
	default:
		return &rtw_regdom_rd;
	}
#else
	return &rtw_regdom_rd;
#endif
}

/*
 * A regulatory hint of the user reaches the adapter's channel plan. The rules
 * and the state are in rtw_regd_user.h: what a hint asks
 * (rtw_regd_user_act()), whether a change is owed (rtw_regd_user_pending()),
 * and how it is carried out (rtw_regd_user_how()).
 *
 * cfg80211 calls the notifier under RTNL: from its own work, from a netlink
 * request, and for a new wiphy from wiphy_register(), with the last request
 * there was. The plan is changed by the command thread, in step with its
 * scans, as every other change of it, and nothing here waits for that
 * thread: cfg80211 ops wait for it under RTNL (a mode change, a start of an
 * AP), so RTNL comes before the command queue and the thread never takes
 * RTNL; a wait from here could only add a stall to that order. The wiphy's
 * channel flags and the TX power limits follow when the thread has applied
 * the plan (set_chplan_hdl()), a moment after the hint returns.
 */

/*
 * Carry out the change a hint is owed, if one is. Called by the notifier
 * (@notifier, under RTNL) for every hint of the user, also one that asks
 * nothing new, so that a change that could not be queued is tried again; and
 * where the command thread starts, for a change that found it stopped or
 * whose command it never ran.
 *
 * The caller's write comes first, a full barrier, then the reads: the
 * notifier writes the country and reads the state of the thread, the start of
 * the thread writes that state and reads the country, so at least one of two
 * that cross sees the other, and a change is not left owed by both.
 */
static void rtw_regd_user_sync(_adapter *adapter, bool notifier)
{
	struct rf_ctl_t *rfctl = adapter_to_rfctl(adapter);
	struct cmd_priv *cmdpriv = &GET_PRIMARY_ADAPTER(adapter)->cmdpriv;
	enum rtw_regd_user_how how;
	bool pending;

	smp_mb();
	pending = rtw_regd_user_pending(READ_ONCE(rfctl->regd_user), READ_ONCE(rfctl->regd_user_done));
	how = rtw_regd_user_how(pending, ATOMIC_READ(&cmdpriv->cmdthd_running) == _TRUE, notifier,
		READ_ONCE(rfctl->regd_cmdthd_seen) != 0, adapter_to_pwrctl(adapter)->bInSuspend == _TRUE);
	if (how != RTW_REGD_USER_QUEUE && how != RTW_REGD_USER_HERE)
		return;

	if (rtw_set_chplan_user_cmd(adapter, how == RTW_REGD_USER_HERE ? RTW_CMDF_DIRECTLY : 0) != _SUCCESS)
		RTW_WARN("%s: the channel plan the user's country asks for was not set; it stays owed\n", __func__);
}

/* the command thread has started (rtw_start_drv_threads()): from now on only it changes the plan for a hint */
void rtw_regd_user_cmdthd_started(_adapter *adapter)
{
	WRITE_ONCE(adapter_to_rfctl(adapter)->regd_cmdthd_seen, 1);
	rtw_regd_user_sync(adapter, false);
}

static void rtw_regd_follow_user(struct wiphy *wiphy, const char *alpha2)
{
	_adapter *adapter = wiphy_to_adapter(wiphy);
	struct rf_ctl_t *rfctl = adapter_to_rfctl(adapter);
	const struct country_chplan *ent = NULL;
	enum rtw_regd_user_act act;
	unsigned int user = rfctl->regd_user;

	if (rtw_regd_alpha2_is_country(alpha2[0], alpha2[1]))
		ent = rtw_get_chplan_from_country(alpha2);

	act = rtw_regd_user_act(alpha2[0], alpha2[1], rtw_regd_user_hint != 0,
		rtw_hal_is_disable_sw_channel_plan(adapter) == _TRUE, user, ent != NULL);
	if (act != RTW_REGD_USER_KEEP) {
		/* what the user asks for from now on; the command thread makes it so */
		WRITE_ONCE(rfctl->regd_user, rtw_regd_user_next(act, alpha2[0], alpha2[1], user));
		if (act == RTW_REGD_USER_RESTORE)
			RTW_PRINT("%s: \"00\": back to the channel plan the adapter was loaded with (0x%02x)\n", __func__,
				rfctl->init_chplan);
		else
			RTW_PRINT("%s: \"%c%c\": channel plan 0x%02x\n", __func__, ent->alpha2[0], ent->alpha2[1], ent->chplan);
	}

	rtw_regd_user_sync(adapter, true);
}

static void rtw_reg_notifier(struct wiphy *wiphy, struct regulatory_request *request)
{
	switch (request->initiator) {
	case NL80211_REGDOM_SET_BY_DRIVER:
		RTW_INFO("%s: %s\n", __func__, "NL80211_REGDOM_SET_BY_DRIVER");
		break;
	case NL80211_REGDOM_SET_BY_CORE:
		RTW_INFO("%s: %s\n", __func__, "NL80211_REGDOM_SET_BY_CORE");
		break;
	case NL80211_REGDOM_SET_BY_USER:
		RTW_INFO("%s: %s alpha2:%c%c\n", __func__, "NL80211_REGDOM_SET_BY_USER"
			, request->alpha2[0], request->alpha2[1]);
		rtw_regd_follow_user(wiphy, request->alpha2);
		break;
	case NL80211_REGDOM_SET_BY_COUNTRY_IE:
		RTW_INFO("%s: %s\n", __func__, "NL80211_REGDOM_SET_BY_COUNTRY_IE");
		break;
	}

	rtw_regd_apply_flags(wiphy);
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 9, 0))
static int rtw_reg_notifier_return(struct wiphy *wiphy, struct regulatory_request *request)
{
	rtw_reg_notifier(wiphy, request);
	return 0;
}
#endif

static void _rtw_regd_init_wiphy(struct rtw_regulatory *reg, struct wiphy *wiphy)
{
	const struct ieee80211_regdomain *regd;

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 9, 0))
	wiphy->reg_notifier = rtw_reg_notifier_return;
#else
	wiphy->reg_notifier = rtw_reg_notifier;
#endif

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 14, 0))
	wiphy->flags |= WIPHY_FLAG_CUSTOM_REGULATORY;
	wiphy->flags &= ~WIPHY_FLAG_STRICT_REGULATORY;
	wiphy->flags &= ~WIPHY_FLAG_DISABLE_BEACON_HINTS;
#else
	wiphy->regulatory_flags |= REGULATORY_CUSTOM_REG;
	wiphy->regulatory_flags &= ~REGULATORY_STRICT_REG;
	wiphy->regulatory_flags &= ~REGULATORY_DISABLE_BEACON_HINTS;
#endif

	regd = _rtw_regdomain_select(reg);
	wiphy_apply_custom_regulatory(wiphy, regd);

	rtw_regd_apply_flags(wiphy);
}

int rtw_regd_init(struct wiphy *wiphy)
{
#if 0
	if (rtw_regd == NULL) {
		rtw_regd = (struct rtw_regulatory *)
			   rtw_malloc(sizeof(struct rtw_regulatory));

		rtw_regd->alpha2[0] = '9';
		rtw_regd->alpha2[1] = '9';

		rtw_regd->country_code = COUNTRY_CODE_USER;
	}

	RTW_INFO("%s: Country alpha2 being used: %c%c\n",
		 __func__, rtw_regd->alpha2[0], rtw_regd->alpha2[1]);
#endif

	_rtw_regd_init_wiphy(NULL, wiphy);

	return 0;
}
#endif /* CONFIG_IOCTL_CFG80211 */
