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
 * The wiphy's channel flags say what the kernel's regulatory domain allows,
 * narrowed by the driver's channel set and never widened by it
 * (rtw_regd_ch_narrow()): a channel the domain disables, keeps from
 * initiating radiation or marks for radar stays so whatever the set says, and
 * the bandwidth limits cfg80211 computed stand, but for the 40 MHz ones it
 * derives from each channel's neighbors, which are derived again from the
 * set in force (rtw_regd_ch_ht40()). They are cfg80211's data.
 * cfg80211 rewrites them under RTNL (for a request of the user or of a
 * country IE: handle_band() in net/wireless/reg.c, just before it calls the
 * notifier below) and reads them in its request paths one word at a time,
 * under the wiphy mutex and without RTNL. So:
 *
 *   - the driver writes them under RTNL only: by the notifier, and by the work
 *     below for a plan the driver changed by itself (the command thread, which
 *     never takes RTNL). Before the wiphy is registered nobody else sees them;
 *   - each channel's word is written once, with its final value. A request
 *     reads the flags a channel had or the ones it has, never a channel that
 *     is disabled in between.
 *
 * The flags can show more than the set allows for a while. Until the work
 * has run they show the plan before. When the last interface of a wiphy
 * disconnects after the user named a country, cfg80211 itself writes them
 * back to the flags the wiphy was registered with (restore_custom_reg_settings()),
 * which are the plan of load time, until its next request reaches the
 * notifier. And a beacon cfg80211 hears can lift NO_IR (its beacon hints).
 * The driver holds a request to its own set meanwhile: one that names a
 * channel the set does not have is refused (a scan, rtw_scan_ch_decision();
 * a remain on channel, a monitor channel, a frame to send on a channel,
 * ioctl_cfg80211.c; the BSS to join, rtw_check_join_candidate()), and a BSS
 * of ours beacons only where the set lets it transmit first
 * (rtw_rfctl_chset_can_beacon(): an IBSS, ioctl_cfg80211.c; the channel of
 * an AP, rtw_ap_ch_specific_chk()).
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
	if (rule & RTW_REGD_CH_NO_HT40MINUS)
		flags |= IEEE80211_CHAN_NO_HT40MINUS;
	if (rule & RTW_REGD_CH_NO_HT40PLUS)
		flags |= IEEE80211_CHAN_NO_HT40PLUS;

	return flags;
}

/* the flags of a channel that the rule above says: the driver's three and the two of 40 MHz */
static u32 rtw_regd_ch_flags_own(void)
{
	return rtw_regd_ch_flags(RTW_REGD_CH_DISABLED | RTW_REGD_CH_NO_IR | RTW_REGD_CH_RADAR | RTW_REGD_CH_NO_HT40);
}

/*
 * The widest channel a rule of the kernel's domain allows. An automatic width
 * is what cfg80211 adds up from the ranges of the rules that touch this one
 * (reg_get_max_bandwidth(), which a driver cannot call): the rule's own range
 * is the least it can be, so a channel is held narrower than 40 MHz wherever
 * cfg80211 holds it so, and at worst where a rule next to it would widen it.
 */
static u32 rtw_regd_kernel_bw_khz(const struct ieee80211_reg_rule *reg_rule)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 15, 0))
	if (reg_rule->flags & NL80211_RRF_AUTO_BW)
		return reg_rule->freq_range.end_freq_khz - reg_rule->freq_range.start_freq_khz;
#endif
	return reg_rule->freq_range.max_bandwidth_khz;
}

/*
 * The rule's own word on a 40 MHz channel with its other half below, and
 * above: kernels before 4.0 may not have it, and say nothing there.
 */
static bool rtw_regd_kernel_no_ht40minus(const struct ieee80211_reg_rule *reg_rule)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 0, 0))
	return (reg_rule->flags & NL80211_RRF_NO_HT40MINUS) != 0;
#else
	return false;
#endif
}

static bool rtw_regd_kernel_no_ht40plus(const struct ieee80211_reg_rule *reg_rule)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 0, 0))
	return (reg_rule->flags & NL80211_RRF_NO_HT40PLUS) != 0;
#else
	return false;
#endif
}

/*
 * What the rule the kernel's domain has for a channel says (rtw_regd_ch_rule()
 * bits, and the 40 MHz ones of the rule itself: rtw_regd_kernel_ch_ht40()). 0,
 * or the error of freq_reg_info(): -ERANGE when the domain has no rule in the
 * channel's band at all. The caller holds RTNL.
 */
static int rtw_regd_kernel_rule_of(struct wiphy *wiphy, struct ieee80211_channel *ch, unsigned int *rule)
{
	const struct ieee80211_reg_rule *reg_rule;
	u32 no_ir;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
	reg_rule = freq_reg_info(wiphy, MHZ_TO_KHZ(ch->center_freq));
	if (IS_ERR(reg_rule))
		return PTR_ERR(reg_rule);
#else
	int r = freq_reg_info(wiphy, MHZ_TO_KHZ(ch->center_freq), MHZ_TO_KHZ(20), &reg_rule);

	if (r)
		return r;
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 14, 0))
	no_ir = NL80211_RRF_NO_IR_ALL;
#else
	no_ir = NL80211_RRF_PASSIVE_SCAN | NL80211_RRF_NO_IBSS;
#endif
	*rule = rtw_regd_kernel_ch_rule(true, (reg_rule->flags & no_ir) != 0, (reg_rule->flags & NL80211_RRF_DFS) != 0);
	*rule |= rtw_regd_kernel_ch_ht40(rtw_regd_kernel_no_ht40minus(reg_rule), rtw_regd_kernel_no_ht40plus(reg_rule),
		rtw_regd_kernel_bw_khz(reg_rule) < MHZ_TO_KHZ(40));
	return 0;
}

/*
 * What the kernel allows of each channel of the wiphy, for the request
 * cfg80211 has just applied (@initiator), kept for every later writing of the
 * flags (rfctl->regd_kernel): the flags cfg80211 computed, but for the ones
 * the rule says (rtw_regd_ch_flags_own()), the rule of the kernel's domain
 * itself. cfg80211 computes the driver's three as the flags the wiphy was
 * registered with (chan->orig_flags) plus the domain's, and the two of 40 MHz
 * from those of each channel's neighbors (reg_process_ht_flags()): the flags
 * of registration are the driver's set of load time (rtw_regd_init()), and
 * taken from cfg80211 they would hold the plan of load time against every
 * country the user names. The 40 MHz bits are derived again from the set in
 * force where the flags are written (rtw_regd_ch_ht40()). The bits that relax NO_IR or RADAR
 * (IEEE80211_CHAN_IR_CONCURRENT, _DFS_CONCURRENT) count only for a wiphy that
 * claims the relaxation, and this one claims none. Called by the notifier,
 * under RTNL and regd_mutex. One table for every wiphy of the device: they
 * have the same bands, and the kernel's domain is the same for each.
 */
static void rtw_regd_kernel_read(struct wiphy *wiphy, enum nl80211_reg_initiator initiator)
{
	struct rf_ctl_t *rfctl = dvobj_to_rfctl(wiphy_to_dvobj(wiphy));
	bool kernel = initiator == NL80211_REGDOM_SET_BY_USER || initiator == NL80211_REGDOM_SET_BY_COUNTRY_IE;
	struct ieee80211_supported_band *sband;
	struct ieee80211_channel *ch;
	struct rtw_regd_kernel_ch *k;
	unsigned int i, j, idx = 0, rule = 0;
	int err = 0;

	for (i = 0; i < NUM_NL80211_BANDS; i++) {
		sband = wiphy->bands[i];
		if (!sband)
			continue;

		for (j = 0; j < sband->n_channels; j++, idx++) {
			if (idx >= ARRAY_SIZE(rfctl->regd_kernel))
				return;
			ch = &sband->channels[j];
			k = &rfctl->regd_kernel[idx];

			if (kernel)
				err = rtw_regd_kernel_rule_of(wiphy, ch, &rule);
			switch (rtw_regd_kernel_take(kernel, initiator == NL80211_REGDOM_SET_BY_COUNTRY_IE,
				kernel && !err, err == -ERANGE)) {
			case RTW_REGD_KERNEL_NONE:
				k->flags = 0;
				k->rule = 0;
				k->ht40 = 0;
				break;
			case RTW_REGD_KERNEL_RULE:
				k->flags = ch->flags & ~rtw_regd_ch_flags_own();
				k->rule = err ? rtw_regd_kernel_ch_rule(false, false, false) : rule;
				k->ht40 = 1;
				break;
			case RTW_REGD_KERNEL_KEEP:
				break;
			}
		}
	}
}

/*
 * What the kernel allows of the @idx-th channel of the wiphy. The table has
 * a place for every channel of the bands (MAX_CHANNEL_NUM_2G and _5G); a
 * channel past it would be disabled.
 */
static const struct rtw_regd_kernel_ch *rtw_regd_kernel_at(struct rf_ctl_t *rfctl, unsigned int idx)
{
	static const struct rtw_regd_kernel_ch past = { .flags = 0, .rule = RTW_REGD_CH_DISABLED };

	return idx < ARRAY_SIZE(rfctl->regd_kernel) ? &rfctl->regd_kernel[idx] : &past;
}

/*
 * The rule @shown (@n entries) has for the channel of @sband at @freq, the
 * band's first channel being the @base-th of the wiphy: disabled for one the
 * band does not have, or one past the table.
 */
static unsigned int rtw_regd_shown_at(const struct ieee80211_supported_band *sband,
	const u8 *shown, unsigned int n, unsigned int base, int freq)
{
	unsigned int j;

	for (j = 0; j < sband->n_channels; j++) {
		if (sband->channels[j].center_freq == freq)
			return base + j < n ? shown[base + j] : RTW_REGD_CH_DISABLED;
	}
	return RTW_REGD_CH_DISABLED;
}

/*
 * The flags of @wiphy's channels from the copy of the channel set in
 * rfctl->regd_set (@num entries) and what the kernel allows
 * (rfctl->regd_kernel). The caller holds regd_mutex, and RTNL or a wiphy
 * that is not registered yet.
 */
static void rtw_regd_flags_write(struct wiphy *wiphy, struct rf_ctl_t *rfctl, u8 num)
{
	struct dvobj_priv *dvobj = rfctl_to_dvobj(rfctl);
	const RT_CHANNEL_INFO *set = rfctl->regd_set;
	const struct rtw_regd_kernel_ch *kernel;
	struct ieee80211_supported_band *sband;
	struct ieee80211_channel *ch;
	u8 shown[ARRAY_SIZE(rfctl->regd_kernel)];
	unsigned int i, j, k, idx = 0, base, rule;
	bool in_set, passive;
	u32 flags;

	/* the rule each channel shows: what the kernel allows, narrowed by the set */
	for (i = 0; i < NUM_NL80211_BANDS; i++) {
		sband = wiphy->bands[i];
		if (!sband)
			continue;

		for (j = 0; j < sband->n_channels && idx < ARRAY_SIZE(shown); j++, idx++) {
			ch = &sband->channels[j];

			in_set = passive = false;
			for (k = 0; k < num; k++) {
				if (rtw_ch2freq(set[k].ChannelNum) != ch->center_freq)
					continue;
				in_set = true;
				passive = set[k].ScanType == SCAN_PASSIVE;
			}

			kernel = rtw_regd_kernel_at(rfctl, idx);
			shown[idx] = rtw_regd_ch_narrow(kernel->rule, rtw_chset_ch_rule(dvobj, ch->hw_value, in_set, passive));
		}
	}

	/*
	 * Then, where the kernel's domain is in force, the 40 MHz bits that
	 * follow from the rules of the neighbors; one store per channel, and
	 * none for a channel that stays as it is.
	 */
	idx = 0;
	for (i = 0; i < NUM_NL80211_BANDS; i++) {
		sband = wiphy->bands[i];
		if (!sband)
			continue;

		base = idx;
		for (j = 0; j < sband->n_channels; j++, idx++) {
			ch = &sband->channels[j];
			kernel = rtw_regd_kernel_at(rfctl, idx);
			rule = idx < ARRAY_SIZE(shown) ? shown[idx] : RTW_REGD_CH_DISABLED;
			if (kernel->ht40 && idx < ARRAY_SIZE(shown)) {
				rule = rtw_regd_ch_ht40(rule, rtw_regd_shown_at(sband, shown, ARRAY_SIZE(shown), base, ch->center_freq - 20),
					rtw_regd_shown_at(sband, shown, ARRAY_SIZE(shown), base, ch->center_freq + 20));
				/* in channel order, each channel's bits standing for it from here on, as in cfg80211's walk */
				shown[idx] = rule;
			}
			flags = kernel->flags | rtw_regd_ch_flags(rule);
			if (ch->flags != flags)
				ch->flags = flags;
		}
	}
}

/*
 * The wiphys of the device whose flags follow the channel set, into @w
 * (room for CONFIG_IFACE_NUMBER + 1): @self if given (the notifier's, which
 * cfg80211 may still be registering), then every other wiphy of an
 * interface that is registered, each once (one wiphy serves every
 * interface with RTW_SINGLE_WIPHY). None while the work is off, and
 * regd_flags_off is read before any wiphy is fetched. The caller holds
 * RTNL: an adapter lets go of its wiphy under RTNL before it frees it
 * (rtw_cfg80211_wiphy_put(), ioctl_cfg80211.c), so a wiphy found here is
 * whole, also when wiphy_register() failed late and no
 * rtw_wiphy_unregister() stopped the work; and the interfaces are torn
 * down only after their wiphys were unregistered, which stops the work
 * first. Returns how many it put in @w.
 */
static unsigned int rtw_regd_wiphys(struct dvobj_priv *dvobj, struct wiphy *self, struct wiphy **w)
{
	bool off = READ_ONCE(dvobj_to_rfctl(dvobj)->regd_flags_off) != 0;
	struct wiphy *wiphy;
	unsigned int i, k, n = 0;

	if (self)
		w[n++] = self;
	for (i = 0; !off && i < dvobj->iface_nums && i < CONFIG_IFACE_NUMBER; i++) {
		wiphy = dvobj->padapters[i] ? adapter_to_wiphy(dvobj->padapters[i]) : NULL;
		if (!wiphy || !rtw_regd_flags_may_follow(off, wiphy->registered))
			continue;
		for (k = 0; k < n && w[k] != wiphy; k++)
			;
		if (k == n)
			w[n++] = wiphy;
	}

	return n;
}

/*
 * Under RTNL: the flags of every wiphy rtw_regd_wiphys() names, all from
 * one copy of the channel set, and behind the last of them what ethtool -S
 * reports of the plan (reg_chplan, reg_country): the plan of that copy.
 * The handler of a change names its plan only when the channel set and the
 * TX power follow it, so the two rows change last. A copy taken between
 * the publish of a set and the naming of its plan has no word
 * (rtw_regd_plan_named()): the flags follow its set, and the rows are left
 * to the work the change schedules last.
 */
static void rtw_regd_apply_flags(struct dvobj_priv *dvobj, struct wiphy *self)
{
	struct rf_ctl_t *rfctl = dvobj_to_rfctl(dvobj);
	struct wiphy *wiphys[CONFIG_IFACE_NUMBER + 1];
	unsigned int i, n;
	u32 plan;
	u8 num;

	n = rtw_regd_wiphys(dvobj, self, wiphys);
	if (!n)
		return;

	_enter_critical_mutex_lock(&rfctl->regd_mutex, NULL);
	num = rtw_rfctl_chset_snapshot_plan(rfctl, rfctl->regd_set, &plan);
	for (i = 0; i < n; i++)
		rtw_regd_flags_write(wiphys[i], rfctl, num);
	_exit_critical_mutex(&rfctl->regd_mutex, NULL);

	if (rtw_regd_plan_named(plan))
		smp_store_release(&rfctl->reg_applied, plan);
}

/*
 * The setup of a wiphy, before its registration (rtw_regd_init(), maybe
 * without RTNL): its own flags only, and nothing for ethtool -S, which
 * holds the plan of load time from the probe on
 * (hal_com_record_channel_plan()) and every later one from
 * rtw_regd_apply_flags().
 */
static void rtw_regd_apply_flags_setup(struct wiphy *wiphy)
{
	struct rf_ctl_t *rfctl = dvobj_to_rfctl(wiphy_to_dvobj(wiphy));
	u8 num;

	_enter_critical_mutex_lock(&rfctl->regd_mutex, NULL);
	num = rtw_rfctl_chset_snapshot(rfctl, rfctl->regd_set);
	rtw_regd_flags_write(wiphy, rfctl, num);
	_exit_critical_mutex(&rfctl->regd_mutex, NULL);
}

/*
 * The driver changed its channel set by itself (set_chplan_hdl()): the
 * flags of every registered wiphy of the device follow from here, under
 * RTNL (rtw_regd_wiphys() says why that keeps the wiphys whole).
 * Scheduled, never waited for.
 */
static void rtw_regd_flags_work(struct work_struct *work)
{
	struct rf_ctl_t *rfctl = container_of(work, struct rf_ctl_t, regd_flags_work);

	rtnl_lock();
	rtw_regd_apply_flags(rfctl_to_dvobj(rfctl), NULL);
	rtnl_unlock();
}

void rtw_regd_flags_init(struct rf_ctl_t *rfctl)
{
	_rtw_mutex_init(&rfctl->regd_mutex);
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
 * A command queued already is not queued again (regd_user_queued): the
 * handler clears the mark before it reads the country, behind a barrier,
 * so a hint that finds the mark set is read by that command.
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
	/* a command queued already takes the country asked for last when it runs: one is enough */
	if (how == RTW_REGD_USER_QUEUE && test_and_set_bit(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued))
		return;

	if (rtw_set_chplan_user_cmd(adapter, how == RTW_REGD_USER_HERE ? RTW_CMDF_DIRECTLY : 0) != _SUCCESS) {
		if (how == RTW_REGD_USER_QUEUE)
			clear_bit(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued);
		RTW_WARN("%s: the channel plan the user's country asks for was not set; it stays owed\n", __func__);
	}
}

/* the command thread has started (rtw_start_drv_threads()): from now on only it changes the plan for a hint */
void rtw_regd_user_cmdthd_started(_adapter *adapter)
{
	/* a command of a hint the thread dropped when it stopped left the mark set */
	clear_bit(RTW_REGD_USER_QUEUED, &adapter_to_rfctl(adapter)->regd_user_queued);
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
	struct rf_ctl_t *rfctl = dvobj_to_rfctl(wiphy_to_dvobj(wiphy));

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

	_enter_critical_mutex_lock(&rfctl->regd_mutex, NULL);
	rtw_regd_kernel_read(wiphy, request->initiator);
	_exit_critical_mutex(&rfctl->regd_mutex, NULL);
	rtw_regd_apply_flags(wiphy_to_dvobj(wiphy), wiphy);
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

	rtw_regd_apply_flags_setup(wiphy);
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
