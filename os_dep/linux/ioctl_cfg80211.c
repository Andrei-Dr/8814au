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
#define  _IOCTL_CFG80211_C_

#include <drv_types.h>
#include <rtw_tx_key.h>
#include <hal_data.h>

#ifdef CONFIG_IOCTL_CFG80211

#ifndef DBG_RTW_CFG80211_STA_PARAM
#define DBG_RTW_CFG80211_STA_PARAM 0
#endif

#ifndef DBG_RTW_CFG80211_MESH_CONF
#define DBG_RTW_CFG80211_MESH_CONF 0
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 0, 0))
#define STATION_INFO_INACTIVE_TIME	BIT(NL80211_STA_INFO_INACTIVE_TIME)
#define STATION_INFO_LLID		BIT(NL80211_STA_INFO_LLID)
#define STATION_INFO_PLID		BIT(NL80211_STA_INFO_PLID)
#define STATION_INFO_PLINK_STATE	BIT(NL80211_STA_INFO_PLINK_STATE)
#define STATION_INFO_SIGNAL		BIT(NL80211_STA_INFO_SIGNAL)
#define STATION_INFO_TX_BITRATE		BIT(NL80211_STA_INFO_TX_BITRATE)
#define STATION_INFO_RX_BITRATE		BIT(NL80211_STA_INFO_RX_BITRATE)
/* the 64-bit counts: nl80211 sends the 32-bit attribute beside each while it fits */
#define STATION_INFO_RX_BYTES		BIT(NL80211_STA_INFO_RX_BYTES64)
#define STATION_INFO_TX_BYTES		BIT(NL80211_STA_INFO_TX_BYTES64)
#define STATION_INFO_CONNECTED_TIME	BIT(NL80211_STA_INFO_CONNECTED_TIME)
#define STATION_INFO_BSS_PARAM		BIT(NL80211_STA_INFO_BSS_PARAM)
#define STATION_INFO_RX_PACKETS		BIT(NL80211_STA_INFO_RX_PACKETS)
#define STATION_INFO_TX_PACKETS		BIT(NL80211_STA_INFO_TX_PACKETS)
#define STATION_INFO_TX_RETRIES		BIT(NL80211_STA_INFO_TX_RETRIES)
#define STATION_INFO_CHAIN_SIGNAL	BIT(NL80211_STA_INFO_CHAIN_SIGNAL)
#define STATION_INFO_TX_FAILED		BIT(NL80211_STA_INFO_TX_FAILED)
#define STATION_INFO_LOCAL_PM		BIT(NL80211_STA_INFO_LOCAL_PM)
#define STATION_INFO_PEER_PM		BIT(NL80211_STA_INFO_PEER_PM)
#define STATION_INFO_NONPEER_PM		BIT(NL80211_STA_INFO_NONPEER_PM)
#define STATION_INFO_ASSOC_REQ_IES	0
#define STATION_INFO_STA_FLAGS		BIT(NL80211_STA_INFO_STA_FLAGS)
#endif /* Linux kernel >= 4.0.0 */

#include <rtw_wifi_regd.h>
#include <rtw_tx_rate_info.h>
#include <rtw_sta_flags.h>
#include <rtw_bss_heard.h>
#include <rtw_gas_req.h>
#include <rtw_scan_dwell.h>

#define RTW_MAX_MGMT_TX_CNT (8)
#define RTW_MAX_MGMT_TX_MS_GAS (500)

#define RTW_SCAN_IE_LEN_MAX      2304
#define RTW_MAX_REMAIN_ON_CHANNEL_DURATION 5000 /* ms */
#define RTW_MAX_NUM_PMKIDS 4

#define RTW_CH_MAX_2G_CHANNEL               14      /* Max channel in 2G band */

#ifdef CONFIG_WAPI_SUPPORT

#ifndef WLAN_CIPHER_SUITE_SMS4
#define WLAN_CIPHER_SUITE_SMS4          0x00147201
#endif

#ifndef WLAN_AKM_SUITE_WAPI_PSK
#define WLAN_AKM_SUITE_WAPI_PSK         0x000FAC04
#endif

#ifndef WLAN_AKM_SUITE_WAPI_CERT
#define WLAN_AKM_SUITE_WAPI_CERT        0x000FAC12
#endif

#ifndef NL80211_WAPI_VERSION_1
#define NL80211_WAPI_VERSION_1          (1 << 2)
#endif

#endif /* CONFIG_WAPI_SUPPORT */

#if (LINUX_VERSION_CODE <= KERNEL_VERSION(4, 11, 12))
#ifdef CONFIG_RTW_80211R
#define WLAN_AKM_SUITE_FT_8021X		0x000FAC03
#define WLAN_AKM_SUITE_FT_PSK			0x000FAC04
#endif
#endif

/*
 * In the current design of Wi-Fi driver, it will return success to the system (e.g. supplicant)
 * when Wi-Fi driver decides to abort the scan request in the scan flow by default.
 * Defining this flag makes Wi-Fi driver to return -EBUSY to the system if Wi-Fi driver is too busy to do the scan.
 */
#ifndef CONFIG_NOTIFY_SCAN_ABORT_WITH_BUSY
	#define CONFIG_NOTIFY_SCAN_ABORT_WITH_BUSY 0
#endif

static const u32 rtw_cipher_suites[] = {
	WLAN_CIPHER_SUITE_WEP40,
	WLAN_CIPHER_SUITE_WEP104,
	WLAN_CIPHER_SUITE_TKIP,
	WLAN_CIPHER_SUITE_CCMP,
#ifdef CONFIG_WAPI_SUPPORT
	WLAN_CIPHER_SUITE_SMS4,
#endif /* CONFIG_WAPI_SUPPORT */
#ifdef CONFIG_IEEE80211W
	WLAN_CIPHER_SUITE_AES_CMAC,
#endif /* CONFIG_IEEE80211W */
};

#define RATETAB_ENT(_rate, _rateid, _flags) \
	{								\
		.bitrate	= (_rate),				\
		.hw_value	= (_rateid),				\
		.flags		= (_flags),				\
	}

#define CHAN2G(_channel, _freq, _flags) {			\
		.band			= NL80211_BAND_2GHZ,		\
		.center_freq		= (_freq),			\
		.hw_value		= (_channel),			\
		.flags			= (_flags),			\
		.max_antenna_gain	= 0,				\
		.max_power		= 30,				\
	}

#define CHAN5G(_channel, _flags) {				\
		.band			= NL80211_BAND_5GHZ,		\
		.center_freq		= 5000 + (5 * (_channel)),	\
		.hw_value		= (_channel),			\
		.flags			= (_flags),			\
		.max_antenna_gain	= 0,				\
		.max_power		= 30,				\
	}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
/* if wowlan is not supported, kernel generate a disconnect at each suspend
 * cf: /net/wireless/sysfs.c, so register a stub wowlan.
 * Moreover wowlan has to be enabled via a the nl80211_set_wowlan callback.
 * (from user space, e.g. iw phy0 wowlan enable)
 * It wakes nothing: without CONFIG_WOWLAN the driver has no suspend op and
 * powers the chip down at suspend (docs/limitations.md).
 */
static const struct wiphy_wowlan_support wowlan_stub = {
	.flags = WIPHY_WOWLAN_ANY,
	.n_patterns = 0,
	.pattern_max_len = 0,
	.pattern_min_len = 0,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 10, 0))
	.max_pkt_offset = 0,
#endif
};
#endif

static struct ieee80211_rate rtw_rates[] = {
	RATETAB_ENT(10,  0x1,   0),
	RATETAB_ENT(20,  0x2,   0),
	RATETAB_ENT(55,  0x4,   0),
	RATETAB_ENT(110, 0x8,   0),
	RATETAB_ENT(60,  0x10,  0),
	RATETAB_ENT(90,  0x20,  0),
	RATETAB_ENT(120, 0x40,  0),
	RATETAB_ENT(180, 0x80,  0),
	RATETAB_ENT(240, 0x100, 0),
	RATETAB_ENT(360, 0x200, 0),
	RATETAB_ENT(480, 0x400, 0),
	RATETAB_ENT(540, 0x800, 0),
};

#define rtw_a_rates		(rtw_rates + 4)
#define RTW_A_RATES_NUM	8
#define rtw_g_rates		(rtw_rates + 0)
#define RTW_G_RATES_NUM	12

/* from center_ch_2g */
static struct ieee80211_channel rtw_2ghz_channels[MAX_CHANNEL_NUM_2G] = {
	CHAN2G(1, 2412, 0),
	CHAN2G(2, 2417, 0),
	CHAN2G(3, 2422, 0),
	CHAN2G(4, 2427, 0),
	CHAN2G(5, 2432, 0),
	CHAN2G(6, 2437, 0),
	CHAN2G(7, 2442, 0),
	CHAN2G(8, 2447, 0),
	CHAN2G(9, 2452, 0),
	CHAN2G(10, 2457, 0),
	CHAN2G(11, 2462, 0),
	CHAN2G(12, 2467, 0),
	CHAN2G(13, 2472, 0),
	CHAN2G(14, 2484, 0),
};

/* from center_ch_5g_20m */
static struct ieee80211_channel rtw_5ghz_a_channels[MAX_CHANNEL_NUM_5G] = {
	CHAN5G(36, 0),	CHAN5G(40, 0),	CHAN5G(44, 0),	CHAN5G(48, 0),

	CHAN5G(52, 0),	CHAN5G(56, 0),	CHAN5G(60, 0),	CHAN5G(64, 0),

	CHAN5G(100, 0),	CHAN5G(104, 0),	CHAN5G(108, 0),	CHAN5G(112, 0),
	CHAN5G(116, 0),	CHAN5G(120, 0),	CHAN5G(124, 0),	CHAN5G(128, 0),
	CHAN5G(132, 0),	CHAN5G(136, 0),	CHAN5G(140, 0),	CHAN5G(144, 0),

	CHAN5G(149, 0),	CHAN5G(153, 0),	CHAN5G(157, 0),	CHAN5G(161, 0),
	CHAN5G(165, 0),	CHAN5G(169, 0),	CHAN5G(173, 0),	CHAN5G(177, 0),
};

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
static u8 rtw_chbw_to_cfg80211_chan_def(struct wiphy *wiphy, struct cfg80211_chan_def *chdef, u8 ch, u8 bw, u8 offset, u8 ht)
{
	int freq, cfreq;
	struct ieee80211_channel *chan;
	u8 ret = _FAIL;

	freq = rtw_ch2freq(ch);
	if (!freq)
		goto exit;

	cfreq = rtw_get_center_ch(ch, bw, offset);
	if (!cfreq)
		goto exit;
	cfreq = rtw_ch2freq(cfreq);
	if (!cfreq)
		goto exit;

	chan = ieee80211_get_channel(wiphy, freq);
	if (!chan)
		goto exit;

	if (bw == CHANNEL_WIDTH_20)
		chdef->width = ht ? NL80211_CHAN_WIDTH_20 : NL80211_CHAN_WIDTH_20_NOHT;
	else if (bw == CHANNEL_WIDTH_40)
		chdef->width = NL80211_CHAN_WIDTH_40;
	else if (bw == CHANNEL_WIDTH_80)
		chdef->width = NL80211_CHAN_WIDTH_80;
	else if (bw == CHANNEL_WIDTH_160)
		chdef->width = NL80211_CHAN_WIDTH_160;
	else {
		rtw_warn_on(1);
		goto exit;
	}

	chdef->chan = chan;
	chdef->center_freq1 = cfreq;
	chdef->center_freq2 = 0;

	ret = _SUCCESS;

exit:
	return ret;
}

#ifdef CONFIG_RTW_MESH
static const char *nl80211_chan_width_str(enum nl80211_chan_width cwidth)
{
	switch (cwidth) {
	case NL80211_CHAN_WIDTH_20_NOHT:
		return "20_NOHT";
	case NL80211_CHAN_WIDTH_20:
		return "20";
	case NL80211_CHAN_WIDTH_40:
		return "40";
	case NL80211_CHAN_WIDTH_80:
		return "80";
	case NL80211_CHAN_WIDTH_80P80:
		return "80+80";
	case NL80211_CHAN_WIDTH_160:
		return "160";
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	case NL80211_CHAN_WIDTH_5:
		return "5";
	case NL80211_CHAN_WIDTH_10:
		return "10";
#endif
	default:
		return "INVALID";
	};
}

static void rtw_get_chbw_from_cfg80211_chan_def(struct cfg80211_chan_def *chdef, u8 *ht, u8 *ch, u8 *bw, u8 *offset)
{
	int pri_freq;
	struct ieee80211_channel *chan = chdef->chan;

	pri_freq = rtw_ch2freq(chan->hw_value);
	if (!pri_freq) {
		RTW_INFO("invalid channel:%d\n", chan->hw_value);
		rtw_warn_on(1);
		*ch = 0;
		return;
	}

	switch (chdef->width) {
	case NL80211_CHAN_WIDTH_20_NOHT:
		*ht = 0;
		*bw = CHANNEL_WIDTH_20;
		*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		*ch = chan->hw_value;
		break;
	case NL80211_CHAN_WIDTH_20:
		*ht = 1;
		*bw = CHANNEL_WIDTH_20;
		*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		*ch = chan->hw_value;
		break;
	case NL80211_CHAN_WIDTH_40:
		*ht = 1;
		*bw = CHANNEL_WIDTH_40;
		*offset = pri_freq > chdef->center_freq1 ? HAL_PRIME_CHNL_OFFSET_UPPER : HAL_PRIME_CHNL_OFFSET_LOWER;
		if (rtw_get_offset_by_chbw(chan->hw_value, *bw, offset))
			*ch = chan->hw_value;
		break;
	case NL80211_CHAN_WIDTH_80:
		*ht = 1;
		*bw = CHANNEL_WIDTH_80;
		if (rtw_get_offset_by_chbw(chan->hw_value, *bw, offset))
			*ch = chan->hw_value;
		break;
	case NL80211_CHAN_WIDTH_160:
		*ht = 1;
		*bw = CHANNEL_WIDTH_160;
		if (rtw_get_offset_by_chbw(chan->hw_value, *bw, offset))
			*ch = chan->hw_value;
		break;
	case NL80211_CHAN_WIDTH_80P80:
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	case NL80211_CHAN_WIDTH_5:
	case NL80211_CHAN_WIDTH_10:
	#endif
	default:
		*ht = 0;
		*bw = CHANNEL_WIDTH_20;
		*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		RTW_INFO("unsupported cwidth:%s\n", nl80211_chan_width_str(chdef->width));
		rtw_warn_on(1);
	};
}
#endif /* CONFIG_RTW_MESH */
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29))
static const char *nl80211_channel_type_str(enum nl80211_channel_type ctype)
{
	switch (ctype) {
	case NL80211_CHAN_NO_HT:
		return "NO_HT";
	case NL80211_CHAN_HT20:
		return "HT20";
	case NL80211_CHAN_HT40MINUS:
		return "HT40-";
	case NL80211_CHAN_HT40PLUS:
		return "HT40+";
	default:
		return "INVALID";
	};
}

static enum nl80211_channel_type rtw_chbw_to_nl80211_channel_type(u8 ch, u8 bw, u8 offset, u8 ht)
{
	rtw_warn_on(!ht && (bw >= CHANNEL_WIDTH_40 || offset != HAL_PRIME_CHNL_OFFSET_DONT_CARE));

	if (!ht)
		return NL80211_CHAN_NO_HT;
	if (bw >= CHANNEL_WIDTH_40) {
		if (offset == HAL_PRIME_CHNL_OFFSET_UPPER)
			return NL80211_CHAN_HT40MINUS;
		else if (offset == HAL_PRIME_CHNL_OFFSET_LOWER)
			return NL80211_CHAN_HT40PLUS;
		else
			rtw_warn_on(1);
	}
	return NL80211_CHAN_HT20;
}

static void rtw_get_chbw_from_nl80211_channel_type(struct ieee80211_channel *chan, enum nl80211_channel_type ctype, u8 *ht, u8 *ch, u8 *bw, u8 *offset)
{
	int pri_freq;

	pri_freq = rtw_ch2freq(chan->hw_value);
	if (!pri_freq) {
		RTW_INFO("invalid channel:%d\n", chan->hw_value);
		rtw_warn_on(1);
		*ch = 0;
		return;
	}
	*ch = chan->hw_value;

	switch (ctype) {
	case NL80211_CHAN_NO_HT:
		*ht = 0;
		*bw = CHANNEL_WIDTH_20;
		*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;
	case NL80211_CHAN_HT20:
		*ht = 1;
		*bw = CHANNEL_WIDTH_20;
		*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;
	case NL80211_CHAN_HT40MINUS:
		*ht = 1;
		*bw = CHANNEL_WIDTH_40;
		*offset = HAL_PRIME_CHNL_OFFSET_UPPER;
		break;
	case NL80211_CHAN_HT40PLUS:
		*ht = 1;
		*bw = CHANNEL_WIDTH_40;
		*offset = HAL_PRIME_CHNL_OFFSET_LOWER;
		break;
	default:
		*ht = 0;
		*bw = CHANNEL_WIDTH_20;
		*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		RTW_INFO("unsupported ctype:%s\n", nl80211_channel_type_str(ctype));
		rtw_warn_on(1);
	};
}
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29)) */

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
/*
 * Whether a done event still applies when the work runs. From 6.0,
 * cfg80211_ch_switch_notify() WARNs for a station without a BSS and for the
 * types that do not hold a channel of their own; this mirrors that switch
 * (older kernels check less, or other types, and are not modeled). An AP or
 * GO that stopped meanwhile (stop_ap ran first under the same lock) gets
 * nothing: cfg80211 would store the channel of a BSS that is gone and tell
 * user space about it. start_ap sets the beacon interval before it drops the
 * lock, so the work always sees the AP it started.
 */
static bool rtw_cfg80211_ch_switch_done_allowed(struct wireless_dev *wdev)
{
	switch (wdev->iftype) {
	case NL80211_IFTYPE_AP:
	case NL80211_IFTYPE_P2P_GO:
#if RTW_WDEV_HAS_LINKS
		return wdev->links[0].ap.beacon_interval != 0;
#else
		return wdev->beacon_interval != 0;
#endif
	case NL80211_IFTYPE_MESH_POINT:
	case NL80211_IFTYPE_ADHOC:
		return true;
	case NL80211_IFTYPE_STATION:
	case NL80211_IFTYPE_P2P_CLIENT:
#if RTW_WDEV_HAS_LINKS
		return wdev->links[0].client.current_bss != NULL;
#else
		return wdev->current_bss != NULL;
#endif
	default:
		return false;
	}
}

/* hand one event to cfg80211; the caller holds the lock it asserts */
static void rtw_cfg80211_ch_switch_deliver(_adapter *adapter, struct net_device *ndev,
	const struct rtw_ch_sw_ev *ev)
{
	struct wireless_dev *wdev = ndev->ieee80211_ptr;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	struct cfg80211_chan_def chdef = {};
#else
	int freq;
	enum nl80211_channel_type ctype;
#endif

	/* cfg80211 drops the wdev on NETDEV_UNREGISTER, under this same lock */
	if (ndev->reg_state != NETREG_REGISTERED)
		return;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	if (rtw_chbw_to_cfg80211_chan_def(wdev->wiphy, &chdef, ev->ch, ev->bw, ev->offset, ev->ht) != _SUCCESS)
		return;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 19, 0))
	if (ev->started) {
		/*
		 * The arguments after chandef: (6.1+) link_id, count, (5.11+) quiet
		 * (block-tx requested by the AP; this path runs for a station before
		 * it connects, so false), (6.3 to 6.8) punct_bitmap.
		 */
#if RTW_CH_SWITCH_STARTED_NOTIFY_ARGS == 6
		cfg80211_ch_switch_started_notify(ndev, &chdef, 0, 0, false, 0);
#elif RTW_CH_SWITCH_STARTED_NOTIFY_ARGS == 5
		cfg80211_ch_switch_started_notify(ndev, &chdef, 0, 0, false);
#elif RTW_CH_SWITCH_STARTED_NOTIFY_ARGS == 4
		cfg80211_ch_switch_started_notify(ndev, &chdef, 0, false);
#else
		cfg80211_ch_switch_started_notify(ndev, &chdef, 0);
#endif
		return;
	}
#endif

	if (!rtw_cfg80211_ch_switch_done_allowed(wdev)) {
		RTW_INFO(FUNC_ADPT_FMT" iftype:%d, drop the switch to ch:%u\n"
			, FUNC_ADPT_ARG(adapter), wdev->iftype, ev->ch);
		return;
	}

	/* (5.19.2+) link_id, (6.3 to 6.8) punct_bitmap */
#if RTW_CH_SWITCH_NOTIFY_ARGS == 4
	cfg80211_ch_switch_notify(ndev, &chdef, 0, 0);
#elif RTW_CH_SWITCH_NOTIFY_ARGS == 3
	cfg80211_ch_switch_notify(ndev, &chdef, 0);
#else
	cfg80211_ch_switch_notify(ndev, &chdef);
#endif

#else
	freq = rtw_ch2freq(ev->ch);
	if (!freq)
		return;

	if (!rtw_cfg80211_ch_switch_done_allowed(wdev))
		return;

	ctype = rtw_chbw_to_nl80211_channel_type(ev->ch, ev->bw, ev->offset, ev->ht);
	cfg80211_ch_switch_notify(ndev, freq, ctype);
#endif
}

static bool rtw_cfg80211_ch_switch_take(struct rtw_wdev_priv *pwdev_priv, struct rtw_ch_sw_ev *ev)
{
	bool got;

	spin_lock_bh(&pwdev_priv->ch_sw_lock);
	got = rtw_ch_sw_queue_take(&pwdev_priv->ch_sw_queue, ev);
	spin_unlock_bh(&pwdev_priv->ch_sw_lock);

	return got;
}

/*
 * Hand every queued event over. Without the wdev mutex (6.7+) this runs as a
 * wiphy work, so cfg80211 already holds the wiphy mutex.
 */
static void rtw_cfg80211_ch_switch_run(struct rtw_wdev_priv *pwdev_priv)
{
	_adapter *adapter = pwdev_priv->padapter;
	struct net_device *ndev = adapter->pnetdev;
	struct wireless_dev *wdev = ndev ? ndev->ieee80211_ptr : NULL;
	struct rtw_ch_sw_ev ev;

	/* 3.14 to 6.6 assert the wdev mutex; up to 3.13 cfg80211_ch_switch_notify() takes it */
#if RTW_WDEV_HAS_MTX && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 14, 0))
	if (wdev)
		mutex_lock(&wdev->mtx);
#endif

	while (rtw_cfg80211_ch_switch_take(pwdev_priv, &ev)) {
		if (wdev)
			rtw_cfg80211_ch_switch_deliver(adapter, ndev, &ev);
	}

#if RTW_WDEV_HAS_MTX && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 14, 0))
	if (wdev)
		mutex_unlock(&wdev->mtx);
#endif
}

#if RTW_WDEV_HAS_MTX
static void rtw_cfg80211_ch_switch_work(struct work_struct *work)
{
	rtw_cfg80211_ch_switch_run(container_of(work, struct rtw_wdev_priv, ch_sw_work));
}
#else
/* cfg80211 runs a wiphy work with the wiphy mutex held */
static void rtw_cfg80211_ch_switch_work(struct wiphy *wiphy, struct wiphy_work *work)
{
	rtw_cfg80211_ch_switch_run(container_of(work, struct rtw_wdev_priv, ch_sw_work));
}
#endif

static void rtw_cfg80211_ch_switch_notify_init(struct rtw_wdev_priv *pwdev_priv)
{
	spin_lock_init(&pwdev_priv->ch_sw_lock);
	/* closed until rtw_os_ndev_register() has registered the netdev */
	rtw_ch_sw_queue_init(&pwdev_priv->ch_sw_queue);
#if RTW_WDEV_HAS_MTX
	INIT_WORK(&pwdev_priv->ch_sw_work, rtw_cfg80211_ch_switch_work);
#else
	wiphy_work_init(&pwdev_priv->ch_sw_work, rtw_cfg80211_ch_switch_work);
#endif
}

/* take events: the netdev is registered, so cfg80211 knows the wdev */
void rtw_cfg80211_ch_switch_notify_start(_adapter *adapter)
{
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(adapter);

	spin_lock_bh(&pwdev_priv->ch_sw_lock);
	rtw_ch_sw_queue_start(&pwdev_priv->ch_sw_queue);
	spin_unlock_bh(&pwdev_priv->ch_sw_lock);
}

/*
 * Before the netdev is unregistered: drop the queued events, refuse new ones
 * (the command thread still runs), and make sure no work delivers one later.
 */
void rtw_cfg80211_ch_switch_notify_stop(_adapter *adapter)
{
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(adapter);
#if !RTW_WDEV_HAS_MTX
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
#endif

	spin_lock_bh(&pwdev_priv->ch_sw_lock);
	rtw_ch_sw_queue_stop(&pwdev_priv->ch_sw_queue);
	spin_unlock_bh(&pwdev_priv->ch_sw_lock);

#if RTW_WDEV_HAS_MTX
	/* the work takes only the wdev mutex, which no caller of this holds */
	cancel_work_sync(&pwdev_priv->ch_sw_work);
#else
	/*
	 * wiphy_work_cancel() wants the wiphy mutex. The del_virtual_intf op holds
	 * it (single-wiphy builds), and must cancel: the adapter goes back to the
	 * pool, and its next rtw_wdev_alloc() runs wiphy_work_init() on this work,
	 * which would corrupt the wiphy's work list if the work were still queued.
	 * Anywhere else the work may stay queued with nothing to deliver:
	 * wiphy_unregister() runs it, under the mutex, before the adapter is freed.
	 */
	if (!rtw_rtnl_lock_needed(dvobj) && dvobj->rtnl_holder_has_wiphy)
		wiphy_work_cancel(adapter_to_wiphy(adapter), &pwdev_priv->ch_sw_work);
#endif
}

/*
 * Tell cfg80211 that the channel is changing (@started) or has changed. The
 * callers run on the command thread, or in a cfg80211 op, with or without
 * the lock cfg80211 asserts, and an op holding it may be waiting for the
 * command thread (start_ap: rtw_startbss_cmd() with RTW_CMDF_WAIT_ACK), so
 * the event is queued and handed over by ch_sw_work under that lock.
 */
u8 rtw_cfg80211_ch_switch_notify(_adapter *adapter, u8 ch, u8 bw, u8 offset,
	 u8 ht, bool started)
{
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(adapter);
	struct rtw_ch_sw_ev ev = {
		.ch = ch,
		.bw = bw,
		.offset = offset,
		.ht = ht,
		.started = started,
	};
	bool queued, dropped;

	spin_lock_bh(&pwdev_priv->ch_sw_lock);
	queued = rtw_ch_sw_queue_put(&pwdev_priv->ch_sw_queue, &ev, &dropped);
	/* under the lock: once stopped, nothing queues the work again */
	if (queued) {
#if RTW_WDEV_HAS_MTX
		schedule_work(&pwdev_priv->ch_sw_work);
#else
		wiphy_work_queue(adapter_to_wiphy(adapter), &pwdev_priv->ch_sw_work);
#endif
	}
	spin_unlock_bh(&pwdev_priv->ch_sw_lock);

	if (dropped)
		RTW_INFO(FUNC_ADPT_FMT" channel switch events pile up, dropped the oldest\n"
			, FUNC_ADPT_ARG(adapter));

	return queued ? _SUCCESS : _FAIL;
}
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0)) */

void rtw_2g_channels_init(struct ieee80211_channel *channels)
{
	_rtw_memcpy((void *)channels, (void *)rtw_2ghz_channels, sizeof(rtw_2ghz_channels));
}

void rtw_5g_channels_init(struct ieee80211_channel *channels)
{
	_rtw_memcpy((void *)channels, (void *)rtw_5ghz_a_channels, sizeof(rtw_5ghz_a_channels));
}

void rtw_2g_rates_init(struct ieee80211_rate *rates)
{
	_rtw_memcpy(rates, rtw_g_rates,
		sizeof(struct ieee80211_rate) * RTW_G_RATES_NUM
	);
}

void rtw_5g_rates_init(struct ieee80211_rate *rates)
{
	_rtw_memcpy(rates, rtw_a_rates,
		sizeof(struct ieee80211_rate) * RTW_A_RATES_NUM
	);
}

struct ieee80211_supported_band *rtw_spt_band_alloc(BAND_TYPE band)
{
	struct ieee80211_supported_band *spt_band = NULL;
	int n_channels, n_bitrates;

	if (band == BAND_ON_2_4G) {
		n_channels = MAX_CHANNEL_NUM_2G;
		n_bitrates = RTW_G_RATES_NUM;
	} else if (band == BAND_ON_5G) {
		n_channels = MAX_CHANNEL_NUM_5G;
		n_bitrates = RTW_A_RATES_NUM;
	} else
		goto exit;

	spt_band = (struct ieee80211_supported_band *)rtw_zmalloc(
		sizeof(struct ieee80211_supported_band)
		+ sizeof(struct ieee80211_channel) * n_channels
		+ sizeof(struct ieee80211_rate) * n_bitrates
	);
	if (!spt_band)
		goto exit;

	spt_band->channels = (struct ieee80211_channel *)(((u8 *)spt_band) + sizeof(struct ieee80211_supported_band));
	spt_band->bitrates = (struct ieee80211_rate *)(((u8 *)spt_band->channels) + sizeof(struct ieee80211_channel) * n_channels);
	spt_band->band = rtw_band_to_nl80211_band(band);
	spt_band->n_channels = n_channels;
	spt_band->n_bitrates = n_bitrates;

	if (band == BAND_ON_2_4G) {
		rtw_2g_channels_init(spt_band->channels);
		rtw_2g_rates_init(spt_band->bitrates);
	} else if (band == BAND_ON_5G) {
		rtw_5g_channels_init(spt_band->channels);
		rtw_5g_rates_init(spt_band->bitrates);
	}

	/* spt_band.ht_cap */

exit:

	return spt_band;
}

void rtw_spt_band_free(struct ieee80211_supported_band *spt_band)
{
	u32 size = 0;

	if (!spt_band)
		return;

	if (spt_band->band == NL80211_BAND_2GHZ) {
		size = sizeof(struct ieee80211_supported_band)
			+ sizeof(struct ieee80211_channel) * MAX_CHANNEL_NUM_2G
			+ sizeof(struct ieee80211_rate) * RTW_G_RATES_NUM;
	} else if (spt_band->band == NL80211_BAND_5GHZ) {
		size = sizeof(struct ieee80211_supported_band)
			+ sizeof(struct ieee80211_channel) * MAX_CHANNEL_NUM_5G
			+ sizeof(struct ieee80211_rate) * RTW_A_RATES_NUM;
	} else {

	}
	rtw_mfree((u8 *)spt_band, size);
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
static const struct ieee80211_txrx_stypes
	rtw_cfg80211_default_mgmt_stypes[NUM_NL80211_IFTYPES] = {
	[NL80211_IFTYPE_ADHOC] = {
		.tx = 0xffff,
		.rx = BIT(IEEE80211_STYPE_ACTION >> 4)
	},
	[NL80211_IFTYPE_STATION] = {
		.tx = 0xffff,
		.rx = BIT(IEEE80211_STYPE_ACTION >> 4) |
		BIT(IEEE80211_STYPE_AUTH >> 4) |
		BIT(IEEE80211_STYPE_PROBE_REQ >> 4)
	},
	[NL80211_IFTYPE_AP] = {
		.tx = 0xffff,
		.rx = BIT(IEEE80211_STYPE_ASSOC_REQ >> 4) |
		BIT(IEEE80211_STYPE_REASSOC_REQ >> 4) |
		BIT(IEEE80211_STYPE_PROBE_REQ >> 4) |
		BIT(IEEE80211_STYPE_DISASSOC >> 4) |
		BIT(IEEE80211_STYPE_AUTH >> 4) |
		BIT(IEEE80211_STYPE_DEAUTH >> 4) |
		BIT(IEEE80211_STYPE_ACTION >> 4)
	},
	[NL80211_IFTYPE_AP_VLAN] = {
		/* copy AP */
		.tx = 0xffff,
		.rx = BIT(IEEE80211_STYPE_ASSOC_REQ >> 4) |
		BIT(IEEE80211_STYPE_REASSOC_REQ >> 4) |
		BIT(IEEE80211_STYPE_PROBE_REQ >> 4) |
		BIT(IEEE80211_STYPE_DISASSOC >> 4) |
		BIT(IEEE80211_STYPE_AUTH >> 4) |
		BIT(IEEE80211_STYPE_DEAUTH >> 4) |
		BIT(IEEE80211_STYPE_ACTION >> 4)
	},
	[NL80211_IFTYPE_P2P_CLIENT] = {
		.tx = 0xffff,
		.rx = BIT(IEEE80211_STYPE_ACTION >> 4) |
		BIT(IEEE80211_STYPE_PROBE_REQ >> 4)
	},
	[NL80211_IFTYPE_P2P_GO] = {
		.tx = 0xffff,
		.rx = BIT(IEEE80211_STYPE_ASSOC_REQ >> 4) |
		BIT(IEEE80211_STYPE_REASSOC_REQ >> 4) |
		BIT(IEEE80211_STYPE_PROBE_REQ >> 4) |
		BIT(IEEE80211_STYPE_DISASSOC >> 4) |
		BIT(IEEE80211_STYPE_AUTH >> 4) |
		BIT(IEEE80211_STYPE_DEAUTH >> 4) |
		BIT(IEEE80211_STYPE_ACTION >> 4)
	},
#if defined(RTW_DEDICATED_P2P_DEVICE)
	[NL80211_IFTYPE_P2P_DEVICE] = {
		.tx = 0xffff,
		.rx = BIT(IEEE80211_STYPE_ACTION >> 4) |
			BIT(IEEE80211_STYPE_PROBE_REQ >> 4)
	},
#endif
#if defined(CONFIG_RTW_MESH)
	[NL80211_IFTYPE_MESH_POINT] = {
		.tx = 0xffff,
		.rx = BIT(IEEE80211_STYPE_ACTION >> 4)
			| BIT(IEEE80211_STYPE_AUTH >> 4)
	},
#endif

};
#endif

NDIS_802_11_NETWORK_INFRASTRUCTURE nl80211_iftype_to_rtw_network_type(enum nl80211_iftype type)
{
	switch (type) {
	case NL80211_IFTYPE_ADHOC:
		return Ndis802_11IBSS;

	#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
	case NL80211_IFTYPE_P2P_CLIENT:
	#endif
	case NL80211_IFTYPE_STATION:
		return Ndis802_11Infrastructure;

#ifdef CONFIG_AP_MODE
	#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
	case NL80211_IFTYPE_P2P_GO:
	#endif
	case NL80211_IFTYPE_AP:
		return Ndis802_11APMode;
#endif

#ifdef CONFIG_RTW_MESH
	case NL80211_IFTYPE_MESH_POINT:
		return Ndis802_11_mesh;
#endif

	case NL80211_IFTYPE_MONITOR:
		return Ndis802_11Monitor;

	default:
		return Ndis802_11InfrastructureMax;
	}
}

u32 nl80211_iftype_to_rtw_mlme_state(enum nl80211_iftype type)
{
	switch (type) {
	case NL80211_IFTYPE_ADHOC:
		return WIFI_ADHOC_STATE;

	#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
	case NL80211_IFTYPE_P2P_CLIENT:
	#endif
	case NL80211_IFTYPE_STATION:
		return WIFI_STATION_STATE;

#ifdef CONFIG_AP_MODE
	#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
	case NL80211_IFTYPE_P2P_GO:
	#endif
	case NL80211_IFTYPE_AP:
		return WIFI_AP_STATE;
#endif

#ifdef CONFIG_RTW_MESH
	case NL80211_IFTYPE_MESH_POINT:
		return WIFI_MESH_STATE;
#endif

	case NL80211_IFTYPE_MONITOR:
		return WIFI_MONITOR_STATE;

	default:
		return WIFI_NULL_STATE;
	}
}

static int rtw_cfg80211_sync_iftype(_adapter *adapter)
{
	struct wireless_dev *rtw_wdev = adapter->rtw_wdev;

	if (!(nl80211_iftype_to_rtw_mlme_state(rtw_wdev->iftype) & MLME_STATE(adapter))) {
		/* iftype and mlme state is not syc */
		NDIS_802_11_NETWORK_INFRASTRUCTURE network_type;

		network_type = nl80211_iftype_to_rtw_network_type(rtw_wdev->iftype);
		if (network_type != Ndis802_11InfrastructureMax) {
			if (rtw_pwr_wakeup(adapter) == _FAIL) {
				RTW_WARN(FUNC_ADPT_FMT" call rtw_pwr_wakeup fail\n", FUNC_ADPT_ARG(adapter));
				return _FAIL;
			}

			/* an AP or a mesh point is stopped by the command thread first: rtw_leave_ap_mode() */
			if (!rtw_leave_ap_mode(adapter, network_type))
				return _FAIL;

			rtw_set_802_11_infrastructure_mode(adapter, network_type, 0);
			rtw_setopmode_cmd(adapter, network_type, RTW_CMDF_WAIT_ACK);
		} else {
			rtw_warn_on(1);
			RTW_WARN(FUNC_ADPT_FMT" iftype:%u is not support\n", FUNC_ADPT_ARG(adapter), rtw_wdev->iftype);
			return _FAIL;
		}
	}

	return _SUCCESS;
}

static u64 rtw_get_systime_us(void)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 20, 0))
	return ktime_to_us(ktime_get_boottime());
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 39))
	struct timespec ts;
	get_monotonic_boottime(&ts);
	return ((u64)ts.tv_sec * 1000000) + ts.tv_nsec / 1000;
#else
	struct timeval tv;
	do_gettimeofday(&tv);
	return ((u64)tv.tv_sec * 1000000) + tv.tv_usec;
#endif
}

/* Try to remove non target BSS's SR to reduce PBC overlap rate */
static int rtw_cfg80211_clear_wps_sr_of_non_target_bss(_adapter *padapter, struct wlan_network *pnetwork, struct cfg80211_ssid *req_ssid)
{
	int ret = 0;
	u8 *psr = NULL, sr = 0;
	NDIS_802_11_SSID *pssid = &pnetwork->network.Ssid;
	u32 wpsielen = 0;
	u8 *wpsie = NULL;

	if (pssid->SsidLength == req_ssid->ssid_len
		&& _rtw_memcmp(pssid->Ssid, req_ssid->ssid, req_ssid->ssid_len) == _TRUE)
		goto exit;

	wpsie = rtw_get_wps_ie(pnetwork->network.IEs + _FIXED_IE_LENGTH_
		, pnetwork->network.IELength - _FIXED_IE_LENGTH_, NULL, &wpsielen);
	if (wpsie && wpsielen > 0)
		psr = rtw_get_wps_attr_content(wpsie, wpsielen, WPS_ATTR_SELECTED_REGISTRAR, &sr, NULL);

	if (psr && sr) {
		if (0)
			RTW_INFO("clear sr of non target bss:%.*s("MAC_FMT")\n"
				, (int)pssid->SsidLength, pssid->Ssid, MAC_ARG(pnetwork->network.MacAddress));
		*psr = 0; /* clear sr */
		ret = 1;
	}

exit:
	return ret;
}

#define MAX_BSSINFO_LEN 1000
struct cfg80211_bss *rtw_cfg80211_inform_bss(_adapter *padapter, struct wlan_network *pnetwork)
{
	struct ieee80211_channel *notify_channel;
	struct cfg80211_bss *bss = NULL;
	/* struct ieee80211_supported_band *band;       */
	u16 channel;
	u32 freq;
	u64 notify_timestamp;
	u16 notify_capability;
	u16 notify_interval;
	u8 *notify_ie;
	size_t notify_ielen;
	s32 notify_signal;
	/* u8 buf[MAX_BSSINFO_LEN]; */

	u8 *pbuf;
	size_t buf_size = MAX_BSSINFO_LEN;
	size_t len, bssinf_len = 0;
	struct rtw_ieee80211_hdr *pwlanhdr;
	unsigned short *fctrl;
	u8	bc_addr[] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

	struct wireless_dev *wdev = padapter->rtw_wdev;
	struct wiphy *wiphy = wdev->wiphy;
	struct mlme_priv *pmlmepriv = &(padapter->mlmepriv);
#if RTW_INFORM_BSS_HAS_BOOTTIME
	struct cfg80211_inform_bss data = {};
#endif
	int ours;

	pbuf = rtw_zmalloc(buf_size);
	if (pbuf == NULL) {
		RTW_INFO("%s pbuf allocate failed  !!\n", __FUNCTION__);
		return bss;
	}

	/* RTW_INFO("%s\n", __func__); */

	bssinf_len = pnetwork->network.IELength + sizeof(struct rtw_ieee80211_hdr_3addr);
	if (bssinf_len > buf_size) {
		RTW_INFO("%s IE Length too long > %zu byte\n", __FUNCTION__, buf_size);
		goto exit;
	}

	channel = pnetwork->network.Configuration.DSConfig;
	freq = rtw_ch2freq(channel);
	notify_channel = ieee80211_get_channel(wiphy, freq);

	/*
	 * An entry of the scan list can be up to SCANQUEUE_LIFETIME old when
	 * it is reported (at a join, for one). The time of a report is when its
	 * BSS was last heard, not now; the BSS this adapter is part of is heard
	 * now (rtw_bss_heard.h).
	 */
	ours = pnetwork == &pmlmepriv->cur_network ||
	       (check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE &&
		is_same_network(&pmlmepriv->cur_network.network, &pnetwork->network, 0));
	notify_timestamp = rtw_bss_heard_us(rtw_get_systime_us(),
					    rtw_bss_age_ms(ours, rtw_get_passing_time_ms(pnetwork->last_scanned)));

	notify_interval = le16_to_cpu(*(u16 *)rtw_get_beacon_interval_from_ie(pnetwork->network.IEs));
	notify_capability = le16_to_cpu(*(u16 *)rtw_get_capability_from_ie(pnetwork->network.IEs));

	notify_ie = pnetwork->network.IEs + _FIXED_IE_LENGTH_;
	notify_ielen = pnetwork->network.IELength - _FIXED_IE_LENGTH_;

	/* We've set wiphy's signal_type as CFG80211_SIGNAL_TYPE_MBM: signal strength in mBm (100*dBm) */
	if (check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE &&
		is_same_network(&pmlmepriv->cur_network.network, &pnetwork->network, 0)) {
		notify_signal = 100 * translate_percentage_to_dbm(padapter->recvpriv.signal_strength); /* dbm */
	} else {
		notify_signal = 100 * translate_percentage_to_dbm(pnetwork->network.PhyInfo.SignalStrength); /* dbm */
	}

#if 0
	RTW_INFO("bssid: "MAC_FMT"\n", MAC_ARG(pnetwork->network.MacAddress));
	RTW_INFO("Channel: %d(%d)\n", channel, freq);
	RTW_INFO("Capability: %X\n", notify_capability);
	RTW_INFO("Beacon interval: %d\n", notify_interval);
	RTW_INFO("Signal: %d\n", notify_signal);
	RTW_INFO("notify_timestamp: %llu\n", notify_timestamp);
#endif

	/* pbuf = buf; */

	pwlanhdr = (struct rtw_ieee80211_hdr *)pbuf;
	fctrl = &(pwlanhdr->frame_ctl);
	*(fctrl) = 0;

	SetSeqNum(pwlanhdr, 0/*pmlmeext->mgnt_seq*/);
	/* pmlmeext->mgnt_seq++; */

	if (pnetwork->network.Reserved[0] == BSS_TYPE_BCN) { /* WIFI_BEACON */
		_rtw_memcpy(pwlanhdr->addr1, bc_addr, ETH_ALEN);
		set_frame_sub_type(pbuf, WIFI_BEACON);
	} else {
		_rtw_memcpy(pwlanhdr->addr1, adapter_mac_addr(padapter), ETH_ALEN);
		set_frame_sub_type(pbuf, WIFI_PROBERSP);
	}

	_rtw_memcpy(pwlanhdr->addr2, pnetwork->network.MacAddress, ETH_ALEN);
	_rtw_memcpy(pwlanhdr->addr3, pnetwork->network.MacAddress, ETH_ALEN);


	/* pbuf += sizeof(struct rtw_ieee80211_hdr_3addr); */
	len = sizeof(struct rtw_ieee80211_hdr_3addr);
	_rtw_memcpy((pbuf + len), pnetwork->network.IEs, pnetwork->network.IELength);
	*((u64 *)(pbuf + len)) = cpu_to_le64(notify_timestamp);

	len += pnetwork->network.IELength;

	#if defined(CONFIG_P2P) && 0
	if(rtw_get_p2p_ie(pnetwork->network.IEs+12, pnetwork->network.IELength-12, NULL, NULL))
		RTW_INFO("%s, got p2p_ie\n", __func__);
	#endif

#if RTW_INFORM_BSS_HAS_BOOTTIME
	/*
	 * cfg80211_inform_bss_frame() stamps the entry with the clock at the
	 * call. This form takes the time: NL80211_BSS_LAST_SEEN_BOOTTIME of the
	 * result is when the BSS was heard.
	 */
	data.chan = notify_channel;
	data.signal = notify_signal;
	data.boottime_ns = rtw_bss_heard_ns(notify_timestamp);
	bss = cfg80211_inform_bss_frame_data(wiphy, &data, (struct ieee80211_mgmt *)pbuf, len, GFP_ATOMIC);
#elif 1
	bss = cfg80211_inform_bss_frame(wiphy, notify_channel, (struct ieee80211_mgmt *)pbuf,
					len, notify_signal, GFP_ATOMIC);
#else

	bss = cfg80211_inform_bss(wiphy, notify_channel, (const u8 *)pnetwork->network.MacAddress,
		notify_timestamp, notify_capability, notify_interval, notify_ie,
		notify_ielen, notify_signal, GFP_ATOMIC/*GFP_KERNEL*/);
#endif

	if (unlikely(!bss)) {
		RTW_INFO(FUNC_ADPT_FMT" bss NULL\n", FUNC_ADPT_ARG(padapter));
		goto exit;
	}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(2, 6, 38))
#ifndef COMPAT_KERNEL_RELEASE
	/* patch for cfg80211, update beacon ies to information_elements */
	if (pnetwork->network.Reserved[0] == BSS_TYPE_BCN) { /* WIFI_BEACON */

		if (bss->len_information_elements != bss->len_beacon_ies) {
			bss->information_elements = bss->beacon_ies;
			bss->len_information_elements =  bss->len_beacon_ies;
		}
	}
#endif /* COMPAT_KERNEL_RELEASE */
#endif /* LINUX_VERSION_CODE < KERNEL_VERSION(2, 6, 38) */

#if 0
	{
		if (bss->information_elements == bss->proberesp_ies) {
			if (bss->len_information_elements !=  bss->len_proberesp_ies)
				RTW_INFO("error!, len_information_elements != bss->len_proberesp_ies\n");
		} else if (bss->len_information_elements <  bss->len_beacon_ies) {
			bss->information_elements = bss->beacon_ies;
			bss->len_information_elements =  bss->len_beacon_ies;
		}
	}
#endif
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0)
	cfg80211_put_bss(wiphy, bss);
#else
	cfg80211_put_bss(bss);
#endif

exit:
	if (pbuf)
		rtw_mfree(pbuf, buf_size);
	return bss;

}

/*
	Check the given bss is valid by kernel API cfg80211_get_bss()
	@padapter : the given adapter

	return _TRUE if bss is valid,  _FALSE for not found.
*/
int rtw_cfg80211_check_bss(_adapter *padapter)
{
	WLAN_BSSID_EX  *pnetwork = &(padapter->mlmeextpriv.mlmext_info.network);
	struct cfg80211_bss *bss = NULL;
	struct ieee80211_channel *notify_channel = NULL;
	u32 freq;

	if (!(pnetwork) || !(padapter->rtw_wdev))
		return _FALSE;

	freq = rtw_ch2freq(pnetwork->Configuration.DSConfig);
	notify_channel = ieee80211_get_channel(padapter->rtw_wdev->wiphy, freq);
	bss = cfg80211_get_bss(padapter->rtw_wdev->wiphy, notify_channel,
			pnetwork->MacAddress, pnetwork->Ssid.Ssid,
			pnetwork->Ssid.SsidLength,
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 1, 0)
			pnetwork->InfrastructureMode == Ndis802_11Infrastructure?IEEE80211_BSS_TYPE_ESS:IEEE80211_BSS_TYPE_IBSS,
			IEEE80211_PRIVACY(pnetwork->Privacy));
#else
			pnetwork->InfrastructureMode == Ndis802_11Infrastructure?WLAN_CAPABILITY_ESS:WLAN_CAPABILITY_IBSS, pnetwork->InfrastructureMode == Ndis802_11Infrastructure?WLAN_CAPABILITY_ESS:WLAN_CAPABILITY_IBSS);
#endif

#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0)
	cfg80211_put_bss(padapter->rtw_wdev->wiphy, bss);
#else
	cfg80211_put_bss(bss);
#endif

	return bss != NULL;
}

void rtw_cfg80211_ibss_indicate_connect(_adapter *padapter)
{
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct wlan_network  *cur_network = &(pmlmepriv->cur_network);
	struct wireless_dev *pwdev = padapter->rtw_wdev;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 15, 0))
	struct wiphy *wiphy = pwdev->wiphy;
	int freq = 2412;
	struct ieee80211_channel *notify_channel;
#endif

	RTW_INFO(FUNC_ADPT_FMT"\n", FUNC_ADPT_ARG(padapter));

	if (pwdev->iftype != NL80211_IFTYPE_ADHOC)
		return;

	if (!rtw_cfg80211_check_bss(padapter)) {
		WLAN_BSSID_EX  *pnetwork = &(padapter->mlmeextpriv.mlmext_info.network);
		struct wlan_network *scanned = READ_ONCE(pmlmepriv->cur_network_scanned);

		if (check_fwstate(pmlmepriv, WIFI_ADHOC_MASTER_STATE) == _TRUE) {

			_rtw_memcpy(&cur_network->network, pnetwork, sizeof(WLAN_BSSID_EX));
			if (cur_network) {
				if (!rtw_cfg80211_inform_bss(padapter, cur_network))
					RTW_INFO(FUNC_ADPT_FMT" inform fail !!\n", FUNC_ADPT_ARG(padapter));
				else
					RTW_INFO(FUNC_ADPT_FMT" inform success !!\n", FUNC_ADPT_ARG(padapter));
			} else {
				RTW_INFO("cur_network is not exist!!!\n");
				return ;
			}
		} else {
			/* no scan entry is named for the IBSS (it left the queue): cfg80211 is told from the copy the join keeps */
			if (scanned == NULL)
				scanned = cur_network;

			if (_rtw_memcmp(&(scanned->network.Ssid), &(pnetwork->Ssid), sizeof(NDIS_802_11_SSID)) == _TRUE
				&& _rtw_memcmp(scanned->network.MacAddress, pnetwork->MacAddress, sizeof(NDIS_802_11_MAC_ADDRESS)) == _TRUE
			) {
				if (!rtw_cfg80211_inform_bss(padapter, scanned))
					RTW_INFO(FUNC_ADPT_FMT" inform fail !!\n", FUNC_ADPT_ARG(padapter));
				else {
					/* RTW_INFO(FUNC_ADPT_FMT" inform success !!\n", FUNC_ADPT_ARG(padapter)); */
				}
			} else {
				/* beacons with the IBSS's address rewrote the entry: it is not reported */
				RTW_INFO("scanned & pnetwork compare fail\n");
			}
		}

		if (!rtw_cfg80211_check_bss(padapter))
			RTW_PRINT(FUNC_ADPT_FMT" BSS not found !!\n", FUNC_ADPT_ARG(padapter));
	}
	/* notify cfg80211 that device joined an IBSS */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 15, 0))
	freq = rtw_ch2freq(cur_network->network.Configuration.DSConfig);
	if (1)
		RTW_INFO("chan: %d, freq: %d\n", cur_network->network.Configuration.DSConfig, freq);
	notify_channel = ieee80211_get_channel(wiphy, freq);
	cfg80211_ibss_joined(padapter->pnetdev, cur_network->network.MacAddress, notify_channel, GFP_ATOMIC);
#else
	cfg80211_ibss_joined(padapter->pnetdev, cur_network->network.MacAddress, GFP_ATOMIC);
#endif
}

/*
 * Whether the join to bssid that just completed is the one a connect request
 * asked for with management frame protection required, of that BSS
 * (rtw_pmf_connect_required()). The request is the one that still waits for
 * its answer: connect_req is in place from the connect operation until the
 * result of its join is reported, and the join comes here before it reports
 * (rtw_joinbss_update_stainfo() ahead of rtw_cfg80211_indicate_connect()).
 * What it said is read under the lock it was written under. An answered
 * request says nothing of a later join: a roam the driver makes by itself
 * finds none.
 */
bool rtw_cfg80211_connect_mfp_required(_adapter *padapter, const u8 *bssid)
{
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
	bool required;
	_irqL irqL;

	_enter_critical_bh(&pwdev_priv->connect_req_lock, &irqL);
	required = rtw_pmf_connect_required(pwdev_priv->connect_req != NULL, pwdev_priv->connect_mfp_required,
					    _rtw_memcmp(pwdev_priv->connect_mfp_bssid, bssid, ETH_ALEN) == _TRUE,
					    rtw_to_roam(padapter) > 0);
	_exit_critical_bh(&pwdev_priv->connect_req_lock, &irqL);

	return required;
}

/*
 * Whether that request's own RSN element names a management group cipher:
 * recorded by the connect operation from the elements user space handed
 * it, only beside the word above, and read here as the word is, for the
 * same join. It is user space's own side of what was negotiated for the
 * association; no element a scan holds for the AP is asked.
 */
bool rtw_cfg80211_connect_mfp_cipher(_adapter *padapter, const u8 *bssid)
{
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
	bool named;
	_irqL irqL;

	_enter_critical_bh(&pwdev_priv->connect_req_lock, &irqL);
	named = rtw_pmf_connect_required(pwdev_priv->connect_req != NULL, pwdev_priv->connect_mfp_cipher,
					 _rtw_memcmp(pwdev_priv->connect_mfp_bssid, bssid, ETH_ALEN) == _TRUE,
					 rtw_to_roam(padapter) > 0);
	_exit_critical_bh(&pwdev_priv->connect_req_lock, &irqL);

	return named;
}

void rtw_cfg80211_indicate_connect(_adapter *padapter)
{
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct wlan_network  *cur_network = &(pmlmepriv->cur_network);
	struct wireless_dev *pwdev = padapter->rtw_wdev;
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
	_irqL irqL;
	_irqL irqL_frames;
	const u8 *req_ie, *resp_ie;
	u32 req_ie_len, resp_ie_len;
#ifdef CONFIG_P2P
	struct wifidirect_info *pwdinfo = &(padapter->wdinfo);
#endif
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 12, 0)
	struct cfg80211_roam_info roam_info ={};
#endif

	RTW_INFO(FUNC_ADPT_FMT"\n", FUNC_ADPT_ARG(padapter));
	if (pwdev->iftype != NL80211_IFTYPE_STATION
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
		&& pwdev->iftype != NL80211_IFTYPE_P2P_CLIENT
		#endif
	)
		return;

	if (!MLME_IS_STA(padapter))
		return;

#ifdef CONFIG_P2P
	if (pwdinfo->driver_interface == DRIVER_CFG80211) {
		#if !RTW_P2P_GROUP_INTERFACE
		if (!rtw_p2p_chk_state(pwdinfo, P2P_STATE_NONE)) {
			rtw_p2p_set_pre_state(pwdinfo, rtw_p2p_state(pwdinfo));
			rtw_p2p_set_role(pwdinfo, P2P_ROLE_CLIENT);
			rtw_p2p_set_state(pwdinfo, P2P_STATE_GONEGO_OK);
			RTW_INFO("%s, role=%d, p2p_state=%d, pre_p2p_state=%d\n", __func__, rtw_p2p_role(pwdinfo), rtw_p2p_state(pwdinfo), rtw_p2p_pre_state(pwdinfo));
		}
		#endif
	}
#endif /* CONFIG_P2P */

	if (check_fwstate(pmlmepriv, WIFI_MONITOR_STATE) != _TRUE) {
		WLAN_BSSID_EX  *pnetwork = &(padapter->mlmeextpriv.mlmext_info.network);
		struct wlan_network *scanned = READ_ONCE(pmlmepriv->cur_network_scanned);

		/* RTW_INFO(FUNC_ADPT_FMT" BSS not found\n", FUNC_ADPT_ARG(padapter)); */

		if (scanned == NULL) {
			rtw_warn_on(1);
			goto check_bss;
		}

		if (_rtw_memcmp(scanned->network.MacAddress, pnetwork->MacAddress, sizeof(NDIS_802_11_MAC_ADDRESS)) == _TRUE
			&& _rtw_memcmp(&(scanned->network.Ssid), &(pnetwork->Ssid), sizeof(NDIS_802_11_SSID)) == _TRUE
		) {
			if (!rtw_cfg80211_inform_bss(padapter, scanned))
				RTW_INFO(FUNC_ADPT_FMT" inform fail !!\n", FUNC_ADPT_ARG(padapter));
			else {
				/* RTW_INFO(FUNC_ADPT_FMT" inform success !!\n", FUNC_ADPT_ARG(padapter)); */
			}
		} else {
			/* beacons with the BSS's address rewrote the entry: it is not reported */
			RTW_INFO("scanned: %.*s("MAC_FMT"), cur: %.*s("MAC_FMT")\n",
				(int)scanned->network.Ssid.SsidLength, scanned->network.Ssid.Ssid, MAC_ARG(scanned->network.MacAddress),
				(int)pnetwork->Ssid.SsidLength, pnetwork->Ssid.Ssid, MAC_ARG(pnetwork->MacAddress)
			);
		}
	}

check_bss:
	if (!rtw_cfg80211_check_bss(padapter))
		RTW_PRINT(FUNC_ADPT_FMT" BSS not found !!\n", FUNC_ADPT_ARG(padapter));

	_enter_critical_bh(&pwdev_priv->connect_req_lock, &irqL);

	/*
	 * The elements of the request this station built and of the response
	 * it took. Either copy can be missing here (a request that was never
	 * built, a copy that found no memory): then there are none, and no
	 * length with a header taken off nothing (rtw_assoc_ies.h). Both are
	 * read under their lock (mlme_priv.assoc_frames_lock) up to the end
	 * of the cfg80211 calls, which copy from them (GFP_ATOMIC): the
	 * command thread drops the request at the next join's start.
	 */
	_enter_critical_bh(&pmlmepriv->assoc_frames_lock, &irqL_frames);
	req_ie = rtw_stored_frame_ies(pmlmepriv->assoc_req, pmlmepriv->assoc_req_len, RTW_STORED_ASSOC_REQ_SKIP, &req_ie_len);
	resp_ie = rtw_stored_frame_ies(pmlmepriv->assoc_rsp, pmlmepriv->assoc_rsp_len, RTW_STORED_ASSOC_RSP_SKIP, &resp_ie_len);

	if (rtw_to_roam(padapter) > 0) {
		#if LINUX_VERSION_CODE > KERNEL_VERSION(2, 6, 39) || defined(COMPAT_KERNEL_RELEASE)
		struct wiphy *wiphy = pwdev->wiphy;
		struct ieee80211_channel *notify_channel;
		u32 freq;
		u16 channel = cur_network->network.Configuration.DSConfig;

		freq = rtw_ch2freq(channel);
		notify_channel = ieee80211_get_channel(wiphy, freq);
		#endif

		#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 12, 0)
#if RTW_ROAM_INFO_HAS_LINKS
		roam_info.links[0].bssid = cur_network->network.MacAddress;
#else
		roam_info.bssid = cur_network->network.MacAddress;
#endif
		roam_info.req_ie = req_ie;
		roam_info.req_ie_len = req_ie_len;
		roam_info.resp_ie = resp_ie;
		roam_info.resp_ie_len = resp_ie_len;

		cfg80211_roamed(padapter->pnetdev, &roam_info, GFP_ATOMIC);
		pwdev_priv->cfg_link_up = true;
		#else
		cfg80211_roamed(padapter->pnetdev
			#if LINUX_VERSION_CODE > KERNEL_VERSION(2, 6, 39) || defined(COMPAT_KERNEL_RELEASE)
			, notify_channel
			#endif
			, cur_network->network.MacAddress
			, req_ie
			, req_ie_len
			, resp_ie
			, resp_ie_len
			, GFP_ATOMIC);
		pwdev_priv->cfg_link_up = true;
		#endif /*LINUX_VERSION_CODE >= KERNEL_VERSION(4, 12, 0)*/

		RTW_INFO(FUNC_ADPT_FMT" call cfg80211_roamed\n", FUNC_ADPT_ARG(padapter));

#ifdef CONFIG_RTW_80211R
		if (rtw_ft_roam(padapter))
			rtw_ft_set_status(padapter, RTW_FT_ASSOCIATED_STA);
#endif
	} else {
		#if LINUX_VERSION_CODE < KERNEL_VERSION(3, 11, 0) || defined(COMPAT_KERNEL_RELEASE)
		RTW_INFO("pwdev->sme_state(b)=%d\n", pwdev->sme_state);
		#endif

		if (check_fwstate(pmlmepriv, WIFI_MONITOR_STATE) != _TRUE) {
			rtw_cfg80211_connect_result(pwdev, cur_network->network.MacAddress
				, req_ie
				, req_ie_len
				, resp_ie
				, resp_ie_len
				, WLAN_STATUS_SUCCESS, GFP_ATOMIC);
			pwdev_priv->cfg_link_up = true;
		}
		#if LINUX_VERSION_CODE < KERNEL_VERSION(3, 11, 0) || defined(COMPAT_KERNEL_RELEASE)
		RTW_INFO("pwdev->sme_state(a)=%d\n", pwdev->sme_state);
		#endif
	}

	_exit_critical_bh(&pmlmepriv->assoc_frames_lock, &irqL_frames);

	rtw_wdev_free_connect_req(pwdev_priv);

	_exit_critical_bh(&pwdev_priv->connect_req_lock, &irqL);
}

#if RTW_HAS_CFG80211_CONNECT_TIMEOUT
static enum nl80211_timeout_reason rtw_join_timeout_reason(enum rtw_join_timeout timeout)
{
	switch (timeout) {
	case RTW_JOIN_TIMEOUT_AUTH:
		return NL80211_TIMEOUT_AUTH;
	case RTW_JOIN_TIMEOUT_ASSOC:
		return NL80211_TIMEOUT_ASSOC;
	default:
		return NL80211_TIMEOUT_SCAN;
	}
}
#endif

/*
 * A failed connect. A join the AP never answered goes up as a timeout, with
 * the BSS it was aimed at when one was chosen, so userspace does not read it
 * as a reject from the AP; a status the AP sent goes up as that status.
 * Kernels without cfg80211_connect_timeout() get the status as before.
 */
static void rtw_cfg80211_connect_failed(_adapter *padapter, u16 status,
	enum rtw_join_timeout timeout, const u8 *bssid)
{
	struct wireless_dev *pwdev = padapter->rtw_wdev;

#if RTW_HAS_CFG80211_CONNECT_TIMEOUT
	if (timeout != RTW_JOIN_TIMEOUT_NONE) {
		RTW_INFO(FUNC_ADPT_FMT" call cfg80211_connect_timeout, timeout:%u\n",
			FUNC_ADPT_ARG(padapter), timeout);
		cfg80211_connect_timeout(wdev_to_ndev(pwdev),
			is_zero_mac_addr(bssid) ? NULL : bssid, NULL, 0, GFP_ATOMIC,
			rtw_join_timeout_reason(timeout));
		return;
	}
#endif
	RTW_INFO(FUNC_ADPT_FMT" call cfg80211_connect_result, status:%u\n",
		FUNC_ADPT_ARG(padapter), status);
	rtw_cfg80211_connect_result(pwdev, NULL, NULL, 0, NULL, 0,
		status ? status : WLAN_STATUS_UNSPECIFIED_FAILURE, GFP_ATOMIC);
}

/*
 * A connect on a linked station ends the old link with the disconnect event
 * held back (RTW_CFG80211_BLOCK_DISCON_WHEN_CONNECT): cfg80211 would take the
 * event for the end of the connect it has just started. When that connect
 * then fails, cfg80211 may still believe in the old connection, and it then
 * answers every later connect with -EALREADY without calling the driver. So
 * the event is owed: send it once the connect has failed.
 *
 * after_result says how it failed:
 *
 * - false: the connect operation returned an error after it ended the old
 *   link. No result follows, and no cfg80211 gives up a connection for an
 *   operation that fails. The event is sent.
 * - true: the join failed and the failed result has just been reported. A
 *   cfg80211 that keeps wdev->connected (Linux 6.0 and later, and kernels
 *   with that wireless stack backported) leaves the flag set when it takes a
 *   failed result, so the event is sent. An older one drops the old BSS with
 *   the failed result (__cfg80211_connect_result() clears current_bss before
 *   it looks at the status), and its __cfg80211_disconnected() has no "not
 *   connected" exit: the event would reach user space as a second disconnect
 *   and delete the keys again. Nothing is sent there.
 *
 * The caller holds connect_req_lock.
 */
static void rtw_cfg80211_link_lost(_adapter *padapter, bool after_result)
{
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);

	if (!pwdev_priv->cfg_link_up)
		return;
	pwdev_priv->cfg_link_up = false;

	if (after_result && !RTW_WDEV_HAS_CONNECTED)
		return;

	RTW_INFO(FUNC_ADPT_FMT" call cfg80211_disconnected for the link the connect replaced\n",
		FUNC_ADPT_ARG(padapter));
	rtw_cfg80211_disconnected(padapter->rtw_wdev, 0, NULL, 0, 1, GFP_ATOMIC);
}

void rtw_cfg80211_indicate_disconnect(_adapter *padapter, u16 reason, u8 locally_generated)
{
	struct wireless_dev *pwdev = padapter->rtw_wdev;
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	enum rtw_join_timeout join_timeout = pmlmepriv->join_timeout;
	u8 join_timeout_bssid[ETH_ALEN];
	_irqL irqL;
#ifdef CONFIG_P2P
	struct wifidirect_info *pwdinfo = &(padapter->wdinfo);
#endif

	/* one failed join, one report: a later disconnect must not reuse the class */
	_rtw_memcpy(join_timeout_bssid, pmlmepriv->join_timeout_bssid, ETH_ALEN);
	pmlmepriv->join_timeout = RTW_JOIN_TIMEOUT_NONE;

	RTW_INFO(FUNC_ADPT_FMT" ,reason = %d\n", FUNC_ADPT_ARG(padapter), reason);

	/*always replace privated definitions with wifi reserved value 0*/
	if (WLAN_REASON_IS_PRIVATE(reason))
		reason = 0;

	if (pwdev->iftype != NL80211_IFTYPE_STATION
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
		&& pwdev->iftype != NL80211_IFTYPE_P2P_CLIENT
		#endif
	)
		return;

	if (!MLME_IS_STA(padapter))
		return;

#ifdef CONFIG_P2P
	if (pwdinfo->driver_interface == DRIVER_CFG80211) {
		if (!rtw_p2p_chk_state(pwdinfo, P2P_STATE_NONE)) {
			rtw_p2p_set_state(pwdinfo, rtw_p2p_pre_state(pwdinfo));

			#if RTW_P2P_GROUP_INTERFACE
			#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
			if (pwdev->iftype != NL80211_IFTYPE_P2P_CLIENT)
			#endif
			#endif
				rtw_p2p_set_role(pwdinfo, P2P_ROLE_DEVICE);

			RTW_INFO("%s, role=%d, p2p_state=%d, pre_p2p_state=%d\n", __func__, rtw_p2p_role(pwdinfo), rtw_p2p_state(pwdinfo), rtw_p2p_pre_state(pwdinfo));
		}
	}
#endif /* CONFIG_P2P */

	_enter_critical_bh(&pwdev_priv->connect_req_lock, &irqL);

	if (padapter->ndev_unregistering || !rtw_wdev_not_indic_disco(pwdev_priv)) {
		#if LINUX_VERSION_CODE < KERNEL_VERSION(3, 11, 0) || defined(COMPAT_KERNEL_RELEASE)
		RTW_INFO("pwdev->sme_state(b)=%d\n", pwdev->sme_state);

		if (pwdev->sme_state == CFG80211_SME_CONNECTING) {
			rtw_cfg80211_connect_failed(padapter, reason, join_timeout,
				join_timeout_bssid);
		} else if (pwdev->sme_state == CFG80211_SME_CONNECTED) {
			RTW_INFO(FUNC_ADPT_FMT" call cfg80211_disconnected, reason:%d\n", FUNC_ADPT_ARG(padapter), reason);
			rtw_cfg80211_disconnected(pwdev, reason, NULL, 0, locally_generated, GFP_ATOMIC);
			pwdev_priv->cfg_link_up = false;
		}

		RTW_INFO("pwdev->sme_state(a)=%d\n", pwdev->sme_state);
		#else
		if (pwdev_priv->connect_req) {
			rtw_cfg80211_connect_failed(padapter, reason, join_timeout,
				join_timeout_bssid);
			rtw_cfg80211_link_lost(padapter, true);
		} else {
			/*
			 * No connect waits for an answer: connect_req goes where
			 * its connect is answered, returns an error or is ended
			 * by a disconnect (here, below). What ends is a link
			 * (the AP left, it was lost, the user disconnected, a
			 * roam's join failed) or nothing, and one event says
			 * so. A failed connect result sent behind it reached
			 * user space as an AP refusing a connect nobody had
			 * asked for, and cfg80211 took it for the answer of the
			 * connect asked for next. No join of a connect starts
			 * without its connect_req (cfg80211_rtw_connect()
			 * returns -ENOMEM when it cannot be allocated), so no
			 * connect is owed an answer here.
			 */
			RTW_INFO(FUNC_ADPT_FMT" call cfg80211_disconnected, reason:%d\n", FUNC_ADPT_ARG(padapter), reason);
			rtw_cfg80211_disconnected(pwdev, reason, NULL, 0, locally_generated, GFP_ATOMIC);
			pwdev_priv->cfg_link_up = false;
		}
		#endif
	}

	rtw_wdev_free_connect_req(pwdev_priv);

	_exit_critical_bh(&pwdev_priv->connect_req_lock, &irqL);
}


#ifdef CONFIG_AP_MODE
static int rtw_cfg80211_ap_set_encryption(struct net_device *dev, struct ieee_param *param)
{
	int ret = 0;
	u32 wep_key_idx, wep_key_len;
	struct sta_info *psta = NULL, *pbcmc_sta = NULL;
	/* the session of the association the station is looked up in: a key is handed over to that one only */
	u32 sta_session = 0;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(dev);
	struct security_priv *psecuritypriv = &(padapter->securitypriv);
	struct sta_priv *pstapriv = &padapter->stapriv;

	RTW_INFO("%s\n", __FUNCTION__);

	param->u.crypt.err = 0;
	param->u.crypt.alg[IEEE_CRYPT_ALG_NAME_LEN - 1] = '\0';

	if (is_broadcast_mac_addr(param->sta_addr)) {
		/*
		 * Key IDs 4 and 5 are the management group key's (BIP): a group
		 * key of another cipher has no slot there, and would leave its
		 * key ID and cipher marked installed with no key behind them.
		 */
		if (!rtw_key_idx_ok(param->u.crypt.alg, param->u.crypt.idx)) {
			ret = -EINVAL;
			goto exit;
		}
	} else {
		psta = rtw_get_stainfo_session(pstapriv, param->sta_addr, &sta_session);
		if (!psta) {
			ret = -EINVAL;
			RTW_INFO(FUNC_ADPT_FMT", sta "MAC_FMT" not found\n"
				, FUNC_ADPT_ARG(padapter), MAC_ARG(param->sta_addr));
			goto exit;
		}
	}

	if (strcmp(param->u.crypt.alg, "none") == 0 && (psta == NULL)) {
		/* todo:clear default encryption keys */

		RTW_INFO("clear default encryption keys, keyid=%d\n", param->u.crypt.idx);

		goto exit;
	}


	if (strcmp(param->u.crypt.alg, "WEP") == 0 && (psta == NULL)) {
		RTW_INFO("r871x_set_encryption, crypt.alg = WEP\n");

		wep_key_idx = param->u.crypt.idx;
		wep_key_len = param->u.crypt.key_len;

		RTW_INFO("r871x_set_encryption, wep_key_idx=%d, len=%d\n", wep_key_idx, wep_key_len);

		if ((wep_key_idx >= WEP_KEYS) || (wep_key_len <= 0)) {
			ret = -EINVAL;
			goto exit;
		}

		if (wep_key_len > 0)
			wep_key_len = rtw_wep_key_len(wep_key_len);

		/* a WPA or RSN BSS that is up keeps its ciphers and its authentication: a WEP key is not one of its keys */
		if (padapter->mlmeextpriv.bstart_bss && rtw_wep_key_add_refused(psecuritypriv)) {
			ret = -EOPNOTSUPP;
			goto exit;
		}

		/*
		 * A default key for a BSS that is not up yet is a setting of
		 * the BSS about to start (rtw_sec_epoch.h): hostapd sets its
		 * static WEP keys before it starts the beacon. The reset still
		 * queued for the station link before it runs here, before the
		 * key is written, not after it, and the start that follows is
		 * the same start's (cfg80211_rtw_start_ap()). For a BSS that is
		 * up it is that BSS's key.
		 */
		if (!padapter->mlmeextpriv.bstart_bss)
			rtw_sec_next_setting(padapter);

		if (psecuritypriv->bWepDefaultKeyIdxSet == 0) {
			/* wep default key has not been set, so use this key index as default key. */

			psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_Auto;
			psecuritypriv->ndisencryptstatus = Ndis802_11Encryption1Enabled;
			psecuritypriv->dot11PrivacyAlgrthm = _WEP40_;
			psecuritypriv->dot118021XGrpPrivacy = _WEP40_;

			if (wep_key_len == 13) {
				psecuritypriv->dot11PrivacyAlgrthm = _WEP104_;
				psecuritypriv->dot118021XGrpPrivacy = _WEP104_;
			}

			psecuritypriv->dot11PrivacyKeyIndex = wep_key_idx;
		}

		_rtw_memcpy(&(psecuritypriv->dot11DefKey[wep_key_idx].skey[0]), param->u.crypt.key, wep_key_len);

		psecuritypriv->dot11DefKeylen[wep_key_idx] = wep_key_len;

		/* the entry is the key the key ID now holds, in its own cipher (rtw_set_key()) */
		rtw_set_key(padapter, psecuritypriv, wep_key_idx, 1, _TRUE);

		goto exit;

	}

	if (!psta) { /* group key */
		if (param->u.crypt.set_tx == 0) { /* group key, TX only */
			/* the group key this key ID already has, handed over again: nothing starts over */
			if (rtw_group_key_reinstall(&padapter->securitypriv, param->u.crypt.idx
						     , rtw_key_alg_cipher(param->u.crypt.alg, param->u.crypt.key_len)
						     , param->u.crypt.key, param->u.crypt.key_len))
				goto exit;
			if (strcmp(param->u.crypt.alg, "WEP") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" set WEP TX GTK idx:%u, len:%u\n"
					, FUNC_ADPT_ARG(padapter), param->u.crypt.idx, param->u.crypt.key_len);
				/* the key, then the mark that the key ID holds one, with the RX walk held; the AP keeps no RX state for its group key */
				rtw_rx_group_key_install(padapter, param->u.crypt.idx, param->u.crypt.key_len == 13 ? _WEP104_ : _WEP40_, 0
					, param->u.crypt.key, param->u.crypt.key_len, NULL, _FALSE);
				psecuritypriv->dot118021XGrpPrivacy = _WEP40_;
				if (param->u.crypt.key_len == 13)
					psecuritypriv->dot118021XGrpPrivacy = _WEP104_;

			} else if (strcmp(param->u.crypt.alg, "TKIP") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" set TKIP TX GTK idx:%u, len:%u\n"
					, FUNC_ADPT_ARG(padapter), param->u.crypt.idx, param->u.crypt.key_len);
				psecuritypriv->dot118021XGrpPrivacy = _TKIP_;
				/* set mic key */
				_rtw_memcpy(psecuritypriv->dot118021XGrptxmickey[param->u.crypt.idx].skey, &(param->u.crypt.key[16]), 8);
				/* the key, RX's MIC key, then the mark, with the RX walk held; the AP keeps no RX state for its group key */
				rtw_rx_group_key_install(padapter, param->u.crypt.idx, _TKIP_, 0
					, param->u.crypt.key, param->u.crypt.key_len, &(param->u.crypt.key[24]), _FALSE);
				psecuritypriv->busetkipkey = _TRUE;

			} else if (strcmp(param->u.crypt.alg, "CCMP") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" set CCMP TX GTK idx:%u, len:%u\n"
					, FUNC_ADPT_ARG(padapter), param->u.crypt.idx, param->u.crypt.key_len);
				psecuritypriv->dot118021XGrpPrivacy = _AES_;
				/* the key, then the mark, with the RX walk held; the AP keeps no RX state for its group key */
				rtw_rx_group_key_install(padapter, param->u.crypt.idx, _AES_, 0
					, param->u.crypt.key, param->u.crypt.key_len, NULL, _FALSE);

			#ifdef CONFIG_IEEE80211W
			} else if (strcmp(param->u.crypt.alg, "BIP") == 0) {
				_irqL bip_irql;

				RTW_INFO(FUNC_ADPT_FMT" set TX IGTK idx:%u, len:%u\n"
					, FUNC_ADPT_ARG(padapter), param->u.crypt.idx, param->u.crypt.key_len);
				/*
				 * The AP signs with this key where a frame is built,
				 * under security_key_mutex (rtw_mgmt_xmitframe_coalesce()):
				 * the key, its key ID and its packet number change under
				 * the same lock, so a frame is signed with one whole key
				 * and carries its ID.
				 */
				_enter_critical_bh(&padapter->security_key_mutex, &bip_irql);
				/* the management group key this key ID already has, handed over again: its packet number stays */
				if (!rtw_bip_key_reinstall(&padapter->securitypriv, param->u.crypt.idx
							   , param->u.crypt.key, param->u.crypt.key_len)) {
					_rtw_memcpy(padapter->securitypriv.dot11wBIPKey[param->u.crypt.idx].skey, param->u.crypt.key, (param->u.crypt.key_len > 16 ? 16 : param->u.crypt.key_len));
					padapter->securitypriv.dot11wBIPKeyid = param->u.crypt.idx;
					psecuritypriv->dot11wBIPtxpn.val = RTW_GET_LE64(param->u.crypt.seq);
					padapter->securitypriv.binstallBIPkey = _TRUE;
				}
				_exit_critical_bh(&padapter->security_key_mutex, &bip_irql);
				goto exit;
			#endif /* CONFIG_IEEE80211W */

			} else if (strcmp(param->u.crypt.alg, "none") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" clear group key, idx:%u\n"
					, FUNC_ADPT_ARG(padapter), param->u.crypt.idx);
				psecuritypriv->dot118021XGrpPrivacy = _NO_PRIVACY_;
			} else {
				RTW_WARN(FUNC_ADPT_FMT" set group key, not support\n"
					, FUNC_ADPT_ARG(padapter));
				goto exit;
			}

			psecuritypriv->dot118021XGrpKeyid = param->u.crypt.idx;
			pbcmc_sta = rtw_get_bcmc_stainfo(padapter);
			if (pbcmc_sta) {
				/* under the lock a group frame draws its number under; a key handed over again is answered before this */
				rtw_tx_key_group_pn_set(pbcmc_sta, RTW_GET_LE64(param->u.crypt.seq));
				rtw_ap_group_port_open(padapter, pbcmc_sta);
				pbcmc_sta->dot118021XPrivacy = psecuritypriv->dot118021XGrpPrivacy; /* rx will use bmc_sta's dot118021XPrivacy			 */
			}
			psecuritypriv->binstallGrpkey = _TRUE;
			psecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot118021XGrpPrivacy;/* !!! */

			/* the entry is the group key the key ID now holds, in its own cipher (rtw_set_key()) */
			rtw_set_key(padapter, psecuritypriv, param->u.crypt.idx, 1, _TRUE);
		}

		goto exit;

	}

	if (psecuritypriv->dot11AuthAlgrthm == dot11AuthAlgrthm_8021X && psta) { /* psk/802_1x */
		if (param->u.crypt.set_tx == 1) {
			/* pairwise key; "none" takes the station's away, and is answered by whether it went */
			bool keyed = strcmp(param->u.crypt.alg, "none") != 0;
			u8 sta_cmd = _SUCCESS;

			/* a cipher the slot does not take changes nothing: no wait, the key stays */
			if (!rtw_key_alg_pairwise(param->u.crypt.alg)) {
				RTW_WARN(FUNC_ADPT_FMT" set pairwise key of "MAC_FMT", not support\n"
					, FUNC_ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr));
				/* the caller must not take the key for installed */
				ret = -EOPNOTSUPP;
				goto exit;
			}
			/* the key the station already has, handed over again: nothing starts over */
			if (rtw_pairwise_key_reinstall(psta, rtw_key_alg_cipher(param->u.crypt.alg, param->u.crypt.key_len)
							, param->u.crypt.key, param->u.crypt.key_len))
				goto exit;
			/* a key the MAC holds lets its frames out before it goes; the key and the number change in one step */
			psta = rtw_tx_key_handover_begin(padapter, psta, sta_session
				, rtw_key_alg_cipher(param->u.crypt.alg, param->u.crypt.key_len) != _NO_PRIVACY_);
			if (!psta)
				goto exit;
			_rtw_memcpy(psta->dot118021x_UncstKey.skey,  param->u.crypt.key, (param->u.crypt.key_len > 16 ? 16 : param->u.crypt.key_len));

			if (strcmp(param->u.crypt.alg, "WEP") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" set WEP PTK of "MAC_FMT" idx:%u, len:%u\n"
					, FUNC_ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr)
					, param->u.crypt.idx, param->u.crypt.key_len);
				psta->dot118021XPrivacy = _WEP40_;
				if (param->u.crypt.key_len == 13)
					psta->dot118021XPrivacy = _WEP104_;

			} else if (strcmp(param->u.crypt.alg, "TKIP") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" set TKIP PTK of "MAC_FMT" idx:%u, len:%u\n"
					, FUNC_ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr)
					, param->u.crypt.idx, param->u.crypt.key_len);
				psta->dot118021XPrivacy = _TKIP_;
				/* set mic key */
				_rtw_memcpy(psta->dot11tkiptxmickey.skey, &(param->u.crypt.key[16]), 8);
				_rtw_memcpy(psta->dot11tkiprxmickey.skey, &(param->u.crypt.key[24]), 8);
				psecuritypriv->busetkipkey = _TRUE;

			} else if (strcmp(param->u.crypt.alg, "CCMP") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" set CCMP PTK of "MAC_FMT" idx:%u, len:%u\n"
					, FUNC_ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr)
					, param->u.crypt.idx, param->u.crypt.key_len);
				psta->dot118021XPrivacy = _AES_;

			} else if (strcmp(param->u.crypt.alg, "none") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" clear pairwise key of "MAC_FMT" idx:%u\n"
					, FUNC_ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr)
					, param->u.crypt.idx);
				psta->dot118021XPrivacy = _NO_PRIVACY_;
			}

			psta->dot11txpn.val = rtw_tx_key_first_pn(RTW_GET_LE64(param->u.crypt.seq), psta->dot11txpn.val);
			/* in the same step as the key: a station of an 802.1X BSS left without a key is sent nothing in the clear */
			psta->ieee8021x_blocked = rtw_tx_key_ap_blocked(psta->dot118021XPrivacy != _NO_PRIVACY_
				, !MLME_IS_MESH(padapter) && psecuritypriv->dot11AuthAlgrthm == dot11AuthAlgrthm_8021X) ? _TRUE : _FALSE;
			/*
			 * Everything else that is stored into the station's entry for
			 * this key, before the hand-over ends: after it the entry may be
			 * another association's.
			 */
			psta->dot11rxpn.val = RTW_GET_LE64(param->u.crypt.seq);
			if (psta->dot118021XPrivacy != _NO_PRIVACY_) {
				psta->bpairwise_key_installed = _TRUE;

				/* WPA2 key-handshake has completed */
				if (psecuritypriv->ndisauthtype == Ndis802_11AuthModeWPA2PSK)
					psta->state &= (~WIFI_UNDER_KEY_HANDSHAKE);
			}
			rtw_tx_key_handover_end(padapter, psta);
			/* the two steps that sleep: for the association that was looked up, or not at all */
			if (rtw_rx_key_install_sta(padapter, psta, sta_session, _TRUE, RTW_GET_LE64(param->u.crypt.seq)))
				sta_cmd = rtw_ap_set_pairwise_key_session(padapter, psta, sta_session);
			/* a removal whose command was not made, for an association that stands, left the key in the CAM */
			if (!keyed && !rtw_sta_key_removed(pstapriv, psta, sta_session, sta_cmd == _SUCCESS))
				ret = -EAGAIN;
		} else {
			/* peer's group key, RX only */
			#ifdef CONFIG_RTW_MESH
			if (strcmp(param->u.crypt.alg, "CCMP") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" set CCMP GTK of "MAC_FMT", idx:%u, len:%u\n"
					, FUNC_ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr)
					, param->u.crypt.idx, param->u.crypt.key_len);
				psta->group_privacy = _AES_;
				_rtw_memcpy(psta->gtk.skey, param->u.crypt.key, (param->u.crypt.key_len > 16 ? 16 : param->u.crypt.key_len));
				psta->gtk_bmp |= BIT(param->u.crypt.idx);
				psta->gtk_pn.val = RTW_GET_LE64(param->u.crypt.seq);

			#ifdef CONFIG_IEEE80211W
			} else if (strcmp(param->u.crypt.alg, "BIP") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" set IGTK of "MAC_FMT", idx:%u, len:%u\n"
					, FUNC_ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr)
					, param->u.crypt.idx, param->u.crypt.key_len);
				_rtw_memcpy(psta->igtk.skey, param->u.crypt.key, (param->u.crypt.key_len > 16 ? 16 : param->u.crypt.key_len));
				psta->igtk_bmp |= BIT(param->u.crypt.idx);
				psta->igtk_id = param->u.crypt.idx;
				psta->igtk_pn.val = RTW_GET_LE64(param->u.crypt.seq);
				goto exit;
			#endif /* CONFIG_IEEE80211W */

			} else if (strcmp(param->u.crypt.alg, "none") == 0) {
				RTW_INFO(FUNC_ADPT_FMT" clear group key of "MAC_FMT", idx:%u\n"
					, FUNC_ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr)
					, param->u.crypt.idx);
				psta->group_privacy = _NO_PRIVACY_;
				psta->gtk_bmp &= ~BIT(param->u.crypt.idx);
			} else
			#endif /* CONFIG_RTW_MESH */
			{
				RTW_WARN(FUNC_ADPT_FMT" set group key of "MAC_FMT", not support\n"
					, FUNC_ADPT_ARG(padapter), MAC_ARG(psta->cmn.mac_addr));
				goto exit;
			}

			#ifdef CONFIG_RTW_MESH
			rtw_ap_set_sta_key(padapter, psta->cmn.mac_addr, psta->group_privacy
				, param->u.crypt.key, param->u.crypt.idx, 1);
			#endif
		}

	}

exit:
	return ret;
}
#endif /* CONFIG_AP_MODE */

static int rtw_cfg80211_set_encryption(struct net_device *dev, struct ieee_param *param)
{
	int ret = 0;
	u32 wep_key_idx, wep_key_len;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(dev);
	struct mlme_priv	*pmlmepriv = &padapter->mlmepriv;
	struct security_priv *psecuritypriv = &padapter->securitypriv;
#ifdef CONFIG_P2P
	struct wifidirect_info *pwdinfo = &padapter->wdinfo;
#endif /* CONFIG_P2P */

	RTW_INFO("%s\n", __func__);

	param->u.crypt.err = 0;
	param->u.crypt.alg[IEEE_CRYPT_ALG_NAME_LEN - 1] = '\0';

	if (is_broadcast_mac_addr(param->sta_addr)) {
		/* key IDs 4 and 5 only for the management group key: see rtw_cfg80211_ap_set_encryption() */
		if (!rtw_key_idx_ok(param->u.crypt.alg, param->u.crypt.idx)) {
			ret = -EINVAL;
			goto exit;
		}
	} else {
#ifdef CONFIG_WAPI_SUPPORT
		if (strcmp(param->u.crypt.alg, "SMS4"))
#endif
		{
			ret = -EINVAL;
			goto exit;
		}
	}

	if (strcmp(param->u.crypt.alg, "WEP") == 0) {
		RTW_INFO("wpa_set_encryption, crypt.alg = WEP\n");

		wep_key_idx = param->u.crypt.idx;
		wep_key_len = param->u.crypt.key_len;

		if ((wep_key_idx >= WEP_KEYS) || (wep_key_len <= 0)) {
			ret = -EINVAL;
			goto exit;
		}

		/* the slot takes 5 or 13 bytes, also when a default key is set */
		wep_key_len = rtw_wep_key_len(wep_key_len);

		/*
		 * A WPA or RSN association, joined or being joined, keeps its
		 * ciphers and its keys' CAM entries: a WEP key is not one of its
		 * keys (cfg80211 offers it to none but a WEP association).
		 */
		if (check_fwstate(pmlmepriv, _FW_LINKED | _FW_UNDER_LINKING) == _TRUE &&
		    rtw_wep_key_add_refused(psecuritypriv)) {
			ret = -EOPNOTSUPP;
			goto exit;
		}

		if (psecuritypriv->bWepDefaultKeyIdxSet == 0) {
			/* wep default key has not been set, so use this key index as default key. */

			psecuritypriv->ndisencryptstatus = Ndis802_11Encryption1Enabled;
			psecuritypriv->dot11PrivacyAlgrthm = _WEP40_;
			psecuritypriv->dot118021XGrpPrivacy = _WEP40_;

			if (wep_key_len == 13) {
				psecuritypriv->dot11PrivacyAlgrthm = _WEP104_;
				psecuritypriv->dot118021XGrpPrivacy = _WEP104_;
			}

			psecuritypriv->dot11PrivacyKeyIndex = wep_key_idx;
		}

		_rtw_memcpy(&(psecuritypriv->dot11DefKey[wep_key_idx].skey[0]), param->u.crypt.key, wep_key_len);

		psecuritypriv->dot11DefKeylen[wep_key_idx] = wep_key_len;

		rtw_set_key(padapter, psecuritypriv, wep_key_idx, 0, _TRUE);

		goto exit;
	}

	/*
	 * An ad-hoc network: the static WEP keys above are the only keys this
	 * driver puts in place there. Any other key is refused, not taken and
	 * left unused while the data goes out in the clear.
	 */
	if (check_fwstate(pmlmepriv, WIFI_ADHOC_STATE | WIFI_ADHOC_MASTER_STATE) == _TRUE) {
		ret = -EOPNOTSUPP;
		goto exit;
	}

	if (padapter->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X) { /* 802_1x */
		struct sta_info *psta, *pbcmc_sta;
		/* the session of the association the station is looked up in: a key is handed over to that one only */
		u32 sta_session = 0;
		bool sta_open, sta_cipher;
		/* the answer of the station's set-key command; none was made for an association that is over */
		u8 sta_cmd = _SUCCESS;
		struct sta_priv *pstapriv = &padapter->stapriv;

		/* RTW_INFO("%s, : dot11AuthAlgrthm == dot11AuthAlgrthm_8021X\n", __func__); */

		if (check_fwstate(pmlmepriv, WIFI_STATION_STATE | WIFI_MP_STATE) == _TRUE) { /* sta mode */
#ifdef CONFIG_RTW_80211R
			if (rtw_ft_roam(padapter))
				psta = rtw_get_stainfo_session(pstapriv, pmlmepriv->assoc_bssid, &sta_session);
			else
#endif
				psta = rtw_get_stainfo_session(pstapriv, get_bssid(pmlmepriv), &sta_session);
			if (psta == NULL) {
				/* DEBUG_ERR( ("Set wpa_set_encryption: Obtain Sta_info fail\n")); */
				RTW_INFO("%s, : Obtain Sta_info fail\n", __func__);
			} else {
				/*
				 * A pairwise key of a cipher the slot does not take (a
				 * name the driver does not know, or a group-only one
				 * such as BIP) changes nothing: the port, the key and
				 * its number stay as they are. As the AP side does.
				 */
				if (param->u.crypt.set_tx == 1 && !rtw_key_alg_pairwise(param->u.crypt.alg)) {
					RTW_WARN(FUNC_ADPT_FMT" set pairwise key, not support\n", FUNC_ADPT_ARG(padapter));
					/* the caller must not take the key for installed */
					ret = -EOPNOTSUPP;
					goto exit;
				}

				/*
				 * A key gives the association the cipher of its data
				 * frames, and a pairwise key opens its 802.1X port (not
				 * while a key is cleared). Both are stores into the
				 * station's pool entry, which may have changed hands
				 * since the lookup above: they are made for the
				 * association that was looked up and for no other. With
				 * a pairwise key, under the hand-over's last look, in the
				 * same step as the key (below). Any other key stores the
				 * cipher only, under the lock a session ends under
				 * (rtw_sta_cipher_set(), which has no way to the port):
				 * without a pairwise key in place there is nothing to
				 * open the port for.
				 */
				sta_open = strcmp(param->u.crypt.alg, "none") != 0;
				sta_cipher = (padapter->securitypriv.ndisencryptstatus == Ndis802_11Encryption2Enabled) ||
					     (padapter->securitypriv.ndisencryptstatus == Ndis802_11Encryption3Enabled);

				if (param->u.crypt.set_tx != 1)
					rtw_sta_cipher_set(pstapriv, psta, sta_session
						, sta_cipher ? &padapter->securitypriv.dot11PrivacyAlgrthm : NULL);

				if (param->u.crypt.set_tx == 1) { /* pairwise key */
					RTW_INFO(FUNC_ADPT_FMT" set %s PTK idx:%u, len:%u\n"
						, FUNC_ADPT_ARG(padapter), param->u.crypt.alg, param->u.crypt.idx, param->u.crypt.key_len);
					/* the key the station already has, handed over again: nothing starts over */
					if (rtw_pairwise_key_reinstall(psta, rtw_key_alg_cipher(param->u.crypt.alg, param->u.crypt.key_len)
									, param->u.crypt.key, param->u.crypt.key_len))
						goto exit;
					/* a key the MAC holds lets its frames out before it goes; the key and the number change in one step */
					psta = rtw_tx_key_handover_begin(padapter, psta, sta_session
						, rtw_key_alg_cipher(param->u.crypt.alg, param->u.crypt.key_len) != _NO_PRIVACY_);
					if (!psta)
						goto exit;
					if (sta_cipher)
						psta->dot118021XPrivacy = padapter->securitypriv.dot11PrivacyAlgrthm;
					_rtw_memcpy(psta->dot118021x_UncstKey.skey,  param->u.crypt.key, (param->u.crypt.key_len > 16 ? 16 : param->u.crypt.key_len));
					if (strcmp(param->u.crypt.alg, "TKIP") == 0) { /* set mic key */
						_rtw_memcpy(psta->dot11tkiptxmickey.skey, &(param->u.crypt.key[16]), 8);
						_rtw_memcpy(psta->dot11tkiprxmickey.skey, &(param->u.crypt.key[24]), 8);
						padapter->securitypriv.busetkipkey = _FALSE;
					}
					/*
					 * The 802.1X port opens with the key in place, in the
					 * same tx_key_lock section, as on the AP side: a frame
					 * bound to the open port takes this key, never the
					 * zeroes before it. Not for "none" (Jeff: don't disable
					 * ieee8021x_blocked while clearing key), nor for a
					 * group key: without a pairwise key in place there is
					 * nothing to open the port for.
					 */
					if (sta_open)
						psta->ieee8021x_blocked = _FALSE;
					psta->dot11txpn.val = rtw_tx_key_first_pn(RTW_GET_LE64(param->u.crypt.seq), psta->dot11txpn.val);
					/*
					 * Everything else that is stored into the station's entry
					 * for this key, before the hand-over ends: after it the
					 * entry may be another association's.
					 */
					psta->dot11rxpn.val = RTW_GET_LE64(param->u.crypt.seq);
					psta->bpairwise_key_installed = _TRUE;
					#ifdef CONFIG_RTW_80211R
					/* the key of a fast transition is one that arrives while the roam is under way */
					psta->ft_pairwise_key_installed = rtw_ft_roam(padapter) ? _TRUE : _FALSE;
					#endif
					/*
					 * "none" takes the key away, and nothing of it stays
					 * in use: the entry (the port shuts, no key is marked,
					 * the bytes go), RX (told below), and the CAM, whose
					 * entry the command removes instead of writing the
					 * key in place back.
					 */
					if (!sta_open)
						rtw_pairwise_key_remove(psta);
					rtw_tx_key_handover_end(padapter, psta);
					/*
					 * The two steps that sleep: for the association that was
					 * looked up, or not at all. The cipher the first reads in
					 * the entry is the BSS's, not the call's: "none" brings no
					 * key, and must not leave RX taking the bytes in place
					 * for a key (rx_key.installed), so both are told.
					 */
					if (rtw_rx_key_install_sta(padapter, psta, sta_session, sta_open, RTW_GET_LE64(param->u.crypt.seq)))
						sta_cmd = rtw_setstakey_cmd_session(padapter, psta, sta_session, sta_open);
					/* a removal whose command was not made, for an association that stands, left the key in the CAM */
					if (!sta_open && !rtw_sta_key_removed(pstapriv, psta, sta_session, sta_cmd == _SUCCESS))
						ret = -EAGAIN;
					/*
					 * The pairwise key of an association whose connect
					 * request required management frame protection of
					 * this BSS, where user space's own side shows it
					 * negotiated: the AP's entry says from here on that
					 * the association protects its management frames
					 * (rtw_pmf_sta_mark()). For a key that is in place,
					 * not one that was taken away; for the association
					 * the entry was looked up in, or not at all; with no
					 * key lock held.
					 */
					if (sta_open)
						rtw_sta_mfp_event(pstapriv, psta, sta_session, RTW_PMF_STA_PTK, psecuritypriv->mfp_opt >= MFP_OPTIONAL);

				} else { /* group key */
					if (strcmp(param->u.crypt.alg, "TKIP") == 0 || strcmp(param->u.crypt.alg, "CCMP") == 0) {
						const u8 *grp_rxmic = NULL;

						RTW_INFO(FUNC_ADPT_FMT" set %s GTK idx:%u, len:%u\n"
							, FUNC_ADPT_ARG(padapter), param->u.crypt.alg, param->u.crypt.idx, param->u.crypt.key_len);
						/* the group key this key ID already has, handed over again: nothing starts over */
						if (rtw_group_key_reinstall(&padapter->securitypriv, param->u.crypt.idx
									     , rtw_key_alg_cipher(param->u.crypt.alg, param->u.crypt.key_len)
									     , param->u.crypt.key, param->u.crypt.key_len))
							goto exit;
						/* the MIC keys of a TKIP key, which nl80211 hands over 32 bytes long */
						if (strcmp(param->u.crypt.alg, "TKIP") == 0) {
							_rtw_memcpy(padapter->securitypriv.dot118021XGrptxmickey[param->u.crypt.idx].skey, &(param->u.crypt.key[16]), 8);
							grp_rxmic = &(param->u.crypt.key[24]);
						}
						padapter->securitypriv.binstallGrpkey = _TRUE;
						/* the key, RX's MIC key, then the mark that the key ID holds a key: with the walk held */
						if (param->u.crypt.idx < 4)
							rtw_rx_group_key_install(padapter, param->u.crypt.idx
								, strcmp(param->u.crypt.alg, "TKIP") == 0 ? _TKIP_ : _AES_
								, RTW_GET_LE64(param->u.crypt.seq), param->u.crypt.key, param->u.crypt.key_len
								, grp_rxmic, _TRUE);
						padapter->securitypriv.dot118021XGrpKeyid = param->u.crypt.idx;
						rtw_set_key(padapter, &padapter->securitypriv, param->u.crypt.idx, 1, _TRUE);

					#ifdef CONFIG_IEEE80211W
					} else if (strcmp(param->u.crypt.alg, "BIP") == 0) {
						_irqL bip_irql;

						RTW_INFO(FUNC_ADPT_FMT" set IGTK idx:%u, len:%u\n"
							, FUNC_ADPT_ARG(padapter), param->u.crypt.idx, param->u.crypt.key_len);
						/* written under the lock a group-addressed robust frame is signed under (rtw_mgmt_xmitframe_coalesce()) */
						_enter_critical_bh(&padapter->security_key_mutex, &bip_irql);
						/* the management group key this key ID already has, handed over again: its packet number stays */
						if (!rtw_bip_key_reinstall(&padapter->securitypriv, param->u.crypt.idx
									   , param->u.crypt.key, param->u.crypt.key_len)) {
							_rtw_memcpy(padapter->securitypriv.dot11wBIPKey[param->u.crypt.idx].skey,  param->u.crypt.key,
								(param->u.crypt.key_len > 16 ? 16 : param->u.crypt.key_len));
							psecuritypriv->dot11wBIPKeyid = param->u.crypt.idx;
							psecuritypriv->dot11wBIPrxpn.val = RTW_GET_LE64(param->u.crypt.seq);
							psecuritypriv->binstallBIPkey = _TRUE;
						}
						_exit_critical_bh(&padapter->security_key_mutex, &bip_irql);
						/*
						 * The handshake of this association handed its
						 * management group key over: from here on the
						 * AP's entry says that the association protects
						 * its management frames (rtw_pmf_sta_mark()). By
						 * this key, which only an AP that takes part
						 * delivers, and by nothing its beacon or probe
						 * response advertises. Also for a key the slot
						 * already has; for the association the entry was
						 * looked up in, or not at all; with no key lock
						 * held.
						 */
						rtw_sta_mfp_event(pstapriv, psta, sta_session, RTW_PMF_STA_IGTK, psecuritypriv->mfp_opt >= MFP_OPTIONAL);
					#endif /* CONFIG_IEEE80211W */

					}

#ifdef CONFIG_P2P
					if (pwdinfo->driver_interface == DRIVER_CFG80211) {
						if (rtw_p2p_chk_state(pwdinfo, P2P_STATE_PROVISIONING_ING))
							rtw_p2p_set_state(pwdinfo, P2P_STATE_PROVISIONING_DONE);
					}
#endif /* CONFIG_P2P */

					/* WPA/WPA2 key-handshake has completed */
					clr_fwstate(pmlmepriv, WIFI_UNDER_KEY_HANDSHAKE);

				}
			}

			pbcmc_sta = rtw_get_bcmc_stainfo(padapter);
			if (pbcmc_sta == NULL) {
				/* DEBUG_ERR( ("Set OID_802_11_ADD_KEY: bcmc stainfo is null\n")); */
			} else {
				/* Jeff: don't disable ieee8021x_blocked while clearing key */
				if (strcmp(param->u.crypt.alg, "none") != 0)
					pbcmc_sta->ieee8021x_blocked = _FALSE;

				if ((padapter->securitypriv.ndisencryptstatus == Ndis802_11Encryption2Enabled) ||
				    (padapter->securitypriv.ndisencryptstatus ==  Ndis802_11Encryption3Enabled))
					pbcmc_sta->dot118021XPrivacy = padapter->securitypriv.dot11PrivacyAlgrthm;
			}
		} else if (check_fwstate(pmlmepriv, WIFI_ADHOC_STATE)) { /* adhoc mode */
		}
	}

	#ifdef CONFIG_WAPI_SUPPORT
	if (strcmp(param->u.crypt.alg, "SMS4") == 0)
		rtw_wapi_set_set_encryption(padapter, param);
	#endif

exit:

	RTW_INFO("%s, ret=%d\n", __func__, ret);


	return ret;
}

static int cfg80211_rtw_add_key(struct wiphy *wiphy, struct net_device *ndev
#if RTW_KEY_OPS_HAVE_LINK_ID
	, int link_id
#endif
	, u8 key_index
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	, bool pairwise
#endif
	, const u8 *mac_addr, struct key_params *params)
{
	char *alg_name;
	u32 param_len;
	struct ieee_param *param = NULL;
	int ret = 0;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct wireless_dev *rtw_wdev = padapter->rtw_wdev;
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
#ifdef CONFIG_TDLS
	struct sta_info *ptdls_sta;
#endif /* CONFIG_TDLS */

	if (mac_addr)
		RTW_INFO(FUNC_NDEV_FMT" adding key for %pM\n", FUNC_NDEV_ARG(ndev), mac_addr);
	RTW_INFO(FUNC_NDEV_FMT" cipher=0x%x\n", FUNC_NDEV_ARG(ndev), params->cipher);
	RTW_INFO(FUNC_NDEV_FMT" key_len=%d, key_index=%d\n", FUNC_NDEV_ARG(ndev), params->key_len, key_index);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	RTW_INFO(FUNC_NDEV_FMT" pairwise=%d\n", FUNC_NDEV_ARG(ndev), pairwise);
#endif

	if (rtw_cfg80211_sync_iftype(padapter) != _SUCCESS) {
		ret = -ENOTSUPP;
		goto addkey_end;
	}

	param_len = sizeof(struct ieee_param) + params->key_len;
	param = rtw_malloc(param_len);
	if (param == NULL)
		return -1;

	_rtw_memset(param, 0, param_len);

	param->cmd = IEEE_CMD_SET_ENCRYPTION;
	_rtw_memset(param->sta_addr, 0xff, ETH_ALEN);

	switch (params->cipher) {
	case IW_AUTH_CIPHER_NONE:
		/* todo: remove key */
		/* remove = 1;	 */
		alg_name = "none";
		break;
	case WLAN_CIPHER_SUITE_WEP40:
	case WLAN_CIPHER_SUITE_WEP104:
		alg_name = "WEP";
		break;
	case WLAN_CIPHER_SUITE_TKIP:
		alg_name = "TKIP";
		break;
	case WLAN_CIPHER_SUITE_CCMP:
		alg_name = "CCMP";
		break;
#ifdef CONFIG_IEEE80211W
	case WLAN_CIPHER_SUITE_AES_CMAC:
		alg_name = "BIP";
		break;
#endif /* CONFIG_IEEE80211W */
#ifdef CONFIG_WAPI_SUPPORT
	case WLAN_CIPHER_SUITE_SMS4:
		alg_name = "SMS4";
		if (pairwise == NL80211_KEYTYPE_PAIRWISE) {
			if (key_index != 0 && key_index != 1) {
				ret = -ENOTSUPP;
				goto addkey_end;
			}
			_rtw_memcpy((void *)param->sta_addr, (void *)mac_addr, ETH_ALEN);
		} else
			RTW_INFO("mac_addr is null\n");
		RTW_INFO("rtw_wx_set_enc_ext: SMS4 case\n");
		break;
#endif

	default:
		ret = -ENOTSUPP;
		goto addkey_end;
	}

	strscpy((char *)param->u.crypt.alg, alg_name, sizeof(param->u.crypt.alg));


	if (!mac_addr || is_broadcast_ether_addr(mac_addr)
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
		|| !pairwise
		#endif
	) {
		param->u.crypt.set_tx = 0; /* for wpa/wpa2 group key */
	} else {
		param->u.crypt.set_tx = 1; /* for wpa/wpa2 pairwise key */
	}

	/*
	 * 802.1X dynamic WEP is not supported: a WEP key of one station (a
	 * pairwise key, with that station's address) is refused, by a station
	 * and by an AP. A station took it as a default key and sent unicast
	 * frames under the key of the TX key ID, the broadcast key every station
	 * of the BSS holds (set_default_key does not tell unicast from
	 * multicast); an AP dropped it and answered 0. Static WEP, default keys
	 * with no station address, is not refused. -EINVAL, not -EOPNOTSUPP:
	 * a WEXT client reaches this through cfg80211's wext-compat, and
	 * wpa_supplicant -Dwext reads -EOPNOTSUPP as "try SIOCSIWENCODE", which
	 * installs the same key as default key 0 and makes it the TX key.
	 */
	if (strcmp(alg_name, "WEP") == 0 && param->u.crypt.set_tx == 1) {
		ret = -EINVAL;
		goto addkey_end;
	}

	param->u.crypt.idx = key_index;

	if (params->seq_len && params->seq) {
		_rtw_memcpy(param->u.crypt.seq, (u8 *)params->seq, params->seq_len);
		RTW_INFO(FUNC_NDEV_FMT" seq_len:%u, seq:0x%llx\n", FUNC_NDEV_ARG(ndev)
			, params->seq_len, RTW_GET_LE64(param->u.crypt.seq));
	}

	if (params->key_len && params->key) {
		param->u.crypt.key_len = params->key_len;
		_rtw_memcpy(param->u.crypt.key, (u8 *)params->key, params->key_len);
	}

	if (check_fwstate(pmlmepriv, WIFI_STATION_STATE) == _TRUE) {
#ifdef CONFIG_TDLS
		if (rtw_tdls_is_driver_setup(padapter) == _FALSE && mac_addr) {
			ptdls_sta = rtw_get_stainfo(&padapter->stapriv, (void *)mac_addr);
			if (ptdls_sta != NULL && ptdls_sta->tdls_sta_state) {
				/* the TPK-TK slot holds a CCMP key, 16 bytes */
				if (params->key_len > sizeof(ptdls_sta->tpk.tk)) {
					ret = -EINVAL;
					goto addkey_end;
				}
				_rtw_memcpy(ptdls_sta->tpk.tk, params->key, params->key_len);
				rtw_tdls_set_key(padapter, ptdls_sta);
				goto addkey_end;
			}
		}
#endif /* CONFIG_TDLS */
		ret = rtw_cfg80211_set_encryption(ndev, param);
	} else if (MLME_IS_AP(padapter) || MLME_IS_MESH(padapter)) {
#ifdef CONFIG_AP_MODE
		if (mac_addr)
			_rtw_memcpy(param->sta_addr, (void *)mac_addr, ETH_ALEN);

		ret = rtw_cfg80211_ap_set_encryption(ndev, param);
#endif
	} else if (check_fwstate(pmlmepriv, WIFI_ADHOC_STATE) == _TRUE
		|| check_fwstate(pmlmepriv, WIFI_ADHOC_MASTER_STATE) == _TRUE
	) {
		/* RTW_INFO("@@@@@@@@@@ fw_state=0x%x, iftype=%d\n", pmlmepriv->fw_state, rtw_wdev->iftype); */
		ret = rtw_cfg80211_set_encryption(ndev, param);
	} else
		RTW_INFO("error! fw_state=0x%x, iftype=%d\n", pmlmepriv->fw_state, rtw_wdev->iftype);


addkey_end:
	if (param)
		rtw_mfree(param, param_len);

	return ret;

}

/*
 * Is @ndev the monitor vif (iw phy ... interface add ... type monitor)? Its
 * private data is the adapter of the interface it was added to, so an op that
 * takes its adapter from the netdev it is called with would act on that
 * interface, not on the vif. An op that cannot work on the vif asks this
 * before anything else and refuses, and one that reads what only an
 * interface with a link has (keys, stations) answers that the vif has none.
 *
 * The vif is known by the netdev operations it was added with, which are
 * its own for as long as its netdev exists. Not by pmon_ndev: the
 * unregister of the adapter's interface clears that pointer under RTNL and
 * only then unregisters the vif, and most of the ops that ask here run
 * under the wiphy mutex without RTNL. A request on the vif that came in
 * between found the pointer cleared, was taken for a request on the
 * interface and went on; a remain-on-channel then kept the wireless device
 * of a vif that was freed a moment later.
 */
#ifdef CONFIG_AP_MODE
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29))
static const struct net_device_ops rtw_cfg80211_monitor_if_ops;
#else
static int rtw_cfg80211_monitor_if_open(struct net_device *ndev);
#endif
#endif

static bool rtw_cfg80211_ndev_is_mon_vif(struct net_device *ndev)
{
#ifndef CONFIG_AP_MODE
	return false;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29))
	return ndev->netdev_ops == &rtw_cfg80211_monitor_if_ops;
#else
	return ndev->open == rtw_cfg80211_monitor_if_open;
#endif
}

static int cfg80211_rtw_get_key(struct wiphy *wiphy, struct net_device *ndev
#if RTW_KEY_OPS_HAVE_LINK_ID
	, int link_id
#endif
	, u8 keyid
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	, bool pairwise
#endif
	, const u8 *mac_addr, void *cookie
	, void (*callback)(void *cookie, struct key_params *))
{
#define GET_KEY_PARAM_FMT_S " keyid=%d"
#define GET_KEY_PARAM_ARG_S , keyid
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	#define GET_KEY_PARAM_FMT_2_6_37 ", pairwise=%d"
	#define GET_KEY_PARAM_ARG_2_6_37 , pairwise
#else
	#define GET_KEY_PARAM_FMT_2_6_37 ""
	#define GET_KEY_PARAM_ARG_2_6_37
#endif
#define GET_KEY_PARAM_FMT_E ", addr=%pM"
#define GET_KEY_PARAM_ARG_E , mac_addr

	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);
	struct security_priv *sec = &adapter->securitypriv;
	struct sta_priv *stapriv = &adapter->stapriv;
	struct sta_info *sta = NULL;
	u32 cipher = _NO_PRIVACY_;
	union Keytype *key = NULL;
	u8 key_len = 0;
	u64 *pn = NULL;
	u8 pn_len = 0;
	u8 pn_val[8] = {0};

	struct key_params params;
	int ret = -ENOENT;

	/* the monitor vif has no keys: the ones reached through its netdev are the interface's */
	if (rtw_cfg80211_ndev_is_mon_vif(ndev))
		return -ENOENT;

	if (keyid >= WEP_KEYS
		#ifdef CONFIG_IEEE80211W
		&& keyid > BIP_MAX_KEYID
		#endif
	)
		goto exit;

	if (!mac_addr || is_broadcast_ether_addr(mac_addr)
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
		|| (MLME_IS_STA(adapter) && !pairwise)
		#endif
	) {
		/* WEP key, TX GTK/IGTK, RX GTK/IGTK(for STA mode) */
		if (is_wep_enc(sec->dot118021XGrpPrivacy)) {
			if (keyid >= WEP_KEYS)
				goto exit;
			if (!(sec->key_mask & BIT(keyid)))
				goto exit;
			cipher = sec->dot118021XGrpPrivacy;
			key = &sec->dot11DefKey[keyid];
		} else {
			if (keyid < WEP_KEYS) {
				if (sec->binstallGrpkey != _TRUE)
					goto exit;
				cipher = sec->dot118021XGrpPrivacy;
				key = &sec->dot118021XGrpKey[keyid];
				sta = rtw_get_bcmc_stainfo(adapter);
				if (sta)
					pn = &sta->dot11txpn.val;
			#ifdef CONFIG_IEEE80211W
			} else if (keyid <= BIP_MAX_KEYID) {
				if (SEC_IS_BIP_KEY_INSTALLED(sec) != _TRUE)
					goto exit;
				cipher = _BIP_;
				key = &sec->dot11wBIPKey[keyid];
				pn = &sec->dot11wBIPtxpn.val;
			#endif
			}
		}
	} else {
		/* Pairwise key, RX GTK/IGTK for specific peer */
		sta = rtw_get_stainfo(stapriv, mac_addr);
		if (!sta)
			goto exit;

		if (keyid < WEP_KEYS && pairwise) {
			if (sta->bpairwise_key_installed != _TRUE)
				goto exit;
			cipher = sta->dot118021XPrivacy;
			key = &sta->dot118021x_UncstKey;
		#ifdef CONFIG_RTW_MESH
		} else if (keyid < WEP_KEYS && !pairwise) {
			if (!(sta->gtk_bmp & BIT(keyid)))
				goto exit;
			cipher = sta->group_privacy;
			key = &sta->gtk;
		#ifdef CONFIG_IEEE80211W
		} else if (keyid <= BIP_MAX_KEYID && !pairwise) {
			if (!(sta->igtk_bmp & BIT(keyid)))
				goto exit;
			cipher = _BIP_;
			key = &sta->igtk;
			pn = &sta->igtk_pn.val;
		#endif
		#endif /* CONFIG_RTW_MESH */
		}
	}

	if (!key)
		goto exit;

	if (cipher == _WEP40_) {
		cipher = WLAN_CIPHER_SUITE_WEP40;
		key_len = sec->dot11DefKeylen[keyid];
	} else if (cipher == _WEP104_) {
		cipher = WLAN_CIPHER_SUITE_WEP104;
		key_len = sec->dot11DefKeylen[keyid];
	} else if (cipher == _TKIP_) {
		cipher = WLAN_CIPHER_SUITE_TKIP;
		key_len = 16;
	} else if (cipher == _AES_) {
		cipher = WLAN_CIPHER_SUITE_CCMP;
		key_len = 16;
	#ifdef CONFIG_IEEE80211W
	} else if (cipher == _BIP_) {
		cipher = WLAN_CIPHER_SUITE_AES_CMAC;
		key_len = 16;
	#endif
	} else {
		RTW_WARN(FUNC_NDEV_FMT" unknown cipher:%u\n", FUNC_NDEV_ARG(ndev), cipher);
		rtw_warn_on(1);
		goto exit;
	}

	if (pn) {
		*((u64 *)pn_val) = cpu_to_le64(*pn);
		pn_len = 6;
	}

	ret = 0;

exit:
	RTW_INFO(FUNC_NDEV_FMT
		GET_KEY_PARAM_FMT_S
		GET_KEY_PARAM_FMT_2_6_37
		GET_KEY_PARAM_FMT_E
		" ret %d\n", FUNC_NDEV_ARG(ndev)
		GET_KEY_PARAM_ARG_S
		GET_KEY_PARAM_ARG_2_6_37
		GET_KEY_PARAM_ARG_E
		, ret);
	if (pn)
		RTW_INFO(FUNC_NDEV_FMT " seq:0x%llx\n", FUNC_NDEV_ARG(ndev), *pn);

	if (ret == 0) {
		_rtw_memset(&params, 0, sizeof(params));

		params.cipher = cipher;
		params.key = key->skey;
		params.key_len = key_len;
		if (pn) {
			params.seq = pn_val;
			params.seq_len = pn_len;
		}

		callback(cookie, &params);
	}

	return ret;
}

/* the AP side's removal of a station's pairwise key, for cfg80211_rtw_del_key(); nothing to remove without AP mode */
static int rtw_cfg80211_ap_del_pairwise(struct net_device *ndev, struct ieee_param *param)
{
#ifdef CONFIG_AP_MODE
	return rtw_cfg80211_ap_set_encryption(ndev, param);
#else
	return 0;
#endif
}

static int cfg80211_rtw_del_key(struct wiphy *wiphy, struct net_device *ndev,
#if RTW_KEY_OPS_HAVE_LINK_ID
	int link_id,
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
				u8 key_index, bool pairwise, const u8 *mac_addr)
#else	/* (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) */
				u8 key_index, const u8 *mac_addr)
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) */
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct security_priv *psecuritypriv = &padapter->securitypriv;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct ieee_param *param;
	bool sta_mode, ap_mode;
	int ret;
#endif

	RTW_INFO(FUNC_NDEV_FMT" key_index=%d, addr=%pM\n", FUNC_NDEV_ARG(ndev), key_index, mac_addr);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	/*
	 * No key that stays in use is answered as removed.
	 *
	 * A pairwise key, deleted while its association stands, is taken away
	 * as a set-key call of "none" takes it: a station's own, for the AP it
	 * is associated with (the port shuts, and nothing of the key stays in
	 * the entry, with RX or in the CAM), and an AP's key for one of its
	 * stations (the AP side's removal). A peer that is not there has no
	 * key in use.
	 *
	 * A group key, a management group key or a WEP key in place is taken
	 * away too, a station's whether or not it is associated, and a BSS's of
	 * our own (rtw_shared_key_delete()): out of the CAM by a command of the key
	 * handler, then out of the table, with RX held off it. A command that
	 * could not be made takes nothing away: the caller is told to ask again.
	 *
	 * Only a key this interface itself encrypts with is refused: an AP's
	 * current group key, and the WEP default key that is the transmit
	 * key. Transmit reads them when a frame is encrypted, not when it is
	 * bound, and a frame bound earlier would be encrypted with what the
	 * removal leaves. They go with the BSS or the association
	 * (stop_ap_mode(), flush_all_cam_entry(), rtw_sec_state_reset()), or
	 * once another key is the one to transmit with.
	 */
	sta_mode = check_fwstate(pmlmepriv, WIFI_STATION_STATE) == _TRUE;
	ap_mode = MLME_IS_AP(padapter) || MLME_IS_MESH(padapter);
	if (pairwise && mac_addr && !is_broadcast_ether_addr(mac_addr)) {
		if (sta_mode && _rtw_memcmp(mac_addr, get_bssid(pmlmepriv), ETH_ALEN) != _TRUE)
			return 0;
		if (ap_mode && !rtw_get_stainfo(&padapter->stapriv, (void *)mac_addr))
			return 0;
		if (!sta_mode && !ap_mode)
			return 0;
		param = rtw_zmalloc(sizeof(*param));
		if (param == NULL)
			return -ENOMEM;
		param->cmd = IEEE_CMD_SET_ENCRYPTION;
		strscpy((char *)param->u.crypt.alg, "none", sizeof(param->u.crypt.alg));
		param->u.crypt.set_tx = 1;
		param->u.crypt.idx = key_index;
		if (sta_mode) {
			_rtw_memset(param->sta_addr, 0xff, ETH_ALEN);
			ret = rtw_cfg80211_set_encryption(ndev, param);
		} else {
			_rtw_memcpy(param->sta_addr, (void *)mac_addr, ETH_ALEN);
			ret = rtw_cfg80211_ap_del_pairwise(ndev, param);
		}
		rtw_mfree(param, sizeof(*param));
		return ret;
	}
	/*
	 * The key this interface encrypts with is refused whether or not its
	 * BSS is up yet. Any other interface's key is taken away in every
	 * state: a station's that is not associated too (a WEP key set for the
	 * next join, a key left of an association that ended), which nothing
	 * transmits with until a join begins.
	 */
	ret = rtw_shared_key_delete(padapter, key_index, ap_mode,
				    ap_mode || check_fwstate(pmlmepriv, _FW_LINKED | _FW_UNDER_LINKING) == _TRUE);
	/* the flag of the WEP default key goes with that key, not with a request that was refused */
	if (ret == 0 && key_index == psecuritypriv->dot11PrivacyKeyIndex)
		psecuritypriv->bWepDefaultKeyIdxSet = 0;
	return ret;
#else
	if (key_index == psecuritypriv->dot11PrivacyKeyIndex) {
		/* clear the flag of wep default key set. */
		psecuritypriv->bWepDefaultKeyIdxSet = 0;
	}

	return 0;
#endif
}

static int cfg80211_rtw_set_default_key(struct wiphy *wiphy,
	struct net_device *ndev,
#if RTW_KEY_OPS_HAVE_LINK_ID
	int link_id,
#endif
	u8 key_index
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38)) || defined(COMPAT_KERNEL_RELEASE)
	, bool unicast, bool multicast
	#endif
)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct security_priv *psecuritypriv = &padapter->securitypriv;

#define SET_DEF_KEY_PARAM_FMT " key_index=%d"
#define SET_DEF_KEY_PARAM_ARG , key_index
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38)) || defined(COMPAT_KERNEL_RELEASE)
	#define SET_DEF_KEY_PARAM_FMT_2_6_38 ", unicast=%d, multicast=%d"
	#define SET_DEF_KEY_PARAM_ARG_2_6_38 , unicast, multicast
#else
	#define SET_DEF_KEY_PARAM_FMT_2_6_38 ""
	#define SET_DEF_KEY_PARAM_ARG_2_6_38
#endif

	RTW_INFO(FUNC_NDEV_FMT
		SET_DEF_KEY_PARAM_FMT
		SET_DEF_KEY_PARAM_FMT_2_6_38
		"\n", FUNC_NDEV_ARG(ndev)
		SET_DEF_KEY_PARAM_ARG
		SET_DEF_KEY_PARAM_ARG_2_6_38
	);

	if ((key_index < WEP_KEYS) && ((psecuritypriv->dot11PrivacyAlgrthm == _WEP40_) || (psecuritypriv->dot11PrivacyAlgrthm == _WEP104_))) { /* set wep default key */
		psecuritypriv->ndisencryptstatus = Ndis802_11Encryption1Enabled;

		psecuritypriv->dot11PrivacyKeyIndex = key_index;

		psecuritypriv->dot11PrivacyAlgrthm = _WEP40_;
		psecuritypriv->dot118021XGrpPrivacy = _WEP40_;
		if (psecuritypriv->dot11DefKeylen[key_index] == 13) {
			psecuritypriv->dot11PrivacyAlgrthm = _WEP104_;
			psecuritypriv->dot118021XGrpPrivacy = _WEP104_;
		}

		psecuritypriv->bWepDefaultKeyIdxSet = 1; /* set the flag to represent that wep default key has been set */

		/* an AP's group-addressed frames go out under the new TX key */
		rtw_wep_tx_key_refresh(padapter);
	}

	return 0;

}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 30))
int cfg80211_rtw_set_default_mgmt_key(struct wiphy *wiphy,
	struct net_device *ndev,
#if RTW_KEY_OPS_HAVE_LINK_ID
	int link_id,
#endif
	u8 key_index)
{
#define SET_DEF_KEY_PARAM_FMT " key_index=%d"
#define SET_DEF_KEY_PARAM_ARG , key_index

	RTW_INFO(FUNC_NDEV_FMT
		SET_DEF_KEY_PARAM_FMT
		"\n", FUNC_NDEV_ARG(ndev)
		SET_DEF_KEY_PARAM_ARG
	);

	return 0;
}
#endif

#if defined(CONFIG_GTK_OL) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 1, 0))
static int cfg80211_rtw_set_rekey_data(struct wiphy *wiphy,
	struct net_device *ndev,
	struct cfg80211_gtk_rekey_data *data)
{
	/*int i;*/
	struct sta_info *psta;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct mlme_priv   *pmlmepriv = &padapter->mlmepriv;
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct security_priv *psecuritypriv = &(padapter->securitypriv);

	psta = rtw_get_stainfo(pstapriv, get_bssid(pmlmepriv));
	if (psta == NULL) {
		RTW_INFO("%s, : Obtain Sta_info fail\n", __func__);
		return -1;
	}

	_rtw_memcpy(psta->kek, data->kek, NL80211_KEK_LEN);
	/*printk("\ncfg80211_rtw_set_rekey_data KEK:");
	for(i=0;i<NL80211_KEK_LEN; i++)
		printk(" %02x ", psta->kek[i]);*/
	_rtw_memcpy(psta->kck, data->kck, NL80211_KCK_LEN);
	/*printk("\ncfg80211_rtw_set_rekey_data KCK:");
	for(i=0;i<NL80211_KCK_LEN; i++)
		printk(" %02x ", psta->kck[i]);*/
	_rtw_memcpy(psta->replay_ctr, data->replay_ctr, NL80211_REPLAY_CTR_LEN);
	psecuritypriv->binstallKCK_KEK = _TRUE;
	/*printk("\nREPLAY_CTR: ");
	for(i=0;i<RTW_REPLAY_CTR_LEN; i++)
		printk(" %02x ", psta->replay_ctr[i]);*/

	return 0;
}
#endif /*CONFIG_GTK_OL*/

#ifdef CONFIG_RTW_MESH
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
static enum nl80211_mesh_power_mode rtw_mesh_ps_to_nl80211_mesh_power_mode(u8 ps)
{
	if (ps == RTW_MESH_PS_UNKNOWN)
		return NL80211_MESH_POWER_UNKNOWN;
	if (ps == RTW_MESH_PS_ACTIVE)
		return NL80211_MESH_POWER_ACTIVE;
	if (ps == RTW_MESH_PS_LSLEEP)
		return NL80211_MESH_POWER_LIGHT_SLEEP;
	if (ps == RTW_MESH_PS_DSLEEP)
		return NL80211_MESH_POWER_DEEP_SLEEP;

	rtw_warn_on(1);
	return NL80211_MESH_POWER_UNKNOWN;
}
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
enum nl80211_plink_state rtw_plink_state_to_nl80211_plink_state(u8 plink_state)
{
	if (plink_state == RTW_MESH_PLINK_UNKNOWN)
		return NUM_NL80211_PLINK_STATES;
	if (plink_state == RTW_MESH_PLINK_LISTEN)
		return NL80211_PLINK_LISTEN;
	if (plink_state == RTW_MESH_PLINK_OPN_SNT)
		return NL80211_PLINK_OPN_SNT;
	if (plink_state == RTW_MESH_PLINK_OPN_RCVD)
		return NL80211_PLINK_OPN_RCVD;
	if (plink_state == RTW_MESH_PLINK_CNF_RCVD)
		return NL80211_PLINK_CNF_RCVD;
	if (plink_state == RTW_MESH_PLINK_ESTAB)
		return NL80211_PLINK_ESTAB;
	if (plink_state == RTW_MESH_PLINK_HOLDING)
		return NL80211_PLINK_HOLDING;
	if (plink_state == RTW_MESH_PLINK_BLOCKED)
		return NL80211_PLINK_BLOCKED;

	rtw_warn_on(1);
	return NUM_NL80211_PLINK_STATES;
}

u8 nl80211_plink_state_to_rtw_plink_state(enum nl80211_plink_state plink_state)
{
	if (plink_state == NL80211_PLINK_LISTEN)
		return RTW_MESH_PLINK_LISTEN;
	if (plink_state == NL80211_PLINK_OPN_SNT)
		return RTW_MESH_PLINK_OPN_SNT;
	if (plink_state == NL80211_PLINK_OPN_RCVD)
		return RTW_MESH_PLINK_OPN_RCVD;
	if (plink_state == NL80211_PLINK_CNF_RCVD)
		return RTW_MESH_PLINK_CNF_RCVD;
	if (plink_state == NL80211_PLINK_ESTAB)
		return RTW_MESH_PLINK_ESTAB;
	if (plink_state == NL80211_PLINK_HOLDING)
		return RTW_MESH_PLINK_HOLDING;
	if (plink_state == NL80211_PLINK_BLOCKED)
		return RTW_MESH_PLINK_BLOCKED;

	rtw_warn_on(1);
	return RTW_MESH_PLINK_UNKNOWN;
}
#endif

static void rtw_cfg80211_fill_mesh_only_sta_info(struct mesh_plink_ent *plink, struct sta_info *sta, struct station_info *sinfo)
{
	sinfo->filled |= STATION_INFO_LLID;
	sinfo->llid = plink->llid;
	sinfo->filled |= STATION_INFO_PLID;
	sinfo->plid = plink->plid;
	sinfo->filled |= STATION_INFO_PLINK_STATE;
	sinfo->plink_state = rtw_plink_state_to_nl80211_plink_state(plink->plink_state);
	if (!sta && plink->scanned) {
		sinfo->filled |= STATION_INFO_SIGNAL;
		sinfo->signal = translate_percentage_to_dbm(plink->scanned->network.PhyInfo.SignalStrength);
		sinfo->filled |= STATION_INFO_INACTIVE_TIME;
		if (plink->plink_state == RTW_MESH_PLINK_UNKNOWN)
			sinfo->inactive_time = 0 - 1;
		else
			sinfo->inactive_time = rtw_get_passing_time_ms(plink->scanned->last_scanned);
	}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
	if (sta) {
		sinfo->filled |= STATION_INFO_LOCAL_PM;
		sinfo->local_pm = rtw_mesh_ps_to_nl80211_mesh_power_mode(sta->local_mps);
		sinfo->filled |= STATION_INFO_PEER_PM;
		sinfo->peer_pm = rtw_mesh_ps_to_nl80211_mesh_power_mode(sta->peer_mps);
		sinfo->filled |= STATION_INFO_NONPEER_PM;
		sinfo->nonpeer_pm = rtw_mesh_ps_to_nl80211_mesh_power_mode(sta->nonpeer_mps);
	}
#endif
}
#endif /* CONFIG_RTW_MESH */

/* a decoded rate as nl80211 reports it; false for one this kernel has no form for */
static bool rtw_cfg80211_rate_info(const struct rtw_tx_rate_info *r, struct rate_info *ri)
{
	_rtw_memset(ri, 0, sizeof(*ri));

	switch (r->kind) {
	case RTW_TXR_LEGACY:
		ri->legacy = r->legacy;
		break;
	case RTW_TXR_HT:
		ri->flags |= RATE_INFO_FLAGS_MCS;
		ri->mcs = r->mcs;
		break;
	case RTW_TXR_VHT:
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
		ri->flags |= RATE_INFO_FLAGS_VHT_MCS;
		ri->mcs = r->mcs;
		ri->nss = r->nss;
		break;
#else
		return false;
#endif
	default:
		return false;
	}

	if (r->sgi)
		ri->flags |= RATE_INFO_FLAGS_SHORT_GI;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 0, 0))
	switch (r->bw) {
	case RTW_TXR_BW_160:
		ri->bw = RATE_INFO_BW_160;
		break;
	case RTW_TXR_BW_80:
		ri->bw = RATE_INFO_BW_80;
		break;
	case RTW_TXR_BW_40:
		ri->bw = RATE_INFO_BW_40;
		break;
	default:
		ri->bw = RATE_INFO_BW_20;
		break;
	}
#else
	/* before 4.0 the width is a flag */
	switch (r->bw) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	case RTW_TXR_BW_160:
		ri->flags |= RATE_INFO_FLAGS_160_MHZ_WIDTH;
		break;
	case RTW_TXR_BW_80:
		ri->flags |= RATE_INFO_FLAGS_80_MHZ_WIDTH;
		break;
#endif
	case RTW_TXR_BW_40:
		ri->flags |= RATE_INFO_FLAGS_40_MHZ_WIDTH;
		break;
	default:
		break;
	}
#endif

	return true;
}

/*
 * The rate data frames to this station are sent at now, not the highest one
 * the link allows. Left out while it is not known: a number that never moves
 * hides what the rate adaptation does on a weak link.
 */
static void rtw_cfg80211_fill_tx_rate(_adapter *padapter, struct sta_info *psta,
	struct station_info *sinfo)
{
	struct rtw_tx_rate_info r;

	if (!rtw_get_current_tx_rate_info(padapter, psta, &r))
		return;
	if (rtw_cfg80211_rate_info(&r, &sinfo->txrate))
		sinfo->filled |= STATION_INFO_TX_BITRATE;
}

/*
 * The rate of the last unicast data frame from this station, at the width
 * its phy status gave, worked out here from the pair the receive path kept
 * as it came (rtw_rx_rate_raw()). The chip's receive status names no guard
 * interval: the rate is reported with the long one. Left out while no such
 * frame came, or the last one had no phy status or no rate this decodes.
 */
static void rtw_cfg80211_fill_rx_rate(struct sta_info *psta, struct station_info *sinfo)
{
	struct rtw_tx_rate_info r;

	if (!rtw_rx_rate_decode(READ_ONCE(psta->rx_rate_bw), &r))
		return;
	if (rtw_cfg80211_rate_info(&r, &sinfo->rxrate))
		sinfo->filled |= STATION_INFO_RX_BITRATE;
}

/*
 * The signal per RX chain of the last frame from this station that had
 * per-chain values; the chain mask says which entries are set.
 */
static void rtw_cfg80211_fill_chain_signal(struct sta_info *psta,
	struct station_info *sinfo)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	u8 mask = psta->rx_chain_mask;
	u8 i;

	BUILD_BUG_ON(RTW_CHAIN_SIGNAL_NUM > IEEE80211_MAX_CHAINS);

	if (!mask)
		return;

	for (i = 0; i < RTW_CHAIN_SIGNAL_NUM; i++)
		if (mask & BIT(i))
			sinfo->chain_signal[i] = psta->rx_chain_signal[i];
	sinfo->chains = mask;
	sinfo->filled |= STATION_INFO_CHAIN_SIGNAL;
#endif
}

/*
 * The peer's state as station flags (rtw_sta_flags.h says which, from what):
 * authorized is the 802.1X port the data path keeps, so `iw station dump`
 * shows whether this driver lets the peer's data through.
 */
static void rtw_cfg80211_fill_sta_flags(_adapter *padapter, struct sta_info *psta,
	bool sta_linked, struct station_info *sinfo)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 0, 0))
	struct rtw_sta_flags_in in;
	u32 state = psta->state;

	BUILD_BUG_ON(RTW_STA_FLAG_AUTHORIZED != NL80211_STA_FLAG_AUTHORIZED);
	BUILD_BUG_ON(RTW_STA_FLAG_SHORT_PREAMBLE != NL80211_STA_FLAG_SHORT_PREAMBLE);
	BUILD_BUG_ON(RTW_STA_FLAG_WME != NL80211_STA_FLAG_WME);
	BUILD_BUG_ON(RTW_STA_FLAG_MFP != NL80211_STA_FLAG_MFP);
	BUILD_BUG_ON(RTW_STA_FLAG_AUTHENTICATED != NL80211_STA_FLAG_AUTHENTICATED);
	BUILD_BUG_ON(RTW_STA_FLAG_ASSOCIATED != NL80211_STA_FLAG_ASSOCIATED);

	in.ap_role = MLME_IS_AP(padapter) ? true : false;
	in.sta_linked = sta_linked;
	in.authenticated = (state & (WIFI_FW_AUTH_SUCCESS | WIFI_FW_ASSOC_STATE | WIFI_FW_ASSOC_SUCCESS)) ? true : false;
	in.associated = (state & _FW_LINKED) ? true : false;
	in.port_blocked = READ_ONCE(psta->ieee8021x_blocked) ? true : false;
	in.wme = psta->qos_option ? true : false;
	in.mfp = (psta->flags & WLAN_STA_MFP) ? true : false;
	in.short_preamble = (psta->flags & WLAN_STA_SHORT_PREAMBLE) ? true : false;
	rtw_sta_flags(&in, &sinfo->sta_flags.mask, &sinfo->sta_flags.set);
	if (sinfo->sta_flags.mask)
		sinfo->filled |= STATION_INFO_STA_FLAGS;
#endif
}

/*
 * The AP's beacon parameters, for a station's link, as the link uses them.
 * Left out while the DTIM period (from the AP's beacons) or the beacon
 * interval is not known: nl80211 would report it as 0.
 */
static void rtw_cfg80211_fill_bss_param(_adapter *padapter, struct station_info *sinfo)
{
	struct mlme_ext_info *pmlmeinfo = &padapter->mlmeextpriv.mlmext_info;
	u8 dtim = rtw_get_bcn_dtim_period(padapter);
	u16 bcn_interval = pmlmeinfo->bcn_interval;

	if (!dtim || !bcn_interval)
		return;
	sinfo->bss_param.flags = 0;
	if (pmlmeinfo->ERP_enable && (pmlmeinfo->ERP_IE & RTW_ERP_INFO_USE_PROTECTION))
		sinfo->bss_param.flags |= BSS_PARAM_FLAGS_CTS_PROT;
	if (pmlmeinfo->preamble_mode == PREAMBLE_SHORT)
		sinfo->bss_param.flags |= BSS_PARAM_FLAGS_SHORT_PREAMBLE;
	if (pmlmeinfo->slotTime == SHORT_SLOT_TIME)
		sinfo->bss_param.flags |= BSS_PARAM_FLAGS_SHORT_SLOT_TIME;
	sinfo->bss_param.dtim_period = dtim;
	sinfo->bss_param.beacon_interval = bcn_interval;
	sinfo->filled |= STATION_INFO_BSS_PARAM;
}

/*
 * What get_station and dump_station report about one peer: both go through
 * here, so a field is never in one answer and missing from the other.
 * psta is NULL for a mesh peer link that has no station entry yet.
 */
static void rtw_cfg80211_fill_sta_info(_adapter *padapter, struct sta_info *psta,
	struct station_info *sinfo)
{
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct rtw_sta_tx_report rpt;
	u8 mac[ETH_ALEN];
	u8 valid;
	bool sta_linked = check_fwstate(pmlmepriv, WIFI_STATION_STATE)
		&& check_fwstate(pmlmepriv, _FW_LINKED);

	/* for infra./P2PClient mode: the only peer is the AP */
	if (sta_linked) {
		sinfo->filled |= STATION_INFO_SIGNAL;
		sinfo->signal = translate_percentage_to_dbm(padapter->recvpriv.signal_strength);
		rtw_cfg80211_fill_bss_param(padapter, sinfo);
	}

	if (!psta)
		return;

	/* a client none of whose frames was measured yet has no signal to report (-1 would read as -101 dBm) */
	if (!sta_linked && rtw_rssi_known(psta->cmn.rssi_stat.rssi)) {
		sinfo->filled |= STATION_INFO_SIGNAL;
		sinfo->signal = translate_percentage_to_dbm(psta->cmn.rssi_stat.rssi);
	}
	rtw_cfg80211_fill_sta_flags(padapter, psta, sta_linked, sinfo);
	rtw_cfg80211_fill_tx_rate(padapter, psta, sinfo);
	rtw_cfg80211_fill_rx_rate(psta, sinfo);
	rtw_cfg80211_fill_chain_signal(psta, sinfo);
	sinfo->filled |= STATION_INFO_INACTIVE_TIME;
	sinfo->inactive_time = rtw_get_passing_time_ms(psta->sta_stats.last_rx_time);
	/*
	 * Received: the MSDUs handed to the stack, as the interface counts
	 * its own, not the MPDUs that arrived (those include what the reorder
	 * window, the replay check and the 802.1X gate dropped afterwards).
	 */
	sinfo->filled |= STATION_INFO_RX_PACKETS;
	sinfo->rx_packets = sta_rx_delivered_pkts(psta);
	sinfo->filled |= STATION_INFO_TX_PACKETS;
	sinfo->tx_packets = psta->sta_stats.tx_pkts;
	/*
	 * Bytes received: the data frames as they arrived, 802.11 header
	 * included, before the reorder window, the replay check and the
	 * 802.1X gate (a duplicate the reorder window drops counts twice).
	 * Bytes sent: the frames written to the USB endpoint, whether the peer
	 * acknowledged them or not.
	 */
	sinfo->rx_bytes = sta_stats_read(&psta->sta_stats.rx_bytes);
	sinfo->filled |= STATION_INFO_RX_BYTES;
	sinfo->tx_bytes = sta_stats_read(&psta->sta_stats.tx_bytes);
	sinfo->filled |= STATION_INFO_TX_BYTES;
	/*
	 * Since the entry's statistics started: the entry's making, and for a
	 * client of an AP its association too, as the counts above.
	 */
	sinfo->connected_time = (u32)rtw_division64(get_jiffies_64() - sta_stats_read(&psta->sta_stats.connected_at), HZ);
	sinfo->filled |= STATION_INFO_CONNECTED_TIME;

	/*
	 * Frames the firmware retransmitted and gave up on, asked from it
	 * here (at most once a second, and without waiting for another
	 * request when it is not asked: see rtw_sta_tx_report()). Each is
	 * left out until the firmware has reported it once for this station.
	 */
	_rtw_memcpy(mac, psta->cmn.mac_addr, ETH_ALEN);
	valid = rtw_sta_tx_report(padapter, mac, false, &rpt);
	if (valid & RTW_TXRPT_GOT_RETRY) {
		sinfo->filled |= STATION_INFO_TX_RETRIES;
		sinfo->tx_retries = (u32)rpt.retry;
	}
	if (valid & RTW_TXRPT_GOT_COUNTS) {
		sinfo->filled |= STATION_INFO_TX_FAILED;
		sinfo->tx_failed = (u32)rpt.fail;
	}
}

static int cfg80211_rtw_get_station(struct wiphy *wiphy,
	struct net_device *ndev,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 16, 0))
	u8 *mac,
#else
	const u8 *mac,
#endif
	struct station_info *sinfo)
{
	int ret = 0;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct sta_info *psta = NULL;
	struct sta_priv *pstapriv = &padapter->stapriv;
#ifdef CONFIG_RTW_MESH
	struct mesh_plink_ent *plink = NULL;
#endif

	/* the monitor vif has no stations: the ones reached through its netdev are the interface's */
	if (rtw_cfg80211_ndev_is_mon_vif(ndev))
		return -ENOENT;

	sinfo->filled = 0;

	if (!mac) {
		RTW_INFO(FUNC_NDEV_FMT" mac==%p\n", FUNC_NDEV_ARG(ndev), mac);
		ret = -ENOENT;
		goto exit;
	}

	psta = rtw_get_stainfo(pstapriv, mac);
#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(padapter)) {
		if (psta)
			plink = psta->plink;
		if (!plink)
			plink = rtw_mesh_plink_get(padapter, mac);
	}
#endif /* CONFIG_RTW_MESH */

	if ((!MLME_IS_MESH(padapter) && !psta)
		#ifdef CONFIG_RTW_MESH
		|| (MLME_IS_MESH(padapter) && !plink)
		#endif
	) {
		RTW_INFO(FUNC_NDEV_FMT" no sta info for mac="MAC_FMT"\n"
			, FUNC_NDEV_ARG(ndev), MAC_ARG(mac));
		ret = -ENOENT;
		goto exit;
	}

#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO(FUNC_NDEV_FMT" mac="MAC_FMT"\n", FUNC_NDEV_ARG(ndev), MAC_ARG(mac));
#endif

	/* for infra./P2PClient mode */
	if (check_fwstate(pmlmepriv, WIFI_STATION_STATE)
		&& check_fwstate(pmlmepriv, _FW_LINKED)
	) {
		struct wlan_network  *cur_network = &(pmlmepriv->cur_network);

		if (_rtw_memcmp((u8 *)mac, cur_network->network.MacAddress, ETH_ALEN) == _FALSE) {
			RTW_INFO("%s, mismatch bssid="MAC_FMT"\n", __func__, MAC_ARG(cur_network->network.MacAddress));
			ret = -ENOENT;
			goto exit;
		}
	}

	rtw_cfg80211_fill_sta_info(padapter, psta, sinfo);

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(padapter))
		rtw_cfg80211_fill_mesh_only_sta_info(plink, psta, sinfo);
#endif

exit:
	return ret;
}

extern int netdev_open(struct net_device *pnetdev);

#if 0
enum nl80211_iftype {
	NL80211_IFTYPE_UNSPECIFIED,
	NL80211_IFTYPE_ADHOC, /* 1 */
	NL80211_IFTYPE_STATION, /* 2 */
	NL80211_IFTYPE_AP, /* 3 */
	NL80211_IFTYPE_AP_VLAN,
	NL80211_IFTYPE_WDS,
	NL80211_IFTYPE_MONITOR, /* 6 */
	NL80211_IFTYPE_MESH_POINT,
	NL80211_IFTYPE_P2P_CLIENT, /* 8 */
	NL80211_IFTYPE_P2P_GO, /* 9 */
	/* keep last */
	NUM_NL80211_IFTYPES,
	NL80211_IFTYPE_MAX = NUM_NL80211_IFTYPES - 1
};
#endif
/*
 * What a cfg80211 request makes of the fcsfail flag of an interface: the
 * adapter's (@who RTW_MON_FCSFAIL_IF) or the monitor vif's
 * (RTW_MON_FCSFAIL_VIF). @given: the request carries monitor flags, @mntr.
 * The rule is rtw_mon_fcsfail_next(). The requests run under RTNL, one at a
 * time; the receive path reads the result without a lock.
 */
static void rtw_cfg80211_mon_fcsfail(_adapter *padapter, u8 who, bool monitor, bool was_monitor,
				     bool given, u32 mntr)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;
	u8 cur = precvpriv->mon_fcsfail;
	u8 next = cur & ~who;

	if (rtw_mon_fcsfail_next(cur & who, monitor, was_monitor, given, mntr & MONITOR_FLAG_FCSFAIL))
		next |= who;
	WRITE_ONCE(precvpriv->mon_fcsfail, next);
}

/*
 * The vif's flag changed, the vif came or went, or the interface or the vif
 * went up or down: whether the MAC hands up frames with an FCS error follows
 * (RCR_ACRC32), in the command thread, which works it out from the flags
 * and the interfaces as they are when it runs. A request on the adapter's
 * own interface needs no call: it sets the interface's mode again, which
 * works the bit out. The request is a flag the thread collects
 * (rtw_cmd_request()), so it allocates nothing and cannot be lost; a burst
 * of them makes one update. When the thread runs it with the hardware not
 * up, the update does nothing, and bringing the hardware up sets the
 * receive filter with the bit worked out then. A frame that arrives unasked
 * meanwhile is dropped at the hand-over.
 *
 * The same events (not the flag) decide whether the receive filter is
 * opened for a vif beside a station, and the same request works that out
 * (rtw_hal_mon_sniff_update()).
 */
void rtw_cfg80211_mon_crc_err_sync(_adapter *padapter)
{
	rtw_cmd_request(padapter, RTW_CMD_REQ_MON_CRC_ERR);
}

/* Is the adapter's monitor vif up? An interface that is down takes no frames (rtw_os_mon_ifaces_up()). */
bool rtw_cfg80211_mon_vif_running(_adapter *padapter)
{
	struct net_device *mon;
	bool running;

	rcu_read_lock();
	mon = rcu_dereference(adapter_wdev_data(padapter)->pmon_ndev);
	running = mon && netif_running(mon);
	rcu_read_unlock();

	return running;
}

static int cfg80211_rtw_change_iface(struct wiphy *wiphy,
				     struct net_device *ndev,
				     enum nl80211_iftype type,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(4, 12, 0))
				     u32 *flags,
#endif
				     struct vif_params *params)
{
	enum nl80211_iftype old_type;
	NDIS_802_11_NETWORK_INFRASTRUCTURE networkType;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct wireless_dev *rtw_wdev = padapter->rtw_wdev;
	struct mlme_ext_priv	*pmlmeext = &(padapter->mlmeextpriv);
#ifdef CONFIG_P2P
	struct wifidirect_info *pwdinfo = &(padapter->wdinfo);
#endif
#ifdef CONFIG_MONITOR_MODE_XMIT
	struct mlme_priv	*pmlmepriv = &(padapter->mlmepriv);
#endif
	int ret = 0;
	u8 change = _FALSE;
	bool mntr_given = false;
	u32 mntr = 0;
	unsigned short old_arphrd;

	RTW_INFO(FUNC_NDEV_FMT" type=%d, hw_port:%d\n", FUNC_NDEV_ARG(ndev), type, padapter->hw_port);

	/*
	 * The monitor flags of the request. Since 4.12 they come in the
	 * parameters, with MONITOR_FLAG_CHANGED when the request carries any.
	 * Before that through a pointer that is NULL when it carries none: a
	 * branch the kernels this was built on (6.1, 6.12) do not compile.
	 */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 12, 0))
	if (params && (params->flags & MONITOR_FLAG_CHANGED)) {
		mntr_given = true;
		mntr = params->flags;
	}
#else
	if (flags) {
		mntr_given = true;
		mntr = *flags;
	}
#endif

	if (adapter_to_dvobj(padapter)->processing_dev_remove == _TRUE) {
		ret = -EPERM;
		goto exit;
	}

	/*
	 * A request on the monitor vif. The private data of its netdev is the
	 * adapter of the interface it was added to, so everything below would
	 * open and retype that interface instead. The vif is a monitor
	 * interface and nothing else; its flags are its own.
	 */
	if (ndev == rcu_access_pointer(adapter_wdev_data(padapter)->pmon_ndev)) {
		if (type != NL80211_IFTYPE_MONITOR) {
			ret = -EOPNOTSUPP;
		} else {
			rtw_cfg80211_mon_fcsfail(padapter, RTW_MON_FCSFAIL_VIF, true, true, mntr_given, mntr);
			rtw_cfg80211_mon_crc_err_sync(padapter);
		}
		goto exit;
	}

	RTW_INFO(FUNC_NDEV_FMT" call netdev_open\n", FUNC_NDEV_ARG(ndev));
	if (netdev_open(ndev) != 0) {
		RTW_INFO(FUNC_NDEV_FMT" call netdev_open fail\n", FUNC_NDEV_ARG(ndev));
		ret = -EPERM;
		goto exit;
	}


	if (_FAIL == rtw_pwr_wakeup(padapter)) {
		RTW_INFO(FUNC_NDEV_FMT" call rtw_pwr_wakeup fail\n", FUNC_NDEV_ARG(ndev));
		ret = -EPERM;
		goto exit;
	}

	old_type = rtw_wdev->iftype;
	RTW_INFO(FUNC_NDEV_FMT" old_iftype=%d, new_iftype=%d\n",
		FUNC_NDEV_ARG(ndev), old_type, type);

	/*
	 * What the request asks for. Nothing of the interface changes until
	 * the last refusal below is behind it: a request that is refused
	 * leaves the netdev's type, the power-save hold of monitor mode and
	 * the P2P role as they were.
	 */
	switch (type) {
	case NL80211_IFTYPE_ADHOC:
		networkType = Ndis802_11IBSS;
		break;

	case NL80211_IFTYPE_STATION:
		networkType = Ndis802_11Infrastructure;
		break;

	case NL80211_IFTYPE_AP:
		networkType = Ndis802_11APMode;
		break;

#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
	case NL80211_IFTYPE_P2P_CLIENT:
		networkType = Ndis802_11Infrastructure;
		break;

	case NL80211_IFTYPE_P2P_GO:
		networkType = Ndis802_11APMode;
		break;
#endif /* defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)) */

#ifdef CONFIG_RTW_MESH
	case NL80211_IFTYPE_MESH_POINT:
		networkType = Ndis802_11_mesh;
		break;
#endif

	case NL80211_IFTYPE_MONITOR:
		networkType = Ndis802_11Monitor;
		break;
	default:
		ret = -EOPNOTSUPP;
		goto exit;
	}

	/*
	 * An AP or a mesh point leaves its mode through the command thread
	 * (rtw_leave_ap_mode()). cfg80211 stops only an AP it knows as
	 * beaconing, and leaves no mesh first; and its stop may have timed
	 * out. Still one: no mode change beside the stop.
	 */
	if (!rtw_leave_ap_mode(padapter, networkType)) {
		ret = -EBUSY;
		goto exit;
	}

	if (old_type != type) {
		change = _TRUE;
		pmlmeext->action_public_rxseq = 0xffff;
		pmlmeext->action_public_dialog_token = 0xff;
	}

	/* IEEE 802.11 + radiotap header (803) for a monitor interface, Ethernet for every other */
	old_arphrd = ndev->type;
	ndev->type = type == NL80211_IFTYPE_MONITOR ? ARPHRD_IEEE80211_RADIOTAP : ARPHRD_ETHER;

	/*
	 * Disable Power Save in moniter mode,
	 * and enable it after leaving moniter mode.
	 */
	if (type == NL80211_IFTYPE_MONITOR) {
		rtw_ps_deny(padapter, PS_DENY_MONITOR_MODE);
		LeaveAllPowerSaveMode(padapter);
	} else if (old_type == NL80211_IFTYPE_MONITOR) {
		/* driver in moniter mode in last time */
		rtw_ps_deny_cancel(padapter, PS_DENY_MONITOR_MODE);
	}

#ifdef CONFIG_P2P
	if (change && pwdinfo->driver_interface == DRIVER_CFG80211) {
		switch (type) {
		#if !RTW_P2P_GROUP_INTERFACE
		case NL80211_IFTYPE_STATION:
			if (rtw_p2p_chk_role(pwdinfo, P2P_ROLE_CLIENT)
				|| rtw_p2p_chk_role(pwdinfo, P2P_ROLE_GO)
			) {
				/* it means remove GC/GO and change mode from GC/GO to station(P2P DEVICE) */
				rtw_p2p_set_role(pwdinfo, P2P_ROLE_DEVICE);
			}
			break;

		case NL80211_IFTYPE_AP:
			if (!rtw_p2p_chk_state(pwdinfo, P2P_STATE_NONE)) {
				/* it means P2P Group created, we will be GO and change mode from  P2P DEVICE to AP(GO) */
				rtw_p2p_set_role(pwdinfo, P2P_ROLE_GO);
			}
			break;
		#endif

		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
		case NL80211_IFTYPE_P2P_CLIENT:
			rtw_p2p_enable(padapter, P2P_ROLE_CLIENT);
			break;

		case NL80211_IFTYPE_P2P_GO:
			rtw_p2p_enable(padapter, P2P_ROLE_GO);
			break;
		#endif

		default:
			break;
		}
	}
#endif /* CONFIG_P2P */

	rtw_wdev->iftype = type;

	if (rtw_set_802_11_infrastructure_mode(padapter, networkType, 0) == _FALSE) {
		/*
		 * Not reached after the stop above (the mode call refuses
		 * only an AP or mesh still up, and a mode this switch does
		 * not ask for): the netdev's type and the power-save hold go
		 * back all the same. The P2P role does not: it has no way
		 * back from here.
		 */
		rtw_wdev->iftype = old_type;
		ndev->type = old_arphrd;
		if (type == NL80211_IFTYPE_MONITOR && old_type != NL80211_IFTYPE_MONITOR)
			rtw_ps_deny_cancel(padapter, PS_DENY_MONITOR_MODE);
		else if (type != NL80211_IFTYPE_MONITOR && old_type == NL80211_IFTYPE_MONITOR)
			rtw_ps_deny(padapter, PS_DENY_MONITOR_MODE);
		ret = -EPERM;
		goto exit;
	}

	/* before the receive filters of the new mode are set */
	rtw_cfg80211_mon_fcsfail(padapter, RTW_MON_FCSFAIL_IF, type == NL80211_IFTYPE_MONITOR,
				 old_type == NL80211_IFTYPE_MONITOR, mntr_given, mntr);

	rtw_setopmode_cmd(padapter, networkType, RTW_CMDF_WAIT_ACK);
#ifdef CONFIG_MONITOR_MODE_XMIT
	if (check_fwstate(pmlmepriv, WIFI_MONITOR_STATE) == _TRUE)
		rtw_indicate_connect(padapter);
#endif
exit:

	RTW_INFO(FUNC_NDEV_FMT" ret:%d\n", FUNC_NDEV_ARG(ndev), ret);
	return ret;
}

/*
 * Every change of scan_request goes through here, under scan_req_lock: the
 * generation tells the deferred completion whether the request it saw is
 * still the same one, which comparing addresses cannot (a newer request can
 * land at a freed one's address).
 */
static inline void rtw_cfg80211_set_scan_req(struct rtw_wdev_priv *pwdev_priv,
					     struct cfg80211_scan_request *req)
{
	pwdev_priv->scan_request = req;
	pwdev_priv->scan_req_gen++;
}

void rtw_cfg80211_indicate_scan_done(_adapter *adapter, bool aborted)
{
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(adapter);
	_irqL	irqL;

#if (KERNEL_VERSION(4, 7, 0) <= LINUX_VERSION_CODE)
	struct cfg80211_scan_info info;

	memset(&info, 0, sizeof(info));
	info.aborted = aborted;
#endif

	_enter_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
	if (pwdev_priv->scan_request != NULL) {
		#ifdef CONFIG_DEBUG_CFG80211
		RTW_INFO("%s with scan req\n", __FUNCTION__);
		#endif

		/* avoid WARN_ON(request != wiphy_to_dev(request->wiphy)->scan_req); */
		if (pwdev_priv->scan_request->wiphy != pwdev_priv->rtw_wdev->wiphy)
			RTW_INFO("error wiphy compare\n");
		else
#if (KERNEL_VERSION(4, 7, 0) <= LINUX_VERSION_CODE)
			cfg80211_scan_done(pwdev_priv->scan_request, &info);
#else
			cfg80211_scan_done(pwdev_priv->scan_request, aborted);
#endif

		rtw_cfg80211_set_scan_req(pwdev_priv, NULL);
	} else {
		#ifdef CONFIG_DEBUG_CFG80211
		RTW_INFO("%s without scan req\n", __FUNCTION__);
		#endif
	}
	/* a deferred completion pending for that request is void now */
	pwdev_priv->deferred_scan_req = NULL;
	_exit_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
}

/*
 * Called on every netdev close path before the interface goes down. Returns
 * with no scan request pending: cfg80211 frees one the driver has not reported
 * once the interface is down, so whatever the wait left behind (a deferred
 * cached-result completion, a survey past the timeout, or RTW_CANNOT_RUN
 * cutting the wait short) is completed as aborted here.
 */
u32 rtw_cfg80211_wait_scan_req_empty(_adapter *adapter, u32 timeout_ms)
{
	struct rtw_wdev_priv *wdev_priv = adapter_wdev_data(adapter);
	u8 empty = _FALSE;
	systime start;
	u32 pass_ms;

	start = rtw_get_current_time();

	while (rtw_get_passing_time_ms(start) <= timeout_ms) {

		if (RTW_CANNOT_RUN(adapter))
			break;

		if (!wdev_priv->scan_request) {
			empty = _TRUE;
			break;
		}

		rtw_msleep_os(10);
	}

	pass_ms = rtw_get_passing_time_ms(start);

	if (empty == _FALSE && pass_ms > timeout_ms)
		RTW_PRINT(FUNC_ADPT_FMT" pass_ms:%u, timeout\n"
			, FUNC_ADPT_ARG(adapter), pass_ms);

	cancel_delayed_work_sync(&wdev_priv->scan_done_work);
	rtw_cfg80211_indicate_scan_done(adapter, _TRUE);

	return pass_ms;
}

void rtw_cfg80211_unlink_bss(_adapter *padapter, struct wlan_network *pnetwork)
{
	struct wireless_dev *pwdev = padapter->rtw_wdev;
	struct wiphy *wiphy = pwdev->wiphy;
	struct cfg80211_bss *bss = NULL;
	WLAN_BSSID_EX select_network = pnetwork->network;

	bss = cfg80211_get_bss(wiphy, NULL/*notify_channel*/,
		select_network.MacAddress, select_network.Ssid.Ssid,
		select_network.Ssid.SsidLength,
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 1, 0)
		select_network.InfrastructureMode == Ndis802_11Infrastructure?IEEE80211_BSS_TYPE_ESS:IEEE80211_BSS_TYPE_IBSS,
		IEEE80211_PRIVACY(select_network.Privacy));
#else
		select_network.InfrastructureMode == Ndis802_11Infrastructure?WLAN_CAPABILITY_ESS:WLAN_CAPABILITY_IBSS,
		select_network.InfrastructureMode == Ndis802_11Infrastructure?WLAN_CAPABILITY_ESS:WLAN_CAPABILITY_IBSS);
#endif

	if (bss) {
		cfg80211_unlink_bss(wiphy, bss);
		RTW_INFO("%s(): cfg80211_unlink %.*s!!\n", __func__, (int)select_network.Ssid.SsidLength, select_network.Ssid.Ssid);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0)
		cfg80211_put_bss(padapter->rtw_wdev->wiphy, bss);
#else
		cfg80211_put_bss(bss);
#endif
	}
	return;
}

/* if target wps scan ongoing, target_ssid is filled */
int rtw_cfg80211_is_target_wps_scan(struct cfg80211_scan_request *scan_req, struct cfg80211_ssid *target_ssid)
{
	int ret = 0;

	if (scan_req->n_ssids != 1
		|| scan_req->ssids[0].ssid_len == 0
		|| scan_req->n_channels != 1
	)
		goto exit;

	/* under target WPS scan */
	_rtw_memcpy(target_ssid, scan_req->ssids, sizeof(struct cfg80211_ssid));
	ret = 1;

exit:
	return ret;
}

static void _rtw_cfg80211_surveydone_event_callback(_adapter *padapter, struct cfg80211_scan_request *scan_req)
{
	struct rf_ctl_t *rfctl = adapter_to_rfctl(padapter);
	_irqL	irqL;
	_list					*plist, *phead;
	struct	mlme_priv	*pmlmepriv = &(padapter->mlmepriv);
	_queue				*queue	= &(pmlmepriv->scanned_queue);
	struct	wlan_network	*pnetwork = NULL;
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
	struct cfg80211_ssid target_ssid;
	u8 target_wps_scan = 0;
	u8 ch;
	systime now;
	int report;

#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO("%s\n", __func__);
#endif

	if (scan_req)
		target_wps_scan = rtw_cfg80211_is_target_wps_scan(scan_req, &target_ssid);
	else {
		_enter_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
		if (pwdev_priv->scan_request != NULL)
			target_wps_scan = rtw_cfg80211_is_target_wps_scan(pwdev_priv->scan_request, &target_ssid);
		_exit_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
	}

	_enter_critical_bh(&(pmlmepriv->scanned_queue.lock), &irqL);

	/*
	 * The list keeps an entry for up to SCANQUEUE_LIFETIME. Reported here
	 * are the entries heard since the last report (rtw_bss_heard.h), and
	 * the BSS this adapter is part of, which is heard now. An entry this
	 * scan did not hear stays in cfg80211 as it was last reported, with
	 * its age, until cfg80211 expires it.
	 */
	now = rtw_get_current_time();

	phead = get_list_head(queue);
	plist = get_next(phead);

	while (1) {
		if (rtw_end_of_queue_search(phead, plist) == _TRUE)
			break;

		pnetwork = LIST_CONTAINOR(plist, struct wlan_network, list);
		ch = pnetwork->network.Configuration.DSConfig;

		/* report network only if the current channel set contains the channel to which this network belongs */
		if (rtw_rfctl_chset_has_ch(rfctl, ch)
			&& rtw_mlme_band_check(padapter, ch) == _TRUE
			&& _TRUE == rtw_validate_ssid(&(pnetwork->network.Ssid))
			&& (!IS_DFS_SLAVE_WITH_RD(rfctl)
				|| rtw_odm_dfs_domain_unknown(rfctl_to_dvobj(rfctl))
				|| !rtw_chset_is_ch_non_ocp(rfctl->channel_set, ch))
		) {
			report = (check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE &&
				  is_same_network(&pmlmepriv->cur_network.network, &pnetwork->network, 0)) ||
				 rtw_bss_heard_since(pmlmepriv->scan_reported, pnetwork->last_scanned,
						     pmlmepriv->scan_reported_time);
			/* an entry whose selected registrar this scan cleared: cfg80211 must not keep the copy that has it set */
			if (target_wps_scan &&
			    rtw_cfg80211_clear_wps_sr_of_non_target_bss(padapter, pnetwork, &target_ssid))
				report = 1;
			if (report)
				rtw_cfg80211_inform_bss(padapter, pnetwork);
		}
#if 0
		/* check ralink testbed RSN IE length */
		{
			if (_rtw_memcmp(pnetwork->network.Ssid.Ssid, "Ralink_11n_AP", 13)) {
				uint ie_len = 0;
				u8 *p = NULL;
				p = rtw_get_ie(pnetwork->network.IEs + _BEACON_IE_OFFSET_, _RSN_IE_2_, &ie_len, (pnetwork->network.IELength - _BEACON_IE_OFFSET_));
				RTW_INFO("ie_len=%d\n", ie_len);
			}
		}
#endif
		plist = get_next(plist);

	}

	pmlmepriv->scan_reported_time = now;
	pmlmepriv->scan_reported = 1;

	_exit_critical_bh(&(pmlmepriv->scanned_queue.lock), &irqL);
}

inline void rtw_cfg80211_surveydone_event_callback(_adapter *padapter)
{
	_rtw_cfg80211_surveydone_event_callback(padapter, NULL);
}

/*
 * Completes a scan request that cfg80211_rtw_scan() answered without
 * scanning. Calling cfg80211_scan_done() inside the scan op let the results
 * event reach userspace before the netlink ACK of the trigger: iw consumes
 * events while it waits for that ACK, dropped the results event and then
 * waited forever.
 */
#define RTW_DEFERRED_SCAN_DONE_MS 50

static void rtw_cfg80211_deferred_scan_done(struct work_struct *work)
{
	struct rtw_wdev_priv *pwdev_priv = container_of(to_delayed_work(work), struct rtw_wdev_priv, scan_done_work);
	_adapter *padapter = pwdev_priv->padapter;
	struct cfg80211_scan_request *req;
	u32 gen;
	bool aborted;
	_irqL irqL;
#if (KERNEL_VERSION(4, 7, 0) <= LINUX_VERSION_CODE)
	struct cfg80211_scan_info info;

	memset(&info, 0, sizeof(info));
#endif

	_enter_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
	req = pwdev_priv->deferred_scan_req;
	pwdev_priv->deferred_scan_req = NULL;
	gen = pwdev_priv->scan_req_gen;
	/* a request refused inside a scan hold-off visited no channel: not a complete scan */
	aborted = pwdev_priv->deferred_scan_aborted;
	/* netdev close or unregister may already have completed it as aborted */
	if (!req || pwdev_priv->scan_request != req) {
		_exit_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
		return;
	}
	_exit_critical_bh(&pwdev_priv->scan_req_lock, &irqL);

	/*
	 * Not req: once the lock is dropped, close or unregister may complete
	 * and free it. NULL makes the callback read scan_request under the lock.
	 */
	_rtw_cfg80211_surveydone_event_callback(padapter, NULL);

	/*
	 * Completed by another path meanwhile, and possibly replaced by a newer
	 * request at the same address: the generation moved, leave it alone.
	 */
	_enter_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
	if (pwdev_priv->scan_req_gen == gen) {
#if (KERNEL_VERSION(4, 7, 0) <= LINUX_VERSION_CODE)
		info.aborted = aborted;
		cfg80211_scan_done(req, &info);
#else
		cfg80211_scan_done(req, aborted);
#endif
		rtw_cfg80211_set_scan_req(pwdev_priv, NULL);
	}
	_exit_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
}

static int rtw_cfg80211_set_probe_req_wpsp2pie(_adapter *padapter, char *buf, int len)
{
	int ret = 0;
	uint wps_ielen = 0;
	u8 *wps_ie;
	u32	p2p_ielen = 0;
	u8 *p2p_ie;
	u32	wfd_ielen = 0;
	u8 *wfd_ie;
	struct mlme_priv *pmlmepriv = &(padapter->mlmepriv);

#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO("%s, ielen=%d\n", __func__, len);
#endif

	if (len > 0) {
		wps_ie = rtw_get_wps_ie(buf, len, NULL, &wps_ielen);
		if (wps_ie) {
			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("probe_req_wps_ielen=%d\n", wps_ielen);
			#endif

			if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_WPS_PROBE_REQ, wps_ie, wps_ielen) != _SUCCESS) {
				RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
				return -EINVAL;
			}
		}

		/* buf += wps_ielen; */
		/* len -= wps_ielen; */

		#ifdef CONFIG_P2P
		p2p_ie = rtw_get_p2p_ie(buf, len, NULL, &p2p_ielen);
		if (p2p_ie) {
			struct wifidirect_info *wdinfo = &padapter->wdinfo;
			u32 attr_contentlen = 0;
			u8 listen_ch_attr[5];

			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("probe_req_p2p_ielen=%d\n", p2p_ielen);
			#endif

			if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_P2P_PROBE_REQ, p2p_ie, p2p_ielen) != _SUCCESS) {
				RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
				return -EINVAL;
			}

			/*
			 * The driver later tunes to the listen channel by itself: one
			 * the channel set in force does not have is not stored, and the
			 * earlier one stays (as remain-on-channel tests its channel).
			 */
			if (rtw_get_p2p_attr_content(p2p_ie, p2p_ielen, P2P_ATTR_LISTEN_CH, (u8 *)listen_ch_attr, (uint *) &attr_contentlen)
				&& attr_contentlen == 5) {
				if (wdinfo->listen_channel != listen_ch_attr[4]
				    && rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), listen_ch_attr[4])) {
					RTW_INFO(FUNC_ADPT_FMT" listen channel - country:%c%c%c, class:%u, ch:%u\n",
						FUNC_ADPT_ARG(padapter), listen_ch_attr[0], listen_ch_attr[1], listen_ch_attr[2],
						listen_ch_attr[3], listen_ch_attr[4]);
					wdinfo->listen_channel = listen_ch_attr[4];
				}
			}
		}
		#endif /* CONFIG_P2P */

		#ifdef CONFIG_WFD
		wfd_ie = rtw_get_wfd_ie(buf, len, NULL, &wfd_ielen);
		if (wfd_ie) {
			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("probe_req_wfd_ielen=%d\n", wfd_ielen);
			#endif

			if (rtw_mlme_update_wfd_ie_data(pmlmepriv, MLME_PROBE_REQ_IE, wfd_ie, wfd_ielen) != _SUCCESS)
				return -EINVAL;
		}
		#endif /* CONFIG_WFD */
	}

	return ret;

}

#ifdef CONFIG_CONCURRENT_MODE
u8 rtw_cfg80211_scan_via_buddy(_adapter *padapter, struct cfg80211_scan_request *request)
{
	int i;
	u8 ret = _FALSE;
	_adapter *iface = NULL;
	_irqL	irqL;
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;

	for (i = 0; i < dvobj->iface_nums; i++) {
		struct mlme_priv *buddy_mlmepriv;
		struct rtw_wdev_priv *buddy_wdev_priv;
		struct rtw_wdev_priv *first, *second;

		iface = dvobj->padapters[i];
		if (iface == NULL)
			continue;

		if (iface == padapter)
			continue;

		if (rtw_is_adapter_up(iface) == _FALSE)
			continue;

		buddy_mlmepriv = &iface->mlmepriv;
		if (!check_fwstate(buddy_mlmepriv, _FW_UNDER_SURVEY))
			continue;

		buddy_wdev_priv = adapter_wdev_data(iface);
		/*
		 * Both interfaces' scan_req_lock: this one's request is set only
		 * while the buddy's is still there, or the buddy's completion
		 * (rtw_cfg80211_indicate_scan_done_for_buddy()) would miss it.
		 * The buddy can be in here for this interface at the same time,
		 * so the two are taken in the order of the interfaces' ids,
		 * whoever asks; the second is one more of the same class.
		 */
		if (padapter->iface_id < iface->iface_id) {
			first = pwdev_priv;
			second = buddy_wdev_priv;
		} else {
			first = buddy_wdev_priv;
			second = pwdev_priv;
		}
		spin_lock_bh(&first->scan_req_lock);
		spin_lock_nested(&second->scan_req_lock, SINGLE_DEPTH_NESTING);
		if (buddy_wdev_priv->scan_request) {
			pmlmepriv->scanning_via_buddy_intf = _TRUE;
			_enter_critical_bh(&pmlmepriv->lock, &irqL);
			set_fwstate(pmlmepriv, _FW_UNDER_SURVEY);
			_exit_critical_bh(&pmlmepriv->lock, &irqL);
			rtw_cfg80211_set_scan_req(pwdev_priv, request);
			ret = _TRUE;
		}
		spin_unlock(&second->scan_req_lock);
		spin_unlock_bh(&first->scan_req_lock);

		if (ret == _TRUE)
			goto exit;
	}

exit:
	return ret;
}

void rtw_cfg80211_indicate_scan_done_for_buddy(_adapter *padapter, bool bscan_aborted)
{
	int i;
	_adapter *iface = NULL;
	_irqL	irqL;
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);
	struct mlme_priv *mlmepriv;
	struct rtw_wdev_priv *wdev_priv;
	bool indicate_buddy_scan;

	for (i = 0; i < dvobj->iface_nums; i++) {
		iface = dvobj->padapters[i];
		if ((iface) && rtw_is_adapter_up(iface)) {

			if (iface == padapter)
				continue;

			mlmepriv = &(iface->mlmepriv);
			wdev_priv = adapter_wdev_data(iface);

			indicate_buddy_scan = _FALSE;
			_enter_critical_bh(&wdev_priv->scan_req_lock, &irqL);
			if (mlmepriv->scanning_via_buddy_intf == _TRUE) {
				mlmepriv->scanning_via_buddy_intf = _FALSE;
				clr_fwstate(mlmepriv, _FW_UNDER_SURVEY);
				if (wdev_priv->scan_request)
					indicate_buddy_scan = _TRUE;
			}
			_exit_critical_bh(&wdev_priv->scan_req_lock, &irqL);

			if (indicate_buddy_scan == _TRUE) {
				rtw_cfg80211_surveydone_event_callback(iface);
				rtw_indicate_scan_done(iface, bscan_aborted);
			}

		}
	}
}
#endif /* CONFIG_CONCURRENT_MODE */

static int cfg80211_rtw_scan(struct wiphy *wiphy
	#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 6, 0))
	, struct net_device *ndev
	#endif
	, struct cfg80211_scan_request *request)
{
	int i;
	u8 _status = _FALSE;
	int ret = 0;
	struct sitesurvey_parm parm;
	_irqL	irqL;
	u8 survey_times = 3;
	u8 survey_times_for_one_ch = 6;
	u16 dwell_ms = 0;
	struct cfg80211_ssid *ssids = request->ssids;
	int social_channel = 0, j = 0;
	bool need_indicate_scan_done = _FALSE;
	bool scan_refused = _FALSE; /* refused inside a scan hold-off, not answered from the last scan */
	bool ps_denied = _FALSE;
	u8 ssc_chk;
	_adapter *padapter;
	struct wireless_dev *wdev;
	struct rtw_wdev_priv *pwdev_priv;
	struct mlme_priv *pmlmepriv = NULL;
#ifdef CONFIG_P2P
	struct wifidirect_info *pwdinfo;
#endif /* CONFIG_P2P */

#if RTW_SCAN_REQUEST_HAS_DURATION
	/*
	 * The dwell per channel the request names (TUs; 0: none), in the
	 * survey's ms. One the survey cannot hold is refused before anything
	 * is done; duration_mandatory needs nothing more, the dwell is kept.
	 * A request that names one and gets no survey of its own (a busy
	 * exit below, or a buddy interface's survey it would have shared) is
	 * reported aborted. A build whose survey has a fixed time per channel
	 * (CONFIG_ATMEL_RC_PATCH) takes no dwell and advertises none.
	 */
#ifndef CONFIG_ATMEL_RC_PATCH
	if (rtw_scan_dwell_ms(request->duration, &dwell_ms) < 0)
		return -EINVAL;
#endif
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	wdev = request->wdev;
	#if defined(RTW_DEDICATED_P2P_DEVICE)
	if (wdev == wiphy_to_pd_wdev(wiphy))
		padapter = wiphy_to_adapter(wiphy);
	else
	#endif
	if (wdev_to_ndev(wdev)) {
		padapter = (_adapter *)rtw_netdev_priv(wdev_to_ndev(wdev));
		/*
		 * A monitor vif shares the primary adapter, so its request would be
		 * kept in the primary's scan state, and nothing on the vif's close
		 * or delete completes it before cfg80211 frees it. It has no reason
		 * to scan: refuse.
		 */
		if (wdev != padapter->rtw_wdev) {
			ret = -EOPNOTSUPP;
			goto exit;
		}
	} else {
		ret = -EINVAL;
		goto exit;
	}
#else
	if (ndev == NULL) {
		ret = -EINVAL;
		goto exit;
	}
	padapter = (_adapter *)rtw_netdev_priv(ndev);
	wdev = ndev_to_wdev(ndev);
#endif

	pwdev_priv = adapter_wdev_data(padapter);
	pmlmepriv = &padapter->mlmepriv;
#ifdef CONFIG_P2P
	pwdinfo = &(padapter->wdinfo);
#endif /* CONFIG_P2P */

	RTW_INFO(FUNC_ADPT_FMT"%s\n", FUNC_ADPT_ARG(padapter)
		, wdev == wiphy_to_pd_wdev(wiphy) ? " PD" : "");

#if 1
	ssc_chk = rtw_sitesurvey_condition_check(padapter, _TRUE);

	if (ssc_chk == SS_DENY_MP_MODE)
		goto bypass_p2p_chk;
#ifdef DBG_LA_MODE
	if (ssc_chk == SS_DENY_LA_MODE)
		goto bypass_p2p_chk;
#endif
#ifdef CONFIG_P2P
	if (pwdinfo->driver_interface == DRIVER_CFG80211) {
		if (request->n_ssids && ssids
			&& _rtw_memcmp(ssids[0].ssid, "DIRECT-", 7)
			&& rtw_get_p2p_ie((u8 *)request->ie, request->ie_len, NULL, NULL)
		) {
			/* a P2P function the enable did not set up is not put in the listen state */
			int listen = 1;

			if (rtw_p2p_chk_state(pwdinfo, P2P_STATE_NONE))
				listen = rtw_p2p_enable(padapter, P2P_ROLE_DEVICE) == _SUCCESS;
			else {
				rtw_p2p_set_pre_state(pwdinfo, rtw_p2p_state(pwdinfo));
				#ifdef CONFIG_DEBUG_CFG80211
				RTW_INFO("%s, role=%d, p2p_state=%d\n", __func__, rtw_p2p_role(pwdinfo), rtw_p2p_state(pwdinfo));
				#endif
			}
			if (listen)
				rtw_p2p_set_state(pwdinfo, P2P_STATE_LISTEN);

			if (request->n_channels == 3 &&
				request->channels[0]->hw_value == 1 &&
				request->channels[1]->hw_value == 6 &&
				request->channels[2]->hw_value == 11
			)
				social_channel = 1;
		}
	}
#endif /*CONFIG_P2P*/

	if (request->ie && request->ie_len > 0)
		rtw_cfg80211_set_probe_req_wpsp2pie(padapter, (u8 *)request->ie, request->ie_len);

bypass_p2p_chk:

	switch (ssc_chk) {
		case SS_ALLOW :
			break;

		case SS_DENY_MP_MODE:
			ret = -EPERM;
			goto exit;
		#ifdef DBG_LA_MODE
		case SS_DENY_LA_MODE:
			ret = -EPERM;
			goto exit;
		#endif
		#ifdef CONFIG_RTW_REPEATER_SON
		case SS_DENY_RSON_SCANING :
		#endif
		case SS_DENY_BLOCK_SCAN :
		case SS_DENY_SELF_AP_UNDER_WPS :
		case SS_DENY_SELF_AP_UNDER_LINKING :
		case SS_DENY_SELF_AP_UNDER_SURVEY :
		case SS_DENY_SELF_STA_UNDER_SURVEY :
		#ifdef CONFIG_CONCURRENT_MODE
		case SS_DENY_BUDDY_UNDER_LINK_WPS :
		#endif
		case SS_DENY_BUSY_TRAFFIC :
			need_indicate_scan_done = _TRUE;
			goto check_need_indicate_scan_done;

		case SS_DENY_BY_DRV :
			/* inside a scan hold-off, no channel visited: reported as aborted, not as a complete scan */
			scan_refused = _TRUE;
			#if CONFIG_NOTIFY_SCAN_ABORT_WITH_BUSY
			ret = -EBUSY;
			goto exit;
			#else
			need_indicate_scan_done = _TRUE;
			goto check_need_indicate_scan_done;
			#endif
			break;

		case SS_DENY_SELF_STA_UNDER_LINKING :
			ret = -EBUSY;
			goto check_need_indicate_scan_done;

		#ifdef CONFIG_CONCURRENT_MODE
		case SS_DENY_BUDDY_UNDER_SURVEY :
			{
				bool scan_via_buddy = dwell_ms ? _FALSE : rtw_cfg80211_scan_via_buddy(padapter, request);

				if (scan_via_buddy == _FALSE)
					need_indicate_scan_done = _TRUE;

				goto check_need_indicate_scan_done;
			}
		#endif

		default :
			RTW_ERR("site survey check code (%d) unknown\n", ssc_chk);
			need_indicate_scan_done = _TRUE;
			goto check_need_indicate_scan_done;
	}

	rtw_ps_deny(padapter, PS_DENY_SCAN);
	ps_denied = _TRUE;
	if (_FAIL == rtw_pwr_wakeup(padapter)) {
		need_indicate_scan_done = _TRUE;
		goto check_need_indicate_scan_done;
	}

#else


#ifdef CONFIG_MP_INCLUDED
	if (rtw_mp_mode_check(padapter)) {
		RTW_INFO("MP mode block Scan request\n");
		ret = -EPERM;
		goto exit;
	}
#endif

#ifdef CONFIG_P2P
	if (pwdinfo->driver_interface == DRIVER_CFG80211) {
		if (request->n_ssids && ssids
			&& _rtw_memcmp(ssids[0].ssid, "DIRECT-", 7)
			&& rtw_get_p2p_ie((u8 *)request->ie, request->ie_len, NULL, NULL)
		) {
			if (rtw_p2p_chk_state(pwdinfo, P2P_STATE_NONE))
				rtw_p2p_enable(padapter, P2P_ROLE_DEVICE);
			else {
				rtw_p2p_set_pre_state(pwdinfo, rtw_p2p_state(pwdinfo));
				#ifdef CONFIG_DEBUG_CFG80211
				RTW_INFO("%s, role=%d, p2p_state=%d\n", __func__, rtw_p2p_role(pwdinfo), rtw_p2p_state(pwdinfo));
				#endif
			}
			rtw_p2p_set_state(pwdinfo, P2P_STATE_LISTEN);

			if (request->n_channels == 3 &&
				request->channels[0]->hw_value == 1 &&
				request->channels[1]->hw_value == 6 &&
				request->channels[2]->hw_value == 11
			)
				social_channel = 1;
		}
	}
#endif /*CONFIG_P2P*/

	if (request->ie && request->ie_len > 0)
		rtw_cfg80211_set_probe_req_wpsp2pie(padapter, (u8 *)request->ie, request->ie_len);

#ifdef CONFIG_RTW_REPEATER_SON
	if (padapter->rtw_rson_scanstage == RSON_SCAN_PROCESS) {
		RTW_INFO(FUNC_ADPT_FMT" blocking scan for under rson scanning process\n", FUNC_ADPT_ARG(padapter));
		need_indicate_scan_done = _TRUE;
		goto check_need_indicate_scan_done;
	}
#endif

	if (adapter_wdev_data(padapter)->block_scan == _TRUE) {
		RTW_INFO(FUNC_ADPT_FMT" wdev_priv.block_scan is set\n", FUNC_ADPT_ARG(padapter));
		need_indicate_scan_done = _TRUE;
		goto check_need_indicate_scan_done;
	}

	rtw_ps_deny(padapter, PS_DENY_SCAN);
	ps_denied = _TRUE;
	if (_FAIL == rtw_pwr_wakeup(padapter)) {
		need_indicate_scan_done = _TRUE;
		goto check_need_indicate_scan_done;
	}

	if (rtw_is_scan_deny(padapter)) {
		RTW_INFO(FUNC_ADPT_FMT	": scan deny\n", FUNC_ADPT_ARG(padapter));
#if CONFIG_NOTIFY_SCAN_ABORT_WITH_BUSY
		ret = -EBUSY;
		goto exit;
#else
		need_indicate_scan_done = _TRUE;
		goto check_need_indicate_scan_done;
#endif
	}

	/* check fw state*/
	if (check_fwstate(pmlmepriv, WIFI_AP_STATE) == _TRUE) {

#ifdef CONFIG_DEBUG_CFG80211
		RTW_INFO(FUNC_ADPT_FMT" under WIFI_AP_STATE\n", FUNC_ADPT_ARG(padapter));
#endif

		if (check_fwstate(pmlmepriv, WIFI_UNDER_WPS | _FW_UNDER_SURVEY | _FW_UNDER_LINKING) == _TRUE) {
			RTW_INFO("%s, fwstate=0x%x\n", __func__, pmlmepriv->fw_state);

			if (check_fwstate(pmlmepriv, WIFI_UNDER_WPS))
				RTW_INFO("AP mode process WPS\n");

			need_indicate_scan_done = _TRUE;
			goto check_need_indicate_scan_done;
		}
	}

	if (check_fwstate(pmlmepriv, _FW_UNDER_SURVEY) == _TRUE) {
		RTW_INFO("%s, fwstate=0x%x\n", __func__, pmlmepriv->fw_state);
		need_indicate_scan_done = _TRUE;
		goto check_need_indicate_scan_done;
	} else if (check_fwstate(pmlmepriv, _FW_UNDER_LINKING) == _TRUE) {
		RTW_INFO("%s, fwstate=0x%x\n", __func__, pmlmepriv->fw_state);
		ret = -EBUSY;
		goto check_need_indicate_scan_done;
	}

#ifdef CONFIG_CONCURRENT_MODE
	if (rtw_mi_buddy_check_fwstate(padapter, _FW_UNDER_LINKING | WIFI_UNDER_WPS)) {
		RTW_INFO("%s exit due to buddy_intf's mlme state under linking or wps\n", __func__);
		need_indicate_scan_done = _TRUE;
		goto check_need_indicate_scan_done;

	} else if (rtw_mi_buddy_check_fwstate(padapter, _FW_UNDER_SURVEY)) {
		bool scan_via_buddy = dwell_ms ? _FALSE : rtw_cfg80211_scan_via_buddy(padapter, request);

		if (scan_via_buddy == _FALSE)
			need_indicate_scan_done = _TRUE;

		goto check_need_indicate_scan_done;
	}
#endif /* CONFIG_CONCURRENT_MODE */

	/* busy traffic check*/
	if (rtw_mi_busy_traffic_check(padapter, _TRUE)) {
		need_indicate_scan_done = _TRUE;
		goto check_need_indicate_scan_done;
	}
#endif

#ifdef CONFIG_P2P
	if (!rtw_p2p_chk_state(pwdinfo, P2P_STATE_NONE) && !rtw_p2p_chk_state(pwdinfo, P2P_STATE_IDLE)) {
		rtw_p2p_set_state(pwdinfo, P2P_STATE_FIND_PHASE_SEARCH);

		if (social_channel == 0)
			rtw_p2p_findphase_ex_set(pwdinfo, P2P_FINDPHASE_EX_NONE);
		else
			rtw_p2p_findphase_ex_set(pwdinfo, P2P_FINDPHASE_EX_SOCIAL_LAST);
	}
#endif /* CONFIG_P2P */

	rtw_init_sitesurvey_parm(padapter, &parm);
	parm.duration = dwell_ms;

	/* parsing request ssids, n_ssids */
	for (i = 0; i < request->n_ssids && ssids && i < RTW_SSID_SCAN_AMOUNT; i++) {
		#ifdef CONFIG_DEBUG_CFG80211
		RTW_INFO("ssid=%.*s, len=%d\n", (int)ssids[i].ssid_len, ssids[i].ssid, ssids[i].ssid_len);
		#endif
		_rtw_memcpy(&parm.ssid[i].Ssid, ssids[i].ssid, ssids[i].ssid_len);
		parm.ssid[i].SsidLength = ssids[i].ssid_len;
	}
	parm.ssid_num = i;

	/* no ssid entry, set the scan type as passvie */
	if (request->n_ssids == 0)
		parm.scan_mode = SCAN_PASSIVE;

	/* parsing channels, n_channels */
	for (i = 0; i < request->n_channels && i < RTW_CHANNEL_SCAN_AMOUNT; i++) {
		#ifdef CONFIG_DEBUG_CFG80211
		RTW_INFO(FUNC_ADPT_FMT CHAN_FMT"\n", FUNC_ADPT_ARG(padapter), CHAN_ARG(request->channels[i]));
		#endif
		parm.ch[i].hw_value = request->channels[i]->hw_value;
		parm.ch[i].flags = request->channels[i]->flags;
	}
	parm.ch_num = i;

	/*
	 * A request that names no dwell surveys few channels more than once
	 * (vendor code that says not why; likely for the peers that answer a
	 * probe late or are on the channel only part of the time, P2P's social
	 * channels among them); one that names a dwell asked for that time per
	 * channel, and gets one pass.
	 */
	if (!parm.duration && request->n_channels == 1) {
		for (i = 1; i < survey_times_for_one_ch; i++)
			_rtw_memcpy(&parm.ch[i], &parm.ch[0], sizeof(struct rtw_ieee80211_channel));
		parm.ch_num = survey_times_for_one_ch;
	} else if (!parm.duration && request->n_channels <= 4) {
		for (j = request->n_channels - 1; j >= 0; j--)
			for (i = 0; i < survey_times; i++)
				_rtw_memcpy(&parm.ch[j * survey_times + i], &parm.ch[j], sizeof(struct rtw_ieee80211_channel));
		parm.ch_num = survey_times * request->n_channels;
	}

	_enter_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
	_enter_critical_bh(&pmlmepriv->lock, &irqL);
	_status = rtw_sitesurvey_cmd(padapter, &parm);
	if (_status == _SUCCESS)
		rtw_cfg80211_set_scan_req(pwdev_priv, request);
	else
		ret = -1;
	_exit_critical_bh(&pmlmepriv->lock, &irqL);
	_exit_critical_bh(&pwdev_priv->scan_req_lock, &irqL);

check_need_indicate_scan_done:
	if (_TRUE == need_indicate_scan_done) {
		/* report the cached results after this op has returned */
		_enter_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
		rtw_cfg80211_set_scan_req(pwdev_priv, request);
		pwdev_priv->deferred_scan_req = request;
		/* a request that named a dwell and gets no survey was not carried out: aborted, not complete */
		pwdev_priv->deferred_scan_aborted = rtw_scan_unrun_aborted(scan_refused, dwell_ms);
		_exit_critical_bh(&pwdev_priv->scan_req_lock, &irqL);
		/*
		 * mod_: a work still pending for an earlier request that another
		 * path completed would otherwise fire early for this one
		 */
		mod_delayed_work(system_wq, &pwdev_priv->scan_done_work, msecs_to_jiffies(RTW_DEFERRED_SCAN_DONE_MS));
	}

	if (ps_denied == _TRUE)
		rtw_ps_deny_cancel(padapter, PS_DENY_SCAN);

exit:
	if (pmlmepriv)
		pmlmepriv->lastscantime = rtw_get_current_time();

	return ret;
}

/*
 * `iw phy <phy> set retry|rts|frag|distance`. cfg80211 has written the
 * values asked for into the wiphy, and puts the old ones back when this
 * refuses: a request is checked whole first (include/rtw_wiphy_params.h
 * says what is refused), then applied. The retry limits are the device's
 * (rtw_hal_set_user_retry_limit()), shown in every wiphy of the device; the
 * RTS threshold is that of the interfaces of this wiphy. A fragmentation
 * threshold is taken only at its maximum or off, which is what the driver
 * does: every frame goes as one MPDU.
 */
#if RTW_SET_WIPHY_PARAMS_HAS_RADIO_IDX
static int cfg80211_rtw_set_wiphy_params(struct wiphy *wiphy, int radio_idx, u32 changed)
#else
static int cfg80211_rtw_set_wiphy_params(struct wiphy *wiphy, u32 changed)
#endif
{
	const u32 handled = WIPHY_PARAM_RETRY_SHORT | WIPHY_PARAM_RETRY_LONG |
		WIPHY_PARAM_RTS_THRESHOLD | WIPHY_PARAM_FRAG_THRESHOLD;
	struct dvobj_priv *dvobj = wiphy_to_dvobj(wiphy);
	struct rtw_wiphy_params p;
	_adapter *iface;
	int err, i;

	_rtw_memset(&p, 0, sizeof(p));
#if RTW_SET_WIPHY_PARAMS_HAS_RADIO_IDX
	p.other = radio_idx != -1;
#endif
	p.other |= (changed & ~handled) != 0;
	p.set_retry_short = (changed & WIPHY_PARAM_RETRY_SHORT) != 0;
	p.set_retry_long = (changed & WIPHY_PARAM_RETRY_LONG) != 0;
	p.set_rts = (changed & WIPHY_PARAM_RTS_THRESHOLD) != 0;
	p.set_frag = (changed & WIPHY_PARAM_FRAG_THRESHOLD) != 0;
	p.retry_short = wiphy->retry_short;
	p.retry_long = wiphy->retry_long;
	p.rts = wiphy->rts_threshold;
	p.frag = wiphy->frag_threshold;
	err = rtw_wiphy_params_check(&p, MAX_FRAG_THRESHOLD);
	if (err) {
		RTW_INFO(FUNC_WIPHY_FMT" changes 0x%x refused: %d\n", FUNC_WIPHY_ARG(wiphy), changed, err);
		return err;
	}

	if (p.set_retry_short || p.set_retry_long) {
		u8 srl = p.set_retry_short ? p.retry_short : dvobj->retry_user_short;
		u8 lrl = p.set_retry_long ? p.retry_long : dvobj->retry_user_long;

		/* the command thread is not running, or the device is going away */
		if (rtw_hal_set_user_retry_limit(dvobj_get_primary_adapter(dvobj), srl, lrl) != _SUCCESS)
			return -EBUSY;
		for (i = 0; i < dvobj->iface_nums; i++) {
			struct wiphy *w;

			iface = dvobj->padapters[i];
			w = iface ? adapter_to_wiphy(iface) : NULL;
			if (!w)
				continue;
			w->retry_short = rtw_retry_limit_pick(srl, RL_VAL_STA);
			w->retry_long = rtw_retry_limit_pick(lrl, RL_VAL_STA);
		}
	}

	if (p.set_rts) {
		u16 thresh = rtw_rts_thresh_from_wiphy(p.rts);

		for (i = 0; i < dvobj->iface_nums; i++) {
			iface = dvobj->padapters[i];
			if (iface && adapter_to_wiphy(iface) == wiphy)
				iface->registrypriv.rts_thresh = thresh;
		}
	}

	RTW_INFO(FUNC_WIPHY_FMT" changes 0x%x: retry %u/%u rts %u frag %u\n", FUNC_WIPHY_ARG(wiphy),
		 changed, wiphy->retry_short, wiphy->retry_long, wiphy->rts_threshold, wiphy->frag_threshold);
	return 0;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 0, 0))
/*
 * The rates this interface may send its peers (`iw dev <if> set bitrates`),
 * put in force for every rate mask phydm sends the firmware from now on and
 * sent again to the peers it has now (rtw_phydm_set_user_ra_mask(),
 * include/rtw_ra_mask.h). The firmware's rate control picks among them. It
 * takes nothing from a frame user space injects (its rate is its own) or
 * from a management frame (sent at the management rate). Refused: a mask for
 * one peer (the firmware's is per interface here), the short guard interval
 * forced (the firmware's rate control can be allowed it, not made to use
 * it), and a band's request that names no rate the firmware can send. A
 * request of one family (VHT rates only, say) cuts the peers of that kind; a
 * peer it has no rate for keeps its own. A band asked for every rate cuts
 * nothing; all bands so is the cleared mask.
 */
#if RTW_SET_BITRATE_MASK_HAS_LINK_ID
static int cfg80211_rtw_set_bitrate_mask(struct wiphy *wiphy, struct net_device *ndev,
	unsigned int link_id, const u8 *peer, const struct cfg80211_bitrate_mask *mask)
#else
static int cfg80211_rtw_set_bitrate_mask(struct wiphy *wiphy, struct net_device *ndev,
	const u8 *peer, const struct cfg80211_bitrate_mask *mask)
#endif
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);
	struct ieee80211_supported_band *sband;
	struct rtw_ra_user_mask m;
	u16 rates[32];
	int b, band, i, n, vht_band;
	u16 vht_tx_map;

	/* the transmit rates are the interface's, toward its peers: the vif has none, and must not set the interface's */
	if (rtw_cfg80211_ndev_is_mon_vif(ndev))
		return -EOPNOTSUPP;

	if (peer)
		return -EOPNOTSUPP;

	_rtw_memset(&m, 0, sizeof(m));
	for (b = 0; b < RTW_RA_MASK_BANDS; b++) {
		band = b ? NL80211_BAND_5GHZ : NL80211_BAND_2GHZ;
		sband = wiphy->bands[band];
		if (!sband)
			continue;
		if (mask->control[band].gi == NL80211_TXRATE_FORCE_SGI)
			return -EOPNOTSUPP;

		n = rtw_min(sband->n_bitrates, 32);
		for (i = 0; i < n; i++)
			rates[i] = sband->bitrates[i].bitrate;
		vht_band = sband->vht_cap.vht_supported ? 1 : 0;
		vht_tx_map = le16_to_cpu(sband->vht_cap.vht_mcs.tx_mcs_map);

		if (!rtw_ra_mask_band_cuts(mask->control[band].legacy, n,
				mask->control[band].ht_mcs, sband->ht_cap.mcs.rx_mask,
				IEEE80211_HT_MCS_MASK_LEN, vht_band,
				mask->control[band].vht_mcs, vht_tx_map, NL80211_VHT_NSS_MAX,
				mask->control[band].gi)) {
			m.band[b].ht = m.band[b].vht = ~0ULL;
			continue;
		}
		if (rtw_ra_mask_band_from_user(&m.band[b], mask->control[band].legacy, rates, n,
				mask->control[band].ht_mcs, IEEE80211_HT_MCS_MASK_LEN,
				mask->control[band].vht_mcs, NL80211_VHT_NSS_MAX,
				mask->control[band].gi == NL80211_TXRATE_FORCE_LGI, vht_band))
			return -EINVAL;
		m.set = 1;
	}

	RTW_INFO(FUNC_NDEV_FMT" transmit rate mask %s\n", FUNC_NDEV_ARG(ndev),
		 m.set ? "in force" : "cleared");
	/* the command thread is not running, or the device is going away */
	if (rtw_phydm_set_user_ra_mask(adapter, &m) != _SUCCESS)
		return -EBUSY;
	return 0;
}
#endif

static int rtw_cfg80211_set_wpa_version(struct security_priv *psecuritypriv, u32 wpa_version)
{
	RTW_INFO("%s, wpa_version=%d\n", __func__, wpa_version);

	if (!wpa_version) {
		psecuritypriv->ndisauthtype = Ndis802_11AuthModeOpen;
		return 0;
	}


	if (wpa_version & (NL80211_WPA_VERSION_1 | NL80211_WPA_VERSION_2))
		psecuritypriv->ndisauthtype = Ndis802_11AuthModeWPAPSK;

#if 0
	if (wpa_version & NL80211_WPA_VERSION_2)
		psecuritypriv->ndisauthtype = Ndis802_11AuthModeWPA2PSK;
#endif

	#ifdef CONFIG_WAPI_SUPPORT
	if (wpa_version & NL80211_WAPI_VERSION_1)
		psecuritypriv->ndisauthtype = Ndis802_11AuthModeWAPI;
	#endif

	return 0;

}

static int rtw_cfg80211_set_auth_type(struct security_priv *psecuritypriv,
		enum nl80211_auth_type sme_auth_type)
{
	RTW_INFO("%s, nl80211_auth_type=%d\n", __func__, sme_auth_type);

	psecuritypriv->auth_type = sme_auth_type;

	if (sme_auth_type == NL80211_AUTHTYPE_SAE) {
		psecuritypriv->auth_alg = WLAN_AUTH_SAE;
		return 0;
	}

	switch (sme_auth_type) {
	case NL80211_AUTHTYPE_AUTOMATIC:

		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_Auto;

		break;
	case NL80211_AUTHTYPE_OPEN_SYSTEM:

		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_Open;

		if (psecuritypriv->ndisauthtype > Ndis802_11AuthModeWPA)
			psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;

#ifdef CONFIG_WAPI_SUPPORT
		if (psecuritypriv->ndisauthtype == Ndis802_11AuthModeWAPI)
			psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_WAPI;
#endif

		break;
	case NL80211_AUTHTYPE_SHARED_KEY:

		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_Shared;

		psecuritypriv->ndisencryptstatus = Ndis802_11Encryption1Enabled;


		break;
	default:
		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_Open;
		/* return -ENOTSUPP; */
	}

	return 0;

}

static int rtw_cfg80211_set_cipher(struct security_priv *psecuritypriv, u32 cipher, bool ucast)
{
	u32 ndisencryptstatus = Ndis802_11EncryptionDisabled;

	u32 *profile_cipher = ucast ? &psecuritypriv->dot11PrivacyAlgrthm :
		&psecuritypriv->dot118021XGrpPrivacy;

	RTW_INFO("%s, ucast=%d, cipher=0x%x\n", __func__, ucast, cipher);


	if (!cipher) {
		*profile_cipher = _NO_PRIVACY_;
		psecuritypriv->ndisencryptstatus = ndisencryptstatus;
		return 0;
	}

	switch (cipher) {
	case IW_AUTH_CIPHER_NONE:
		*profile_cipher = _NO_PRIVACY_;
		ndisencryptstatus = Ndis802_11EncryptionDisabled;
#ifdef CONFIG_WAPI_SUPPORT
		if (psecuritypriv->dot11PrivacyAlgrthm == _SMS4_)
			*profile_cipher = _SMS4_;
#endif
		break;
	case WLAN_CIPHER_SUITE_WEP40:
		*profile_cipher = _WEP40_;
		ndisencryptstatus = Ndis802_11Encryption1Enabled;
		break;
	case WLAN_CIPHER_SUITE_WEP104:
		*profile_cipher = _WEP104_;
		ndisencryptstatus = Ndis802_11Encryption1Enabled;
		break;
	case WLAN_CIPHER_SUITE_TKIP:
		*profile_cipher = _TKIP_;
		ndisencryptstatus = Ndis802_11Encryption2Enabled;
		break;
	case WLAN_CIPHER_SUITE_CCMP:
		*profile_cipher = _AES_;
		ndisencryptstatus = Ndis802_11Encryption3Enabled;
		break;
#ifdef CONFIG_WAPI_SUPPORT
	case WLAN_CIPHER_SUITE_SMS4:
		*profile_cipher = _SMS4_;
		ndisencryptstatus = Ndis802_11_EncrypteionWAPI;
		break;
#endif
	default:
		RTW_INFO("Unsupported cipher: 0x%x\n", cipher);
		return -ENOTSUPP;
	}

	if (ucast) {
		psecuritypriv->ndisencryptstatus = ndisencryptstatus;

		/* if(psecuritypriv->dot11PrivacyAlgrthm >= _AES_) */
		/*	psecuritypriv->ndisauthtype = Ndis802_11AuthModeWPA2PSK; */
	}

	return 0;
}

static int rtw_cfg80211_set_key_mgt(struct security_priv *psecuritypriv, u32 key_mgt)
{
	RTW_INFO("%s, key_mgt=0x%x\n", __func__, key_mgt);

	if (key_mgt == WLAN_AKM_SUITE_8021X) {
		/* *auth_type = UMAC_AUTH_TYPE_8021X; */
		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
		psecuritypriv->rsn_akm_suite_type = 1;
	} else if (key_mgt == WLAN_AKM_SUITE_PSK) {
		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
		psecuritypriv->rsn_akm_suite_type = 2;
	}
#ifdef CONFIG_WAPI_SUPPORT
	else if (key_mgt == WLAN_AKM_SUITE_WAPI_PSK)
		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_WAPI;
	else if (key_mgt == WLAN_AKM_SUITE_WAPI_CERT)
		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_WAPI;
#endif
#ifdef CONFIG_RTW_80211R
	else if (key_mgt == WLAN_AKM_SUITE_FT_8021X) {
		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
		psecuritypriv->rsn_akm_suite_type = 3;
	} else if (key_mgt == WLAN_AKM_SUITE_FT_PSK) {
		psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
		psecuritypriv->rsn_akm_suite_type = 4;
	}
#endif
	else {
		RTW_INFO("Invalid key mgt: 0x%x\n", key_mgt);
		/* return -EINVAL; */
	}

	return 0;
}

static int rtw_cfg80211_set_wpa_ie(_adapter *padapter, u8 *pie, size_t ielen)
{
	u8 *buf = NULL, *pos = NULL;
	int group_cipher = 0, pairwise_cipher = 0;
	u8 mfp_opt = MFP_NO;
	int ret = 0;
	int wpa_ielen = 0;
	int wpa2_ielen = 0;
	u8 *pwpa, *pwpa2;
	int user_ie_len;

	padapter->securitypriv.assoc_req_user_ie_len = 0;

	if (pie == NULL || !ielen) {
		/* Treat this as normal case, but need to clear WIFI_UNDER_WPS */
		_clr_fwstate_(&padapter->mlmepriv, WIFI_UNDER_WPS);
		goto exit;
	}

	if (ielen > MAX_WPA_IE_LEN + MAX_WPS_IE_LEN + MAX_P2P_IE_LEN) {
		ret = -EINVAL;
		goto exit;
	}

	buf = rtw_zmalloc(ielen);
	if (buf == NULL) {
		ret =  -ENOMEM;
		goto exit;
	}

	_rtw_memcpy(buf, pie , ielen);

	user_ie_len = rtw_assoc_req_user_ies(buf, ielen, padapter->securitypriv.assoc_req_user_ie,
					     sizeof(padapter->securitypriv.assoc_req_user_ie));
	if (user_ie_len < 0) {
		ret = -EINVAL;
		goto exit;
	}
	padapter->securitypriv.assoc_req_user_ie_len = user_ie_len;

	RTW_INFO("set wpa_ie(length:%zu):\n", ielen);
	RTW_INFO_DUMP(NULL, buf, ielen);

	pos = buf;
	if (ielen < RSN_HEADER_LEN) {
		ret  = -1;
		goto exit;
	}

	/* either element is kept whole, whatever its length byte states */
	BUILD_BUG_ON(sizeof(padapter->securitypriv.supplicant_ie) < 2 + 255);

	pwpa = rtw_get_wpa_ie(buf, &wpa_ielen, ielen);
	if (pwpa && wpa_ielen > 0) {
		if (rtw_parse_wpa_ie(pwpa, wpa_ielen + 2, &group_cipher, &pairwise_cipher, NULL) == _SUCCESS) {
			padapter->securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
			padapter->securitypriv.ndisauthtype = Ndis802_11AuthModeWPAPSK;
			_rtw_memcpy(padapter->securitypriv.supplicant_ie, &pwpa[0], wpa_ielen + 2);

			RTW_INFO("got wpa_ie, wpa_ielen:%u\n", wpa_ielen);
		}
	}

	pwpa2 = rtw_get_wpa2_ie(buf, &wpa2_ielen, ielen);
	if (pwpa2 && wpa2_ielen > 0) {
		if (rtw_parse_wpa2_ie(pwpa2, wpa2_ielen + 2, &group_cipher, &pairwise_cipher, NULL, &mfp_opt) == _SUCCESS) {
			padapter->securitypriv.dot11AuthAlgrthm = dot11AuthAlgrthm_8021X;
			padapter->securitypriv.ndisauthtype = Ndis802_11AuthModeWPA2PSK;
			_rtw_memcpy(padapter->securitypriv.supplicant_ie, &pwpa2[0], wpa2_ielen + 2);

			RTW_INFO("got wpa2_ie, wpa2_ielen:%u\n", wpa2_ielen);
		}
	}

	if (group_cipher == 0)
		group_cipher = WPA_CIPHER_NONE;
	if (pairwise_cipher == 0)
		pairwise_cipher = WPA_CIPHER_NONE;

	switch (group_cipher) {
	case WPA_CIPHER_NONE:
		padapter->securitypriv.dot118021XGrpPrivacy = _NO_PRIVACY_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11EncryptionDisabled;
		break;
	case WPA_CIPHER_WEP40:
		padapter->securitypriv.dot118021XGrpPrivacy = _WEP40_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11Encryption1Enabled;
		break;
	case WPA_CIPHER_TKIP:
		padapter->securitypriv.dot118021XGrpPrivacy = _TKIP_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11Encryption2Enabled;
		break;
	case WPA_CIPHER_CCMP:
		padapter->securitypriv.dot118021XGrpPrivacy = _AES_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11Encryption3Enabled;
		break;
	case WPA_CIPHER_WEP104:
		padapter->securitypriv.dot118021XGrpPrivacy = _WEP104_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11Encryption1Enabled;
		break;
	}

	switch (pairwise_cipher) {
	case WPA_CIPHER_NONE:
		padapter->securitypriv.dot11PrivacyAlgrthm = _NO_PRIVACY_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11EncryptionDisabled;
		break;
	case WPA_CIPHER_WEP40:
		padapter->securitypriv.dot11PrivacyAlgrthm = _WEP40_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11Encryption1Enabled;
		break;
	case WPA_CIPHER_TKIP:
		padapter->securitypriv.dot11PrivacyAlgrthm = _TKIP_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11Encryption2Enabled;
		break;
	case WPA_CIPHER_CCMP:
		padapter->securitypriv.dot11PrivacyAlgrthm = _AES_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11Encryption3Enabled;
		break;
	case WPA_CIPHER_WEP104:
		padapter->securitypriv.dot11PrivacyAlgrthm = _WEP104_;
		padapter->securitypriv.ndisencryptstatus = Ndis802_11Encryption1Enabled;
		break;
	}

	if (mfp_opt == MFP_INVALID) {
		RTW_INFO(FUNC_ADPT_FMT" invalid MFP setting\n", FUNC_ADPT_ARG(padapter));
		ret = -EINVAL;
		goto exit;
	}
	padapter->securitypriv.mfp_opt = mfp_opt;

	{/* handle wps_ie */
		uint wps_ielen;
		u8 *wps_ie;

		wps_ie = rtw_get_wps_ie(buf, ielen, NULL, &wps_ielen);
		if (wps_ie && wps_ielen > 0) {
			RTW_INFO("got wps_ie, wps_ielen:%u\n", wps_ielen);
			padapter->securitypriv.wps_ie_len = wps_ielen < MAX_WPS_IE_LEN ? wps_ielen : MAX_WPS_IE_LEN;
			_rtw_memcpy(padapter->securitypriv.wps_ie, wps_ie, padapter->securitypriv.wps_ie_len);
			set_fwstate(&padapter->mlmepriv, WIFI_UNDER_WPS);
		} else
			_clr_fwstate_(&padapter->mlmepriv, WIFI_UNDER_WPS);
	}

	#ifdef CONFIG_P2P
	{/* check p2p_ie for assoc req; */
		uint p2p_ielen = 0;
		u8 *p2p_ie;
		struct mlme_priv *pmlmepriv = &(padapter->mlmepriv);

		p2p_ie = rtw_get_p2p_ie(buf, ielen, NULL, &p2p_ielen);
		if (p2p_ie) {
			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("%s p2p_assoc_req_ielen=%d\n", __FUNCTION__, p2p_ielen);
			#endif

			if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_P2P_ASSOC_REQ, p2p_ie, p2p_ielen) != _SUCCESS) {
				RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
				goto exit;
			}
		}
	}
	#endif /* CONFIG_P2P */

	#ifdef CONFIG_WFD
	{
		uint wfd_ielen = 0;
		u8 *wfd_ie;
		struct mlme_priv *pmlmepriv = &(padapter->mlmepriv);

		wfd_ie = rtw_get_wfd_ie(buf, ielen, NULL, &wfd_ielen);
		if (wfd_ie) {
			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("%s wfd_assoc_req_ielen=%d\n", __FUNCTION__, wfd_ielen);
			#endif

			if (rtw_mlme_update_wfd_ie_data(pmlmepriv, MLME_ASSOC_REQ_IE, wfd_ie, wfd_ielen) != _SUCCESS)
				goto exit;
		}
	}
	#endif /* CONFIG_WFD */

	/* TKIP and AES disallow multicast packets until installing group key: in the command thread */
	if (padapter->securitypriv.dot11PrivacyAlgrthm == _TKIP_
		|| padapter->securitypriv.dot11PrivacyAlgrthm == _TKIP_WTMIC_
		|| padapter->securitypriv.dot11PrivacyAlgrthm == _AES_) {
		/* WPS open need to enable multicast */
		/* || check_fwstate(&padapter->mlmepriv, WIFI_UNDER_WPS) == _TRUE) */
		if (rtw_rcr_am_off_cmd(padapter) != _SUCCESS)
			ret = -ENOMEM;
	}


exit:
	if (buf)
		rtw_mfree(buf, ielen);
	if (ret)
		_clr_fwstate_(&padapter->mlmepriv, WIFI_UNDER_WPS);

	return ret;
}

/*
 * Whether an IBSS join that asks for privacy brings keys this driver puts in
 * place. For an ad-hoc network those are static WEP keys and no others:
 * nothing installs a pairwise or a group key there (rtw_cfg80211_set_encryption()
 * refuses them), so an RSN or WPA-None network would be joined open and its
 * data sent in the clear. Where the kernel does not hand the WEP keys over
 * with the request, the request cannot be told from one of those.
 */
static bool rtw_ibss_privacy_keyed(const struct cfg80211_ibss_params *params)
{
#if defined(RTW_IBSS_PARAMS_HAS_WEP_KEYS) && RTW_IBSS_PARAMS_HAS_WEP_KEYS
	return params->wep_keys != NULL;
#else
	return false;
#endif
}

/*
 * The static WEP keys of an IBSS join (rtw_ibss_privacy_keyed()), in place
 * before the join goes out. The kernel hands them to add_key only once the
 * network is joined; until then the join would choose or start the network
 * without privacy (rtw_is_desired_network(), the beacon of a network this
 * station starts) and send its frames in the clear. Each key goes in as
 * add_key puts a WEP key in place (rtw_cfg80211_set_encryption()), then the
 * TX key becomes the default one as set_default_key makes it
 * (cfg80211_rtw_set_default_key()); the kernel's add_key and
 * set_default_key calls after the join put the same keys in place again.
 * Every key is checked before the first one is written: on -EINVAL nothing
 * has changed.
 */
static int rtw_cfg80211_ibss_wep_keys(_adapter *padapter, const struct cfg80211_ibss_params *params)
{
#if defined(RTW_IBSS_PARAMS_HAS_WEP_KEYS) && RTW_IBSS_PARAMS_HAS_WEP_KEYS
	struct security_priv *psecuritypriv = &padapter->securitypriv;
	const struct key_params *k;
	int i;

	if (!params->wep_keys)
		return 0;

	/* a key is there when it has bytes: WEP-40 or WEP-104, and the TX key one of them */
	for (i = 0; i < WEP_KEYS; i++) {
		k = &params->wep_keys[i];
		if (k->key && k->key_len && k->key_len != 5 && k->key_len != 13)
			return -EINVAL;
	}
	if (params->wep_tx_key < 0 || params->wep_tx_key >= WEP_KEYS)
		return -EINVAL;
	k = &params->wep_keys[params->wep_tx_key];
	if (!k->key || !k->key_len)
		return -EINVAL;

	for (i = 0; i < WEP_KEYS; i++) {
		k = &params->wep_keys[i];
		if (!k->key || !k->key_len)
			continue;
		/* rtw_set_key() takes the key's cipher from here */
		psecuritypriv->dot11PrivacyAlgrthm = k->key_len == 13 ? _WEP104_ : _WEP40_;
		psecuritypriv->dot118021XGrpPrivacy = psecuritypriv->dot11PrivacyAlgrthm;
		_rtw_memcpy(psecuritypriv->dot11DefKey[i].skey, k->key, k->key_len);
		psecuritypriv->dot11DefKeylen[i] = k->key_len;
		rtw_set_key(padapter, psecuritypriv, i, 0, _TRUE);
	}

	i = params->wep_tx_key;
	psecuritypriv->ndisencryptstatus = Ndis802_11Encryption1Enabled;
	psecuritypriv->dot11PrivacyKeyIndex = i;
	psecuritypriv->dot11PrivacyAlgrthm = psecuritypriv->dot11DefKeylen[i] == 13 ? _WEP104_ : _WEP40_;
	psecuritypriv->dot118021XGrpPrivacy = psecuritypriv->dot11PrivacyAlgrthm;
#endif
	return 0;
}

static int cfg80211_rtw_join_ibss(struct wiphy *wiphy, struct net_device *ndev,
				  struct cfg80211_ibss_params *params)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	NDIS_802_11_SSID ndis_ssid;
	struct security_priv *psecuritypriv = &padapter->securitypriv;
	struct mlme_ext_priv *pmlmeext = &padapter->mlmeextpriv;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	struct cfg80211_chan_def *pch_def;
#endif
	struct ieee80211_channel *pch;
	int ret = 0;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	pch_def = (struct cfg80211_chan_def *)(&params->chandef);
	pch = (struct ieee80211_channel *) pch_def->chan;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 31))
	pch = (struct ieee80211_channel *)(params->channel);
#endif

	if (!params->ssid || !params->ssid_len) {
		ret = -EINVAL;
		goto exit;
	}

	if (params->ssid_len > IW_ESSID_MAX_SIZE) {
		ret = -E2BIG;
		goto exit;
	}

	/* an encrypted network this driver would join open: refused, not joined in the clear */
	if (params->privacy && !rtw_ibss_privacy_keyed(params)) {
		ret = -EOPNOTSUPP;
		goto exit;
	}

	/*
	 * The same for a network whose own elements say WPA or WPA2: the
	 * privacy flag is not the whole request. wpa_supplicant sends a
	 * WPA-None network's join without the flag (its pairwise cipher is
	 * "none") and with the WPA element for the beacon; the kernel takes
	 * that network's key only once it is joined.
	 */
	if (rtw_ies_have_wpa(params->ie, params->ie_len)) {
		ret = -EOPNOTSUPP;
		goto exit;
	}

	rtw_ps_deny(padapter, PS_DENY_JOIN);
	if (_FAIL == rtw_pwr_wakeup(padapter)) {
		ret = -EPERM;
		goto cancel_ps_deny;
	}

#ifdef CONFIG_CONCURRENT_MODE
	if (rtw_mi_buddy_check_fwstate(padapter, _FW_UNDER_LINKING)) {
		RTW_INFO("%s, but buddy_intf is under linking\n", __FUNCTION__);
		ret = -EINVAL;
		goto cancel_ps_deny;
	}
	rtw_mi_buddy_scan_abort(padapter, _TRUE); /* OR rtw_mi_scan_abort(padapter, _TRUE);*/
#endif /*CONFIG_CONCURRENT_MODE*/


	_rtw_memset(&ndis_ssid, 0, sizeof(NDIS_802_11_SSID));
	ndis_ssid.SsidLength = params->ssid_len;
	_rtw_memcpy(ndis_ssid.Ssid, (u8 *)params->ssid, params->ssid_len);

	/* RTW_INFO("ssid=%s, len=%zu\n", ndis_ssid.Ssid, params->ssid_len); */

	/* the settings of the next association are written from here: rtw_sec_epoch.h */
	rtw_sec_next_assoc(padapter);

	psecuritypriv->ndisencryptstatus = Ndis802_11EncryptionDisabled;
	psecuritypriv->dot11PrivacyAlgrthm = _NO_PRIVACY_;
	psecuritypriv->dot118021XGrpPrivacy = _NO_PRIVACY_;
	psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_Open; /* open system */
	psecuritypriv->ndisauthtype = Ndis802_11AuthModeOpen;

	ret = rtw_cfg80211_set_auth_type(psecuritypriv, NL80211_AUTHTYPE_OPEN_SYSTEM);
	rtw_set_802_11_authentication_mode(padapter, psecuritypriv->ndisauthtype);

	/* a WEP network is joined with its keys, not open until the kernel hands them over */
	ret = rtw_cfg80211_ibss_wep_keys(padapter, params);
	if (ret) {
		rtw_sec_assoc_abandoned(padapter);
		goto cancel_ps_deny;
	}

	RTW_INFO("%s: center_freq = %d\n", __func__, pch->center_freq);
	/* the wiphy's flags can still be those of the plan before (wifi_regd.c): the driver's channel set decides where an IBSS beacons */
	if (!rtw_rfctl_chset_can_beacon(adapter_to_rfctl(padapter), rtw_freq2ch(pch->center_freq), CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE)) {
		ret = -EINVAL;
		goto cancel_ps_deny;
	}
	pmlmeext->cur_channel = rtw_freq2ch(pch->center_freq);

	if (rtw_set_802_11_ssid(padapter, &ndis_ssid) == _FALSE) {
		/* no join will follow the settings written above: rtw_sec_epoch.h */
		rtw_sec_assoc_abandoned(padapter);
		ret = -1;
		goto cancel_ps_deny;
	}

cancel_ps_deny:
	rtw_ps_deny_cancel(padapter, PS_DENY_JOIN);
exit:
	return ret;
}

static int cfg80211_rtw_leave_ibss(struct wiphy *wiphy, struct net_device *ndev)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct wireless_dev *rtw_wdev = padapter->rtw_wdev;
	enum nl80211_iftype old_type;
	int ret = 0;

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

#if (RTW_CFG80211_BLOCK_STA_DISCON_EVENT & RTW_CFG80211_BLOCK_DISCON_WHEN_DISCONNECT)
	rtw_wdev_set_not_indic_disco(adapter_wdev_data(padapter), 1);
#endif

	old_type = rtw_wdev->iftype;

	rtw_join_call_off(padapter, true);

	/*
	 * A master has no link until its first peer joins, and it beacons
	 * from the start: it leaves as a linked interface does, or it stays
	 * in ad hoc mode and goes on beaconing the IBSS the user left.
	 */
	if (check_fwstate(&padapter->mlmepriv, _FW_LINKED | WIFI_ADHOC_MASTER_STATE)) {
		rtw_scan_abort(padapter);
		LeaveAllPowerSaveMode(padapter);

		rtw_wdev->iftype = NL80211_IFTYPE_STATION;

		if (rtw_set_802_11_infrastructure_mode(padapter, Ndis802_11Infrastructure, 0) == _FALSE) {
			rtw_wdev->iftype = old_type;
			ret = -EPERM;
			goto leave_ibss;
		}
		rtw_setopmode_cmd(padapter, Ndis802_11Infrastructure, RTW_CMDF_WAIT_ACK);
	}

leave_ibss:
#if (RTW_CFG80211_BLOCK_STA_DISCON_EVENT & RTW_CFG80211_BLOCK_DISCON_WHEN_DISCONNECT)
	rtw_wdev_set_not_indic_disco(adapter_wdev_data(padapter), 0);
#endif

	return 0;
}

static int _rtw_disconnect(struct wiphy *wiphy, struct net_device *ndev)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);


	/* if(check_fwstate(&padapter->mlmepriv, _FW_LINKED)) */
	{
		rtw_scan_abort(padapter);
		rtw_join_abort_timeout(padapter, 300);
		LeaveAllPowerSaveMode(padapter);
		rtw_disassoc_cmd(padapter, 500, RTW_CMDF_WAIT_ACK);
#ifdef CONFIG_RTW_REPEATER_SON
		rtw_rson_do_disconnect(padapter);
#endif
		RTW_INFO("%s...call rtw_indicate_disconnect\n", __func__);

		rtw_free_assoc_resources_cmd(padapter, _TRUE, RTW_CMDF_WAIT_ACK);

		/* indicate locally_generated = 0 when suspend */
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 2, 0))
		rtw_indicate_disconnect(padapter, 0, wiphy->dev.power.is_prepared ? _FALSE : _TRUE);
		#else
		/*
		* for kernel < 4.2, DISCONNECT event is hardcoded with
		* NL80211_ATTR_DISCONNECTED_BY_AP=1 in NL80211 layer
		* no need to judge if under suspend
		*/
		rtw_indicate_disconnect(padapter, 0, _TRUE);
		#endif

		rtw_pwr_wakeup(padapter);
	}
	return 0;
}

#if (KERNEL_VERSION(4, 17, 0) > LINUX_VERSION_CODE)
static bool rtw_check_connect_sae_compat(struct cfg80211_connect_params *sme)
{
	struct rtw_ieee802_11_elems elems;
	struct rsne_info info;
	u8 AKM_SUITE_SAE[] = { 0x00, 0x0f, 0xac, 8 };
	int i;

	if (sme->auth_type != 1)
		return false;

	if (rtw_ieee802_11_parse_elems((u8 *)sme->ie, sme->ie_len, &elems, 0)
	    == ParseFailed)
		return false;

	if (!elems.rsn_ie)
		return false;

	if (rtw_rsne_info_parse(elems.rsn_ie - 2, elems.rsn_ie_len + 2, &info) == _FAIL)
		return false;

	for (i = 0; i < info.akm_cnt; i++)
		if (memcmp(info.akm_list + i * RSN_SELECTOR_LEN,
			   AKM_SUITE_SAE, RSN_SELECTOR_LEN) == 0)
			return true;

	return false;
}
#else
#define rtw_check_connect_sae_compat(sme)	false
#endif

/*
 * Whether a connect request requires management frame protection of a BSS
 * it names; then that BSS's address is copied out, the request being the
 * caller's memory. A request that names no BSS, or an address no BSS has
 * (rtw_set_802_11_connect() joins by the SSID alone then), binds nothing.
 * Kernels before 3.9 hand no such word over (struct cfg80211_connect_params
 * of include/net/cfg80211.h has no mfp member at v3.8).
 */
static bool rtw_connect_mfp_bound(struct cfg80211_connect_params *sme, u8 *bssid)
{
	_rtw_memset(bssid, 0, ETH_ALEN);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0)
	if (sme->mfp == NL80211_MFP_REQUIRED && sme->bssid && rtw_validate_bssid((u8 *)sme->bssid) == _TRUE) {
		_rtw_memcpy(bssid, sme->bssid, ETH_ALEN);
		return true;
	}
#endif
	return false;
}

static int cfg80211_rtw_connect(struct wiphy *wiphy, struct net_device *ndev,
				struct cfg80211_connect_params *sme)
{
	int ret = 0;
	NDIS_802_11_AUTHENTICATION_MODE authmode;
	NDIS_802_11_SSID ndis_ssid;
	/* u8 matched_by_bssid=_FALSE; */
	/* u8 matched_by_ssid=_FALSE; */
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct security_priv *psecuritypriv = &padapter->securitypriv;
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
	struct mlme_priv *pmlmepriv = &(padapter->mlmepriv);
	bool link_ended = false;
	bool sec_begun = false;
	bool called_off = false;
	bool have_req;
	_irqL irqL;

#if (RTW_CFG80211_BLOCK_STA_DISCON_EVENT & RTW_CFG80211_BLOCK_DISCON_WHEN_CONNECT)
	rtw_wdev_set_not_indic_disco(pwdev_priv, 1);
#endif

	RTW_INFO("=>"FUNC_NDEV_FMT" - Start to Connection\n", FUNC_NDEV_ARG(ndev));
	RTW_INFO("privacy=%d, key=%p, key_len=%d, key_idx=%d, auth_type=%d\n",
		sme->privacy, sme->key, sme->key_len, sme->key_idx, sme->auth_type);

	if (rtw_check_connect_sae_compat(sme)) {
		sme->auth_type = NL80211_AUTHTYPE_SAE;
		RTW_INFO("%s set sme->auth_type=%d for SAE compat\n", __FUNCTION__,
			 NL80211_AUTHTYPE_SAE);
	}

	if (pwdev_priv->block == _TRUE) {
		ret = -EBUSY;
		RTW_INFO("%s wdev_priv.block is set\n", __FUNCTION__);
		goto exit;
	}

	/*
	 * This request takes the place of any earlier one: the join that one
	 * still waits for (its scan may outlive the abort below) is called
	 * off before this one's settings are written, so it can never go out
	 * on them, half written or given up (rtw_join_call_off()).
	 */
	rtw_join_call_off(padapter, false);
	called_off = true;

	if (check_fwstate(pmlmepriv, _FW_LINKED | _FW_UNDER_LINKING) == _TRUE) {

		_rtw_disconnect(wiphy, ndev);
		link_ended = true;
		RTW_INFO("%s disconnect before connecting! fw_state=0x%x\n",
			__FUNCTION__, pmlmepriv->fw_state);
	}

#ifdef CONFIG_PLATFORM_MSTAR_SCAN_BEFORE_CONNECT
	printk("MStar Android!\n");
	if (pwdev_priv->bandroid_scan == _FALSE) {
#ifdef CONFIG_P2P
		struct wifidirect_info *pwdinfo = &(padapter->wdinfo);
		if (rtw_p2p_chk_state(pwdinfo, P2P_STATE_NONE))
#endif /* CONFIG_P2P */
		{
			ret = -EBUSY;
			printk("Android hasn't attached yet!\n");
			goto exit;
		}
	}
#endif

	if (!sme->ssid || !sme->ssid_len) {
		ret = -EINVAL;
		goto exit;
	}

	if (sme->ssid_len > IW_ESSID_MAX_SIZE) {
		ret = -E2BIG;
		goto exit;
	}

	rtw_ps_deny(padapter, PS_DENY_JOIN);
	if (_FAIL == rtw_pwr_wakeup(padapter)) {
		ret = -EPERM;
		goto cancel_ps_deny;
	}

	rtw_mi_scan_abort(padapter, _TRUE);

	rtw_join_abort_timeout(padapter, 300);
#ifdef CONFIG_CONCURRENT_MODE
	if (rtw_mi_buddy_check_fwstate(padapter, _FW_UNDER_LINKING)) {
		ret = -EINVAL;
		goto cancel_ps_deny;
	}
#endif

	_rtw_memset(&ndis_ssid, 0, sizeof(NDIS_802_11_SSID));
	ndis_ssid.SsidLength = sme->ssid_len;
	_rtw_memcpy(ndis_ssid.Ssid, (u8 *)sme->ssid, sme->ssid_len);

	RTW_INFO("ssid=%.*s, len=%zu\n", (int)ndis_ssid.SsidLength, ndis_ssid.Ssid, sme->ssid_len);


	if (sme->bssid)
		RTW_INFO("bssid="MAC_FMT"\n", MAC_ARG(sme->bssid));


	/*
	 * The settings of the next association are written from here. A
	 * link that just ended (above, or on its own) has queued the reset
	 * of the security state to the command thread; run after these
	 * writes it would clear them, and the join would go out as an open
	 * association. It runs now instead: rtw_sec_epoch.h.
	 */
	rtw_sec_next_assoc(padapter);
	sec_begun = true;

	psecuritypriv->ndisencryptstatus = Ndis802_11EncryptionDisabled;
	psecuritypriv->dot11PrivacyAlgrthm = _NO_PRIVACY_;
	psecuritypriv->dot118021XGrpPrivacy = _NO_PRIVACY_;
	psecuritypriv->dot11AuthAlgrthm = dot11AuthAlgrthm_Open; /* open system */
	psecuritypriv->ndisauthtype = Ndis802_11AuthModeOpen;
	psecuritypriv->auth_alg = WLAN_AUTH_OPEN;
	psecuritypriv->extauth_status = WLAN_STATUS_UNSPECIFIED_FAILURE;

#ifdef CONFIG_WAPI_SUPPORT
	padapter->wapiInfo.bWapiEnable = false;
#endif

	ret = rtw_cfg80211_set_wpa_version(psecuritypriv, sme->crypto.wpa_versions);
	if (ret < 0)
		goto cancel_ps_deny;

#ifdef CONFIG_WAPI_SUPPORT
	if (sme->crypto.wpa_versions & NL80211_WAPI_VERSION_1) {
		padapter->wapiInfo.bWapiEnable = true;
		padapter->wapiInfo.extra_prefix_len = WAPI_EXT_LEN;
		padapter->wapiInfo.extra_postfix_len = SMS4_MIC_LEN;
	}
#endif

	ret = rtw_cfg80211_set_auth_type(psecuritypriv, sme->auth_type);

#ifdef CONFIG_WAPI_SUPPORT
	if (psecuritypriv->dot11AuthAlgrthm == dot11AuthAlgrthm_WAPI)
		padapter->mlmeextpriv.mlmext_info.auth_algo = psecuritypriv->dot11AuthAlgrthm;
#endif


	if (ret < 0)
		goto cancel_ps_deny;

	RTW_INFO("%s, ie_len=%zu\n", __func__, sme->ie_len);

	ret = rtw_cfg80211_set_wpa_ie(padapter, (u8 *)sme->ie, sme->ie_len);
	if (ret < 0)
		goto cancel_ps_deny;

	if (sme->crypto.n_ciphers_pairwise) {
		ret = rtw_cfg80211_set_cipher(psecuritypriv, sme->crypto.ciphers_pairwise[0], _TRUE);
		if (ret < 0)
			goto cancel_ps_deny;
	}

	/* For WEP Shared auth */
	if (sme->key_len > 0 && sme->key) {
		u32 wep_key_idx, wep_key_len, wep_total_len;
		NDIS_802_11_WEP	*pwep = NULL;
		RTW_INFO("%s(): Shared/Auto WEP\n", __FUNCTION__);

		wep_key_idx = sme->key_idx;
		wep_key_len = sme->key_len;

		if (sme->key_idx >= WEP_KEYS) {
			ret = -EINVAL;
			goto cancel_ps_deny;
		}

		if (wep_key_len > 0) {
			wep_key_len = rtw_wep_key_len(wep_key_len);
			wep_total_len = wep_key_len + FIELD_OFFSET(NDIS_802_11_WEP, KeyMaterial);
			pwep = (NDIS_802_11_WEP *) rtw_malloc(wep_total_len);
			if (pwep == NULL) {
				RTW_INFO(" wpa_set_encryption: pwep allocate fail !!!\n");
				ret = -ENOMEM;
				goto cancel_ps_deny;
			}

			_rtw_memset(pwep, 0, wep_total_len);

			pwep->KeyLength = wep_key_len;
			pwep->Length = wep_total_len;

			if (wep_key_len == 13) {
				padapter->securitypriv.dot11PrivacyAlgrthm = _WEP104_;
				padapter->securitypriv.dot118021XGrpPrivacy = _WEP104_;
			}
		} else {
			ret = -EINVAL;
			goto cancel_ps_deny;
		}

		pwep->KeyIndex = wep_key_idx;
		pwep->KeyIndex |= 0x80000000;

		_rtw_memcpy(pwep->KeyMaterial, (void *)sme->key, pwep->KeyLength);

		if (rtw_set_802_11_add_wep(padapter, pwep) == (u8)_FAIL)
			ret = -EOPNOTSUPP ;

		if (pwep)
			rtw_mfree((u8 *)pwep, wep_total_len);

		if (ret < 0)
			goto cancel_ps_deny;
	}

	ret = rtw_cfg80211_set_cipher(psecuritypriv, sme->crypto.cipher_group, _FALSE);
	if (ret < 0)
		goto cancel_ps_deny;

	if (sme->crypto.n_akm_suites) {
		ret = rtw_cfg80211_set_key_mgt(psecuritypriv, sme->crypto.akm_suites[0]);
		if (ret < 0)
			goto cancel_ps_deny;
	}
#ifdef CONFIG_8011R
	else {
		/*It could be a connection without RSN IEs*/
		psecuritypriv->rsn_akm_suite_type = 0;
	}
#endif

#ifdef CONFIG_WAPI_SUPPORT
	if (sme->crypto.akm_suites[0] == WLAN_AKM_SUITE_WAPI_PSK)
		padapter->wapiInfo.bWapiPSK = true;
	else if (sme->crypto.akm_suites[0] == WLAN_AKM_SUITE_WAPI_CERT)
		padapter->wapiInfo.bWapiPSK = false;
#endif

	authmode = psecuritypriv->ndisauthtype;
	rtw_set_802_11_authentication_mode(padapter, authmode);

	/* rtw_set_802_11_encryption_mode(padapter, padapter->securitypriv.ndisencryptstatus); */

	/*
	 * cfg80211 set the SSID and the connect's keys before it called this
	 * operation (cfg80211_connect(), net/wireless/sme.c), and keeps them
	 * until a connect result or a disconnect event comes: until then it
	 * answers a connect to another SSID with -EALREADY and a WEP connect
	 * with -EINPROGRESS, without calling the driver. So the join started
	 * below is answered however it ends, on the command thread perhaps
	 * before this operation returns. connect_req, which
	 * rtw_cfg80211_indicate_disconnect() answers with a failed connect
	 * result, is in place before the join starts, and no join starts
	 * without it. The disconnect event held back for the old link's end
	 * above (RTW_CFG80211_BLOCK_DISCON_WHEN_CONNECT) is not held from here
	 * on: what ends now is this connect, and a join that failed while it
	 * was held went unanswered, its connect_req freed with nothing sent.
	 */
	_enter_critical_bh(&pwdev_priv->connect_req_lock, &irqL);

	if (pwdev_priv->connect_req) {
		rtw_wdev_free_connect_req(pwdev_priv);
		RTW_INFO(FUNC_NDEV_FMT" free existing connect_req\n", FUNC_NDEV_ARG(ndev));
	}

	pwdev_priv->connect_req = (struct cfg80211_connect_params *)rtw_malloc(sizeof(*pwdev_priv->connect_req));
	have_req = pwdev_priv->connect_req != NULL;
	if (have_req) {
		/*
		 * Kept only as the sign that a connect waits for its answer.
		 * The request is the caller's, and what it points to (the
		 * SSID, the elements, the keys) is gone when this operation
		 * returns: nothing of it is copied, so no pointer into it is
		 * kept. What a later step needs of it is taken by value here.
		 */
		_rtw_memset(pwdev_priv->connect_req, 0, sizeof(*pwdev_priv->connect_req));
		/* what the request says of the association its join makes: rtw_cfg80211_connect_mfp_required() */
		pwdev_priv->connect_mfp_required = rtw_connect_mfp_bound(sme, pwdev_priv->connect_mfp_bssid);
		/*
		 * and, beside that word, whether the request's own RSN element
		 * names a management group cipher, read from the caller's
		 * elements while they are here: rtw_cfg80211_connect_mfp_cipher()
		 */
		pwdev_priv->connect_mfp_cipher = pwdev_priv->connect_mfp_required && rtw_rsn_names_mgmt_group_cipher(sme->ie, sme->ie_len);
#if (RTW_CFG80211_BLOCK_STA_DISCON_EVENT & RTW_CFG80211_BLOCK_DISCON_WHEN_CONNECT)
		rtw_wdev_set_not_indic_disco(pwdev_priv, 0);
#endif
	}

	_exit_critical_bh(&pwdev_priv->connect_req_lock, &irqL);

	if (!have_req) {
		RTW_WARN(FUNC_NDEV_FMT" alloc connect_req fail\n", FUNC_NDEV_ARG(ndev));
		ret = -ENOMEM;
		goto cancel_ps_deny;
	}

	if (rtw_set_802_11_connect(padapter, (u8 *)sme->bssid, &ndis_ssid) == _FALSE) {
		ret = -1;
		goto cancel_ps_deny;
	}

	RTW_INFO("set ssid:dot11AuthAlgrthm=%d, dot11PrivacyAlgrthm=%d, dot118021XGrpPrivacy=%d\n", psecuritypriv->dot11AuthAlgrthm, psecuritypriv->dot11PrivacyAlgrthm,
		psecuritypriv->dot118021XGrpPrivacy);

cancel_ps_deny:
	rtw_ps_deny_cancel(padapter, PS_DENY_JOIN);

exit:
	RTW_INFO("<=%s, ret %d\n", __FUNCTION__, ret);

#if (RTW_CFG80211_BLOCK_STA_DISCON_EVENT & RTW_CFG80211_BLOCK_DISCON_WHEN_CONNECT)
	rtw_wdev_set_not_indic_disco(pwdev_priv, 0);
#endif

	/*
	 * No join was started, so no result will follow, and the earlier
	 * request's join was called off above: cfg80211 forgets a connect
	 * whose successor fails, so that request's stays unanswered, and
	 * its connect_req goes (the join-abort wait would wait on it). A
	 * driver roam has nothing left to join with: it ends here. If the
	 * old link was ended above with its disconnect event held back, or a
	 * roam was replacing it, cfg80211 still believes in it: say so now.
	 */
	if (ret < 0 && called_off) {
		bool roam_ended = rtw_join_call_off(padapter, true);

		_enter_critical_bh(&pwdev_priv->connect_req_lock, &irqL);
		if (link_ended || roam_ended)
			rtw_cfg80211_link_lost(padapter, false);
		rtw_wdev_free_connect_req(pwdev_priv);
		_exit_critical_bh(&pwdev_priv->connect_req_lock, &irqL);
	}

	/*
	 * And the settings written above wait for a join that will not come:
	 * they go now (rtw_sec_epoch.h), instead of staying in place, with
	 * every later reset void, until the next connect.
	 */
	if (ret < 0 && sec_begun)
		rtw_sec_assoc_abandoned(padapter);

	return ret;
}

static int cfg80211_rtw_disconnect(struct wiphy *wiphy, struct net_device *ndev,
				   u16 reason_code)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);

	RTW_INFO(FUNC_NDEV_FMT" - Start to Disconnect\n", FUNC_NDEV_ARG(ndev));

#if (RTW_CFG80211_BLOCK_STA_DISCON_EVENT & RTW_CFG80211_BLOCK_DISCON_WHEN_DISCONNECT)
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	if (!wiphy->dev.power.is_prepared)
	#endif
		rtw_wdev_set_not_indic_disco(adapter_wdev_data(padapter), 1);
#endif

	/* the join of a connect not answered yet, and a driver roam: under the lock the scan's end reads them */
	rtw_join_call_off(padapter, true);

	/* if(check_fwstate(&padapter->mlmepriv, _FW_LINKED)) */
	{
		_rtw_disconnect(wiphy, ndev);
	}

	/*
	 * A connect that had not got to its join yet ends here too (its scan
	 * and its join were aborted above): its settings do not stay in
	 * place waiting for a join (rtw_sec_epoch.h). A link that was up has
	 * no settings waiting, and its reset is queued as always.
	 */
	rtw_sec_assoc_abandoned(padapter);

#if (RTW_CFG80211_BLOCK_STA_DISCON_EVENT & RTW_CFG80211_BLOCK_DISCON_WHEN_DISCONNECT)
	rtw_wdev_set_not_indic_disco(adapter_wdev_data(padapter), 0);
#endif

	/*
	 * cfg80211 asked for this disconnect: the link it knew of is over for
	 * it, with the event (sent above, unless this kernel wants it held
	 * back here) or without. Nothing is owed for it if a later connect
	 * fails (rtw_cfg80211_link_lost()).
	 */
	{
		struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
		_irqL irqL;

		_enter_critical_bh(&pwdev_priv->connect_req_lock, &irqL);
		pwdev_priv->cfg_link_up = false;
		_exit_critical_bh(&pwdev_priv->connect_req_lock, &irqL);
	}

	RTW_INFO(FUNC_NDEV_FMT" return 0\n", FUNC_NDEV_ARG(ndev));
	return 0;
}

static int cfg80211_rtw_set_txpower(struct wiphy *wiphy,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	struct wireless_dev *wdev,
#endif
#if RTW_SET_TX_POWER_HAS_RADIO_IDX
	int radio_idx,
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 36)) || defined(COMPAT_KERNEL_RELEASE)
	enum nl80211_tx_power_setting type, int mbm)
#else
	enum tx_power_setting type, int dbm)
#endif
{
	_adapter *padapter = wiphy_to_adapter(wiphy);
	struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);
	HAL_DATA_TYPE *pHalData = GET_HAL_DATA(padapter);
	struct rtw_txpwr_user user = { RTW_TXPWR_AUTO, 0 };

	/*
	 * A power in dBm per transmit path (rtw_txpwr_user.h): automatic is
	 * the power the calibration and the power-by-rate table give each
	 * rate, a limit caps it, and a fixed power sets every rate to it.
	 * All three stay under the regulatory limit table when that is on.
	 */
	switch (type) {
	case NL80211_TX_POWER_AUTOMATIC:
		break;
	case NL80211_TX_POWER_LIMITED:
		user.type = RTW_TXPWR_LIMITED;
		break;
	case NL80211_TX_POWER_FIXED:
		user.type = RTW_TXPWR_FIXED;
		break;
	default:
		return -EOPNOTSUPP;
	}
	if (user.type != RTW_TXPWR_AUTO) {
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 36)) || defined(COMPAT_KERNEL_RELEASE)
		user.mbm = mbm;
#else
		user.mbm = dbm * 100;
#endif
		/* far outside what any index reaches, and no overflow in the mapping */
		if (user.mbm < -10000 || user.mbm > 10000)
			return -EINVAL;
		/* a power in dBm maps through the base power of the rate sections */
		if (!phy_txpwr_base_known(padapter))
			return -EOPNOTSUPP;
	}

	/*
	 * A channel switch writes the power indexes of the channel it sets,
	 * from this request: both under the channel lock, so that the indexes
	 * in the chip are those of one request and one channel. A chip that
	 * is not up gets them with its first channel.
	 */
	_enter_critical_mutex_lock(&dvobj->setch_mutex, NULL);
	pHalData->txpwr_user = user;
	if (rtw_is_hw_init_completed(padapter))
		rtw_hal_set_tx_power_level(padapter, pHalData->current_channel);
	_exit_critical_mutex(&dvobj->setch_mutex, NULL);

	RTW_INFO("%s type %d, %d mBm\n", __func__, user.type, user.mbm);
	return 0;
}

static int cfg80211_rtw_get_txpower(struct wiphy *wiphy,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	struct wireless_dev *wdev,
#endif
#if RTW_GET_TX_POWER_HAS_RADIO_IDX
	int radio_idx,
#endif
#if RTW_GET_TX_POWER_HAS_LINK_ID
	unsigned int link_id,
#endif
	int *dbm)
{
	_adapter *padapter = wiphy_to_adapter(wiphy);
	s32 mbm;

	/*
	 * The power in force on the current channel, per transmit path: what
	 * the strongest rate is set to (phy_get_tx_power_mbm()), rounded down.
	 * Not known without a base power: cfg80211 then reports none.
	 */
	if (phy_get_tx_power_mbm(padapter, &mbm) != _SUCCESS)
		return -EOPNOTSUPP;

	*dbm = mbm >= 0 ? mbm / 100 : -((-mbm + 99) / 100);

	return 0;
}

inline bool rtw_cfg80211_pwr_mgmt(_adapter *adapter)
{
	struct rtw_wdev_priv *rtw_wdev_priv = adapter_wdev_data(adapter);
	return rtw_wdev_priv->power_mgmt;
}

/*
 * whether the build has power save to apply: LPS, the only one a station's
 * power save state drives. It decides the default the wiphy advertises, never
 * the answer to a request: cfg80211_rtw_set_power_mgmt() takes "on" in every
 * build
 */
static bool rtw_cfg80211_has_lps(void)
{
#ifdef CONFIG_LPS
	return true;
#else
	return false;
#endif
}

static int cfg80211_rtw_set_power_mgmt(struct wiphy *wiphy,
				       struct net_device *ndev,
				       bool enabled, int timeout)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct rtw_wdev_priv *rtw_wdev_priv = adapter_wdev_data(padapter);

	/* power save is a station's, toward its AP: the vif has none, and must not set the interface's */
	if (rtw_cfg80211_ndev_is_mon_vif(ndev))
		return -EOPNOTSUPP;

	RTW_INFO(FUNC_NDEV_FMT" enabled:%u, timeout:%d\n", FUNC_NDEV_ARG(ndev),
		enabled, timeout);

	rtw_wdev_priv->power_mgmt = enabled;

#ifdef CONFIG_LPS
	if (!enabled)
		rtw_lps_ctrl_wk_cmd(padapter, LPS_CTRL_LEAVE_CFG80211_PWRMGMT, 0);
#endif

	return 0;
}

static void _rtw_set_pmksa(struct net_device *ndev,
	u8 *bssid, u8 *pmkid)
{
	rtw_sec_pmksa_set((_adapter *)rtw_netdev_priv(ndev), bssid, pmkid);
}

/*
 * The association of an SAE join, on the command thread, where the join's
 * end on a timeout runs too (rtw_mlmeext_end_timed_out_join()): it starts
 * only if the join is not aborted (the abort's timer ends it:
 * rtw_join_abort.h), is still in the authentication stage there, and is still
 * the join to the BSS the status was reported for: a join to another BSS
 * that was queued ahead of this command is in its own authentication stage
 * by now.
 */
static void rtw_cfg80211_sae_start_assoc(void *ctx)
{
	_adapter *padapter = (_adapter *)ctx;
	struct mlme_ext_info *pmlmeinfo = &padapter->mlmeextpriv.mlmext_info;

	if (rtw_join_aborted(padapter->mlmeextpriv.join_abort)
		|| !padapter->securitypriv.extauth_asked
		|| !check_fwstate(&padapter->mlmepriv, WIFI_UNDER_LINKING)
		|| !(pmlmeinfo->state & WIFI_FW_AUTH_STATE)
		|| !rtw_sae_status_for_request(padapter->securitypriv.extauth_bssid, get_my_bssid(&pmlmeinfo->network))) {
		RTW_INFO(FUNC_ADPT_FMT" SAE join no longer authenticating, no assoc\n", FUNC_ADPT_ARG(padapter));
		return;
	}

	RTW_PRINT("SAE: auth success, start assoc\n");
	start_clnt_assoc(padapter);
}

/*
 * An SAE join stays in the authentication stage while user space runs the
 * external authentication, and associates once user space reports it a
 * success (rtw_sae_assoc_due()), as nl80211 defines the hand-over: queued
 * to the command thread (rtw_cfg80211_sae_start_assoc()). The PMKSA user
 * space derived is not waited for: it is set after the status or never,
 * and it is only kept, for the next join to this BSS. The status is used
 * once. Called for the status, and for a PMKSA set while a success is
 * still unused, which is the case only if the association could not be
 * queued for the status.
 */
static void rtw_cfg80211_sae_assoc_when_done(_adapter *padapter)
{
	struct security_priv *psecuritypriv = &padapter->securitypriv;
	struct mlme_ext_info *pmlmeinfo = &padapter->mlmeextpriv.mlmext_info;

	if (!rtw_sae_assoc_due(psecuritypriv->extauth_asked,
			psecuritypriv->extauth_status,
			check_fwstate(&padapter->mlmepriv, WIFI_UNDER_LINKING),
			(pmlmeinfo->state & WIFI_FW_AUTH_STATE) != 0))
		return;

	psecuritypriv->extauth_status = WLAN_STATUS_UNSPECIFIED_FAILURE;
	if (rtw_run_in_thread_cmd(padapter, rtw_cfg80211_sae_start_assoc, padapter) != _SUCCESS) {
		/* left for a PMKSA set after it, or for the join timeout */
		psecuritypriv->extauth_status = WLAN_STATUS_SUCCESS;
		RTW_WARN(FUNC_ADPT_FMT" could not queue the SAE association\n", FUNC_ADPT_ARG(padapter));
	}
}

/*
 * The end of an SAE join whose external authentication user space reported
 * failed, on the command thread, as its association is
 * (rtw_cfg80211_sae_start_assoc()): the join ends with the reported status
 * as its result, as one whose authentication the AP refused does, if it is
 * not aborted (the abort's timer ends it and reports that), still in the
 * authentication stage and still the join to the BSS the
 * status was reported for. If the result cannot be queued the stage stays,
 * for the join timer to end (rtw_mlmeext_end_timed_out_join()).
 */
static void rtw_cfg80211_sae_end_join(void *ctx)
{
	_adapter *padapter = (_adapter *)ctx;
	struct security_priv *psecuritypriv = &padapter->securitypriv;
	struct mlme_ext_info *pmlmeinfo = &padapter->mlmeextpriv.mlmext_info;
	u16 status = psecuritypriv->extauth_status;

	if (rtw_join_aborted(padapter->mlmeextpriv.join_abort)
		|| !rtw_sae_join_failed(psecuritypriv->extauth_asked,
			status,
			check_fwstate(&padapter->mlmepriv, WIFI_UNDER_LINKING),
			(pmlmeinfo->state & WIFI_FW_AUTH_STATE) != 0)
		|| !rtw_sae_status_for_request(psecuritypriv->extauth_bssid, get_my_bssid(&pmlmeinfo->network)))
		return;

	RTW_PRINT("SAE: auth failed, status %u: end the join\n", status);
	if (report_join_res(padapter, -1, status) != _FAIL)
		pmlmeinfo->state = WIFI_FW_NULL_STATE;
}

/*
 * A status that is no success ends the join (rtw_sae_join_failed()): queued
 * to the command thread, where the stage is looked at again. status is the
 * one user space reported just now: the stored one also reads as a failure
 * once a success has been used.
 */
static void rtw_cfg80211_sae_fail_when_done(_adapter *padapter, u16 status)
{
	struct mlme_ext_info *pmlmeinfo = &padapter->mlmeextpriv.mlmext_info;

	if (!rtw_sae_join_failed(padapter->securitypriv.extauth_asked,
			status,
			check_fwstate(&padapter->mlmepriv, WIFI_UNDER_LINKING),
			(pmlmeinfo->state & WIFI_FW_AUTH_STATE) != 0))
		return;

	if (rtw_run_in_thread_cmd(padapter, rtw_cfg80211_sae_end_join, padapter) != _SUCCESS)
		RTW_WARN(FUNC_ADPT_FMT" could not queue the end of the SAE join\n", FUNC_ADPT_ARG(padapter));
}

static int cfg80211_rtw_set_pmksa(struct wiphy *wiphy,
				  struct net_device *ndev,
				  struct cfg80211_pmksa *pmksa)
{
	u8	index, blInserted = _FALSE;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct mlme_priv *mlme = &padapter->mlmepriv;
	u8	strZeroMacAddress[ETH_ALEN] = { 0x00 };
	bool sae_auth = rtw_sec_chk_auth_type(padapter, NL80211_AUTHTYPE_SAE);

	/* a PMKSA named by SSID and FILS cache identifier has no BSSID: not kept here */
	if (!pmksa->bssid)
		return -EOPNOTSUPP;
	/* nl80211 sends no set without a PMKID; none is kept without one either */
	if (!pmksa->pmkid)
		return -EINVAL;

	RTW_INFO(FUNC_NDEV_FMT" "MAC_FMT" "KEY_FMT"\n", FUNC_NDEV_ARG(ndev)
		, MAC_ARG(pmksa->bssid), KEY_ARG(pmksa->pmkid));

	if (_rtw_memcmp((u8 *)pmksa->bssid, strZeroMacAddress, ETH_ALEN) == _TRUE)
		return -EINVAL;

	if (check_fwstate(mlme, _FW_LINKED) == _FALSE && !sae_auth) {
		RTW_INFO(FUNC_NDEV_FMT" not set pmksa cause not in linked state\n", FUNC_NDEV_ARG(ndev));
		return -EINVAL;
	}

	_rtw_set_pmksa(ndev, (u8 *)pmksa->bssid, (u8 *)pmksa->pmkid);

	rtw_cfg80211_sae_assoc_when_done(padapter);

	return 0;
}

static int cfg80211_rtw_del_pmksa(struct wiphy *wiphy,
				  struct net_device *ndev,
				  struct cfg80211_pmksa *pmksa)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	int index;

	/* a PMKSA named by SSID and FILS cache identifier has no BSSID: none is kept here */
	if (!pmksa->bssid)
		return -EOPNOTSUPP;

	/* the entry goes by its BSSID; nl80211 may leave the PMKID out of a delete */
	RTW_INFO(FUNC_NDEV_FMT" "MAC_FMT"\n", FUNC_NDEV_ARG(ndev), MAC_ARG(pmksa->bssid));

	index = rtw_sec_pmksa_del(padapter, pmksa->bssid);
	if (index >= 0)
		RTW_INFO(FUNC_NDEV_FMT" clear id:%d\n", FUNC_NDEV_ARG(ndev), index);
	else {
		RTW_INFO(FUNC_NDEV_FMT" do not have matched BSSID\n"
			, FUNC_NDEV_ARG(ndev));
		return -EINVAL;
	}

	return 0;
}

static int cfg80211_rtw_flush_pmksa(struct wiphy *wiphy,
				    struct net_device *ndev)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	rtw_sec_pmksa_flush(padapter);

	return 0;
}

#ifdef CONFIG_AP_MODE
void rtw_cfg80211_indicate_sta_assoc(_adapter *padapter, u8 *pmgmt_frame, uint frame_len)
{
#if !defined(RTW_USE_CFG80211_STA_EVENT) && !defined(COMPAT_KERNEL_RELEASE)
	s32 freq;
	int channel;
	struct wireless_dev *pwdev = padapter->rtw_wdev;
	struct mlme_ext_priv *pmlmeext = &(padapter->mlmeextpriv);
#endif
	struct net_device *ndev = padapter->pnetdev;

	RTW_INFO(FUNC_ADPT_FMT"\n", FUNC_ADPT_ARG(padapter));

#if defined(RTW_USE_CFG80211_STA_EVENT) || defined(COMPAT_KERNEL_RELEASE)
	{
		struct station_info sinfo;
		u8 ie_offset;
		if (get_frame_sub_type(pmgmt_frame) == WIFI_ASSOCREQ)
			ie_offset = _ASOCREQ_IE_OFFSET_;
		else /* WIFI_REASSOCREQ */
			ie_offset = _REASOCREQ_IE_OFFSET_;

		memset(&sinfo, 0, sizeof(sinfo));
		sinfo.filled = STATION_INFO_ASSOC_REQ_IES;
		sinfo.assoc_req_ies = pmgmt_frame + WLAN_HDR_A3_LEN + ie_offset;
		sinfo.assoc_req_ies_len = frame_len - WLAN_HDR_A3_LEN - ie_offset;
		cfg80211_new_sta(RTW_STA_EVENT_DEV(ndev), get_addr2_ptr(pmgmt_frame), &sinfo, GFP_ATOMIC);
	}
#else /* defined(RTW_USE_CFG80211_STA_EVENT) */
	channel = pmlmeext->cur_channel;
	freq = rtw_ch2freq(channel);

	#ifdef COMPAT_KERNEL_RELEASE
	rtw_cfg80211_rx_mgmt(pwdev, freq, 0, pmgmt_frame, frame_len, GFP_ATOMIC);
	#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) && !defined(CONFIG_CFG80211_FORCE_COMPATIBLE_2_6_37_UNDER)
	rtw_cfg80211_rx_mgmt(pwdev, freq, 0, pmgmt_frame, frame_len, GFP_ATOMIC);
	#else /* COMPAT_KERNEL_RELEASE */
	{
		/* to avoid WARN_ON(wdev->iftype != NL80211_IFTYPE_STATION)  when calling cfg80211_send_rx_assoc() */
		#ifndef CONFIG_PLATFORM_MSTAR
		pwdev->iftype = NL80211_IFTYPE_STATION;
		#endif /* CONFIG_PLATFORM_MSTAR */
		RTW_INFO("iftype=%d before call cfg80211_send_rx_assoc()\n", pwdev->iftype);
		rtw_cfg80211_send_rx_assoc(padapter, NULL, pmgmt_frame, frame_len);
		RTW_INFO("iftype=%d after call cfg80211_send_rx_assoc()\n", pwdev->iftype);
		pwdev->iftype = NL80211_IFTYPE_AP;
		/* cfg80211_rx_action(padapter->pnetdev, freq, pmgmt_frame, frame_len, GFP_ATOMIC); */
	}
	#endif /* COMPAT_KERNEL_RELEASE */
#endif /* defined(RTW_USE_CFG80211_STA_EVENT) */

}

void rtw_cfg80211_indicate_sta_disassoc(_adapter *padapter, const u8 *da, unsigned short reason)
{
#if !defined(RTW_USE_CFG80211_STA_EVENT) && !defined(COMPAT_KERNEL_RELEASE)
	s32 freq;
	int channel;
	u8 *pmgmt_frame;
	uint frame_len;
	struct rtw_ieee80211_hdr *pwlanhdr;
	unsigned short *fctrl;
	u8 mgmt_buf[128] = {0};
	struct mlme_ext_priv	*pmlmeext = &(padapter->mlmeextpriv);
	struct mlme_ext_info	*pmlmeinfo = &(pmlmeext->mlmext_info);
	struct wireless_dev *wdev = padapter->rtw_wdev;
#endif
	struct net_device *ndev = padapter->pnetdev;

	RTW_INFO(FUNC_ADPT_FMT"\n", FUNC_ADPT_ARG(padapter));

#if defined(RTW_USE_CFG80211_STA_EVENT) || defined(COMPAT_KERNEL_RELEASE)
	cfg80211_del_sta(RTW_DEL_STA_EVENT_DEV(ndev), da, GFP_ATOMIC);
#else /* defined(RTW_USE_CFG80211_STA_EVENT) */
	channel = pmlmeext->cur_channel;
	freq = rtw_ch2freq(channel);

	pmgmt_frame = mgmt_buf;
	pwlanhdr = (struct rtw_ieee80211_hdr *)pmgmt_frame;

	fctrl = &(pwlanhdr->frame_ctl);
	*(fctrl) = 0;

	_rtw_memcpy(pwlanhdr->addr1, adapter_mac_addr(padapter), ETH_ALEN);
	_rtw_memcpy(pwlanhdr->addr2, da, ETH_ALEN);
	_rtw_memcpy(pwlanhdr->addr3, get_my_bssid(&(pmlmeinfo->network)), ETH_ALEN);

	/* the frame goes to cfg80211, not to the xmit path: no attribute to number */
	SetSeqNum(pwlanhdr, rtw_seq_next(&pmlmeext->mgnt_seq));
	set_frame_sub_type(pmgmt_frame, WIFI_DEAUTH);

	pmgmt_frame += sizeof(struct rtw_ieee80211_hdr_3addr);
	frame_len = sizeof(struct rtw_ieee80211_hdr_3addr);

	reason = cpu_to_le16(reason);
	pmgmt_frame = rtw_set_fixed_ie(pmgmt_frame, _RSON_CODE_ , (unsigned char *)&reason, &frame_len);

	#ifdef COMPAT_KERNEL_RELEASE
	rtw_cfg80211_rx_mgmt(wdev, freq, 0, mgmt_buf, frame_len, GFP_ATOMIC);
	#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) && !defined(CONFIG_CFG80211_FORCE_COMPATIBLE_2_6_37_UNDER)
	rtw_cfg80211_rx_mgmt(wdev, freq, 0, mgmt_buf, frame_len, GFP_ATOMIC);
	#else /* COMPAT_KERNEL_RELEASE */
	cfg80211_send_disassoc(padapter->pnetdev, mgmt_buf, frame_len);
	/* cfg80211_rx_action(padapter->pnetdev, freq, mgmt_buf, frame_len, GFP_ATOMIC); */
	#endif /* COMPAT_KERNEL_RELEASE */
#endif /* defined(RTW_USE_CFG80211_STA_EVENT) */
}

/*
 * What the monitor vif receives goes by the mode of the adapter's interface
 * (rtw_mon_vif_rx_of()): every frame while that is in monitor mode
 * (rtw_mon_vif_rx()), what the receive filter opened for it lets in while it
 * is a station (rtw_mon_sniff.h: no frames with an FCS error, and no other
 * BSS's beacons while the station is linked), nothing in any other mode,
 * where it only transmits. A capture on the vif would then thin out or wait
 * in silence, so the kernel log says it: when the vif is brought up beside
 * an interface that is not in monitor mode, and when a change of the
 * interface's mode changes what the vif receives, under a vif that is up.
 * One line per change, at the level the driver always prints. Rate-limited
 * with a budget of its own in case something switches the mode in a loop:
 * beyond ten lines in five seconds the log says how many were held back,
 * and the last change may be among them.
 */
static void rtw_mon_vif_say(struct net_device *mon, _adapter *padapter, bool receives)
{
#ifdef CONFIG_RTW_DEBUG
	static DEFINE_RATELIMIT_STATE(rs, 5 * HZ, 10);

	if (rtw_drv_log_level < _DRV_ALWAYS_ || !__ratelimit(&rs))
		return;

	switch (rtw_mon_vif_rx_of(receives, MLME_IS_STA(padapter))) {
	case RTW_MON_VIF_RX_ALL:
		RTW_PRINT(NDEV_FMT" receives every frame: "NDEV_FMT" is in monitor mode\n",
			  NDEV_ARG(mon), NDEV_ARG(padapter->pnetdev));
		break;
	case RTW_MON_VIF_RX_STA:
		RTW_PRINT(NDEV_FMT" receives beside the station "NDEV_FMT
			  ": no frames with an FCS error, no other BSS's beacons while it is linked\n",
			  NDEV_ARG(mon), NDEV_ARG(padapter->pnetdev));
		break;
	default:
		RTW_PRINT(NDEV_FMT" transmits only: it receives while "NDEV_FMT" is a station or in monitor mode\n",
			  NDEV_ARG(mon), NDEV_ARG(padapter->pnetdev));
		break;
	}
#endif
}

/*
 * A change of the mode of the adapter's interface changed what its vif
 * receives; @monitor: the interface is in monitor mode now.
 */
void rtw_cfg80211_mon_vif_primary_mode(_adapter *padapter, bool monitor)
{
	struct net_device *mon;

	rcu_read_lock();
	mon = rcu_dereference(adapter_wdev_data(padapter)->pmon_ndev);
	if (mon && netif_running(mon))
		rtw_mon_vif_say(mon, padapter, monitor);
	rcu_read_unlock();
}

static int rtw_cfg80211_monitor_if_open(struct net_device *ndev)
{
	int ret = 0;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);

	RTW_INFO("%s\n", __func__);

	/*
	 * It takes and sends frames only while the radio is on. Power saving
	 * entered before it came up (IPS powered the radio down, LPS dozes)
	 * is left here, ahead of its command below, which the chip would not
	 * get while powered down; from here on the IPS and LPS checks see it
	 * up and do not enter again (rtw_pwr_mon_up()). A vif of an interface
	 * that is down takes no frames: bringing the interface up powers the
	 * radio.
	 */
	if (padapter->netif_up)
		rtw_pwr_wakeup(padapter);

	if (!MLME_IS_MONITOR(padapter))
		rtw_mon_vif_say(ndev, padapter, false);

	rtw_netif_start_queue(ndev);

	/* up: if it asked for frames with an FCS error, the MAC is asked now */
	rtw_cfg80211_mon_crc_err_sync(padapter);

	return ret;
}

static int rtw_cfg80211_monitor_if_close(struct net_device *ndev)
{
	int ret = 0;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);

	RTW_INFO("%s\n", __func__);

	/*
	 * This netdev may be unregistered and freed next: none of the frames
	 * that wait may point to it then. The ones on the queue are dropped
	 * here, with the xmit tasklet kept out; a transmit that is still under
	 * way finds the netdev closing and leaves none
	 * (rtw_mon_pend_add()).
	 */
	rtw_mon_pend_purge(padapter, ndev);

	/* down: its flag asks the MAC for no frames with an FCS error until it is up again */
	rtw_cfg80211_mon_crc_err_sync(padapter);

	return ret;
}

/*
 * Raw injection through a monitor vif (iw ... interface add ... type
 * monitor) takes the same bounded entry as a monitor-mode interface.
 * ndo_start_xmit: the exact netdev_tx_t prototype keeps kCFI kernels from
 * trapping on the call.
 *
 * No radar test here, as on a monitor-mode interface: whoever injects on a
 * radar channel watches for radar. While an access point of this adapter
 * runs its channel availability check the transmit queues are paused
 * (rtw_dfs_rd_enable()), so a frame injected then is held in the MAC and
 * goes out when the check ends: nothing is on air during the check.
 */
static netdev_tx_t rtw_cfg80211_monitor_if_xmit_entry(struct sk_buff *skb, struct net_device *ndev)
{
	return rtw_monitor_xmit_entry(skb, ndev);
}

/*
 * The vif counts in its netdev's own statistics, except the frames that
 * were not sent: those are counted in more than one context at a time
 * (xmit_priv.mon_vif_tx_drop).
 */
static struct net_device_stats *rtw_cfg80211_monitor_if_get_stats(struct net_device *ndev)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);

	ndev->stats.tx_dropped = atomic_long_read(&padapter->xmitpriv.mon_vif_tx_drop);
	return &ndev->stats;
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 2, 0))
static void rtw_cfg80211_monitor_if_set_multicast_list(struct net_device *ndev)
{
	RTW_INFO("%s\n", __func__);
}
#endif
/*
 * The vif's address is its netdev's and nothing more: a frame injected
 * through the vif goes out as it was given. A request to set it sets it, by
 * the kernel's rules for an Ethernet address (not while the netdev is up, a
 * valid unicast address).
 */
static int rtw_cfg80211_monitor_if_set_mac_address(struct net_device *ndev, void *addr)
{
	return eth_mac_addr(ndev, addr);
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29))
static const struct net_device_ops rtw_cfg80211_monitor_if_ops = {
	.ndo_open = rtw_cfg80211_monitor_if_open,
	.ndo_stop = rtw_cfg80211_monitor_if_close,
	.ndo_start_xmit = rtw_cfg80211_monitor_if_xmit_entry,
	.ndo_get_stats = rtw_cfg80211_monitor_if_get_stats,
	#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 2, 0))
	.ndo_set_multicast_list = rtw_cfg80211_monitor_if_set_multicast_list,
	#endif
	.ndo_set_mac_address = rtw_cfg80211_monitor_if_set_mac_address,
};
#endif

static int rtw_cfg80211_add_monitor_if(_adapter *padapter, char *name, struct net_device **ndev)
{
	int ret = 0;
	struct net_device *mon_ndev = NULL;
	struct wireless_dev *mon_wdev = NULL;
	struct rtw_netdev_priv_indicator *pnpi;
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);

	ASSERT_RTNL();

	if (!name) {
		RTW_INFO(FUNC_ADPT_FMT" without specific name\n", FUNC_ADPT_ARG(padapter));
		ret = -EINVAL;
		goto out;
	}

	/*
	 * The interface this vif would be added to is being unregistered
	 * (rtw_wdev_unregister() closed it, under the RTNL this request
	 * holds). The wiphy is still there for a moment and takes requests,
	 * but a vif added now would stay registered with an adapter that is
	 * freed next.
	 */
	if (pwdev_priv->mon_vif_closed) {
		RTW_INFO(FUNC_ADPT_FMT" is being unregistered: no monitor interface\n", FUNC_ADPT_ARG(padapter));
		ret = -ENODEV;
		goto out;
	}

	if (rcu_access_pointer(pwdev_priv->pmon_ndev)) {
		RTW_INFO(FUNC_ADPT_FMT" monitor interface exist: %s\n",
			FUNC_ADPT_ARG(padapter), pwdev_priv->ifname_mon);
		ret = -EBUSY;
		goto out;
	}

	mon_ndev = alloc_etherdev(sizeof(struct rtw_netdev_priv_indicator));
	if (!mon_ndev) {
		RTW_INFO(FUNC_ADPT_FMT" allocate ndev fail\n", FUNC_ADPT_ARG(padapter));
		ret = -ENOMEM;
		goto out;
	}

	mon_ndev->type = ARPHRD_IEEE80211_RADIOTAP;
	strscpy(mon_ndev->name, name, sizeof(mon_ndev->name));

	/*
	 * mac80211 gives its monitor interfaces the wiphy's address; a netdev
	 * allocated here has none until one is set. The monitor interface takes
	 * the adapter's address, set the way rtw_os_ndev_init() sets it on the
	 * adapter's other netdevs (os_dep/linux/os_intfs.c).
	 */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 17, 0))
	eth_hw_addr_set(mon_ndev, adapter_mac_addr(padapter));
#else
	_rtw_memcpy(mon_ndev->dev_addr, adapter_mac_addr(padapter), ETH_ALEN);
#endif

	/*
	 * No qdisc, as on a mac80211 interface: the transmit entry never
	 * stops this queue or hands a frame back, it keeps the frames it has
	 * no room for (rtw_mon_pend_add()), so a qdisc would have nothing to
	 * hold, only a policy of its own to drop by. The primary interface
	 * keeps its qdisc: it is a station most of the time.
	 */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 3, 0))
	mon_ndev->priv_flags |= IFF_NO_QUEUE;
#else
	mon_ndev->tx_queue_len = 0;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29))
	mon_ndev->netdev_ops = &rtw_cfg80211_monitor_if_ops;
#else
	mon_ndev->open = rtw_cfg80211_monitor_if_open;
	mon_ndev->stop = rtw_cfg80211_monitor_if_close;
	mon_ndev->hard_start_xmit = rtw_cfg80211_monitor_if_xmit_entry;
	mon_ndev->get_stats = rtw_cfg80211_monitor_if_get_stats;
	mon_ndev->set_mac_address = rtw_cfg80211_monitor_if_set_mac_address;
#endif

	pnpi = netdev_priv(mon_ndev);
	pnpi->priv = padapter;
	pnpi->sizeof_priv = sizeof(_adapter);
	/* a new netdev starts at zero; the vif before it is gone, with whatever counted for it */
	atomic_long_set(&padapter->xmitpriv.mon_vif_tx_drop, 0);

	/*  wdev */
	mon_wdev = (struct wireless_dev *)rtw_zmalloc(sizeof(struct wireless_dev));
	if (!mon_wdev) {
		RTW_INFO(FUNC_ADPT_FMT" allocate mon_wdev fail\n", FUNC_ADPT_ARG(padapter));
		ret = -ENOMEM;
		goto out;
	}

	mon_wdev->wiphy = padapter->rtw_wdev->wiphy;
	mon_wdev->netdev = mon_ndev;
	mon_wdev->iftype = NL80211_IFTYPE_MONITOR;
	mon_ndev->ieee80211_ptr = mon_wdev;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0))
	/*
	 * nl80211 calls add_virtual_intf with the wiphy mutex held; plain
	 * register_netdevice() makes cfg80211's NETDEV_REGISTER notifier take
	 * that mutex again and the task deadlocks holding the RTNL.
	 */
	ret = cfg80211_register_netdevice(mon_ndev);
#else
	ret = register_netdevice(mon_ndev);
#endif
	if (ret)
		goto out;

	/*
	 * Install the destructor only once registered: register_netdevice()
	 * runs it on its own error paths, and the out: path below frees the
	 * ndev and wdev itself.
	 */
#if (LINUX_VERSION_CODE > KERNEL_VERSION(4, 11, 8))
	mon_ndev->priv_destructor = rtw_ndev_destructor;
#else
	mon_ndev->destructor = rtw_ndev_destructor;
#endif

	rcu_assign_pointer(pwdev_priv->pmon_ndev, mon_ndev);
	*ndev = mon_ndev;
	strscpy(pwdev_priv->ifname_mon, name, sizeof(pwdev_priv->ifname_mon));

out:
	if (ret && mon_wdev) {
		rtw_mfree((u8 *)mon_wdev, sizeof(struct wireless_dev));
		mon_wdev = NULL;
	}

	if (ret && mon_ndev) {
		free_netdev(mon_ndev);
		*ndev = mon_ndev = NULL;
	}

	return ret;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
static struct wireless_dev *
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38)) || defined(COMPAT_KERNEL_RELEASE)
static struct net_device *
#else
static int
#endif
	cfg80211_rtw_add_virtual_intf(
		struct wiphy *wiphy,
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 7, 0))
		const char *name,
		#else
		char *name,
		#endif
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 1, 0))
		unsigned char name_assign_type,
		#endif
		enum nl80211_iftype type,
		#if (LINUX_VERSION_CODE < KERNEL_VERSION(4, 12, 0))
		u32 *flags,
		#endif
		struct vif_params *params)
{
	int ret = 0;
	struct wireless_dev *wdev = NULL;
	struct net_device *ndev = NULL;
	_adapter *padapter;
	struct dvobj_priv *dvobj = wiphy_to_dvobj(wiphy);
	bool mntr_given = false;
	u32 mntr = 0;

	/* the monitor flags of the request, as in cfg80211_rtw_change_iface() */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 12, 0))
	if (params && (params->flags & MONITOR_FLAG_CHANGED)) {
		mntr_given = true;
		mntr = params->flags;
	}
#else
	if (flags) {
		mntr_given = true;
		mntr = *flags;
	}
#endif

	rtw_set_rtnl_lock_holder(dvobj, current);
#if defined(RTW_SINGLE_WIPHY) && (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0))
	/* nl80211 holds this wiphy's mutex; every netdev here belongs to it */
	dvobj->rtnl_holder_has_wiphy = 1;
#endif

	RTW_INFO(FUNC_WIPHY_FMT" name:%s, type:%d\n", FUNC_WIPHY_ARG(wiphy), name, type);

	/*
	 * The teardown has started: rtw_os_ndevs_unregister() closed the
	 * interfaces under the RTNL this request holds, and its loop reads
	 * the pool without RTNL. An interface added now could stay registered
	 * on an adapter that is freed next.
	 */
	if (dvobj->ndevs_closed) {
		RTW_INFO(FUNC_WIPHY_FMT" device going away: no interface added\n", FUNC_WIPHY_ARG(wiphy));
		ret = -ENODEV;
		goto exit;
	}

	switch (type) {
	case NL80211_IFTYPE_MONITOR:
		padapter = wiphy_to_adapter(wiphy); /* TODO: get ap iface ? */
		ret = rtw_cfg80211_add_monitor_if(padapter, (char *)name, &ndev);
		if (ret == 0) {
			wdev = ndev->ieee80211_ptr;
			/* a new vif: the flags it is given, or none */
			rtw_cfg80211_mon_fcsfail(padapter, RTW_MON_FCSFAIL_VIF, true, false, mntr_given, mntr);
			rtw_cfg80211_mon_crc_err_sync(padapter);
		}
		break;

#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
	case NL80211_IFTYPE_P2P_CLIENT:
	case NL80211_IFTYPE_P2P_GO:
#endif
	case NL80211_IFTYPE_STATION:
	case NL80211_IFTYPE_AP:
#ifdef CONFIG_RTW_MESH
	case NL80211_IFTYPE_MESH_POINT:
#endif
#if !defined(RTW_SINGLE_WIPHY)
		/*
		 * Each adapter owns its wiphy here, so a netdev of another
		 * adapter means registering that adapter's wiphy from inside this
		 * op: wiphy_register() takes RTNL, which nl80211 holds for the op
		 * (self-deadlock), and the netdev would not be on the wiphy that
		 * nl80211 asked for. The probe registers every adapter's netdev,
		 * so an unregistered one is only found while the probe or the
		 * teardown is part way through them, and taking it would race
		 * them. Refused, as cfg80211_rtw_del_virtual_intf() refuses to
		 * delete one.
		 */
		RTW_INFO(FUNC_WIPHY_FMT" refuse to add a netdev that needs a wiphy of its own\n", FUNC_WIPHY_ARG(wiphy));
		ret = -EOPNOTSUPP;
		break;
#else
		/*
		 * One wiphy for all adapters: the probe registers it before the
		 * primary adapter's netdev. Until that netdev is registered, the
		 * pool would hand out the primary adapter itself, its netdev
		 * allocated again under the probe: refused. In the teardown
		 * this flag is not enough: it is cleared only at the end of the
		 * primary adapter's unregistration, and the teardown reads the
		 * other adapters' flags without RTNL. ndevs_closed above refuses
		 * a request there.
		 */
		if (!dvobj_get_primary_adapter(dvobj)->registered) {
			RTW_INFO(FUNC_WIPHY_FMT" primary adapter not registered: no interface added\n",
				FUNC_WIPHY_ARG(wiphy));
			ret = -ENODEV;
			break;
		}
		padapter = dvobj_get_unregisterd_adapter(dvobj);
		if (!padapter) {
			RTW_WARN("adapter pool empty!\n");
			ret = -ENODEV;
			break;
		}
		if (rtw_os_ndev_init(padapter, name) != _SUCCESS) {
			RTW_WARN("ndev init fail!\n");
			ret = -ENODEV;
			break;
		}
		#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
		if (type == NL80211_IFTYPE_P2P_CLIENT || type == NL80211_IFTYPE_P2P_GO)
			rtw_p2p_enable(padapter, P2P_ROLE_DEVICE);
		#endif
		ndev = padapter->pnetdev;
		wdev = ndev->ieee80211_ptr;
		break;
#endif

#if defined(CONFIG_P2P) && defined(RTW_DEDICATED_P2P_DEVICE)
	case NL80211_IFTYPE_P2P_DEVICE:
		ret = rtw_pd_iface_alloc(wiphy, name, &wdev);
		break;
#endif

	case NL80211_IFTYPE_ADHOC:
	case NL80211_IFTYPE_AP_VLAN:
	case NL80211_IFTYPE_WDS:
	default:
		ret = -ENODEV;
		RTW_INFO("Unsupported interface type\n");
		break;
	}

exit:
	if (ndev)
		RTW_INFO(FUNC_WIPHY_FMT" ndev:%p, ret:%d\n", FUNC_WIPHY_ARG(wiphy), ndev, ret);
	else
		RTW_INFO(FUNC_WIPHY_FMT" wdev:%p, ret:%d\n", FUNC_WIPHY_ARG(wiphy), wdev, ret);

	dvobj->rtnl_holder_has_wiphy = 0;
	rtw_set_rtnl_lock_holder(dvobj, NULL);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	return wdev ? wdev : ERR_PTR(ret);
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38)) || defined(COMPAT_KERNEL_RELEASE)
	return ndev ? ndev : ERR_PTR(ret);
#else
	return ret;
#endif
}

static int cfg80211_rtw_del_virtual_intf(struct wiphy *wiphy,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	struct wireless_dev *wdev
#else
	struct net_device *ndev
#endif
)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	struct net_device *ndev = wdev_to_ndev(wdev);
#endif
	int ret = 0;
	struct dvobj_priv *dvobj = wiphy_to_dvobj(wiphy);
	_adapter *adapter;
	struct rtw_wdev_priv *pwdev_priv;

	rtw_set_rtnl_lock_holder(dvobj, current);
#if defined(RTW_SINGLE_WIPHY) && (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0))
	/* nl80211 holds this wiphy's mutex; every netdev here belongs to it */
	dvobj->rtnl_holder_has_wiphy = 1;
#endif

	if (ndev) {
		adapter = (_adapter *)rtw_netdev_priv(ndev);
		pwdev_priv = adapter_wdev_data(adapter);

		if (ndev == rcu_access_pointer(pwdev_priv->pmon_ndev)) {
			/*
			 * Cleared before the netdev is unregistered: the receive
			 * path reads it under RCU (rtw_mon_vif_rx()), and
			 * unregistering waits for those readers.
			 */
			RCU_INIT_POINTER(pwdev_priv->pmon_ndev, NULL);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0))
			/* wiphy mutex held, see rtw_cfg80211_add_monitor_if() */
			cfg80211_unregister_netdevice(ndev);
#else
			unregister_netdevice(ndev);
#endif
			pwdev_priv->ifname_mon[0] = '\0';
			/* its monitor flags go with it */
			rtw_cfg80211_mon_fcsfail(adapter, RTW_MON_FCSFAIL_VIF, false, true, false, 0);
			rtw_cfg80211_mon_crc_err_sync(adapter);
			RTW_INFO(FUNC_NDEV_FMT" remove monitor ndev\n", FUNC_NDEV_ARG(ndev));
		} else {
#if !defined(RTW_SINGLE_WIPHY)
			/*
			 * Each adapter owns its wiphy here, and unregistering the
			 * netdev also unregisters that wiphy: from inside an nl80211
			 * op on it (RTNL and wiphy mutex held) that deadlocks and
			 * frees the rdev under nl80211. Only the monitor vif can go.
			 * nl80211 has already closed the netdev at this point, so it
			 * stays down after the refusal.
			 */
			RTW_INFO(FUNC_NDEV_FMT" refuse to delete a wiphy's own netdev\n", FUNC_NDEV_ARG(ndev));
			ret = -EOPNOTSUPP;
			goto exit;
#else
			/*
			 * The teardown has started (rtw_os_ndevs_unregister() closed
			 * the interfaces under the RTNL this request holds): its loop
			 * may have read this adapter as registered without RTNL and
			 * unregisters the netdev itself. Unregistered here too, it
			 * would be unregistered twice.
			 */
			if (dvobj->ndevs_closed) {
				RTW_INFO(FUNC_NDEV_FMT" device going away: the teardown unregisters it\n",
					FUNC_NDEV_ARG(ndev));
				ret = -ENODEV;
				goto exit;
			}
			RTW_INFO(FUNC_NDEV_FMT" unregister ndev\n", FUNC_NDEV_ARG(ndev));
			rtw_os_ndev_unregister(adapter);
#endif
		}
	} else
#if defined(CONFIG_P2P) && defined(RTW_DEDICATED_P2P_DEVICE)
	if (wdev->iftype == NL80211_IFTYPE_P2P_DEVICE) {
		if (wdev == wiphy_to_pd_wdev(wiphy))
			rtw_pd_iface_free(wiphy);
		else {
			RTW_ERR(FUNC_WIPHY_FMT" unknown P2P Device wdev:%p\n", FUNC_WIPHY_ARG(wiphy), wdev);
			rtw_warn_on(1);
		}
	} else
#endif
	{
		ret = -EINVAL;
		goto exit;
	}

exit:
	dvobj->rtnl_holder_has_wiphy = 0;
	rtw_set_rtnl_lock_holder(dvobj, NULL);
	return ret;
}

/*
 * ch: the channel the BSS is on, as user space gave it beside the beacon
 * or as the running BSS has it (0: not known). A beacon names its channel
 * in a DS parameter set or in an HT operation element. One with neither (a
 * 5 GHz beacon without HT, or a head made by hand for "iw ap start") made
 * the driver choose a channel of its own, whatever frequency was asked
 * for: such a beacon gets a DS parameter set with ch.
 */
static int rtw_add_beacon(_adapter *adapter, const u8 *head, size_t head_len, const u8 *tail, size_t tail_len, u8 ch)
{
	int ret = 0;
	u8 *pbuf = NULL;
	uint len, wps_ielen = 0;
	uint p2p_ielen = 0;
	u8 got_p2p_ie = _FALSE;
	struct mlme_priv *pmlmepriv = &(adapter->mlmepriv);
	/* struct sta_priv *pstapriv = &padapter->stapriv; */


	RTW_INFO("%s beacon_head_len=%zu, beacon_tail_len=%zu\n", __FUNCTION__, head_len, tail_len);


	if (check_fwstate(pmlmepriv, WIFI_AP_STATE) != _TRUE)
		return -EINVAL;

	if (head_len < 24)
		return -EINVAL;
	/* the 12 bytes of fixed fields behind the header are read below */
	if (head_len + tail_len < 24 + _FIXED_IE_LENGTH_)
		return -EINVAL;

	#ifdef CONFIG_FW_HANDLE_TXBCN
	if (!rtw_ap_nums_check(adapter)) {
		RTW_ERR(FUNC_ADPT_FMT"failed, con't support over %d BCN\n", FUNC_ADPT_ARG(adapter), CONFIG_LIMITED_AP_NUM);
		return -EINVAL;
	}
	#endif /*CONFIG_FW_HANDLE_TXBCN*/

	pbuf = rtw_zmalloc(head_len + tail_len);
	if (!pbuf)
		return -ENOMEM;


	/* _rtw_memcpy(&pstapriv->max_num_sta, param->u.bcn_ie.reserved, 2); */

	/* if((pstapriv->max_num_sta>NUM_STA) || (pstapriv->max_num_sta<=0)) */
	/*	pstapriv->max_num_sta = NUM_STA; */


	_rtw_memcpy(pbuf, (void *)head + 24, head_len - 24); /* 24=beacon header len. */
	_rtw_memcpy(pbuf + head_len - 24, (void *)tail, tail_len);

	len = head_len + tail_len - 24;

	/* check wps ie if inclued */
	if (rtw_get_wps_ie(pbuf + _FIXED_IE_LENGTH_, len - _FIXED_IE_LENGTH_, NULL, &wps_ielen))
		RTW_INFO("add bcn, wps_ielen=%d\n", wps_ielen);

#ifdef CONFIG_P2P
	if (adapter->wdinfo.driver_interface == DRIVER_CFG80211) {
		/* check p2p if enable */
		if (rtw_get_p2p_ie(pbuf + _FIXED_IE_LENGTH_, len - _FIXED_IE_LENGTH_, NULL, &p2p_ielen)) {
			struct wifidirect_info *pwdinfo = &(adapter->wdinfo);

			RTW_INFO("got p2p_ie, len=%d\n", p2p_ielen);

			got_p2p_ie = _TRUE;

			if (rtw_p2p_chk_state(pwdinfo, P2P_STATE_NONE)) {
				RTW_INFO("Enable P2P function for the first time\n");
				rtw_p2p_enable(adapter, P2P_ROLE_GO);

				adapter->stapriv.expire_to = 3; /* 3x2 = 6 sec in p2p mode */
			} else {
				RTW_INFO("enter GO Mode, p2p_ielen=%d\n", p2p_ielen);

				rtw_p2p_set_role(pwdinfo, P2P_ROLE_GO);
				rtw_p2p_set_state(pwdinfo, P2P_STATE_GONEGO_OK);
				pwdinfo->intent = 15;
			}
		}
	}
#endif /* CONFIG_P2P */

	/* pbss_network->IEs will not include p2p_ie, wfd ie */
	rtw_ies_remove_ie(pbuf, &len, _BEACON_IE_OFFSET_, _VENDOR_SPECIFIC_IE_, P2P_OUI, 4);
	rtw_ies_remove_ie(pbuf, &len, _BEACON_IE_OFFSET_, _VENDOR_SPECIFIC_IE_, WFD_OUI, 4);

	if (ch) {
		u8 ie_ch, ie_bw, ie_offset;

		rtw_ies_get_chbw(pbuf + _BEACON_IE_OFFSET_, len - _BEACON_IE_OFFSET_, &ie_ch, &ie_bw, &ie_offset, 1, 1);
		if (ie_ch == 0) {
			/*
			 * The buffer has the 24 bytes of the header to spare. A
			 * beacon the element would leave without room in a
			 * network for the TIM put in later stays as it is and
			 * starts as it did before.
			 */
			const u8 ds[] = { _DSSET_IE_, 1, ch };
			u32 room = rtw_min(head_len + tail_len, (size_t)MAX_IE_SZ) - _BEACON_IE_OFFSET_;
			u32 n;

			room = rtw_bcn_room_keep_tim(pbuf + _BEACON_IE_OFFSET_, len - _BEACON_IE_OFFSET_, room);
			n = rtw_bcn_ie_put(pbuf + _BEACON_IE_OFFSET_, len - _BEACON_IE_OFFSET_
				, room, ds, sizeof(ds));

			if (n)
				len = _BEACON_IE_OFFSET_ + n;
		}
	}

	if (rtw_check_beacon_data(adapter, pbuf,  len) == _SUCCESS) {
#ifdef CONFIG_P2P
		/* check p2p if enable */
		if (got_p2p_ie == _TRUE) {
			struct mlme_ext_priv *pmlmeext = &adapter->mlmeextpriv;
			struct wifidirect_info *pwdinfo = &(adapter->wdinfo);
			pwdinfo->operating_channel = pmlmeext->cur_channel;
		}
#endif /* CONFIG_P2P */
		ret = 0;
	} else
		ret = -EINVAL;


	rtw_mfree(pbuf, head_len + tail_len);

	return ret;
}

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 4, 0)) && !defined(COMPAT_KERNEL_RELEASE)
static int cfg80211_rtw_add_beacon(struct wiphy *wiphy, struct net_device *ndev,
		struct beacon_parameters *info)
{
	int ret = 0;
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	if (rtw_cfg80211_sync_iftype(adapter) != _SUCCESS) {
		ret = -ENOTSUPP;
		goto exit;
	}
	/* the BSS's security settings are written from here: as in the start_ap variant below */
	rtw_sec_next_setting(adapter);
	rtw_mi_scan_abort(adapter, _TRUE);
	rtw_mi_buddy_set_scan_deny(adapter, 300);
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 7, 0)
	ret = rtw_add_beacon(adapter, info->beacon.head, info->beacon.head_len, info->beacon.tail, info->beacon.tail_len, 0);
#else
	ret = rtw_add_beacon(adapter, info->head, info->head_len, info->tail, info->tail_len, 0);
#endif
	/* the BSS did not start: its settings do not stay in place (rtw_sec_epoch.h) */
	if (ret)
		rtw_sec_assoc_abandoned(adapter);

exit:
	return ret;
}

static int cfg80211_rtw_set_beacon(struct wiphy *wiphy, struct net_device *ndev,
		struct beacon_parameters *info)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);
	struct mlme_ext_priv *pmlmeext = &(adapter->mlmeextpriv);

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	pmlmeext->bstart_bss = _TRUE;

	cfg80211_rtw_add_beacon(wiphy, ndev, info);

	return 0;
}

static int	cfg80211_rtw_del_beacon(struct wiphy *wiphy, struct net_device *ndev)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	/*
	 * The stop is the command thread's, waited for, or made in place when
	 * no command thread runs (rtw_leave_ap_mode()). One that was not made
	 * with the thread running (not queued, or its turn did not come in time
	 * and it was taken back: it never runs later) is answered as not made:
	 * cfg80211 keeps the AP it could not stop, and the next stop or mode
	 * change finds it. Answered as made, the BSS went on beaconing and
	 * serving its stations under its keys with nobody knowing of it.
	 */
	if (!rtw_leave_ap_mode(adapter, Ndis802_11Infrastructure))
		return -EBUSY;
	return 0;
}
#else
static int cfg80211_rtw_start_ap(struct wiphy *wiphy, struct net_device *ndev,
		struct cfg80211_ap_settings *settings)
{
	int ret = 0;
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);
	u8 ch = 0;

	RTW_INFO(FUNC_NDEV_FMT" hidden_ssid:%d, auth_type:%d\n", FUNC_NDEV_ARG(ndev),
		settings->hidden_ssid, settings->auth_type);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	if (settings->chandef.chan)
		ch = (u8)ieee80211_frequency_to_channel(settings->chandef.chan->center_freq);
#endif

	if (rtw_cfg80211_sync_iftype(adapter) != _SUCCESS) {
		ret = -ENOTSUPP;
		goto exit;
	}

	/*
	 * The BSS's security settings are written from here. A station link
	 * that the change to AP mode ended has queued the reset of the
	 * security state behind its own commands; run after these writes it
	 * would clear them. It runs before the first of them instead
	 * (rtw_sec_epoch.h): here, or at the static WEP key hostapd set before
	 * this start (rtw_cfg80211_ap_set_encryption()), whose key this start
	 * is one more setting of and must not clear.
	 */
	rtw_sec_next_setting(adapter);

	/*
	Kernel < v5.1, the auth_type set as NL80211_AUTHTYPE_AUTOMATIC.
	if the AKM SAE in the RSN IE, we have to update the auth_type for SAE
	in rtw_check_beacon_data().
	*/
	rtw_cfg80211_set_auth_type(&adapter->securitypriv, settings->auth_type);

	rtw_mi_scan_abort(adapter, _TRUE);
	rtw_mi_buddy_set_scan_deny(adapter, 300);

	adapter->mlmeextpriv.mlmext_info.hidden_ssid_mode = settings->hidden_ssid;
	ret = rtw_add_beacon(adapter, settings->beacon.head, settings->beacon.head_len,
		settings->beacon.tail, settings->beacon.tail_len, ch);
	/* the BSS did not start: its settings do not stay in place (rtw_sec_epoch.h) */
	if (ret)
		rtw_sec_assoc_abandoned(adapter);

	// In cases like WPS, the proberesp and assocresp IEs vary from the beacon, and need to be explicitly set
	if(ret == 0) {
		if(settings->beacon.proberesp_ies && settings->beacon.proberesp_ies_len > 0) {
			rtw_cfg80211_set_mgnt_wpsp2pie(ndev, (char *)settings->beacon.proberesp_ies,
				settings->beacon.proberesp_ies_len, 0x2/*PROBE_RESP*/);
		}
		if(settings->beacon.assocresp_ies && settings->beacon.assocresp_ies_len > 0) {
			rtw_cfg80211_set_mgnt_wpsp2pie(ndev, (char *)settings->beacon.assocresp_ies,
				settings->beacon.assocresp_ies_len, 0x4/*ASSOC_RESP*/);
		}
	}

	/* the SSID of a BSS that started: a refused start leaves the one that was there */
	if (ret == 0 && settings->ssid && settings->ssid_len) {
		WLAN_BSSID_EX *pbss_network = &adapter->mlmepriv.cur_network.network;
		WLAN_BSSID_EX *pbss_network_ext = &adapter->mlmeextpriv.mlmext_info.network;

		if (0)
			RTW_INFO(FUNC_ADPT_FMT" ssid:(%.*s,%zu), from ie:(%.*s,%d)\n", FUNC_ADPT_ARG(adapter),
				(int)settings->ssid_len, settings->ssid, settings->ssid_len,
				(int)pbss_network->Ssid.SsidLength, pbss_network->Ssid.Ssid, pbss_network->Ssid.SsidLength);

		_rtw_memcpy(pbss_network->Ssid.Ssid, (void *)settings->ssid, settings->ssid_len);
		pbss_network->Ssid.SsidLength = settings->ssid_len;
		_rtw_memcpy(pbss_network_ext->Ssid.Ssid, (void *)settings->ssid, settings->ssid_len);
		pbss_network_ext->Ssid.SsidLength = settings->ssid_len;

		if (0)
			RTW_INFO(FUNC_ADPT_FMT" after ssid:(%.*s,%d), (%.*s,%d)\n", FUNC_ADPT_ARG(adapter),
				(int)pbss_network->Ssid.SsidLength, pbss_network->Ssid.Ssid, pbss_network->Ssid.SsidLength,
				(int)pbss_network_ext->Ssid.SsidLength, pbss_network_ext->Ssid.Ssid, pbss_network_ext->Ssid.SsidLength);
	}

exit:
	return ret;
}

static int cfg80211_rtw_change_beacon(struct wiphy *wiphy, struct net_device *ndev,
#if RTW_CHANGE_BEACON_TAKES_AP_UPDATE
	struct cfg80211_ap_update *info)
#else
	struct cfg80211_beacon_data *info)
#endif
{
	int ret = 0;
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);
	/* a new beacon for the BSS that runs: it stays on its channel */
	u8 ch = MLME_IS_ASOC(adapter) ? adapter->mlmeextpriv.cur_channel : 0;

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

#if RTW_CHANGE_BEACON_TAKES_AP_UPDATE
	ret = rtw_add_beacon(adapter, info->beacon.head, info->beacon.head_len, info->beacon.tail, info->beacon.tail_len, ch);
#else
	ret = rtw_add_beacon(adapter, info->head, info->head_len, info->tail, info->tail_len, ch);
#endif

	// In cases like WPS, the proberesp and assocresp IEs vary from the beacon, and need to be explicitly set
	if(ret == 0) {
#if RTW_CHANGE_BEACON_TAKES_AP_UPDATE
		if(info->beacon.proberesp_ies && info->beacon.proberesp_ies_len > 0) {
			rtw_cfg80211_set_mgnt_wpsp2pie(ndev, (char *)info->beacon.proberesp_ies, info->beacon.proberesp_ies_len, 0x2/*PROBE_RESP*/);
#else
		if(info->proberesp_ies && info->proberesp_ies_len > 0) {
			rtw_cfg80211_set_mgnt_wpsp2pie(ndev, (char *)info->proberesp_ies, info->proberesp_ies_len, 0x2/*PROBE_RESP*/);
#endif
		}
#if RTW_CHANGE_BEACON_TAKES_AP_UPDATE
		if(info->beacon.assocresp_ies && info->beacon.assocresp_ies_len > 0) {
			rtw_cfg80211_set_mgnt_wpsp2pie(ndev, (char *)info->beacon.assocresp_ies, info->beacon.assocresp_ies_len, 0x4/*ASSOC_RESP*/);
#else
		if(info->assocresp_ies && info->assocresp_ies_len > 0) {
			rtw_cfg80211_set_mgnt_wpsp2pie(ndev, (char *)info->assocresp_ies, info->assocresp_ies_len, 0x4/*ASSOC_RESP*/);
#endif
		}
	}

	return ret;
}

#if RTW_STOP_AP_HAS_LINK_ID
static int cfg80211_rtw_stop_ap(struct wiphy *wiphy, struct net_device *ndev,
		unsigned int link_id)
#else
static int cfg80211_rtw_stop_ap(struct wiphy *wiphy, struct net_device *ndev)
#endif
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	/*
	 * The stop is the command thread's, waited for, or made in place when
	 * no command thread runs (rtw_leave_ap_mode()). One that was not made
	 * with the thread running (not queued, or its turn did not come in time
	 * and it was taken back: it never runs later) is answered as not made:
	 * cfg80211 keeps the AP it could not stop, and the next stop or mode
	 * change finds it. Answered as made, the BSS went on beaconing and
	 * serving its stations under its keys with nobody knowing of it.
	 */
	if (!rtw_leave_ap_mode(adapter, Ndis802_11Infrastructure))
		return -EBUSY;
	return 0;
}
#endif /* (LINUX_VERSION_CODE < KERNEL_VERSION(3, 4, 0)) */

#if CONFIG_RTW_MACADDR_ACL && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
static int cfg80211_rtw_set_mac_acl(struct wiphy *wiphy, struct net_device *ndev,
		const struct cfg80211_acl_data *params)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);
	u8 acl_mode = RTW_ACL_MODE_DISABLED;
	int ret = -1;
	int i;

	if (!params) {
		RTW_WARN(FUNC_ADPT_FMT" params NULL\n", FUNC_ADPT_ARG(adapter));
		rtw_macaddr_acl_clear(adapter, RTW_ACL_PERIOD_BSS);
		goto exit;
	}

	RTW_INFO(FUNC_ADPT_FMT" acl_policy:%d, entry_num:%d\n"
		, FUNC_ADPT_ARG(adapter), params->acl_policy, params->n_acl_entries);

	if (params->acl_policy == NL80211_ACL_POLICY_ACCEPT_UNLESS_LISTED)
		acl_mode = RTW_ACL_MODE_ACCEPT_UNLESS_LISTED;
	else if (params->acl_policy == NL80211_ACL_POLICY_DENY_UNLESS_LISTED)
		acl_mode = RTW_ACL_MODE_DENY_UNLESS_LISTED;

	rtw_macaddr_acl_clear(adapter, RTW_ACL_PERIOD_BSS);

	rtw_set_macaddr_acl(adapter, RTW_ACL_PERIOD_BSS, acl_mode);

	for (i = 0; i < params->n_acl_entries; i++)
		rtw_acl_add_sta(adapter, RTW_ACL_PERIOD_BSS, params->mac_addrs[i].addr);

	ret = 0;

exit:
	return ret;
}
#endif /* CONFIG_RTW_MACADDR_ACL && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0)) */

const char *_nl80211_sta_flags_str[] = {
	"INVALID",
	"AUTHORIZED",
	"SHORT_PREAMBLE",
	"WME",
	"MFP",
	"AUTHENTICATED",
	"TDLS_PEER",
	"ASSOCIATED",
};

#define nl80211_sta_flags_str(_f) ((_f <= NL80211_STA_FLAG_MAX) ? _nl80211_sta_flags_str[_f] : _nl80211_sta_flags_str[0])

const char *_nl80211_plink_state_str[] = {
	"LISTEN",
	"OPN_SNT",
	"OPN_RCVD",
	"CNF_RCVD",
	"ESTAB",
	"HOLDING",
	"BLOCKED",
	"UNKNOWN",
};

#define nl80211_plink_state_str(_s) ((_s < NUM_NL80211_PLINK_STATES) ? _nl80211_plink_state_str[_s] : _nl80211_plink_state_str[NUM_NL80211_PLINK_STATES])

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 10, 0))
#define NL80211_PLINK_ACTION_NO_ACTION PLINK_ACTION_INVALID
#define NL80211_PLINK_ACTION_OPEN PLINK_ACTION_OPEN
#define NL80211_PLINK_ACTION_BLOCK PLINK_ACTION_BLOCK
#define NUM_NL80211_PLINK_ACTIONS 3
#endif

const char *_nl80211_plink_actions_str[] = {
	"NO_ACTION",
	"OPEN",
	"BLOCK",
	"UNKNOWN",
};

#define nl80211_plink_actions_str(_a) ((_a < NUM_NL80211_PLINK_ACTIONS) ? _nl80211_plink_actions_str[_a] : _nl80211_plink_actions_str[NUM_NL80211_PLINK_ACTIONS])

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
const char *_nl80211_mesh_power_mode_str[] = {
	"UNKNOWN",
	"ACTIVE",
	"LIGHT_SLEEP",
	"DEEP_SLEEP",
};

#define nl80211_mesh_power_mode_str(_p) ((_p <= NL80211_MESH_POWER_MAX) ? _nl80211_mesh_power_mode_str[_p] : _nl80211_mesh_power_mode_str[0])
#endif

void dump_station_parameters(void *sel, struct wiphy *wiphy, const struct station_parameters *params)
{
#if DBG_RTW_CFG80211_STA_PARAM
	if (params->supported_rates_len) {
		#define SUPP_RATES_BUF_LEN (3 * RTW_G_RATES_NUM + 1)
		int i;
		char supp_rates_buf[SUPP_RATES_BUF_LEN] = {0};
		u8 cnt = 0;

		rtw_warn_on(params->supported_rates_len > RTW_G_RATES_NUM);

		for (i = 0; i < params->supported_rates_len; i++) {
			if (i >= RTW_G_RATES_NUM)
				break;
			cnt += snprintf(supp_rates_buf + cnt, SUPP_RATES_BUF_LEN - cnt -1
				, "%02X ", params->supported_rates[i]);
			if (cnt >= SUPP_RATES_BUF_LEN - 1)
				break;
		}

		RTW_PRINT_SEL(sel, "supported_rates:%s\n", supp_rates_buf);
	}

	if (params->vlan)
		RTW_PRINT_SEL(sel, "vlan:"NDEV_FMT"\n", NDEV_ARG(params->vlan));

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 31))
	if (params->sta_flags_mask) {
		#define STA_FLAGS_BUF_LEN 128
		int i = 0;
		char sta_flags_buf[STA_FLAGS_BUF_LEN] = {0};
		u8 cnt = 0;

		for (i = 1; i <= NL80211_STA_FLAG_MAX; i++) {
			if (params->sta_flags_mask & BIT(i)) {
				cnt += snprintf(sta_flags_buf + cnt, STA_FLAGS_BUF_LEN - cnt -1, "%s=%u "
					, nl80211_sta_flags_str(i), (params->sta_flags_set & BIT(i)) ? 1 : 0);
				if (cnt >= STA_FLAGS_BUF_LEN - 1)
					break;
			}
		}

		RTW_PRINT_SEL(sel, "sta_flags:%s\n", sta_flags_buf);
	}
#else
	u32 station_flags;
	#error "TBD\n"
#endif

	if (params->listen_interval != -1)
		RTW_PRINT_SEL(sel, "listen_interval:%d\n", params->listen_interval);

	if (params->aid)
		RTW_PRINT_SEL(sel, "aid:%u\n", params->aid);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 8, 0))
	if (params->peer_aid)
		RTW_PRINT_SEL(sel, "peer_aid:%u\n", params->peer_aid);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 26))
	if (params->plink_action != NL80211_PLINK_ACTION_NO_ACTION)
		RTW_PRINT_SEL(sel, "plink_action:%s\n", nl80211_plink_actions_str(params->plink_action));
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 10, 0))
	if (params->sta_modify_mask & STATION_PARAM_APPLY_PLINK_STATE)
	#endif
		RTW_PRINT_SEL(sel, "plink_state:%s\n"
			, nl80211_plink_state_str(params->plink_state));
#endif

#if 0 /* TODO */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 28))
	const struct ieee80211_ht_cap *ht_capa;
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	const struct ieee80211_vht_cap *vht_capa;
#endif
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	if (params->sta_modify_mask & STATION_PARAM_APPLY_UAPSD)
		RTW_PRINT_SEL(sel, "uapsd_queues:0x%02x\n", params->uapsd_queues);
	if (params->max_sp)
		RTW_PRINT_SEL(sel, "max_sp:%u\n", params->max_sp);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
	if (params->local_pm != NL80211_MESH_POWER_UNKNOWN) {
		RTW_PRINT_SEL(sel, "local_pm:%s\n"
			, nl80211_mesh_power_mode_str(params->local_pm));
	}

	if (params->sta_modify_mask & STATION_PARAM_APPLY_CAPABILITY)
		RTW_PRINT_SEL(sel, "capability:0x%04x\n", params->capability);

#if 0 /* TODO */
	const u8 *ext_capab;
	u8 ext_capab_len;
#endif
#endif

#if 0 /* TODO */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 13, 0))
	const u8 *supported_channels;
	u8 supported_channels_len;
	const u8 *supported_oper_classes;
	u8 supported_oper_classes_len;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 14, 0))
	u8 opmode_notif;
	bool opmode_notif_used;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 7, 0))
	int support_p2p_ps;
#endif
#endif
#endif /* DBG_RTW_CFG80211_STA_PARAM */
}

static int	cfg80211_rtw_add_station(struct wiphy *wiphy, struct net_device *ndev,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 16, 0))
	u8 *mac,
#else
	const u8 *mac,
#endif
	struct station_parameters *params)
{
	int ret = 0;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
#if defined(CONFIG_TDLS) || defined(CONFIG_RTW_MESH)
	struct sta_priv *pstapriv = &padapter->stapriv;
#endif
#ifdef CONFIG_TDLS
	struct sta_info *psta;
#endif /* CONFIG_TDLS */

	RTW_INFO(FUNC_NDEV_FMT" mac:"MAC_FMT"\n", FUNC_NDEV_ARG(ndev), MAC_ARG(mac));

#if CONFIG_RTW_MACADDR_ACL
	if (rtw_access_ctrl(padapter, mac) == _FALSE) {
		RTW_INFO(FUNC_NDEV_FMT" deny by macaddr ACL\n", FUNC_NDEV_ARG(ndev));
		ret = -EINVAL;
		goto exit;
	}
#endif

	dump_station_parameters(RTW_DBGDUMP, wiphy, params);

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(padapter)) {
		struct rtw_mesh_cfg *mcfg = &padapter->mesh_cfg;
		struct rtw_mesh_info *minfo = &padapter->mesh_info;
		struct mesh_plink_pool *plink_ctl = &minfo->plink_ctl;
		struct mesh_plink_ent *plink = NULL;
		struct wlan_network *scanned = NULL;
		bool acnode = 0;
		u8 add_new_sta = 0, probe_req = 0;
		_irqL irqL;

		if (params->plink_state != NL80211_PLINK_LISTEN) {
			RTW_WARN(FUNC_NDEV_FMT" %s\n", FUNC_NDEV_ARG(ndev), nl80211_plink_state_str(params->plink_state));
			rtw_warn_on(1);
		}
		if (!params->aid || params->aid > pstapriv->max_aid) {
			RTW_WARN(FUNC_NDEV_FMT" invalid aid:%u\n", FUNC_NDEV_ARG(ndev), params->aid);
			rtw_warn_on(1);
			ret = -EINVAL;
			goto exit;
		}

		_enter_critical_bh(&(plink_ctl->lock), &irqL);

		plink = _rtw_mesh_plink_get(padapter, mac);
		if (plink)
			goto release_plink_ctl;

		#if CONFIG_RTW_MESH_PEER_BLACKLIST
		if (rtw_mesh_peer_blacklist_search(padapter, mac)) {
			RTW_INFO(FUNC_NDEV_FMT" deny by peer blacklist\n"
				, FUNC_NDEV_ARG(ndev));
			ret = -EINVAL;
			goto release_plink_ctl;
		}
		#endif

		scanned = rtw_find_network(&padapter->mlmepriv.scanned_queue, mac);
		if (!scanned
			|| rtw_get_passing_time_ms(scanned->last_scanned) >= mcfg->peer_sel_policy.scanr_exp_ms
		) {
			if (!scanned)
				RTW_INFO(FUNC_NDEV_FMT" corresponding network not found\n", FUNC_NDEV_ARG(ndev));
			else
				RTW_INFO(FUNC_NDEV_FMT" corresponding network too old\n", FUNC_NDEV_ARG(ndev));

			if (adapter_to_rfctl(padapter)->offch_state == OFFCHS_NONE)
				probe_req = 1;

			ret = -EINVAL;
			goto release_plink_ctl;
		}

		#if CONFIG_RTW_MESH_ACNODE_PREVENT
		if (plink_ctl->acnode_rsvd)
			acnode = rtw_mesh_scanned_is_acnode_confirmed(padapter, scanned);
		#endif

		/* wpa_supplicant's auto peer will initiate peering when candidate peer is reported without max_peer_links consideration */
		if (plink_ctl->num >= mcfg->max_peer_links + acnode ? 1 : 0) {
			RTW_INFO(FUNC_NDEV_FMT" exceed max_peer_links:%u%s\n"
				, FUNC_NDEV_ARG(ndev), mcfg->max_peer_links, acnode ? " acn" : "");
			ret = -EINVAL;
			goto release_plink_ctl;
		}

		if (!rtw_bss_is_candidate_mesh_peer(&padapter->mlmepriv.cur_network.network, &scanned->network, 1, 1)) {
			RTW_WARN(FUNC_NDEV_FMT" corresponding network is not candidate with same ch\n"
				, FUNC_NDEV_ARG(ndev));
			ret = -EINVAL;
			goto release_plink_ctl;
		}

		#if CONFIG_RTW_MESH_CTO_MGATE_BLACKLIST
		if (!rtw_mesh_cto_mgate_network_filter(padapter, scanned)) {
			RTW_INFO(FUNC_NDEV_FMT" peer filtered out by cto_mgate check\n"
				, FUNC_NDEV_ARG(ndev));
			ret = -EINVAL;
			goto release_plink_ctl;
		}
		#endif

		if (_rtw_mesh_plink_add(padapter, mac) == _SUCCESS) {
			/* hook corresponding network in scan queue */
			plink = _rtw_mesh_plink_get(padapter, mac);
			plink->aid = params->aid;
			plink->scanned = scanned;

			#if CONFIG_RTW_MESH_ACNODE_PREVENT
			if (acnode) {
				RTW_INFO(FUNC_ADPT_FMT" acnode "MAC_FMT"\n"
				, FUNC_ADPT_ARG(padapter), MAC_ARG(scanned->network.MacAddress));
			}
			#endif

			add_new_sta = 1;
		} else {
			RTW_WARN(FUNC_NDEV_FMT" rtw_mesh_plink_add not success\n"
				, FUNC_NDEV_ARG(ndev));
			ret = -EINVAL;
		}
release_plink_ctl:
		_exit_critical_bh(&(plink_ctl->lock), &irqL);

		if (probe_req)
			issue_probereq(padapter, &padapter->mlmepriv.cur_network.network.mesh_id, mac);

		if (add_new_sta) {
			struct station_info sinfo;

			#ifdef CONFIG_DFS_MASTER
			if (IS_UNDER_CAC(adapter_to_rfctl(padapter)))
				rtw_force_stop_cac(adapter_to_rfctl(padapter), 300);
			#endif

			/* indicate new sta */
			_rtw_memset(&sinfo, 0, sizeof(sinfo));
			cfg80211_new_sta(RTW_STA_EVENT_DEV(ndev), mac, &sinfo, GFP_ATOMIC);
		}
		goto exit;
	}
#endif /* CONFIG_RTW_MESH */

#ifdef CONFIG_TDLS
	psta = rtw_get_stainfo(pstapriv, (u8 *)mac);
	if (psta == NULL) {
		psta = rtw_alloc_stainfo(pstapriv, (u8 *)mac);
		if (psta == NULL) {
			RTW_INFO("[%s] Alloc station for "MAC_FMT" fail\n", __FUNCTION__, MAC_ARG(mac));
			ret = -EOPNOTSUPP;
			goto exit;
		}
	}
#endif /* CONFIG_TDLS */

exit:
	return ret;
}

/*
 * The daemon's removal of a station that authenticated and has not
 * associated. Its entry is on the authentication list alone, which the walk
 * of the association list in cfg80211_rtw_del_station() never meets: the
 * handler reported such a removal as done, and the entry stayed until the
 * list's expiry freed it.
 *
 * The entry goes as that expiry frees one (expire_auth_list()): it leaves the
 * list and its session is read in ONE hold of auth_list_lock, and the free
 * runs after the lock was let go, by that session. The free takes this lock
 * itself, and the table's before it; an entry that was given back since, or
 * whose station holds a new session by then, is left alone
 * (rtw_free_stainfo_session()). An entry whose session is over is on its way
 * out and is passed over, after the step to the next entry: its own free
 * takes it off the list. No frame is sent, as at the expiry: a station
 * without an entry is told at its next frame.
 *
 * Returns whether the address had an entry on the list.
 */
static bool rtw_cfg80211_del_authed_sta(_adapter *padapter, const u8 *mac)
{
	_irqL irqL;
	_list *phead, *plist;
	struct sta_info *psta, *authed = NULL;
	struct sta_priv *pstapriv = &padapter->stapriv;
	u32 session = 0;

	_enter_critical_bh(&pstapriv->auth_list_lock, &irqL);

	phead = &pstapriv->auth_list;
	plist = get_next(phead);

	while ((rtw_end_of_queue_search(phead, plist)) == _FALSE) {
		psta = LIST_CONTAINOR(plist, struct sta_info, auth_list);

		plist = get_next(plist);

		session = READ_ONCE(psta->session);
		if (!rtw_sta_session_live(session))
			continue;

		if (_rtw_memcmp((u8 *)mac, psta->cmn.mac_addr, ETH_ALEN)) {
			rtw_list_delete(&psta->auth_list);
			pstapriv->auth_list_cnt--;
			authed = psta;
			break;
		}
	}

	_exit_critical_bh(&pstapriv->auth_list_lock, &irqL);

	if (!authed)
		return false;

	RTW_INFO("%s: " MAC_FMT " authenticated only, its entry is freed\n", __func__, MAC_ARG(mac));
	rtw_free_stainfo_session(padapter, authed, session);

	return true;
}

static int	cfg80211_rtw_del_station(struct wiphy *wiphy, struct net_device *ndev,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 16, 0))
	u8 *mac
#elif (LINUX_VERSION_CODE < KERNEL_VERSION(3, 19, 0))
	const u8 *mac
#else
	struct station_del_parameters *params
#endif
)
{
	int ret = 0;
	_irqL irqL;
	_list	*phead, *plist;
	u8 updated = _FALSE;
	bool removed = false;
	struct ap_sta_rx_end rx_end = { NULL, 0, 0 };
	const u8 *target_mac;
	struct sta_info *psta = NULL;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct mlme_priv *pmlmepriv = &(padapter->mlmepriv);
	struct sta_priv *pstapriv = &padapter->stapriv;

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 19, 0))
	target_mac = mac;
#else
	target_mac = params->mac;
#endif

	RTW_INFO("+"FUNC_NDEV_FMT" mac=%pM\n", FUNC_NDEV_ARG(ndev), target_mac);

	/*
	 * The operation is an AP's, and a mesh's: the role decides, not the link.
	 * check_fwstate() is true when any bit it is given is set, so a test that
	 * also named the link bit let a linked station or IBSS interface through.
	 */
	if (check_fwstate(pmlmepriv, (WIFI_AP_STATE | WIFI_MESH_STATE)) != _TRUE) {
		RTW_INFO("%s, fw_state is neither WIFI_AP_STATE nor WIFI_MESH_STATE\n", __func__);
		return -EINVAL;
	}


	if (!target_mac) {
		RTW_INFO("flush all sta, and cam_entry\n");

		/* the key table has one writer, the command thread: the flush runs there */
		rtw_flush_all_cam_cmd(padapter, RTW_CMDF_WAIT_ACK);

#ifdef CONFIG_AP_MODE
		ret = rtw_sta_flush(padapter, _TRUE);
#endif
		return ret;
	}


	RTW_INFO("free sta macaddr =" MAC_FMT "\n", MAC_ARG(target_mac));

	if (target_mac[0] == 0xff && target_mac[1] == 0xff &&
	    target_mac[2] == 0xff && target_mac[3] == 0xff &&
	    target_mac[4] == 0xff && target_mac[5] == 0xff)
		return -EINVAL;


	_enter_critical_bh(&pstapriv->asoc_list_lock, &irqL);

	phead = &pstapriv->asoc_list;
	plist = get_next(phead);

	/* check asoc_queue */
	while ((rtw_end_of_queue_search(phead, plist)) == _FALSE) {
		psta = LIST_CONTAINOR(plist, struct sta_info, asoc_list);

		plist = get_next(plist);

		/*
		 * An entry whose session is over is on its way out: rtw_free_stainfo()
		 * unhashed it and takes it off this list next. It is not ended a
		 * second time; the walk goes on to the entry the station has now.
		 */
		if (!rtw_sta_session_live(READ_ONCE(psta->session)))
			continue;

		if (_rtw_memcmp((u8 *)target_mac, psta->cmn.mac_addr, ETH_ALEN)) {
			/*
			 * The address alone decides. A station whose pairwise key is not
			 * installed yet is removed like any other: left alone, a station in
			 * its handshake could not be ended by the daemon, which was told the
			 * removal was done. Whatever the entry holds, its association ends
			 * here, in the hold of the list's lock that takes it off the list.
			 */
			RTW_INFO("free psta=%p, aid=%d\n", psta, psta->cmn.aid);

			rtw_list_delete(&psta->asoc_list);
			pstapriv->asoc_list_cnt--;
			STA_SET_MESH_PLINK(psta, NULL);

			/* the end of its receive reordering after the lock (ap_free_sta_locked()) */
			if (MLME_IS_AP(padapter))
				updated = ap_free_sta_locked(padapter, psta, _TRUE, WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end);
			else
				updated = ap_free_sta_locked(padapter, psta, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _TRUE, &rx_end);

			removed = true;
			psta = NULL;

			break;
		}

	}

	_exit_critical_bh(&pstapriv->asoc_list_lock, &irqL);
	ap_free_sta_rx_end(padapter, &rx_end);

	associated_clients_update(padapter, updated, STA_INFO_UPDATE_ALL);

	/*
	 * No association of that address ended: a station that only
	 * authenticated is on the authentication list, and goes from there.
	 */
	if (!removed)
		removed = rtw_cfg80211_del_authed_sta(padapter, target_mac);

	/*
	 * Neither list held the address and the table holds no entry for it:
	 * the daemon is told so, as mac80211 tells it (hostapd takes -ENOENT
	 * for a removal that is done). In the table and on neither list: a
	 * teardown under way (the removal is being done), an entry a frame's
	 * handler is about to put on a list, or the AP's own; the answer stays
	 * 0. A mesh keeps its answer: its peers are in the peer link table too.
	 */
	if (!removed && MLME_IS_AP(padapter) && !rtw_get_stainfo(pstapriv, target_mac))
		ret = -ENOENT;

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(padapter))
		rtw_mesh_plink_del(padapter, target_mac);
#endif

	RTW_INFO("-"FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	return ret;

}

/*
 * AP side: the daemon's AUTHORIZED flag of a client is the client's 802.1X
 * port. A clear closes it on every BSS: nothing but EAPOL is sent to the
 * station (receive reads the port on an 802.1X BSS only). A set opens it
 * only where a key install would (rtw_tx_key_ap_blocked()) and not on an
 * AP that stops. Under the locks the transmit key hand-over takes: the
 * station table's lock around the
 * lookup and the store, so the entry is the association the address names,
 * and the entry's transmit key lock, the lock a frame's port is read under
 * and the stop's close takes behind its mark.
 * Only an associated client's entry: the lookup maps any group address to
 * the group entry, and the table also holds the AP's own entry and entries
 * made by an authentication alone.
 */
static void rtw_cfg80211_ap_sta_authorized(_adapter *adapter, const u8 *mac, u32 mask, u32 set)
{
	struct sta_priv *stapriv = &adapter->stapriv;
	struct security_priv *sec = &adapter->securitypriv;
	struct sta_info *sta;

	spin_lock_bh(&stapriv->sta_hash_lock);
	sta = rtw_get_stainfo_locked(stapriv, mac);
	if (sta && rtw_ap_sta_associated(sta)) {
		spin_lock(&sta->sta_xmitpriv.tx_key_lock);
		sta->ieee8021x_blocked = rtw_sta_port_blocked_after(sta->ieee8021x_blocked == _TRUE,
			mask, set,
			rtw_tx_key_ap_blocked(sta->dot118021XPrivacy != _NO_PRIVACY_,
				!MLME_IS_MESH(adapter) && sec->dot11AuthAlgrthm == dot11AuthAlgrthm_8021X),
			rtw_ap_stopping(adapter)) ? _TRUE : _FALSE;
		spin_unlock(&sta->sta_xmitpriv.tx_key_lock);
	}
	spin_unlock_bh(&stapriv->sta_hash_lock);
}

static int	cfg80211_rtw_change_station(struct wiphy *wiphy, struct net_device *ndev,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 16, 0))
	u8 *mac,
#else
	const u8 *mac,
#endif
	struct station_parameters *params)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);
#ifdef CONFIG_RTW_MESH
	struct sta_priv *stapriv = &adapter->stapriv;
	struct sta_info *sta = NULL;
	_irqL irqL;
#endif
	int ret = 0;

	RTW_INFO(FUNC_NDEV_FMT" mac:"MAC_FMT"\n", FUNC_NDEV_ARG(ndev), MAC_ARG(mac));

	dump_station_parameters(RTW_DBGDUMP, wiphy, params);

	/* an AP reads the daemon's AUTHORIZED flag of the client, and no other field */
	if (MLME_IS_AP(adapter))
		rtw_cfg80211_ap_sta_authorized(adapter, mac, params->sta_flags_mask,
					       params->sta_flags_set);

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(adapter)) {
		enum cfg80211_station_type sta_type = CFG80211_STA_MESH_PEER_USER;
		struct rtw_mesh_info *minfo = &adapter->mesh_info;
		struct mesh_plink_pool *plink_ctl = &minfo->plink_ctl;
		struct mesh_plink_ent *plink = NULL;
		_irqL irqL2;
		struct sta_info *del_sta = NULL;

		ret = cfg80211_check_station_change(wiphy, params, sta_type);
		if (ret) {
			RTW_INFO("cfg80211_check_station_change return %d\n", ret);
			goto exit;
		}

		_enter_critical_bh(&(plink_ctl->lock), &irqL2);

		plink = _rtw_mesh_plink_get(adapter, mac);
		if (!plink) {
			ret = -ENOENT;
			goto release_plink_ctl;
		}

		plink->plink_state = nl80211_plink_state_to_rtw_plink_state(params->plink_state);

		#if CONFIG_RTW_MESH_ACNODE_PREVENT
		if (params->plink_state == NL80211_PLINK_OPN_SNT
			#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 10, 0))
			&& (params->sta_modify_mask & STATION_PARAM_APPLY_PLINK_STATE)
			#endif
		) {
			if (rtw_mesh_scanned_is_acnode_confirmed(adapter, plink->scanned)
				&& rtw_mesh_acnode_prevent_allow_sacrifice(adapter)
			) {
				struct sta_info *sac = rtw_mesh_acnode_prevent_pick_sacrifice(adapter);

				if (sac) {
					del_sta = sac;
					_enter_critical_bh(&stapriv->asoc_list_lock, &irqL);
					if (!rtw_is_list_empty(&del_sta->asoc_list)) {
						rtw_list_delete(&del_sta->asoc_list);
						stapriv->asoc_list_cnt--;
						STA_SET_MESH_PLINK(del_sta, NULL);
					}
					_exit_critical_bh(&stapriv->asoc_list_lock, &irqL);
					RTW_INFO(FUNC_ADPT_FMT" sacrifice "MAC_FMT" for acnode\n"
						, FUNC_ADPT_ARG(adapter), MAC_ARG(del_sta->cmn.mac_addr));
				}
			}
		} else
		#endif
		if ((params->plink_state == NL80211_PLINK_OPN_RCVD
				|| params->plink_state == NL80211_PLINK_CNF_RCVD
				|| params->plink_state == NL80211_PLINK_ESTAB)
			#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 10, 0))
			&& (params->sta_modify_mask & STATION_PARAM_APPLY_PLINK_STATE)
			#endif
		) {
			sta = rtw_get_stainfo(stapriv, mac);
			if (!sta) {
				sta = rtw_alloc_stainfo(stapriv, mac);
				if (!sta)
					goto release_plink_ctl;
			}

			if (params->plink_state == NL80211_PLINK_ESTAB) {
				if (rtw_mesh_peer_establish(adapter, plink, sta) != _SUCCESS) {
					rtw_free_stainfo(adapter, sta);
					ret = -ENOENT;
					goto release_plink_ctl;
				}
			}
		}
		else if (params->plink_state == NL80211_PLINK_HOLDING
			#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 10, 0))
			&& (params->sta_modify_mask & STATION_PARAM_APPLY_PLINK_STATE)
			#endif
		) {
			del_sta = rtw_get_stainfo(stapriv, mac);
			if (!del_sta)
				goto release_plink_ctl;

			_enter_critical_bh(&stapriv->asoc_list_lock, &irqL);
			if (!rtw_is_list_empty(&del_sta->asoc_list)) {
				rtw_list_delete(&del_sta->asoc_list);
				stapriv->asoc_list_cnt--;
				STA_SET_MESH_PLINK(del_sta, NULL);
			}
			_exit_critical_bh(&stapriv->asoc_list_lock, &irqL);
		}

release_plink_ctl:
		_exit_critical_bh(&(plink_ctl->lock), &irqL2);

		if (del_sta) {
			u8 sta_addr[ETH_ALEN];
			u8 updated = _FALSE;

			_rtw_memcpy(sta_addr, del_sta->cmn.mac_addr, ETH_ALEN);
			updated = ap_free_sta(adapter, del_sta, 0, 0, 1);
			rtw_mesh_expire_peer(stapriv->padapter, sta_addr);

			associated_clients_update(adapter, updated, STA_INFO_UPDATE_ALL);
		}
	}

exit:
#endif /* CONFIG_RTW_MESH */

	return ret;
}

struct sta_info *rtw_sta_info_get_by_idx(struct sta_priv *pstapriv, const int idx, u8 *asoc_list_num)
{
	_list	*phead, *plist;
	struct sta_info *psta = NULL;
	int i = 0;

	phead = &pstapriv->asoc_list;
	plist = get_next(phead);

	/* check asoc_queue */
	while ((rtw_end_of_queue_search(phead, plist)) == _FALSE) {
		if (idx == i)
			psta = LIST_CONTAINOR(plist, struct sta_info, asoc_list);
		plist = get_next(plist);
		i++;
	}

	if (asoc_list_num)
		*asoc_list_num = i;

	return psta;
}

static int	cfg80211_rtw_dump_station(struct wiphy *wiphy, struct net_device *ndev,
		int idx, u8 *mac, struct station_info *sinfo)
{
#define DBG_DUMP_STATION 0

	int ret = 0;
	_irqL irqL;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct mlme_priv *pmlmepriv = &padapter->mlmepriv;
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct sta_info *psta = NULL;
#ifdef CONFIG_RTW_MESH
	struct mesh_plink_ent *plink = NULL;
#endif
	u8 asoc_list_num;

	/* the monitor vif has no stations (cfg80211_rtw_get_station()): its list ends at once */
	if (rtw_cfg80211_ndev_is_mon_vif(ndev))
		return -ENOENT;

	if (DBG_DUMP_STATION)
		RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	if (check_fwstate(pmlmepriv, WIFI_STATION_STATE)) {
		/*
		 * A station's only peer is its AP, which is never on asoc_list
		 * (that list holds the stations of an AP or mesh interface).
		 */
		asoc_list_num = 0;
		if (idx == 0 && check_fwstate(pmlmepriv, _FW_LINKED))
			psta = rtw_get_stainfo(pstapriv, get_bssid(pmlmepriv));
	} else {
		_enter_critical_bh(&pstapriv->asoc_list_lock, &irqL);
		psta = rtw_sta_info_get_by_idx(pstapriv, idx, &asoc_list_num);
		_exit_critical_bh(&pstapriv->asoc_list_lock, &irqL);
	}

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(padapter)) {
		if (psta)
			plink = psta->plink;
		if (!plink)
			plink = rtw_mesh_plink_get_no_estab_by_idx(padapter, idx - asoc_list_num);
	}
#endif /* CONFIG_RTW_MESH */

	if ((!MLME_IS_MESH(padapter) && !psta)
		#ifdef CONFIG_RTW_MESH
		|| (MLME_IS_MESH(padapter) && !plink)
		#endif
	) {
		if (DBG_DUMP_STATION)
			RTW_INFO(FUNC_NDEV_FMT" end with idx:%d\n", FUNC_NDEV_ARG(ndev), idx);
		ret = -ENOENT;
		goto exit;
	}

	if (psta)
		_rtw_memcpy(mac, psta->cmn.mac_addr, ETH_ALEN);
	#ifdef CONFIG_RTW_MESH
	else
		_rtw_memcpy(mac, plink->addr, ETH_ALEN);
	#endif

	sinfo->filled = 0;

	rtw_cfg80211_fill_sta_info(padapter, psta, sinfo);

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(padapter))
		rtw_cfg80211_fill_mesh_only_sta_info(plink, psta, sinfo);
#endif

exit:
	return ret;
}

static int	cfg80211_rtw_change_bss(struct wiphy *wiphy, struct net_device *ndev,
		struct bss_parameters *params)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(ndev);

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	/*
	 * Client isolation (hostapd's ap_isolate): -1 when the request does not
	 * carry it, which changes nothing. The relay of the receive side reads
	 * it (rtw_os_recv_indicate_pkt()). The other fields are not taken, and
	 * the answer stays 0 for every request: hostapd sends one at every AP
	 * start, and a refusal there would stop the start.
	 */
	if (params->ap_isolate >= 0)
		WRITE_ONCE(adapter->mlmeextpriv.ap_isolate, params->ap_isolate ? 1 : 0);
/*
	RTW_INFO("use_cts_prot=%d\n", params->use_cts_prot);
	RTW_INFO("use_short_preamble=%d\n", params->use_short_preamble);
	RTW_INFO("use_short_slot_time=%d\n", params->use_short_slot_time);
	RTW_INFO("ap_isolate=%d\n", params->ap_isolate);

	RTW_INFO("basic_rates_len=%d\n", params->basic_rates_len);
	for(i = 0; i < params->basic_rates_len; i++)
		RTW_INFO("basic_rates=%d\n", params->basic_rates[i]);
*/
	return 0;

}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29))
static int	cfg80211_rtw_set_txq_params(struct wiphy *wiphy
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	, struct net_device *ndev
#endif
	, struct ieee80211_txq_params *params)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	_adapter *padapter = rtw_netdev_priv(ndev);
#else
	_adapter *padapter = wiphy_to_adapter(wiphy);
#endif
	struct mlme_ext_priv	*pmlmeext = &padapter->mlmeextpriv;
	struct mlme_ext_info	*pmlmeinfo = &(pmlmeext->mlmext_info);
	u8	ac, AIFS, ECWMin, ECWMax, aSifsTime;
	u16	TXOP;
	u8	shift_count = 0;
	u32	acParm;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	ac = params->ac;
#else
	ac = params->queue;
#endif

	switch (ac) {
	case NL80211_TXQ_Q_VO:
		ac = XMIT_VO_QUEUE;
		break;

	case NL80211_TXQ_Q_VI:
		ac = XMIT_VI_QUEUE;
		break;

	case NL80211_TXQ_Q_BE:
		ac = XMIT_BE_QUEUE;
		break;

	case NL80211_TXQ_Q_BK:
		ac = XMIT_BK_QUEUE;
		break;

	default:
		break;
	}

#if 0
	RTW_INFO("ac=%d\n", ac);
	RTW_INFO("txop=%u\n", params->txop);
	RTW_INFO("cwmin=%u\n", params->cwmin);
	RTW_INFO("cwmax=%u\n", params->cwmax);
	RTW_INFO("aifs=%u\n", params->aifs);
#endif

	if (is_supported_5g(pmlmeext->cur_wireless_mode) ||
	    (pmlmeext->cur_wireless_mode & WIRELESS_11_24N))
		aSifsTime = 16;
	else
		aSifsTime = 10;

	AIFS = rtw_wmm_aifs_us(params->aifs, pmlmeinfo->slotTime, aSifsTime);

	while ((params->cwmin + 1) >> shift_count != 1) {
		shift_count++;
		if (shift_count == 15)
			break;
	}

	ECWMin = shift_count;

	shift_count = 0;
	while ((params->cwmax + 1) >> shift_count != 1) {
		shift_count++;
		if (shift_count == 15)
			break;
	}

	ECWMax = shift_count;

	TXOP = le16_to_cpu(params->txop);

	acParm = AIFS | (ECWMin << 8) | (ECWMax << 12) | (TXOP << 16);

	set_txq_params_cmd(padapter, acParm, ac);

	return 0;
}
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29)) */

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 6, 0))
static int	cfg80211_rtw_set_channel(struct wiphy *wiphy
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 35))
	, struct net_device *ndev
	#endif
	, struct ieee80211_channel *chan, enum nl80211_channel_type channel_type)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 35))
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
#else
	_adapter *padapter = wiphy_to_adapter(wiphy);
#endif
	int chan_target = (u8) ieee80211_frequency_to_channel(chan->center_freq);
	int chan_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
	int chan_width = CHANNEL_WIDTH_20;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 35))
	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));
#endif

	switch (channel_type) {
	case NL80211_CHAN_NO_HT:
	case NL80211_CHAN_HT20:
		chan_width = CHANNEL_WIDTH_20;
		chan_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;
	case NL80211_CHAN_HT40MINUS:
		chan_width = CHANNEL_WIDTH_40;
		chan_offset = HAL_PRIME_CHNL_OFFSET_UPPER;
		break;
	case NL80211_CHAN_HT40PLUS:
		chan_width = CHANNEL_WIDTH_40;
		chan_offset = HAL_PRIME_CHNL_OFFSET_LOWER;
		break;
	default:
		chan_width = CHANNEL_WIDTH_20;
		chan_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;
	}

	RTW_INFO(FUNC_ADPT_FMT" ch:%d bw:%d, offset:%d\n"
		, FUNC_ADPT_ARG(padapter), chan_target, chan_width, chan_offset);

	/* the wiphy's flags can still be those of the plan before (wifi_regd.c): the driver's channel set decides */
	if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), chan_target))
		return -EINVAL;

	/* refused by its handler (the set changed since the check above), or not done in time */
	if (rtw_set_chbw_cmd(padapter, chan_target, chan_width, chan_offset, RTW_CMDF_WAIT_ACK) != _SUCCESS)
		return -EINVAL;

	return 0;
}
#endif /*#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 6, 0))*/

static int cfg80211_rtw_set_monitor_channel(struct wiphy *wiphy
#if RTW_SET_MONITOR_CHANNEL_HAS_NDEV
	, struct net_device *dev
	, struct cfg80211_chan_def *chandef
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	, struct cfg80211_chan_def *chandef
#else
	, struct ieee80211_channel *chan
	, enum nl80211_channel_type channel_type
#endif
)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	struct ieee80211_channel *chan = chandef->chan;
#endif

	_adapter *padapter = wiphy_to_adapter(wiphy);
	int target_channal = chan->hw_value;
	int target_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
	int target_width = CHANNEL_WIDTH_20;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO("center_freq %u Mhz ch %u width %u freq1 %u freq2 %u\n"
		, chan->center_freq
		, chan->hw_value
		, chandef->width
		, chandef->center_freq1
		, chandef->center_freq2);
#endif /* CONFIG_DEBUG_CFG80211 */

	switch (chandef->width) {
	case NL80211_CHAN_WIDTH_20_NOHT:
	case NL80211_CHAN_WIDTH_20:
		target_width = CHANNEL_WIDTH_20;
		target_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;
	case NL80211_CHAN_WIDTH_40:
		target_width = CHANNEL_WIDTH_40;
		if (chandef->center_freq1 > chan->center_freq)
			target_offset = HAL_PRIME_CHNL_OFFSET_LOWER;
		else
			target_offset = HAL_PRIME_CHNL_OFFSET_UPPER;
		break;
	case NL80211_CHAN_WIDTH_80: {
		u8 offset80 = HAL_PRIME_CHNL_OFFSET_DONT_CARE;

		/*
		 * The HAL locates the primary 20 MHz inside the 80 MHz block
		 * through the 40 MHz offset; DONT_CARE trips a warn_on in
		 * rtw_get_scch_by_cch_offset() and leaves it unresolved. The
		 * HAL picks the block from its own channel table, so refuse a
		 * center frequency that is not that block's.
		 */
		if (!rtw_get_offset_by_chbw(target_channal, CHANNEL_WIDTH_80, &offset80)
			|| rtw_ch2freq(rtw_get_center_ch(target_channal, CHANNEL_WIDTH_80, offset80))
				!= chandef->center_freq1)
			return -EINVAL;
		target_width = CHANNEL_WIDTH_80;
		target_offset = offset80;
		break;
	}
	case NL80211_CHAN_WIDTH_80P80:
		target_width = CHANNEL_WIDTH_80_80;
		target_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;
	case NL80211_CHAN_WIDTH_160:
		target_width = CHANNEL_WIDTH_160;
		target_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	case NL80211_CHAN_WIDTH_5:
	case NL80211_CHAN_WIDTH_10:
#endif
	default:
		target_width = CHANNEL_WIDTH_20;
		target_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;
	}
#else
#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO("center_freq %u Mhz ch %u channel_type %u\n"
		, chan->center_freq
		, chan->hw_value
		, channel_type);
#endif /* CONFIG_DEBUG_CFG80211 */

	switch (channel_type) {
	case NL80211_CHAN_NO_HT:
	case NL80211_CHAN_HT20:
		target_width = CHANNEL_WIDTH_20;
		target_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;
	case NL80211_CHAN_HT40MINUS:
		target_width = CHANNEL_WIDTH_40;
		target_offset = HAL_PRIME_CHNL_OFFSET_UPPER;
		break;
	case NL80211_CHAN_HT40PLUS:
		target_width = CHANNEL_WIDTH_40;
		target_offset = HAL_PRIME_CHNL_OFFSET_LOWER;
		break;
	default:
		target_width = CHANNEL_WIDTH_20;
		target_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		break;
	}
#endif
	RTW_INFO(FUNC_ADPT_FMT" ch:%d bw:%d, offset:%d\n"
		, FUNC_ADPT_ARG(padapter), target_channal, target_width, target_offset);

	/* the wiphy's flags can still be those of the plan before (wifi_regd.c): the driver's channel set decides */
	if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), target_channal))
		return -EINVAL;

	/* refused by its handler (the set changed since the check above), or not done in time */
	if (rtw_set_chbw_cmd(padapter, target_channal, target_width, target_offset, RTW_CMDF_WAIT_ACK) != _SUCCESS)
		return -EINVAL;

	return 0;
}
/*
static int	cfg80211_rtw_auth(struct wiphy *wiphy, struct net_device *ndev,
		struct cfg80211_auth_request *req)
{
	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	return 0;
}

static int	cfg80211_rtw_assoc(struct wiphy *wiphy, struct net_device *ndev,
		struct cfg80211_assoc_request *req)
{
	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(ndev));

	return 0;
}
*/
#endif /* CONFIG_AP_MODE */

void rtw_cfg80211_external_auth_request(_adapter *padapter, union recv_frame *rframe)
{
#if (KERNEL_VERSION(4, 17, 0) <= LINUX_VERSION_CODE)
	struct cfg80211_external_auth_params params;
#endif
	struct wireless_dev *wdev = padapter->rtw_wdev;
	struct net_device *netdev = wdev_to_ndev(wdev);
	struct mlme_ext_priv *pmlmeext = &(padapter->mlmeextpriv);
	struct mlme_ext_info *pmlmeinfo = &(pmlmeext->mlmext_info);

	u8 frame[256] = { 0 };
	uint frame_len = 24;
	s32 freq = 0;

	/* rframe, in this case is null point */

	freq = rtw_ch2freq(pmlmeext->cur_channel);

#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO(FUNC_ADPT_FMT": freq(%d, %d)\n", FUNC_ADPT_ARG(padapter), freq);
#endif

#if (KERNEL_VERSION(4, 17, 0) <= LINUX_VERSION_CODE)
	/* zeroed: since 6.3 cfg80211 also sends mld_addr, unless it is all zero */
	_rtw_memset(&params, 0, sizeof(params));
	params.action = NL80211_EXTERNAL_AUTH_START;
	_rtw_memcpy(params.bssid, get_my_bssid(&pmlmeinfo->network), ETH_ALEN);
	params.ssid.ssid_len = pmlmeinfo->network.Ssid.SsidLength;
	_rtw_memcpy(params.ssid.ssid, pmlmeinfo->network.Ssid.Ssid,
		pmlmeinfo->network.Ssid.SsidLength);
	/*
	 * The SAE AKM suite with its bytes swapped, as the first external
	 * authentication drivers sent it: wpa_supplicant 2.9 and 2.10 take only
	 * this form (RSN_SELECTOR_GET() of the value), 2.11 takes both.
	 */
	params.key_mgmt_suite = 0x8ac0f00;

	cfg80211_external_auth_request(netdev, &params, GFP_ATOMIC);
#elif (KERNEL_VERSION(2, 6, 37) <= LINUX_VERSION_CODE)
	set_frame_sub_type(frame, WIFI_AUTH);

	_rtw_memcpy(frame + 4, get_my_bssid(&pmlmeinfo->network), ETH_ALEN);
	_rtw_memcpy(frame + 10, adapter_mac_addr(padapter), ETH_ALEN);
	_rtw_memcpy(frame + 16, get_my_bssid(&pmlmeinfo->network), ETH_ALEN);
	RTW_PUT_LE32((frame + 18), 0x8ac0f00);

	if (pmlmeinfo->network.Ssid.SsidLength) {
		*(frame + 23) = pmlmeinfo->network.Ssid.SsidLength;
		_rtw_memcpy(frame + 24, pmlmeinfo->network.Ssid.Ssid,
			pmlmeinfo->network.Ssid.SsidLength);
		frame_len = 24 + pmlmeinfo->network.Ssid.SsidLength;
	}
	rtw_cfg80211_rx_mgmt(wdev, freq, 0, frame, frame_len, GFP_ATOMIC);
#endif
}

void rtw_cfg80211_rx_probe_request(_adapter *adapter, union recv_frame *rframe)
{
	struct wireless_dev *wdev = adapter->rtw_wdev;
	u8 *frame = get_recvframe_data(rframe);
	uint frame_len = rframe->u.hdr.len;
	s32 freq;
	u8 ch, sch = rtw_get_oper_ch(adapter);

	ch = rframe->u.hdr.attrib.ch ? rframe->u.hdr.attrib.ch : sch;
	freq = rtw_ch2freq(ch);

#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO("RTW_Rx: probe request, ch=%d(%d), ta="MAC_FMT"\n"
		, ch, sch, MAC_ARG(get_addr2_ptr(frame)));
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2,6,37)) || defined(COMPAT_KERNEL_RELEASE)
	rtw_cfg80211_rx_mgmt(wdev, freq, 0, frame, frame_len, GFP_ATOMIC);
#else
	cfg80211_rx_action(adapter->pnetdev, freq, frame, frame_len, GFP_ATOMIC);
#endif
}

void rtw_cfg80211_rx_action_p2p(_adapter *adapter, union recv_frame *rframe)
{
	struct wireless_dev *wdev = adapter->rtw_wdev;
	u8 *frame = get_recvframe_data(rframe);
	uint frame_len = rframe->u.hdr.len;
	s32 freq;
	u8 ch, sch = rtw_get_oper_ch(adapter);
	u8 category, action;
	int type;

	ch = rframe->u.hdr.attrib.ch ? rframe->u.hdr.attrib.ch : sch;
	freq = rtw_ch2freq(ch);

	RTW_INFO("RTW_Rx:ch=%d(%d), ta="MAC_FMT"\n"
		, ch, sch, MAC_ARG(get_addr2_ptr(frame)));
#ifdef CONFIG_P2P
	type = rtw_p2p_check_frames(adapter, frame, frame_len, _FALSE, NULL);
	if (type >= 0)
		goto indicate;
#endif
	rtw_action_frame_parse(frame, frame_len, &category, &action);
	RTW_INFO("RTW_Rx:category(%u), action(%u)\n", category, action);
#ifdef CONFIG_P2P
indicate:
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	rtw_cfg80211_rx_mgmt(wdev, freq, 0, frame, frame_len, GFP_ATOMIC);
#else
	cfg80211_rx_action(adapter->pnetdev, freq, frame, frame_len, GFP_ATOMIC);
#endif
}

void rtw_cfg80211_rx_p2p_action_public(_adapter *adapter, union recv_frame *rframe)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct wireless_dev *wdev = adapter->rtw_wdev;
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(adapter);
	u8 *frame = get_recvframe_data(rframe);
	uint frame_len = rframe->u.hdr.len;
	s32 freq;
	u8 ch, sch = rtw_get_oper_ch(adapter);
	u8 category, action;
	int type;
	bool answered = _FALSE;

	ch = rframe->u.hdr.attrib.ch ? rframe->u.hdr.attrib.ch : sch;
	freq = rtw_ch2freq(ch);

	RTW_INFO("RTW_Rx:ch=%d(%d), ta="MAC_FMT"\n"
		, ch, sch, MAC_ARG(get_addr2_ptr(frame)));
	#ifdef CONFIG_P2P
	type = rtw_p2p_check_frames(adapter, frame, frame_len, _FALSE, &answered);
	if (type >= 0) {
		switch (type) {
		case P2P_GO_NEGO_CONF:
			/* a scan hold-off moves only for a frame that answers one of ours */
			if (!answered)
				break;
			if (0) {
				RTW_INFO(FUNC_ADPT_FMT" Nego confirm. state=%u, status=%u, iaddr="MAC_FMT"\n"
					, FUNC_ADPT_ARG(adapter), pwdev_priv->nego_info.state, pwdev_priv->nego_info.status
					, MAC_ARG(pwdev_priv->nego_info.iface_addr));
			}
			if (pwdev_priv->nego_info.state == 2
				&& pwdev_priv->nego_info.status == 0
				&& rtw_check_invalid_mac_address(pwdev_priv->nego_info.iface_addr, _FALSE) == _FALSE
			) {
				_adapter *intended_iface = dvobj_get_adapter_by_addr(dvobj, pwdev_priv->nego_info.iface_addr);

				if (intended_iface) {
					RTW_INFO(FUNC_ADPT_FMT" Nego confirm. Allow only "ADPT_FMT" to scan for 2000 ms\n"
						, FUNC_ADPT_ARG(adapter), ADPT_ARG(intended_iface));
					/* allow only intended_iface to do scan for 2000 ms */
					rtw_mi_set_scan_deny(adapter, 2000);
					rtw_clear_scan_deny(intended_iface);
				}
			}
			break;
		case P2P_PROVISION_DISC_RESP:
		case P2P_INVIT_RESP:
			if (!answered)
				break;
			rtw_clear_scan_deny(adapter);
			#if !RTW_P2P_GROUP_INTERFACE
			rtw_mi_buddy_set_scan_deny(adapter, 2000);
			#endif
			break;
		}
		goto indicate;
	}
	#endif
	rtw_action_frame_parse(frame, frame_len, &category, &action);
	RTW_INFO("RTW_Rx:category(%u), action(%u)\n", category, action);
#ifdef CONFIG_P2P
indicate:
#endif
	#if defined(RTW_DEDICATED_P2P_DEVICE)
	/* the P2P device wdev is freed one RCU grace period after it is cleared */
	rcu_read_lock();
	if (rtw_cfg80211_redirect_pd_wdev(dvobj_to_wiphy(dvobj), get_ra(frame), &wdev))
		if (0)
			RTW_INFO("redirect to pd_wdev:%p\n", wdev);
	#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	rtw_cfg80211_rx_mgmt(wdev, freq, 0, frame, frame_len, GFP_ATOMIC);
#else
	cfg80211_rx_action(adapter->pnetdev, freq, frame, frame_len, GFP_ATOMIC);
#endif
	#if defined(RTW_DEDICATED_P2P_DEVICE)
	rcu_read_unlock();
	#endif
}

void rtw_cfg80211_rx_action(_adapter *adapter, union recv_frame *rframe, const char *msg)
{
	struct wireless_dev *wdev = adapter->rtw_wdev;
	u8 *frame = get_recvframe_data(rframe);
	uint frame_len = rframe->u.hdr.len;
	s32 freq;
	u8 ch, sch = rtw_get_oper_ch(adapter);
	u8 category, action;
	int type = -1;

	ch = rframe->u.hdr.attrib.ch ? rframe->u.hdr.attrib.ch : sch;
	freq = rtw_ch2freq(ch);

	RTW_INFO("RTW_Rx:ch=%d(%d), ta="MAC_FMT"\n"
		, ch, sch, MAC_ARG(get_addr2_ptr(frame)));

#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(adapter)) {
		type = rtw_mesh_check_frames_rx(adapter, frame, frame_len);
		if (type >= 0)
			goto indicate;
	}
#endif
	rtw_action_frame_parse(frame, frame_len, &category, &action);
	/*
	 * Any station in range can send this request: scans are held off for
	 * the answer only where an exchange of user space it can belong to is
	 * open (rtw_gas_req.h). The frame goes up below in every case.
	 */
	if (category == RTW_WLAN_CATEGORY_PUBLIC && action == ACT_PUBLIC_GAS_INITIAL_REQ
		&& rtw_gas_req_holds_scan(DEV_ROCH_NUM(adapter_to_dvobj(adapter)) > 0,
			MLME_IS_AP(adapter), wdev->iftype == NL80211_IFTYPE_P2P_CLIENT)) {
		rtw_mi_set_scan_deny(adapter, 200);
		rtw_mi_scan_abort(adapter, _FALSE); /*rtw_scan_abort_no_wait*/
	}
#ifdef CONFIG_RTW_MESH
indicate:
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	rtw_cfg80211_rx_mgmt(wdev, freq, 0, frame, frame_len, GFP_ATOMIC);
#else
	cfg80211_rx_action(adapter->pnetdev, freq, frame, frame_len, GFP_ATOMIC);
#endif

	if (type == -1) {
		if (msg)
			RTW_INFO("RTW_Rx:%s\n", msg);
		else
			RTW_INFO("RTW_Rx:category(%u), action(%u)\n", category, action);
	}
}

#ifdef CONFIG_RTW_80211K
void rtw_cfg80211_rx_rrm_action(_adapter *adapter, union recv_frame *rframe)
{
	struct wireless_dev *wdev = adapter->rtw_wdev;
	u8 *frame = get_recvframe_data(rframe);
	uint frame_len = rframe->u.hdr.len;
	s32 freq;
	u8 ch, sch = rtw_get_oper_ch(adapter);

	ch = rframe->u.hdr.attrib.ch ? rframe->u.hdr.attrib.ch : sch;
	freq = rtw_ch2freq(ch);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	rtw_cfg80211_rx_mgmt(wdev, freq, 0, frame, frame_len, GFP_ATOMIC);
#else
	cfg80211_rx_action(adapter->pnetdev, freq, frame, frame_len, GFP_ATOMIC);
#endif
	RTW_INFO("RTW_Rx:ch=%d(%d), ta="MAC_FMT"\n"
		, ch, sch, MAC_ARG(get_addr2_ptr(frame)));
}
#endif /* CONFIG_RTW_80211K */

void rtw_cfg80211_rx_mframe(_adapter *adapter, union recv_frame *rframe, const char *msg)
{
	struct wireless_dev *wdev = adapter->rtw_wdev;
	u8 *frame = get_recvframe_data(rframe);
	uint frame_len = rframe->u.hdr.len;
	s32 freq;
	u8 ch, sch = rtw_get_oper_ch(adapter);

	ch = rframe->u.hdr.attrib.ch ? rframe->u.hdr.attrib.ch : sch;
	freq = rtw_ch2freq(ch);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	rtw_cfg80211_rx_mgmt(wdev, freq, 0, frame, frame_len, GFP_ATOMIC);
#else
	cfg80211_rx_action(adapter->pnetdev, freq, frame, frame_len, GFP_ATOMIC);
#endif

	RTW_INFO("RTW_Rx:ch=%d(%d), ta="MAC_FMT"\n", ch, sch, MAC_ARG(get_addr2_ptr(frame)));
	if (!rtw_sae_preprocess(adapter, frame, frame_len, _FALSE, 0)) {
		if (msg)
			RTW_INFO("RTW_Rx:%s\n", msg);
		else
			RTW_INFO("RTW_Rx:frame_control:0x%02x\n", le16_to_cpu(((struct rtw_ieee80211_hdr_3addr *)rframe)->frame_ctl));
	}
}

#ifdef CONFIG_P2P
void rtw_cfg80211_issue_p2p_provision_request(_adapter *padapter, const u8 *buf, size_t len)
{
	u16	wps_devicepassword_id = 0x0000;
	uint	wps_devicepassword_id_len = 0;
	u8			wpsie[255] = { 0x00 }, p2p_ie[255] = { 0x00 };
	uint			p2p_ielen = 0;
	uint			wpsielen = 0;
	u32	devinfo_contentlen = 0;
	u8	*devinfo_content = NULL;
	u8	*src_ie;
	u16	capability = 0;
	uint capability_len = 0;

	unsigned char category = RTW_WLAN_CATEGORY_PUBLIC;
	u8			action = P2P_PUB_ACTION_ACTION;
	u8			dialogToken = 1;
	u32			p2poui = cpu_to_be32(P2POUI);
	u8			oui_subtype = P2P_PROVISION_DISC_REQ;
	u32			p2pielen = 0;
#ifdef CONFIG_WFD
	u32					wfdielen = 0;
#endif

	struct xmit_frame			*pmgntframe;
	struct pkt_attrib			*pattrib;
	unsigned char					*pframe;
	struct rtw_ieee80211_hdr	*pwlanhdr;
	unsigned short				*fctrl;
	struct xmit_priv			*pxmitpriv = &(padapter->xmitpriv);
	struct mlme_ext_priv	*pmlmeext = &(padapter->mlmeextpriv);

	struct wifidirect_info *pwdinfo = &(padapter->wdinfo);
	u8 *frame_body = (unsigned char *)(buf + sizeof(struct rtw_ieee80211_hdr_3addr));
	size_t frame_body_len = len - sizeof(struct rtw_ieee80211_hdr_3addr);


	RTW_INFO("[%s] In\n", __FUNCTION__);

	/* prepare for building provision_request frame	 */
	_rtw_memcpy(pwdinfo->tx_prov_disc_info.peerIFAddr, GetAddr1Ptr(buf), ETH_ALEN);
	_rtw_memcpy(pwdinfo->tx_prov_disc_info.peerDevAddr, GetAddr1Ptr(buf), ETH_ALEN);

	pwdinfo->tx_prov_disc_info.wps_config_method_request = WPS_CM_PUSH_BUTTON;

	/*
	 * The elements of the caller's frame are read where they lie:
	 * wpsie[] and p2p_ie[] hold only what is built below.
	 */
	src_ie = rtw_get_wps_ie(frame_body + _PUBLIC_ACTION_IE_OFFSET_, frame_body_len - _PUBLIC_ACTION_IE_OFFSET_, NULL, &wpsielen);
	rtw_get_wps_attr_content(src_ie, wpsielen, WPS_ATTR_DEVICE_PWID, (u8 *) &wps_devicepassword_id, &wps_devicepassword_id_len);
	wps_devicepassword_id = be16_to_cpu(wps_devicepassword_id);

	switch (wps_devicepassword_id) {
	case WPS_DPID_PIN:
		pwdinfo->tx_prov_disc_info.wps_config_method_request = WPS_CM_LABEL;
		break;
	case WPS_DPID_USER_SPEC:
		pwdinfo->tx_prov_disc_info.wps_config_method_request = WPS_CM_DISPLYA;
		break;
	case WPS_DPID_MACHINE_SPEC:
		break;
	case WPS_DPID_REKEY:
		break;
	case WPS_DPID_PBC:
		pwdinfo->tx_prov_disc_info.wps_config_method_request = WPS_CM_PUSH_BUTTON;
		break;
	case WPS_DPID_REGISTRAR_SPEC:
		pwdinfo->tx_prov_disc_info.wps_config_method_request = WPS_CM_KEYPAD;
		break;
	default:
		break;
	}


	src_ie = rtw_get_p2p_ie(frame_body + _PUBLIC_ACTION_IE_OFFSET_, frame_body_len - _PUBLIC_ACTION_IE_OFFSET_, NULL, &p2p_ielen);
	if (src_ie) {
		/*
		 * The Device Info attribute is as long as its device name
		 * and secondary device types make it. It goes into the
		 * request whole, or not at all when the one element built
		 * below cannot hold it behind its OUI (4 bytes) and the
		 * capability attribute (5), with its own header (3).
		 */
		devinfo_content = rtw_get_p2p_attr_content(src_ie, p2p_ielen, P2P_ATTR_DEVICE_INFO, NULL, &devinfo_contentlen);
		if (devinfo_contentlen > sizeof(p2p_ie) - 4 - 5 - 3) {
			devinfo_content = NULL;
			devinfo_contentlen = 0;
		}
		rtw_get_p2p_attr_content(src_ie, p2p_ielen, P2P_ATTR_CAPABILITY, (u8 *)&capability, &capability_len);
	}


	/* start to build provision_request frame	 */
	_rtw_memset(wpsie, 0, sizeof(wpsie));
	_rtw_memset(p2p_ie, 0, sizeof(p2p_ie));
	p2p_ielen = 0;

	pmgntframe = alloc_mgtxmitframe(pxmitpriv);
	if (pmgntframe == NULL)
		return;


	/* update attribute */
	pattrib = &pmgntframe->attrib;
	update_mgntframe_attrib(padapter, pattrib);

	_rtw_memset(pmgntframe->buf_addr, 0, WLANHDR_OFFSET + TXDESC_OFFSET);

	pframe = (u8 *)(pmgntframe->buf_addr) + TXDESC_OFFSET;
	pwlanhdr = (struct rtw_ieee80211_hdr *)pframe;

	fctrl = &(pwlanhdr->frame_ctl);
	*(fctrl) = 0;

	_rtw_memcpy(pwlanhdr->addr1, pwdinfo->tx_prov_disc_info.peerDevAddr, ETH_ALEN);
	_rtw_memcpy(pwlanhdr->addr2, adapter_mac_addr(padapter), ETH_ALEN);
	_rtw_memcpy(pwlanhdr->addr3, pwdinfo->tx_prov_disc_info.peerDevAddr, ETH_ALEN);

	pattrib->seqnum = rtw_seq_next(&pmlmeext->mgnt_seq);
	SetSeqNum(pwlanhdr, pattrib->seqnum);
	set_frame_sub_type(pframe, WIFI_ACTION);

	pframe += sizeof(struct rtw_ieee80211_hdr_3addr);
	pattrib->pktlen = sizeof(struct rtw_ieee80211_hdr_3addr);

	pframe = rtw_set_fixed_ie(pframe, 1, &(category), &(pattrib->pktlen));
	pframe = rtw_set_fixed_ie(pframe, 1, &(action), &(pattrib->pktlen));
	pframe = rtw_set_fixed_ie(pframe, 4, (unsigned char *) &(p2poui), &(pattrib->pktlen));
	pframe = rtw_set_fixed_ie(pframe, 1, &(oui_subtype), &(pattrib->pktlen));
	pframe = rtw_set_fixed_ie(pframe, 1, &(dialogToken), &(pattrib->pktlen));


	/* build_prov_disc_request_p2p_ie	 */
	/*	P2P OUI */
	p2pielen = 0;
	p2p_ie[p2pielen++] = 0x50;
	p2p_ie[p2pielen++] = 0x6F;
	p2p_ie[p2pielen++] = 0x9A;
	p2p_ie[p2pielen++] = 0x09;	/*	WFA P2P v1.0 */

	/*	Commented by Albert 20110301 */
	/*	According to the P2P Specification, the provision discovery request frame should contain 3 P2P attributes */
	/*	1. P2P Capability */
	/*	2. Device Info */
	/*	3. Group ID ( When joining an operating P2P Group ) */

	/*	P2P Capability ATTR */
	/*	Type:	 */
	p2p_ie[p2pielen++] = P2P_ATTR_CAPABILITY;

	/*	Length: */
	/* *(u16*) ( p2pie + p2pielen ) = cpu_to_le16( 0x0002 ); */
	RTW_PUT_LE16(p2p_ie + p2pielen, 0x0002);
	p2pielen += 2;

	/*	Value: */
	/*	Device Capability Bitmap, 1 byte */
	/*	Group Capability Bitmap, 1 byte */
	_rtw_memcpy(p2p_ie + p2pielen, &capability, 2);
	p2pielen += 2;


	/*	Device Info ATTR */
	/*	Type: */
	p2p_ie[p2pielen++] = P2P_ATTR_DEVICE_INFO;

	/*	Length: */
	/*	21->P2P Device Address (6bytes) + Config Methods (2bytes) + Primary Device Type (8bytes)  */
	/*	+ NumofSecondDevType (1byte) + WPS Device Name ID field (2bytes) + WPS Device Name Len field (2bytes) */
	/* *(u16*) ( p2pie + p2pielen ) = cpu_to_le16( 21 + pwdinfo->device_name_len ); */
	RTW_PUT_LE16(p2p_ie + p2pielen, devinfo_contentlen);
	p2pielen += 2;

	/*	Value: */
	if (devinfo_contentlen)
		_rtw_memcpy(p2p_ie + p2pielen, devinfo_content, devinfo_contentlen);
	p2pielen += devinfo_contentlen;


	pframe = rtw_set_ie(pframe, _VENDOR_SPECIFIC_IE_, p2pielen, (unsigned char *) p2p_ie, &p2p_ielen);
	/* p2pielen = build_prov_disc_request_p2p_ie( pwdinfo, pframe, NULL, 0, pwdinfo->tx_prov_disc_info.peerDevAddr); */
	/* pframe += p2pielen; */
	pattrib->pktlen += p2p_ielen;

	wpsielen = 0;
	/*	WPS OUI */
	*(u32 *)(wpsie) = cpu_to_be32(WPSOUI);
	wpsielen += 4;

	/*	WPS version */
	/*	Type: */
	*(u16 *)(wpsie + wpsielen) = cpu_to_be16(WPS_ATTR_VER1);
	wpsielen += 2;

	/*	Length: */
	*(u16 *)(wpsie + wpsielen) = cpu_to_be16(0x0001);
	wpsielen += 2;

	/*	Value: */
	wpsie[wpsielen++] = WPS_VERSION_1;	/*	Version 1.0 */

	/*	Config Method */
	/*	Type: */
	*(u16 *)(wpsie + wpsielen) = cpu_to_be16(WPS_ATTR_CONF_METHOD);
	wpsielen += 2;

	/*	Length: */
	*(u16 *)(wpsie + wpsielen) = cpu_to_be16(0x0002);
	wpsielen += 2;

	/*	Value: */
	*(u16 *)(wpsie + wpsielen) = cpu_to_be16(pwdinfo->tx_prov_disc_info.wps_config_method_request);
	wpsielen += 2;

	pframe = rtw_set_ie(pframe, _VENDOR_SPECIFIC_IE_, wpsielen, (unsigned char *) wpsie, &pattrib->pktlen);


#ifdef CONFIG_WFD
	wfdielen = build_provdisc_req_wfd_ie(pwdinfo, pframe);
	pframe += wfdielen;
	pattrib->pktlen += wfdielen;
#endif

	pattrib->last_txcmdsz = pattrib->pktlen;

	/* dump_mgntframe(padapter, pmgntframe); */
	/* handed to the transmit path: the request a response may answer */
	rtw_p2p_sent_set(&adapter_wdev_data(padapter)->pd_req, pwdinfo->tx_prov_disc_info.peerDevAddr,
		dialogToken);
	if (dump_mgntframe_and_wait_ack(padapter, pmgntframe) != _SUCCESS)
		RTW_INFO("%s, ack to\n", __func__);

	#if 0
	if(wps_devicepassword_id == WPS_DPID_REGISTRAR_SPEC) {
		RTW_INFO("waiting for p2p peer key-in PIN CODE\n");
		rtw_msleep_os(15000); /* 15 sec for key in PIN CODE, workaround for GS2 before issuing Nego Req. */
	}
	#endif

}

#ifdef CONFIG_RTW_80211R
static s32 cfg80211_rtw_update_ft_ies(struct wiphy *wiphy,
	struct net_device *ndev,
	struct cfg80211_update_ft_ies_params *ftie)
{
	_adapter *padapter = NULL;
	struct mlme_priv *pmlmepriv = NULL;
	struct ft_roam_info *pft_roam = NULL;
	_irqL irqL;
	u8 *p;
	u8 *pie = NULL;
	u32 ie_len = 0;

	if (ndev == NULL)
		return  -EINVAL;

	padapter = (_adapter *)rtw_netdev_priv(ndev);
	pmlmepriv = &(padapter->mlmepriv);
	pft_roam = &(pmlmepriv->ft_roam);

	p = (u8 *)ftie->ie;
	if (ftie->ie_len <= sizeof(pft_roam->updated_ft_ies)) {
		_enter_critical_bh(&pmlmepriv->lock, &irqL);
		_rtw_memcpy(pft_roam->updated_ft_ies, ftie->ie, ftie->ie_len);
		pft_roam->updated_ft_ies_len = ftie->ie_len;
		_exit_critical_bh(&pmlmepriv->lock, &irqL);
	} else {
		RTW_ERR("FTIEs parsing fail!\n");
		return -EINVAL;
	}

	if (rtw_ft_roam_status(padapter, RTW_FT_AUTHENTICATED_STA)) {
		RTW_PRINT("auth success, start reassoc\n");
		rtw_ft_lock_set_status(padapter, RTW_FT_ASSOCIATING_STA, &irqL);
		start_clnt_assoc(padapter);
	}

	return 0;
}
#endif

inline void rtw_cfg80211_set_is_roch(_adapter *adapter, bool val)
{
	adapter->cfg80211_wdinfo.is_ro_ch = val;
	rtw_mi_update_iface_status(&(adapter->mlmepriv), 0);
}

inline bool rtw_cfg80211_get_is_roch(_adapter *adapter)
{
	return adapter->cfg80211_wdinfo.is_ro_ch;
}

inline bool rtw_cfg80211_is_ro_ch_once(_adapter *adapter)
{
	return adapter->cfg80211_wdinfo.last_ro_ch_time ? 1 : 0;
}

inline void rtw_cfg80211_set_last_ro_ch_time(_adapter *adapter)
{
	adapter->cfg80211_wdinfo.last_ro_ch_time = rtw_get_current_time();

	if (!adapter->cfg80211_wdinfo.last_ro_ch_time)
		adapter->cfg80211_wdinfo.last_ro_ch_time++;
}

inline s32 rtw_cfg80211_get_last_ro_ch_passing_ms(_adapter *adapter)
{
	return rtw_get_passing_time_ms(adapter->cfg80211_wdinfo.last_ro_ch_time);
}

static s32 cfg80211_rtw_remain_on_channel(struct wiphy *wiphy,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	struct wireless_dev *wdev,
#else
	struct net_device *ndev,
#endif
	struct ieee80211_channel *channel,
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 8, 0))
	enum nl80211_channel_type channel_type,
#endif
	unsigned int duration,
#if RTW_ROC_COOKIE_BY_VALUE
	u64 roc_cookie
#else
	u64 *cookie
#endif
#if RTW_ROC_HAS_RX_ADDR
	/* always NULL: cfg80211 refuses an address without NL80211_EXT_FEATURE_ROC_ADDR_FILTER */
	, const u8 *rx_addr
#endif
	)
{
#if RTW_ROC_COOKIE_BY_VALUE
	u64 *cookie = &roc_cookie; /* cfg80211 allocated it */
#endif
	s32 err = 0;
	u8 remain_ch = (u8) ieee80211_frequency_to_channel(channel->center_freq);
	_adapter *padapter = NULL;
	struct rtw_wdev_priv *pwdev_priv;
	struct wifidirect_info *pwdinfo;
	struct cfg80211_wifidirect_info *pcfg80211_wdinfo;
	/* a P2P function the enable did not set up is not put in the listen state */
	int listen = 1;
#ifdef CONFIG_CONCURRENT_MODE
	u8 is_p2p_find = _FALSE;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	#if defined(RTW_DEDICATED_P2P_DEVICE)
	if (wdev == wiphy_to_pd_wdev(wiphy))
		padapter = wiphy_to_adapter(wiphy);
	else
	#endif
	if (wdev_to_ndev(wdev))
		padapter = (_adapter *)rtw_netdev_priv(wdev_to_ndev(wdev));
	else {
		err = -EINVAL;
		goto exit;
	}
#else
	struct wireless_dev *wdev;

	if (ndev == NULL) {
		err = -EINVAL;
		goto exit;
	}
	padapter = (_adapter *)rtw_netdev_priv(ndev);
	wdev = ndev_to_wdev(ndev);
#endif

	/*
	 * Not for the monitor vif: the request would abort the interface's
	 * scan, turn on its P2P role and take the radio off its channel, and
	 * the vif's wireless device would be kept for the report at the end,
	 * past a delete of the vif.
	 */
	if (wdev_to_ndev(wdev) && rtw_cfg80211_ndev_is_mon_vif(wdev_to_ndev(wdev))) {
		err = -EOPNOTSUPP;
		goto exit;
	}

	pwdev_priv = adapter_wdev_data(padapter);
	pwdinfo = &padapter->wdinfo;
	pcfg80211_wdinfo = &padapter->cfg80211_wdinfo;
#ifdef CONFIG_CONCURRENT_MODE
	is_p2p_find = (duration < (pwdinfo->ext_listen_interval)) ? _TRUE : _FALSE;
#endif

#if !RTW_ROC_COOKIE_BY_VALUE
	*cookie = ATOMIC_INC_RETURN(&pcfg80211_wdinfo->ro_ch_cookie_gen);
#endif

	RTW_INFO(FUNC_ADPT_FMT"%s ch:%u duration:%d, cookie:0x%llx\n"
		, FUNC_ADPT_ARG(padapter), wdev == wiphy_to_pd_wdev(wiphy) ? " PD" : ""
		, remain_ch, duration, *cookie);

	if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), remain_ch)) {
		RTW_WARN(FUNC_ADPT_FMT" invalid ch:%u\n", FUNC_ADPT_ARG(padapter), remain_ch);
		err = -EFAULT;
		goto exit;
	}

#ifdef CONFIG_MP_INCLUDED
	if (rtw_mp_mode_check(padapter)) {
		RTW_INFO("MP mode block remain_on_channel request\n");
		err = -EFAULT;
		goto exit;
	}
#endif

	if (_FAIL == rtw_pwr_wakeup(padapter)) {
		err = -EFAULT;
		goto exit;
	}

	rtw_scan_abort(padapter);
#ifdef CONFIG_CONCURRENT_MODE
	/*don't scan_abort during p2p_listen.*/
	if (is_p2p_find)
		rtw_mi_buddy_scan_abort(padapter, _TRUE);
#endif /*CONFIG_CONCURRENT_MODE*/

	if (rtw_cfg80211_get_is_roch(padapter) == _TRUE) {
		_cancel_timer_ex(&padapter->cfg80211_wdinfo.remain_on_ch_timer);
		p2p_cancel_roch_cmd(padapter, 0, NULL, RTW_CMDF_WAIT_ACK);
	}

	/* if(!rtw_p2p_chk_role(pwdinfo, P2P_ROLE_CLIENT) && !rtw_p2p_chk_role(pwdinfo, P2P_ROLE_GO)) */
	if (rtw_p2p_chk_state(pwdinfo, P2P_STATE_NONE)
		#if defined(CONFIG_ANDROID) && !defined(RTW_SINGLE_WIPHY)
		&& (!is_primary_adapter(padapter))
		/*wlan0 can't be p2p device in CONFIG_ANDROID */
		#endif
	){
		if (rtw_p2p_enable(padapter, P2P_ROLE_DEVICE) != _SUCCESS)
			listen = 0;
		padapter->wdinfo.listen_channel = remain_ch;
		RTW_INFO(FUNC_ADPT_FMT" init listen_channel %u\n"
			, FUNC_ADPT_ARG(padapter), padapter->wdinfo.listen_channel);
	} else if (rtw_p2p_chk_state(pwdinfo , P2P_STATE_LISTEN)
		&& (time_after_eq(rtw_get_current_time(), pwdev_priv->probe_resp_ie_update_time)
			&& rtw_get_passing_time_ms(pwdev_priv->probe_resp_ie_update_time) < 50)
	) {
		if (padapter->wdinfo.listen_channel != remain_ch) {
			padapter->wdinfo.listen_channel = remain_ch;
			RTW_INFO(FUNC_ADPT_FMT" update listen_channel %u\n"
				, FUNC_ADPT_ARG(padapter), padapter->wdinfo.listen_channel);
		}
	} else {
		rtw_p2p_set_pre_state(pwdinfo, rtw_p2p_state(pwdinfo));
#ifdef CONFIG_DEBUG_CFG80211
		RTW_INFO("%s, role=%d, p2p_state=%d\n", __func__, rtw_p2p_role(pwdinfo), rtw_p2p_state(pwdinfo));
#endif
	}

	if (listen)
		rtw_p2p_set_state(pwdinfo, P2P_STATE_LISTEN);

	#ifdef RTW_ROCH_DURATION_ENLARGE
	if (duration < 400)
		duration = duration * 3; /* extend from exper */
	#endif

#if defined(RTW_ROCH_BACK_OP) && defined(CONFIG_CONCURRENT_MODE)
	if (rtw_mi_check_status(padapter, MI_LINKED)) {
		if (is_p2p_find) /* p2p_find , duration<1000 */
			duration = duration + pwdinfo->ext_listen_interval;
		else /* p2p_listen, duration=5000 */
			duration = pwdinfo->ext_listen_interval + (pwdinfo->ext_listen_interval / 4);
	}
#endif /*defined (RTW_ROCH_BACK_OP) && defined(CONFIG_CONCURRENT_MODE) */

	rtw_cfg80211_set_is_roch(padapter, _TRUE);
	pcfg80211_wdinfo->ro_ch_wdev = wdev;
	pcfg80211_wdinfo->remain_on_ch_cookie = *cookie;
	rtw_cfg80211_set_last_ro_ch_time(padapter);
	_rtw_memcpy(&pcfg80211_wdinfo->remain_on_ch_channel, channel, sizeof(struct ieee80211_channel));
	#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 8, 0))
	pcfg80211_wdinfo->remain_on_ch_type = channel_type;
	#endif
	pcfg80211_wdinfo->restore_channel = rtw_get_oper_ch(padapter);

	/*
	 * Refused by its handler (the set changed since the check above), or
	 * not done in time: no listen is reported, and a handler that runs late
	 * finds none to start (ro_ch_handler()).
	 */
	if (p2p_roch_cmd(padapter, *cookie, wdev, channel, pcfg80211_wdinfo->remain_on_ch_type,
		duration, RTW_CMDF_WAIT_ACK) != _SUCCESS) {
		rtw_cfg80211_set_is_roch(padapter, _FALSE);
		err = -EFAULT;
		goto exit;
	}

	/*
	 * Reported from inside the request, on purpose: the command above was
	 * waited for, so the radio is on the channel, and
	 * cfg80211_ready_on_channel() only sends the event (it reads no state
	 * that cfg80211 sets when this function returns, unlike
	 * cfg80211_scan_done() for a scan). The event carries the cookie the
	 * answer to the request carries.
	 */
	rtw_cfg80211_ready_on_channel(wdev, *cookie, channel, channel_type, duration, GFP_KERNEL);
exit:
	return err;
}

static s32 cfg80211_rtw_cancel_remain_on_channel(struct wiphy *wiphy,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	struct wireless_dev *wdev,
#else
	struct net_device *ndev,
#endif
	u64 cookie)
{
	s32 err = 0;
	_adapter *padapter;
	struct rtw_wdev_priv *pwdev_priv;
	struct wifidirect_info *pwdinfo;
	struct cfg80211_wifidirect_info *pcfg80211_wdinfo;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	#if defined(RTW_DEDICATED_P2P_DEVICE)
	if (wdev == wiphy_to_pd_wdev(wiphy))
		padapter = wiphy_to_adapter(wiphy);
	else
	#endif
	if (wdev_to_ndev(wdev))
		padapter = (_adapter *)rtw_netdev_priv(wdev_to_ndev(wdev));
	else {
		err = -EINVAL;
		goto exit;
	}
#else
	struct wireless_dev *wdev;

	if (ndev == NULL) {
		err = -EINVAL;
		goto exit;
	}
	padapter = (_adapter *)rtw_netdev_priv(ndev);
	wdev = ndev_to_wdev(ndev);
#endif

	/* the vif has none to cancel (it is refused one), and must not cancel the interface's */
	if (wdev_to_ndev(wdev) && rtw_cfg80211_ndev_is_mon_vif(wdev_to_ndev(wdev))) {
		err = -EOPNOTSUPP;
		goto exit;
	}

	pwdev_priv = adapter_wdev_data(padapter);
	pwdinfo = &padapter->wdinfo;
	pcfg80211_wdinfo = &padapter->cfg80211_wdinfo;

	RTW_INFO(FUNC_ADPT_FMT"%s cookie:0x%llx\n"
		, FUNC_ADPT_ARG(padapter), wdev == wiphy_to_pd_wdev(wiphy) ? " PD" : ""
		, cookie);

	if (rtw_cfg80211_get_is_roch(padapter) == _TRUE) {
		_cancel_timer_ex(&padapter->cfg80211_wdinfo.remain_on_ch_timer);
		p2p_cancel_roch_cmd(padapter, cookie, wdev, RTW_CMDF_WAIT_ACK);
	}

exit:
	return err;
}

inline int rtw_cfg80211_iface_has_p2p_group_cap(_adapter *adapter)
{
#if RTW_P2P_GROUP_INTERFACE
	if (is_primary_adapter(adapter))
		return 0;
#endif
	return 1;
}

inline int rtw_cfg80211_is_p2p_scan(_adapter *adapter)
{
#if RTW_P2P_GROUP_INTERFACE
	if (rtw_cfg80211_iface_has_p2p_group_cap(adapter))
#endif
	{
		struct wifidirect_info *wdinfo = &adapter->wdinfo;

		return rtw_p2p_chk_state(wdinfo, P2P_STATE_SCAN)
			|| rtw_p2p_chk_state(wdinfo, P2P_STATE_FIND_PHASE_SEARCH);
	}

#if RTW_P2P_GROUP_INTERFACE
	#if defined(RTW_DEDICATED_P2P_DEVICE)
	if (wiphy_to_pd_wdev(adapter_to_wiphy(adapter))) /* pd_wdev exist */
		return rtw_cfg80211_is_scan_by_pd_wdev(adapter);
	#endif
	{
		/*
		* For 2 RTW_P2P_GROUP_INTERFACE cases:
		* 1. RTW_DEDICATED_P2P_DEVICE defined but upper layer don't use pd_wdev or
		* 2. RTW_DEDICATED_P2P_DEVICE not defined
		*/
		struct rtw_wdev_priv *wdev_data = adapter_wdev_data(adapter);
		_irqL irqL;
		int is_p2p_scan = 0;

		_enter_critical_bh(&wdev_data->scan_req_lock, &irqL);
		if (wdev_data->scan_request
			&& wdev_data->scan_request->n_ssids
			&& wdev_data->scan_request->ssids
			&& wdev_data->scan_request->ie
		) {
			if (_rtw_memcmp(wdev_data->scan_request->ssids[0].ssid, "DIRECT-", 7)
				&& rtw_get_p2p_ie((u8 *)wdev_data->scan_request->ie, wdev_data->scan_request->ie_len, NULL, NULL))
				is_p2p_scan = 1;
		}
		_exit_critical_bh(&wdev_data->scan_req_lock, &irqL);

		return is_p2p_scan;
	}
#endif
}

#if defined(RTW_DEDICATED_P2P_DEVICE)
int rtw_pd_iface_alloc(struct wiphy *wiphy, const char *name, struct wireless_dev **pd_wdev)
{
	struct rtw_wiphy_data *wiphy_data = rtw_wiphy_priv(wiphy);
	struct wireless_dev *wdev = NULL;
	struct rtw_netdev_priv_indicator *npi;
	_adapter *primary_adpt = wiphy_to_adapter(wiphy);
	int ret = 0;

	if (wiphy_data->pd_wdev) {
		RTW_WARN(FUNC_WIPHY_FMT" pd_wdev already exists\n", FUNC_WIPHY_ARG(wiphy));
		ret = -EBUSY;
		goto exit;
	}

	wdev = (struct wireless_dev *)rtw_zmalloc(sizeof(struct wireless_dev));
	if (!wdev) {
		RTW_WARN(FUNC_WIPHY_FMT" allocate wdev fail\n", FUNC_WIPHY_ARG(wiphy));
		ret = -ENOMEM;
		goto exit;
	}

	wdev->wiphy = wiphy;
	wdev->iftype = NL80211_IFTYPE_P2P_DEVICE;
	_rtw_memcpy(wdev->address, adapter_mac_addr(primary_adpt), ETH_ALEN);

	/* RX reads it under RCU (rtw_cfg80211_rx_p2p_action_public()) */
	rcu_assign_pointer(wiphy_data->pd_wdev, wdev);
	*pd_wdev = wdev;

	RTW_INFO(FUNC_WIPHY_FMT" pd_wdev:%p, addr="MAC_FMT" added\n"
		, FUNC_WIPHY_ARG(wiphy), wdev, MAC_ARG(wdev_address(wdev)));

exit:
	if (ret && wdev) {
		rtw_mfree((u8 *)wdev, sizeof(struct wireless_dev));
		wdev = NULL;
	}

	return ret;
}

void rtw_pd_iface_free(struct wiphy *wiphy)
{
	struct dvobj_priv *dvobj = wiphy_to_dvobj(wiphy);
	struct rtw_wiphy_data *wiphy_data = rtw_wiphy_priv(wiphy);
	struct wireless_dev *pd_wdev;
	u8 rtnl_lock_needed;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0))
	bool wiphy_lock_needed;
#endif

	rtnl_lock_needed = rtw_rtnl_lock_needed(dvobj);
	if (rtnl_lock_needed)
		rtnl_lock();
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0))
	/*
	 * cfg80211_unregister_wdev() wants the RTNL and the wiphy mutex. The
	 * del_virtual_intf op holds both; rtw_wiphy_unregister() holds neither.
	 */
	wiphy_lock_needed = rtnl_lock_needed || !dvobj->rtnl_holder_has_wiphy;
	if (wiphy_lock_needed)
		wiphy_lock(wiphy);
#endif
	/*
	 * Read it only under the locks that every writer holds: at rmmod the
	 * primary netdev goes first, wpa_supplicant then deletes its P2P device
	 * through the del_virtual_intf op, and that op frees it while this path
	 * waits for the locks.
	 */
	pd_wdev = wiphy_data->pd_wdev;
	if (pd_wdev) {
		RTW_INFO(FUNC_WIPHY_FMT" pd_wdev:%p, addr="MAC_FMT"\n"
			, FUNC_WIPHY_ARG(wiphy), pd_wdev, MAC_ARG(wdev_address(pd_wdev)));
		cfg80211_unregister_wdev(pd_wdev);
		RCU_INIT_POINTER(wiphy_data->pd_wdev, NULL);
	}
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0))
	if (wiphy_lock_needed)
		wiphy_unlock(wiphy);
#endif
	if (rtnl_lock_needed)
		rtnl_unlock();

	if (pd_wdev) {
		/* RX may still hold it inside rcu_read_lock() */
		synchronize_rcu();
		rtw_mfree((u8 *)pd_wdev, sizeof(struct wireless_dev));
	}
}

static int cfg80211_rtw_start_p2p_device(struct wiphy *wiphy, struct wireless_dev *wdev)
{
	_adapter *adapter = wiphy_to_adapter(wiphy);

	RTW_INFO(FUNC_WIPHY_FMT" wdev=%p\n", FUNC_WIPHY_ARG(wiphy), wdev);

	rtw_p2p_enable(adapter, P2P_ROLE_DEVICE);
	return 0;
}

static void cfg80211_rtw_stop_p2p_device(struct wiphy *wiphy, struct wireless_dev *wdev)
{
	_adapter *adapter = wiphy_to_adapter(wiphy);
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(adapter);

	RTW_INFO(FUNC_WIPHY_FMT" wdev=%p\n", FUNC_WIPHY_ARG(wiphy), wdev);

	if (rtw_cfg80211_is_p2p_scan(adapter))
		rtw_scan_abort(adapter);

	/*
	 * The P2P device's scan is kept in the primary adapter's scan state,
	 * and cfg80211 frees a scan request on this wdev as soon as this op
	 * returns. A survey the abort did not finish, or a deferred completion,
	 * would then write to a freed request: complete it now, as aborted.
	 * cfg80211 holds the wiphy mutex, so no new scan starts meanwhile.
	 */
	if (rtw_cfg80211_is_scan_by_pd_wdev(adapter)) {
		cancel_delayed_work_sync(&pwdev_priv->scan_done_work);
		if (rtw_cfg80211_is_scan_by_pd_wdev(adapter))
			rtw_cfg80211_indicate_scan_done(adapter, _TRUE);
	}

	rtw_p2p_enable(adapter, P2P_ROLE_DISABLE);
}

inline int rtw_cfg80211_redirect_pd_wdev(struct wiphy *wiphy, u8 *ra, struct wireless_dev **wdev)
{
	/* the caller holds rcu_read_lock() */
	struct wireless_dev *pd_wdev = rcu_dereference(wiphy_to_pd_wdev(wiphy));

	if (pd_wdev && pd_wdev != *wdev
		&& _rtw_memcmp(wdev_address(pd_wdev), ra, ETH_ALEN) == _TRUE
	) {
		*wdev = pd_wdev;
		return 1;
	}
	return 0;
}

inline int rtw_cfg80211_is_scan_by_pd_wdev(_adapter *adapter)
{
	struct wiphy *wiphy = adapter_to_wiphy(adapter);
	struct rtw_wdev_priv *wdev_data = adapter_wdev_data(adapter);
	struct wireless_dev *wdev = NULL;
	_irqL irqL;

	_enter_critical_bh(&wdev_data->scan_req_lock, &irqL);
	if (wdev_data->scan_request)
		wdev = wdev_data->scan_request->wdev;
	_exit_critical_bh(&wdev_data->scan_req_lock, &irqL);

	if (wdev && wdev == wiphy_to_pd_wdev(wiphy))
		return 1;

	return 0;
}
#endif /* RTW_DEDICATED_P2P_DEVICE */
#endif /* CONFIG_P2P */

inline void rtw_cfg80211_set_is_mgmt_tx(_adapter *adapter, u8 val)
{
	struct rtw_wdev_priv *wdev_priv = adapter_wdev_data(adapter);

	wdev_priv->is_mgmt_tx = val;
	rtw_mi_update_iface_status(&(adapter->mlmepriv), 0);
}

inline u8 rtw_cfg80211_get_is_mgmt_tx(_adapter *adapter)
{
	struct rtw_wdev_priv *wdev_priv = adapter_wdev_data(adapter);

	return wdev_priv->is_mgmt_tx;
}

static int _cfg80211_rtw_mgmt_tx(_adapter *padapter, u8 tx_ch, u8 no_cck, const u8 *buf, size_t len, int wait_ack, u8 *outcome)
{
	struct xmit_frame	*pmgntframe;
	struct pkt_attrib	*pattrib;
	unsigned char	*pframe;
	int ret = _FAIL;
	bool ack = _TRUE;
	u8 w = RTW_MGNT_TX_SENT;
	struct rtw_ieee80211_hdr *pwlanhdr;
#if defined(RTW_ROCH_BACK_OP) && defined(CONFIG_P2P) && defined(CONFIG_CONCURRENT_MODE)
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
#endif
	struct xmit_priv	*pxmitpriv = &(padapter->xmitpriv);
	struct mlme_ext_priv	*pmlmeext = &(padapter->mlmeextpriv);
	u8 u_ch = rtw_mi_get_union_chan(padapter);
	u8 leave_op = 0;
#ifdef CONFIG_P2P
	struct cfg80211_wifidirect_info *pcfg80211_wdinfo = &padapter->cfg80211_wdinfo;
	#ifdef CONFIG_CONCURRENT_MODE
	struct wifidirect_info *pwdinfo = &padapter->wdinfo;
	#endif
#endif

	rtw_cfg80211_set_is_mgmt_tx(padapter, 1);

#ifdef CONFIG_BT_COEXIST
	rtw_btcoex_ScanNotify(padapter, _TRUE);
#endif

#ifdef CONFIG_P2P
	if (rtw_cfg80211_get_is_roch(padapter) == _TRUE) {
		#ifdef CONFIG_CONCURRENT_MODE
		if (!check_fwstate(&padapter->mlmepriv, _FW_LINKED)) {
			RTW_INFO("%s, extend ro ch time\n", __func__);
			_set_timer(&padapter->cfg80211_wdinfo.remain_on_ch_timer, pwdinfo->ext_listen_period);
		}
		#endif /* CONFIG_CONCURRENT_MODE */
	}
#endif /* CONFIG_P2P */

#ifdef CONFIG_MCC_MODE
	if (MCC_EN(padapter)) {
		if (rtw_hal_check_mcc_status(padapter, MCC_STATUS_DOING_MCC))
			/* don't set channel, issue frame directly */
			goto issue_mgmt_frame;
	}
#endif /* CONFIG_MCC_MODE */

	if (rtw_mi_check_status(padapter, MI_LINKED)
		&& tx_ch != u_ch
	) {
		rtw_leave_opch(padapter);
		leave_op = 1;

		#if defined(RTW_ROCH_BACK_OP) && defined(CONFIG_P2P) && defined(CONFIG_CONCURRENT_MODE)
		if (rtw_cfg80211_get_is_roch(padapter)
			&& ATOMIC_READ(&pwdev_priv->switch_ch_to) == 1
		) {
			u16 ext_listen_period;

			if (check_fwstate(&padapter->mlmepriv, _FW_LINKED))
				ext_listen_period = 500;
			else
				ext_listen_period = pwdinfo->ext_listen_period;
			ATOMIC_SET(&pwdev_priv->switch_ch_to, 0);
			_set_timer(&pwdinfo->ap_p2p_switch_timer, ext_listen_period);
			RTW_INFO("%s, set switch ch timer, period=%d\n", __func__, ext_listen_period);
		}
		#endif /* RTW_ROCH_BACK_OP && CONFIG_P2P && CONFIG_CONCURRENT_MODE */
	}

	if (tx_ch != rtw_get_oper_ch(padapter))
		set_channel_bwmode(padapter, tx_ch, HAL_PRIME_CHNL_OFFSET_DONT_CARE, CHANNEL_WIDTH_20);
#ifdef CONFIG_MCC_MODE
issue_mgmt_frame:
#endif
	/*
	 * The frame is copied into a management xmit buffer below.
	 * cfg80211_rtw_mgmt_tx() has refused a longer one; this is for a
	 * frame that grew on the way here (the mesh path may replace it).
	 */
	if (len > RTW_MGMT_TX_MAX_LEN) {
		ret = _FAIL;
		goto exit;
	}

	/* starting alloc mgmt frame to dump it */
	pmgntframe = alloc_mgtxmitframe(pxmitpriv);
	if (pmgntframe == NULL) {
		/* ret = -ENOMEM; */
		ret = _FAIL;
		goto exit;
	}

	/* update attribute */
	pattrib = &pmgntframe->attrib;
	update_mgntframe_attrib(padapter, pattrib);

	if (no_cck && IS_CCK_RATE(pattrib->rate)) {
		/* force OFDM 6M rate*/
		pattrib->rate = MGN_6M;
		pattrib->raid = rtw_get_mgntframe_raid(padapter, WIRELESS_11G);
	}

	pattrib->retry_ctrl = _FALSE;

	_rtw_memset(pmgntframe->buf_addr, 0, WLANHDR_OFFSET + TXDESC_OFFSET);

	pframe = (u8 *)(pmgntframe->buf_addr) + TXDESC_OFFSET;

	_rtw_memcpy(pframe, (void *)buf, len);
	pattrib->pktlen = len;

	pwlanhdr = (struct rtw_ieee80211_hdr *)pframe;
	/* update seq number */
	/* the frame keeps the number the caller put into it; the counter is
	 * seeded with it, so the next draw continues after this frame */
	pattrib->seqnum = GetSequence(pwlanhdr);
	ATOMIC_SET(&pmlmeext->mgnt_seq, pattrib->seqnum);

#ifdef CONFIG_P2P
	rtw_xframe_chk_wfd_ie(pmgntframe);
#endif /* CONFIG_P2P */

	pattrib->last_txcmdsz = pattrib->pktlen;

	if (wait_ack) {
#ifndef CONFIG_XMIT_ACK
		/*
		 * The chip reports no ACK in this build: the status is what became
		 * of the frame's write to the bus (rtw_mlme_ext.h). A completed
		 * write is followed by the same 50 ms as before, so a caller that
		 * goes on once it has the status (to the next frame of an exchange,
		 * off the channel) does so no sooner than it did; so is a write
		 * that completed with an error. Only a frame that never reached
		 * the bus is tried again by the caller's loop: one whose write
		 * completed with an error, or with no completion, may have gone
		 * out or still go out, and is sent once, as asked.
		 */
		w = dump_mgntframe_and_wait_write(padapter, pmgntframe, 500);
		if (w == RTW_MGNT_TX_SENT || w == RTW_MGNT_TX_WRITE_ERR)
			rtw_msleep_os(50);
		ack = w == RTW_MGNT_TX_SENT;
		ret = w == RTW_MGNT_TX_NOT_SENT ? _FAIL : _SUCCESS;
#ifdef CONFIG_DEBUG_CFG80211
		RTW_INFO("%s, write outcome %u\n", __func__, w);
#endif
#else
		if (dump_mgntframe_and_wait_ack(padapter, pmgntframe) != _SUCCESS) {
			ack = _FALSE;
			ret = _FAIL;
			w = RTW_MGNT_TX_NOT_SENT;

#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("%s, ack == _FAIL\n", __func__);
#endif
		} else {

			if (!MLME_IS_MESH(padapter)) /* TODO: remove this sleep for all mode */
				rtw_msleep_os(50);
#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("%s, ack=%d, ok!\n", __func__, ack);
#endif
			ret = _SUCCESS;
		}
#endif /* CONFIG_XMIT_ACK */
	} else {
		/* not awaited: reported as before, once handed over */
		dump_mgntframe(padapter, pmgntframe);
		ret = _SUCCESS;
	}
	if (outcome)
		*outcome = w;

exit:
	#ifdef CONFIG_P2P
	if (rtw_cfg80211_get_is_roch(padapter)
		&& !roch_stay_in_cur_chan(padapter)
		&& pcfg80211_wdinfo->remain_on_ch_channel.hw_value != u_ch
	) {
		/* roch is ongoing, switch back to rch */
		if (pcfg80211_wdinfo->remain_on_ch_channel.hw_value != tx_ch)
			set_channel_bwmode(padapter, pcfg80211_wdinfo->remain_on_ch_channel.hw_value
				, HAL_PRIME_CHNL_OFFSET_DONT_CARE, CHANNEL_WIDTH_20);
	} else
	#endif
	if (leave_op) {
		if (rtw_mi_check_status(padapter, MI_LINKED)) {
			u8 u_bw = rtw_mi_get_union_bw(padapter);
			u8 u_offset = rtw_mi_get_union_offset(padapter);

			set_channel_bwmode(padapter, u_ch, u_offset, u_bw);
		}
		rtw_back_opch(padapter);
	}

	rtw_cfg80211_set_is_mgmt_tx(padapter, 0);

#ifdef CONFIG_BT_COEXIST
	rtw_btcoex_ScanNotify(padapter, _FALSE);
#endif

#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO("%s, ret=%d\n", __func__, ret);
#endif

	return ret;

}

/*
 * The channel @adapter is on left the channel plan in force
 * (rtw_chplan_end_users()): cfg80211 stops the interface as it does one on a
 * channel a change of its regulatory domain removed (cfg80211_leave(): a
 * station disconnects, an IBSS leaves, an AP stops), through the driver's own
 * ops, and tells userspace. False where cfg80211 has no such call.
 */
bool rtw_cfg80211_stop_iface(_adapter *adapter)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 19, 0))
	if (adapter->rtw_wdev) {
		cfg80211_stop_iface(adapter_to_wiphy(adapter), adapter->rtw_wdev, GFP_KERNEL);
		return true;
	}
#endif
	return false;
}

/*
 * The TX status of a frame user space handed to cfg80211_rtw_mgmt_tx(), once
 * per cookie and only with the verdict: after the frame went out (@ack: the
 * peer acknowledged it where the chip reports that, CONFIG_XMIT_ACK, and
 * otherwise that it was transmitted), or once it never will be. Never before
 * the handler has decided: it can still refuse the frame (the channel set in
 * force), and its caller acts on the status (wpa_supplicant roams after an
 * accepting BSS transition response, ends a GAS or P2P exchange that waits).
 * A response the peer sends before this status is fine: wpa_supplicant
 * matches a status to its pending frame by content and drops a stale one.
 */
void rtw_cfg80211_mgmt_tx_verdict(struct wireless_dev *wdev, u64 cookie, const u8 *buf, size_t len, bool ack, gfp_t gfp)
{
	if (!wdev)
		return;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	rtw_cfg80211_mgmt_tx_status(wdev, cookie, buf, len, ack, gfp);
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 34) && LINUX_VERSION_CODE <= KERNEL_VERSION(2, 6, 36))
	cfg80211_action_tx_status(wdev_to_ndev(wdev), cookie, buf, len, ack, gfp);
#endif
}

u8 rtw_mgnt_tx_handler(_adapter *adapter, u8 *buf)
{
	u8 rst = H2C_CMD_FAIL;
	struct mgnt_tx_parm *mgnt_parm = (struct mgnt_tx_parm *)buf;

	/* the channel set in force decides, as at the caller: a change may have come between (rtw_chplan_rules.h, rtw_ch_user) */
	if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(adapter), mgnt_parm->tx_ch))
		return H2C_PARAMETERS_ERROR;

	if (_cfg80211_rtw_mgmt_tx(adapter, mgnt_parm->tx_ch, mgnt_parm->no_cck,
		mgnt_parm->buf, mgnt_parm->len, mgnt_parm->wait_ack, mgnt_parm->outcome) == _SUCCESS)
		rst = H2C_SUCCESS;

	return rst;
}

static int cfg80211_rtw_mgmt_tx(struct wiphy *wiphy,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	struct wireless_dev *wdev,
#else
	struct net_device *ndev,
#endif
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 14, 0)) || defined(COMPAT_KERNEL_RELEASE)
	struct ieee80211_channel *chan,
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38)) || defined(COMPAT_KERNEL_RELEASE)
	bool offchan,
	#endif
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 34)) && (LINUX_VERSION_CODE < KERNEL_VERSION(3, 8, 0))
	enum nl80211_channel_type channel_type,
	#endif
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 36)) && (LINUX_VERSION_CODE < KERNEL_VERSION(3, 8, 0))
	bool channel_type_valid,
	#endif
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38)) || defined(COMPAT_KERNEL_RELEASE)
	unsigned int wait,
	#endif
	const u8 *buf, size_t len,
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	bool no_cck,
	#endif
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 3, 0))
	bool dont_wait_for_ack,
	#endif
#else
	struct cfg80211_mgmt_tx_params *params,
#endif
#if RTW_MGMT_TX_COOKIE_BY_VALUE
	u64 tx_cookie)
#else
	u64 *cookie)
#endif
{
#if RTW_MGMT_TX_COOKIE_BY_VALUE
	u64 *cookie = &tx_cookie; /* cfg80211 allocated it */
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 14, 0)) || defined(COMPAT_KERNEL_RELEASE)
	struct ieee80211_channel *chan = params->chan;
	const u8 *buf = params->buf;
	size_t len = params->len;
	bool no_cck = params->no_cck;
#endif
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 2, 0))
	bool no_cck = 0;
#endif
	int ret = 0;
	u8 tx_ret;
	u8 outcome = RTW_MGNT_TX_NOT_SENT;
	int wait_ack = 1;
	const u8 *dump_buf = buf;
	size_t dump_len = len;
	u32 dump_limit = RTW_MAX_MGMT_TX_CNT;
	u32 dump_cnt = 0;
	u32 sleep_ms = 0;
	u32 retry_guarantee_ms = 0;
	u8 tx_ch;
	u8 category, action;
	u8 frame_styp;
#ifdef CONFIG_P2P
	u8 is_p2p = 0;
#endif
	int type = (-1);
	systime start = rtw_get_current_time();
	_adapter *padapter;
	struct dvobj_priv *dvobj;
	struct rtw_wdev_priv *pwdev_priv;
	struct rf_ctl_t *rfctl;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	#if defined(RTW_DEDICATED_P2P_DEVICE)
	if (wdev == wiphy_to_pd_wdev(wiphy))
		padapter = wiphy_to_adapter(wiphy);
	else
	#endif
	if (wdev_to_ndev(wdev))
		padapter = (_adapter *)rtw_netdev_priv(wdev_to_ndev(wdev));
	else {
		ret = -EINVAL;
		goto exit;
	}
#else
	struct wireless_dev *wdev;

	if (ndev == NULL) {
		ret = -EINVAL;
		goto exit;
	}
	padapter = (_adapter *)rtw_netdev_priv(ndev);
	wdev = ndev_to_wdev(ndev);
#endif

	/*
	 * Without a channel the frame goes out on the interface's current one
	 * (nl80211_tx_mgmt()): wpa_supplicant 2.9 sends the SAE frames of an
	 * external authentication that way. An interface has a current channel
	 * while it is on a BSS, or once a join has tuned to the BSS and has
	 * started to authenticate (before that, while the join scans,
	 * cur_channel can still be the last BSS's): that BSS's channel.
	 */
	if (chan) {
		tx_ch = (u8)ieee80211_frequency_to_channel(chan->center_freq);
		/* the wiphy's flags can still be those of the plan before (wifi_regd.c): the driver's channel set decides */
		if (!rtw_rfctl_chset_has_ch(adapter_to_rfctl(padapter), tx_ch)) {
			ret = -EINVAL;
			goto exit;
		}
	} else if (check_fwstate(&padapter->mlmepriv, WIFI_ASOC_STATE)
		|| (check_fwstate(&padapter->mlmepriv, WIFI_UNDER_LINKING)
			&& (padapter->mlmeextpriv.mlmext_info.state & (WIFI_FW_AUTH_STATE | WIFI_FW_AUTH_SUCCESS
				| WIFI_FW_ASSOC_STATE | WIFI_FW_ASSOC_SUCCESS)))) {
		tx_ch = padapter->mlmeextpriv.cur_channel;
	} else {
		ret = -EINVAL;
		goto exit;
	}

	/*
	 * nl80211 takes a frame of up to IEEE80211_MAX_DATA_LEN (2304) bytes;
	 * the management xmit buffer it is copied into is smaller. Refused
	 * before a cookie is drawn and before a TX status is reported for it.
	 */
	if (len > RTW_MGMT_TX_MAX_LEN) {
		ret = -EINVAL;
		goto exit;
	}

	rfctl = adapter_to_rfctl(padapter);
	if (IS_CH_WAITING(rfctl)) {
		#ifdef CONFIG_DFS_MASTER
		if (_rtw_rfctl_overlap_radar_detect_ch(rfctl, tx_ch, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE)) {
			ret = -EINVAL;
			goto exit;
		}
		#endif
	}

	dvobj = adapter_to_dvobj(padapter);
	pwdev_priv = adapter_wdev_data(padapter);

#if !RTW_MGMT_TX_COOKIE_BY_VALUE
	/* cookie generation */
	*cookie = pwdev_priv->mgmt_tx_cookie++;
#endif

#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO(FUNC_ADPT_FMT"%s len=%zu, ch=%d"
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 34)) && (LINUX_VERSION_CODE < KERNEL_VERSION(3, 8, 0))
		", ch_type=%d"
		#endif
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 36)) && (LINUX_VERSION_CODE < KERNEL_VERSION(3, 8, 0))
		", channel_type_valid=%d"
		#endif
		"\n", FUNC_ADPT_ARG(padapter), wdev == wiphy_to_pd_wdev(wiphy) ? " PD" : ""
		, len, tx_ch
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 34)) && (LINUX_VERSION_CODE < KERNEL_VERSION(3, 8, 0))
		, channel_type
		#endif
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 34)) && (LINUX_VERSION_CODE < KERNEL_VERSION(3, 8, 0))
		, channel_type_valid
		#endif
	);
#endif /* CONFIG_DEBUG_CFG80211 */

	/*
	 * The TX status is the verdict, reported once the frame went out or
	 * never will (rtw_cfg80211_mgmt_tx_verdict()); an error return has none.
	 */
	frame_styp = le16_to_cpu(((struct rtw_ieee80211_hdr_3addr *)buf)->frame_ctl) & IEEE80211_FCTL_STYPE;
	if (IEEE80211_STYPE_PROBE_RESP == frame_styp) {
#ifdef CONFIG_DEBUG_CFG80211
		RTW_INFO("RTW_Tx: probe_resp tx_ch=%d, no_cck=%u, da="MAC_FMT"\n", tx_ch, no_cck, MAC_ARG(GetAddr1Ptr(buf)));
#endif /* CONFIG_DEBUG_CFG80211 */
		wait_ack = 0;
		goto dump;
	}
	else if (frame_styp == RTW_IEEE80211_STYPE_AUTH) {
		int retval = 0;

		RTW_INFO("RTW_Tx:tx_ch=%d, no_cck=%u, da="MAC_FMT"\n", tx_ch, no_cck, MAC_ARG(GetAddr1Ptr(buf)));

		retval = rtw_sae_preprocess(padapter, buf, len, _TRUE, *cookie);
		/* held for the external auth status: its TX status comes when it is sent or dropped */
		if (retval == 2)
			goto exit;
		if (retval == 0)
			RTW_INFO("RTW_Tx:AUTH\n");
		dump_limit = 1;
		goto dump;
	}

	if (rtw_action_frame_parse(buf, len, &category, &action) == _FALSE) {
		RTW_INFO(FUNC_ADPT_FMT" frame_control:0x%02x\n", FUNC_ADPT_ARG(padapter),
			le16_to_cpu(((struct rtw_ieee80211_hdr_3addr *)buf)->frame_ctl));
		/* not a frame this path sends: refused, not reported as sent */
		ret = -EINVAL;
		goto exit;
	}

	RTW_INFO("RTW_Tx:tx_ch=%d, no_cck=%u, da="MAC_FMT"\n", tx_ch, no_cck, MAC_ARG(GetAddr1Ptr(buf)));
#ifdef CONFIG_P2P
	/*
	 * The frame is nl80211's. Built with one channel under concurrency, or
	 * with the invitation workaround, rtw_p2p_check_frames() rewrites the
	 * channels and an invitation status of a P2P frame to send: there it
	 * looks at the driver's copy, a P2P frame is sent from that copy, and
	 * the TX status reports the caller's frame as it was handed over.
	 * Without those options it writes nothing and needs no copy.
	 */
#if (defined(CONFIG_CONCURRENT_MODE) && defined(CONFIG_CFG80211_ONECHANNEL_UNDER_CONCURRENT)) || defined(CONFIG_P2P_INVITE_IOT)
	{
		u8 *p2p_buf = rtw_malloc(len);

		if (!p2p_buf) {
			ret = -ENOMEM;
			goto exit;
		}
		_rtw_memcpy(p2p_buf, buf, len);
		type = rtw_p2p_check_frames(padapter, p2p_buf, len, _TRUE, NULL);
		if (type >= 0) {
			is_p2p = 1;
			no_cck = 1; /* force no CCK for P2P frames */
			dump_buf = p2p_buf;
			goto dump;
		}
		rtw_mfree(p2p_buf, len);
	}
#else
	type = rtw_p2p_check_frames(padapter, buf, len, _TRUE, NULL);
	if (type >= 0) {
		is_p2p = 1;
		no_cck = 1; /* force no CCK for P2P frames */
		goto dump;
	}
#endif
#endif
#ifdef CONFIG_RTW_MESH
	if (MLME_IS_MESH(padapter)) {
		type = rtw_mesh_check_frames_tx(padapter, &dump_buf, &dump_len);
		if (type >= 0) {
			dump_limit = 1;
			goto dump;
		}
	}
#endif
	if (category == RTW_WLAN_CATEGORY_PUBLIC) {
		RTW_INFO("RTW_Tx:%s\n", action_public_str(action));
		switch (action) {
		case ACT_PUBLIC_GAS_INITIAL_REQ:
		case ACT_PUBLIC_GAS_INITIAL_RSP:
			sleep_ms = 50;
			retry_guarantee_ms = RTW_MAX_MGMT_TX_MS_GAS;
			break;
		}
	}
#ifdef CONFIG_RTW_80211K
	else if (category == RTW_WLAN_CATEGORY_RADIO_MEAS)
		RTW_INFO("RTW_Tx: RRM Action\n");
#endif
	else
		RTW_INFO("RTW_Tx:category(%u), action(%u)\n", category, action);

dump:

	rtw_ps_deny(padapter, PS_DENY_MGNT_TX);
	if (_FAIL == rtw_pwr_wakeup(padapter)) {
		ret = -EFAULT;
		goto cancel_ps_deny;
	}

	while (1) {
		dump_cnt++;

		rtw_mi_set_scan_deny(padapter, 1000);
		rtw_mi_scan_abort(padapter, _TRUE);
		tx_ret = rtw_mgnt_tx_cmd(padapter, tx_ch, no_cck, dump_buf, dump_len, wait_ack, RTW_CMDF_WAIT_ACK, &outcome);
		if (tx_ret == _SUCCESS
			|| (dump_cnt >= dump_limit && rtw_get_passing_time_ms(start) >= retry_guarantee_ms))
			break;

		if (sleep_ms > 0)
			rtw_msleep_os(sleep_ms);
	}

	/*
	 * every try ran or never will (rtw_cmd_wait()): this is the verdict; a
	 * write with no completion (it may still go out) or that completed with
	 * an error is not acknowledged
	 */
	rtw_cfg80211_mgmt_tx_verdict(wdev, *cookie, buf, len, tx_ret == _SUCCESS && outcome == RTW_MGNT_TX_SENT, GFP_KERNEL);

	if (tx_ret != _SUCCESS || dump_cnt > 1) {
		RTW_INFO(FUNC_ADPT_FMT" %s (%d/%d) in %d ms\n", FUNC_ADPT_ARG(padapter),
			tx_ret == _SUCCESS ? "OK" : "FAIL", dump_cnt, dump_limit, rtw_get_passing_time_ms(start));
	}

#ifdef CONFIG_P2P
	if (is_p2p) {
		switch (type) {
		case P2P_GO_NEGO_CONF:
			if (0) {
				RTW_INFO(FUNC_ADPT_FMT" Nego confirm. state=%u, status=%u, iaddr="MAC_FMT"\n"
					, FUNC_ADPT_ARG(padapter), pwdev_priv->nego_info.state, pwdev_priv->nego_info.status
					, MAC_ARG(pwdev_priv->nego_info.iface_addr));
			}
			if (pwdev_priv->nego_info.state == 2
				&& pwdev_priv->nego_info.status == 0
				&& rtw_check_invalid_mac_address(pwdev_priv->nego_info.iface_addr, _FALSE) == _FALSE
			) {
				_adapter *intended_iface = dvobj_get_adapter_by_addr(dvobj, pwdev_priv->nego_info.iface_addr);

				if (intended_iface) {
					RTW_INFO(FUNC_ADPT_FMT" Nego confirm. Allow only "ADPT_FMT" to scan for 2000 ms\n"
						, FUNC_ADPT_ARG(padapter), ADPT_ARG(intended_iface));
					/* allow only intended_iface to do scan for 2000 ms */
					rtw_mi_set_scan_deny(padapter, 2000);
					rtw_clear_scan_deny(intended_iface);
				}
			}
			break;
		case P2P_INVIT_RESP:
			if (pwdev_priv->invit_info.flags & BIT(0)
				&& pwdev_priv->invit_info.status == 0
			) {
				rtw_clear_scan_deny(padapter);
				RTW_INFO(FUNC_ADPT_FMT" agree with invitation of persistent group\n",
					FUNC_ADPT_ARG(padapter));
				#if !RTW_P2P_GROUP_INTERFACE
				rtw_mi_buddy_set_scan_deny(padapter, 5000);
				#endif
				rtw_pwr_wakeup_ex(padapter, 5000);
			}
			break;
		}
	}
#endif /* CONFIG_P2P */

cancel_ps_deny:
	rtw_ps_deny_cancel(padapter, PS_DENY_MGNT_TX);

	if (dump_buf != buf)
		rtw_mfree((u8 *)dump_buf, dump_len);
exit:
	return ret;
}

#if RTW_HAS_UPDATE_MGMT_FRAME_REGISTRATIONS
static void cfg80211_rtw_update_mgmt_frame_register(struct wiphy *wiphy,
					struct wireless_dev *wdev,
					struct mgmt_frame_regs *upd)
#else
static void cfg80211_rtw_mgmt_frame_register(struct wiphy *wiphy,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	struct wireless_dev *wdev,
#else
	struct net_device *ndev,
#endif
	u16 frame_type, bool reg)
#endif
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	struct net_device *ndev = wdev_to_ndev(wdev);
#endif
	_adapter *adapter;

	struct rtw_wdev_priv *pwdev_priv;

	if (ndev == NULL)
		goto exit;

	adapter = (_adapter *)rtw_netdev_priv(ndev);
	pwdev_priv = adapter_wdev_data(adapter);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	/* a monitor interface's netdev leads to its parent adapter: its registrations are not the parent's */
	if (wdev != adapter->rtw_wdev)
		goto exit;
#endif

#if RTW_HAS_UPDATE_MGMT_FRAME_REGISTRATIONS
#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO(FUNC_ADPT_FMT" interface_stypes:0x%x\n", FUNC_ADPT_ARG(adapter),
		upd->interface_stypes);
#endif
	/* every subtype registered on this interface, each time one comes or goes */
	pwdev_priv->report_mgmt = upd->interface_stypes & RTW_CFG80211_REPORT_MGMT_STYPES;
#else
	{
		u8 i = (frame_type & IEEE80211_FCTL_STYPE) >> 4;

#ifdef CONFIG_DEBUG_CFG80211
		RTW_INFO(FUNC_ADPT_FMT" frame_type:%x, reg:%d\n", FUNC_ADPT_ARG(adapter),
			frame_type, reg);
#endif
		/*
		 * One call per registration made and per registration gone, both
		 * under RTNL (from 4.4). A subtype can have several on one interface
		 * (wpa_supplicant 2.11 registers authentication frames once for
		 * SAE and once for PASN): it is reported while any stands.
		 */
		if (!(BIT(i) & RTW_CFG80211_REPORT_MGMT_STYPES))
			goto exit;
		if (reg)
			pwdev_priv->report_mgmt_regs[i]++;
		else if (pwdev_priv->report_mgmt_regs[i])
			pwdev_priv->report_mgmt_regs[i]--;
		if (pwdev_priv->report_mgmt_regs[i])
			pwdev_priv->report_mgmt |= BIT(i);
		else
			pwdev_priv->report_mgmt &= ~BIT(i);
	}
#endif

exit:
	return;
}

#if defined(CONFIG_TDLS) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
static int cfg80211_rtw_tdls_mgmt(struct wiphy *wiphy,
	struct net_device *ndev,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 16, 0))
	const u8 *peer,
#else
	u8 *peer,
#endif
#if RTW_TDLS_MGMT_HAS_LINK_ID
	int link_id,
#endif
	u8 action_code,
	u8 dialog_token,
	u16 status_code,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 15, 0))
	u32 peer_capability,
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 17, 0))
	bool initiator,
#endif
	const u8 *buf,
	size_t len)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct mlme_ext_priv	*pmlmeext = &padapter->mlmeextpriv;
	struct mlme_ext_info	*pmlmeinfo = &pmlmeext->mlmext_info;
	int ret = 0;
	struct tdls_txmgmt txmgmt;

	if (hal_chk_wl_func(padapter, WL_FUNC_TDLS) == _FALSE) {
		RTW_INFO("Discard tdls action:%d, since hal doesn't support tdls\n", action_code);
		goto discard;
	}

	if (rtw_is_tdls_enabled(padapter) == _FALSE) {
		RTW_INFO("TDLS is not enabled\n");
		goto discard;
	}

	if (rtw_tdls_is_driver_setup(padapter)) {
		RTW_INFO("Discard tdls action:%d, let driver to set up direct link\n", action_code);
		goto discard;
	}

	_rtw_memset(&txmgmt, 0x00, sizeof(struct tdls_txmgmt));
	_rtw_memcpy(txmgmt.peer, peer, ETH_ALEN);
	txmgmt.action_code = action_code;
	txmgmt.dialog_token = dialog_token;
	txmgmt.status_code = status_code;
	txmgmt.len = len;
	txmgmt.buf = (u8 *)rtw_malloc(txmgmt.len);
	if (txmgmt.buf == NULL) {
		ret = -ENOMEM;
		goto bad;
	}
	_rtw_memcpy(txmgmt.buf, (void *)buf, txmgmt.len);

	/* Debug purpose */
#if 1
	RTW_INFO("%s %d\n", __FUNCTION__, __LINE__);
	RTW_INFO("peer:"MAC_FMT", action code:%d, dialog:%d, status code:%d\n",
		MAC_ARG(txmgmt.peer), txmgmt.action_code,
		txmgmt.dialog_token, txmgmt.status_code);
	if (txmgmt.len > 0) {
		int i = 0;
		for (; i < len; i++)
			printk("%02x ", *(txmgmt.buf + i));
		RTW_INFO("len:%d\n", (u32)txmgmt.len);
	}
#endif

	switch (txmgmt.action_code) {
	case TDLS_SETUP_REQUEST:
		issue_tdls_setup_req(padapter, &txmgmt, _TRUE);
		break;
	case TDLS_SETUP_RESPONSE:
		issue_tdls_setup_rsp(padapter, &txmgmt);
		break;
	case TDLS_SETUP_CONFIRM:
		issue_tdls_setup_cfm(padapter, &txmgmt);
		break;
	case TDLS_TEARDOWN:
		issue_tdls_teardown(padapter, &txmgmt, _TRUE);
		break;
	case TDLS_DISCOVERY_REQUEST:
		issue_tdls_dis_req(padapter, &txmgmt);
		break;
	case TDLS_DISCOVERY_RESPONSE:
		issue_tdls_dis_rsp(padapter, &txmgmt, pmlmeinfo->enc_algo ? _TRUE : _FALSE);
		break;
	}

bad:
	if (txmgmt.buf)
		rtw_mfree(txmgmt.buf, txmgmt.len);

discard:
	return ret;
}

static int cfg80211_rtw_tdls_oper(struct wiphy *wiphy,
	struct net_device *ndev,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 16, 0))
	const u8 *peer,
#else
	u8 *peer,
#endif
	enum nl80211_tdls_operation oper)
{
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct tdls_info *ptdlsinfo = &padapter->tdlsinfo;
	struct tdls_txmgmt	txmgmt;
	struct sta_info *ptdls_sta = NULL;

	RTW_INFO(FUNC_NDEV_FMT", nl80211_tdls_operation:%d\n", FUNC_NDEV_ARG(ndev), oper);

	if (hal_chk_wl_func(padapter, WL_FUNC_TDLS) == _FALSE) {
		RTW_INFO("Discard tdls oper:%d, since hal doesn't support tdls\n", oper);
		return 0;
	}

	if (rtw_is_tdls_enabled(padapter) == _FALSE) {
		RTW_INFO("TDLS is not enabled\n");
		return 0;
	}

#ifdef CONFIG_LPS
	rtw_lps_ctrl_wk_cmd(padapter, LPS_CTRL_LEAVE, 0);
#endif /* CONFIG_LPS */

	_rtw_memset(&txmgmt, 0x00, sizeof(struct tdls_txmgmt));
	if (peer)
		_rtw_memcpy(txmgmt.peer, peer, ETH_ALEN);

	if (rtw_tdls_is_driver_setup(padapter)) {
		/* these two cases are done by driver itself */
		if (oper == NL80211_TDLS_ENABLE_LINK || oper == NL80211_TDLS_DISABLE_LINK)
			return 0;
	}

	switch (oper) {
	case NL80211_TDLS_DISCOVERY_REQ:
		issue_tdls_dis_req(padapter, &txmgmt);
		break;
	case NL80211_TDLS_SETUP:
#ifdef CONFIG_WFD
		if (_AES_ != padapter->securitypriv.dot11PrivacyAlgrthm) {
			if (padapter->wdinfo.wfd_tdls_weaksec == _TRUE)
				issue_tdls_setup_req(padapter, &txmgmt, _TRUE);
			else
				RTW_INFO("[%s] Current link is not AES, SKIP sending the tdls setup request!!\n", __FUNCTION__);
		} else
#endif /* CONFIG_WFD */
		{
			issue_tdls_setup_req(padapter, &txmgmt, _TRUE);
		}
		break;
	case NL80211_TDLS_TEARDOWN:
		ptdls_sta = rtw_get_stainfo(&(padapter->stapriv), txmgmt.peer);
		if (ptdls_sta != NULL) {
			txmgmt.status_code = _RSON_TDLS_TEAR_UN_RSN_;
			issue_tdls_teardown(padapter, &txmgmt, _TRUE);
		} else
			RTW_INFO("TDLS peer not found\n");
		break;
	case NL80211_TDLS_ENABLE_LINK:
		RTW_INFO(FUNC_NDEV_FMT", NL80211_TDLS_ENABLE_LINK;mac:"MAC_FMT"\n", FUNC_NDEV_ARG(ndev), MAC_ARG(peer));
		ptdls_sta = rtw_get_stainfo(&(padapter->stapriv), (u8 *)peer);
		if (ptdls_sta != NULL) {
			rtw_tdls_set_link_established(padapter, _TRUE);
			ptdls_sta->tdls_sta_state |= TDLS_LINKED_STATE;
			ptdls_sta->tdls_sta_state &= ~(TDLS_RESETUP_RSP_STATE | TDLS_RESETUP_CFM_STATE);
			ptdls_sta->state |= _FW_LINKED;
			rtw_tdls_cmd(padapter, txmgmt.peer, TDLS_ESTABLISHED);
		}
		break;
	case NL80211_TDLS_DISABLE_LINK:
		RTW_INFO(FUNC_NDEV_FMT", NL80211_TDLS_DISABLE_LINK;mac:"MAC_FMT"\n", FUNC_NDEV_ARG(ndev), MAC_ARG(peer));
		ptdls_sta = rtw_get_stainfo(&(padapter->stapriv), (u8 *)peer);
		if (ptdls_sta != NULL) {
			rtw_tdls_teardown_pre_hdl(padapter, ptdls_sta);
			rtw_tdls_cmd(padapter, (u8 *)peer, TDLS_TEARDOWN_STA_LOCALLY_POST);
		}
		break;
	}
	return 0;
}
#endif /* CONFIG_TDLS */

#if defined(CONFIG_RTW_MESH) && (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38))

#if DBG_RTW_CFG80211_MESH_CONF
#define LEGACY_RATES_STR_LEN (RTW_G_RATES_NUM * 5 + 1)
int get_legacy_rates_str(struct wiphy *wiphy, enum nl80211_band band, u32 mask, char *buf)
{
	int i;
	int cnt = 0;

	for (i = 0; i < wiphy->bands[band]->n_bitrates; i++) {
		if (mask & BIT(i)) {
			cnt += snprintf(buf + cnt, LEGACY_RATES_STR_LEN - cnt -1, "%d.%d "
				, wiphy->bands[band]->bitrates[i].bitrate / 10
				, wiphy->bands[band]->bitrates[i].bitrate % 10);
			if (cnt >= LEGACY_RATES_STR_LEN - 1)
				break;
		}
	}

	return cnt;
}

void dump_mesh_setup(void *sel, struct wiphy *wiphy, const struct mesh_setup *setup)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	struct cfg80211_chan_def *chdef = (struct cfg80211_chan_def *)(&setup->chandef);
#endif
	struct ieee80211_channel *chan;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	chan = (struct ieee80211_channel *)chdef->chan;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	chan = (struct ieee80211_channel *)setup->channel;
#endif

	RTW_PRINT_SEL(sel, "mesh_id:\"%.*s\", len:%u\n", (int)setup->mesh_id_len, setup->mesh_id, setup->mesh_id_len);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	RTW_PRINT_SEL(sel, "sync_method:%u\n", setup->sync_method);
#endif
	RTW_PRINT_SEL(sel, "path_sel_proto:%u, path_metric:%u\n", setup->path_sel_proto, setup->path_metric);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	RTW_PRINT_SEL(sel, "auth_id:%u\n", setup->auth_id);
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
	if (setup->ie && setup->ie_len) {
		RTW_PRINT_SEL(sel, "ie:%p, len:%u\n", setup->ie, setup->ie_len);
		dump_ies(RTW_DBGDUMP, setup->ie, setup->ie_len);
	}
#else
	if (setup->vendor_ie && setup->vendor_ie_len) {
		RTW_PRINT_SEL(sel, "ie:%p, len:%u\n", setup->vendor_ie, setup->vendor_ie_len);
		dump_ies(RTW_DBGDUMP, setup->vendor_ie, setup->vendor_ie_len);
	}
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
	RTW_PRINT_SEL(sel, "is_authenticated:%d, is_secure:%d\n", setup->is_authenticated, setup->is_secure);
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 10, 0))
	RTW_PRINT_SEL(sel, "user_mpm:%d\n", setup->user_mpm);
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
	RTW_PRINT_SEL(sel, "dtim_period:%u, beacon_interval:%u\n", setup->dtim_period, setup->beacon_interval);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	RTW_PRINT_SEL(sel, "center_freq:%u, ch:%u, width:%s, cfreq1:%u, cfreq2:%u\n"
		, chan->center_freq, chan->hw_value, nl80211_chan_width_str(chdef->width), chdef->center_freq1, chdef->center_freq2);
#else
	RTW_PRINT_SEL(sel, "center_freq:%u, ch:%u, channel_type:%s\n"
		, chan->center_freq, chan->hw_value, nl80211_channel_type_str(setup->channel_type));
#endif
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 3, 0))
	if (setup->mcast_rate[chan->band]) {
		RTW_PRINT_SEL(sel, "mcast_rate:%d.%d\n"
			, wiphy->bands[chan->band]->bitrates[setup->mcast_rate[chan->band] - 1].bitrate / 10
			, wiphy->bands[chan->band]->bitrates[setup->mcast_rate[chan->band] - 1].bitrate % 10
		);
	}
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	if (setup->basic_rates) {
		char buf[LEGACY_RATES_STR_LEN] = {0};

		get_legacy_rates_str(wiphy, chan->band, setup->basic_rates, buf);
		RTW_PRINT_SEL(sel, "basic_rates:%s\n", buf);
	}
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 9, 0))
	if (setup->beacon_rate.control[chan->band].legacy) {
		char buf[LEGACY_RATES_STR_LEN] = {0};

		get_legacy_rates_str(wiphy, chan->band, setup->beacon_rate.control[chan->band].legacy, buf);
		RTW_PRINT_SEL(sel, "beacon_rate.legacy:%s\n", buf);
	}
	if (*((u32 *)&(setup->beacon_rate.control[chan->band].ht_mcs[0]))
		|| *((u32 *)&(setup->beacon_rate.control[chan->band].ht_mcs[4]))
		|| *((u16 *)&(setup->beacon_rate.control[chan->band].ht_mcs[8]))
	) {
		RTW_PRINT_SEL(sel, "beacon_rate.ht_mcs:"HT_RX_MCS_BMP_FMT"\n"
			, HT_RX_MCS_BMP_ARG(setup->beacon_rate.control[chan->band].ht_mcs));
	}

	if (setup->beacon_rate.control[chan->band].vht_mcs[0]
		|| setup->beacon_rate.control[chan->band].vht_mcs[1]
		|| setup->beacon_rate.control[chan->band].vht_mcs[2]
		|| setup->beacon_rate.control[chan->band].vht_mcs[3]
	) {
		int i;

		for (i = 0; i < 4; i++) {/* parsing up to 4SS */
			u16 mcs_mask = setup->beacon_rate.control[chan->band].vht_mcs[i];

			RTW_PRINT_SEL(sel, "beacon_rate.vht_mcs[%d]:%s\n", i
				, mcs_mask == 0x00FF ? "0~7" : mcs_mask == 0x01FF ? "0~8" : mcs_mask == 0x03FF ? "0~9" : "invalid");
		}
	}

	if (setup->beacon_rate.control[chan->band].gi) {
		RTW_PRINT_SEL(sel, "beacon_rate.gi:%s\n"
			, setup->beacon_rate.control[chan->band].gi == NL80211_TXRATE_FORCE_SGI ? "SGI" :
				setup->beacon_rate.control[chan->band].gi == NL80211_TXRATE_FORCE_LGI ? "LGI" : "invalid"
		);
	}
#endif
}

void dump_mesh_config(void *sel, const struct mesh_config *conf)
{
	RTW_PRINT_SEL(sel, "dot11MeshRetryTimeout:%u\n", conf->dot11MeshRetryTimeout);
	RTW_PRINT_SEL(sel, "dot11MeshConfirmTimeout:%u\n", conf->dot11MeshConfirmTimeout);
	RTW_PRINT_SEL(sel, "dot11MeshHoldingTimeout:%u\n", conf->dot11MeshHoldingTimeout);
	RTW_PRINT_SEL(sel, "dot11MeshMaxPeerLinks:%u\n", conf->dot11MeshMaxPeerLinks);
	RTW_PRINT_SEL(sel, "dot11MeshMaxRetries:%u\n", conf->dot11MeshMaxRetries);
	RTW_PRINT_SEL(sel, "dot11MeshTTL:%u\n", conf->dot11MeshTTL);
	RTW_PRINT_SEL(sel, "element_ttl:%u\n", conf->element_ttl);
	RTW_PRINT_SEL(sel, "auto_open_plinks:%d\n", conf->auto_open_plinks);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	RTW_PRINT_SEL(sel, "dot11MeshNbrOffsetMaxNeighbor:%u\n", conf->dot11MeshNbrOffsetMaxNeighbor);
#endif

	RTW_PRINT_SEL(sel, "dot11MeshHWMPmaxPREQretries:%u\n", conf->dot11MeshHWMPmaxPREQretries);
	RTW_PRINT_SEL(sel, "path_refresh_time:%u\n", conf->path_refresh_time);
	RTW_PRINT_SEL(sel, "min_discovery_timeout:%u\n", conf->min_discovery_timeout);
	RTW_PRINT_SEL(sel, "dot11MeshHWMPactivePathTimeout:%u\n", conf->dot11MeshHWMPactivePathTimeout);
	RTW_PRINT_SEL(sel, "dot11MeshHWMPpreqMinInterval:%u\n", conf->dot11MeshHWMPpreqMinInterval);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 3, 0))
	RTW_PRINT_SEL(sel, "dot11MeshHWMPperrMinInterval:%u\n", conf->dot11MeshHWMPperrMinInterval);
#endif
	RTW_PRINT_SEL(sel, "dot11MeshHWMPnetDiameterTraversalTime:%u\n", conf->dot11MeshHWMPnetDiameterTraversalTime);
	RTW_PRINT_SEL(sel, "dot11MeshHWMPRootMode:%u\n", conf->dot11MeshHWMPRootMode);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	RTW_PRINT_SEL(sel, "dot11MeshHWMPRannInterval:%u\n", conf->dot11MeshHWMPRannInterval);
	RTW_PRINT_SEL(sel, "dot11MeshGateAnnouncementProtocol:%d\n", conf->dot11MeshGateAnnouncementProtocol);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 4, 0))
	RTW_PRINT_SEL(sel, "dot11MeshForwarding:%d\n", conf->dot11MeshForwarding);
	RTW_PRINT_SEL(sel, "rssi_threshold:%d\n", conf->rssi_threshold);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	RTW_PRINT_SEL(sel, "ht_opmode:0x%04x\n", conf->ht_opmode);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	RTW_PRINT_SEL(sel, "dot11MeshHWMPactivePathToRootTimeout:%u\n", conf->dot11MeshHWMPactivePathToRootTimeout);
	RTW_PRINT_SEL(sel, "dot11MeshHWMProotInterval:%u\n", conf->dot11MeshHWMProotInterval);
	RTW_PRINT_SEL(sel, "dot11MeshHWMPconfirmationInterval:%u\n", conf->dot11MeshHWMPconfirmationInterval);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
	RTW_PRINT_SEL(sel, "power_mode:%s\n", nl80211_mesh_power_mode_str(conf->power_mode));
	RTW_PRINT_SEL(sel, "dot11MeshAwakeWindowDuration:%u\n", conf->dot11MeshAwakeWindowDuration);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	RTW_PRINT_SEL(sel, "plink_timeout:%u\n", conf->plink_timeout);
#endif
}
#endif /* DBG_RTW_CFG80211_MESH_CONF */

static void rtw_cfg80211_mesh_info_set_profile(struct rtw_mesh_info *minfo, const struct mesh_setup *setup)
{
	_rtw_memcpy(minfo->mesh_id, setup->mesh_id, setup->mesh_id_len);
	minfo->mesh_id_len = setup->mesh_id_len;
	minfo->mesh_pp_id = setup->path_sel_proto;
	minfo->mesh_pm_id = setup->path_metric;
	minfo->mesh_cc_id = 0;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	minfo->mesh_sp_id = setup->sync_method;
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	minfo->mesh_auth_id = setup->auth_id;
#else
	if (setup->is_authenticated) {
		u8 *rsn_ie;
		sint rsn_ie_len;
		struct rsne_info info;
		u8 *akm;
		u8 AKM_SUITE_SAE[4] = {0x00, 0x0F, 0xAC, 0x08};

		rsn_ie = rtw_get_ie(setup->ie, WLAN_EID_RSN, &rsn_ie_len, setup->ie_len);
		if (!rsn_ie || !rsn_ie_len) {
			rtw_warn_on(1);
			return;
		}

		if (rtw_rsne_info_parse(rsn_ie, rsn_ie_len + 2, &info) != _SUCCESS) {
			rtw_warn_on(1);
			return;
		}

		if (!info.akm_list || !info.akm_cnt) {
			rtw_warn_on(1);
			return;
		}

		akm = info.akm_list;
		while (akm < info.akm_list + info.akm_cnt * 4) {
			if (_rtw_memcmp(akm, AKM_SUITE_SAE, 4) == _TRUE) {
				minfo->mesh_auth_id = 0x01;
				break;
			}
		}

		if (!minfo->mesh_auth_id) {
			rtw_warn_on(1);
			return;
		}
	}
#endif
}

static inline bool chk_mesh_attr(enum nl80211_meshconf_params parm, u32 mask)
{
	return (mask >> (parm - 1)) & 0x1;
}

static void rtw_cfg80211_mesh_cfg_set(_adapter *adapter, const struct mesh_config *conf, u32 mask)
{
	struct rtw_mesh_cfg *mcfg = &adapter->mesh_cfg;

#if 0 /* driver MPM */
	if (chk_mesh_attr(NL80211_MESHCONF_RETRY_TIMEOUT, mask));
	if (chk_mesh_attr(NL80211_MESHCONF_CONFIRM_TIMEOUT, mask));
	if (chk_mesh_attr(NL80211_MESHCONF_HOLDING_TIMEOUT, mask));
	if (chk_mesh_attr(NL80211_MESHCONF_MAX_PEER_LINKS, mask));
	if (chk_mesh_attr(NL80211_MESHCONF_MAX_RETRIES, mask));
#endif

	if (chk_mesh_attr(NL80211_MESHCONF_TTL, mask))
		mcfg->dot11MeshTTL = conf->dot11MeshTTL;
	if (chk_mesh_attr(NL80211_MESHCONF_ELEMENT_TTL, mask))
		mcfg->element_ttl = conf->element_ttl;

#if 0 /* driver MPM */
	if (chk_mesh_attr(NL80211_MESHCONF_AUTO_OPEN_PLINKS, mask));
#endif

#if 0 /* TBD: synchronization */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	if (chk_mesh_attr(NL80211_MESHCONF_SYNC_OFFSET_MAX_NEIGHBOR, mask));
#endif
#endif

	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_MAX_PREQ_RETRIES, mask))
		mcfg->dot11MeshHWMPmaxPREQretries = conf->dot11MeshHWMPmaxPREQretries;
	if (chk_mesh_attr(NL80211_MESHCONF_PATH_REFRESH_TIME, mask))
		mcfg->path_refresh_time = conf->path_refresh_time;
	if (chk_mesh_attr(NL80211_MESHCONF_MIN_DISCOVERY_TIMEOUT, mask))
		mcfg->min_discovery_timeout = conf->min_discovery_timeout;
	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_ACTIVE_PATH_TIMEOUT, mask))
		mcfg->dot11MeshHWMPactivePathTimeout = conf->dot11MeshHWMPactivePathTimeout;
	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_PREQ_MIN_INTERVAL, mask))
		mcfg->dot11MeshHWMPpreqMinInterval = conf->dot11MeshHWMPpreqMinInterval;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 3, 0))
	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_PERR_MIN_INTERVAL, mask))
		mcfg->dot11MeshHWMPperrMinInterval = conf->dot11MeshHWMPperrMinInterval;
#endif
	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_NET_DIAM_TRVS_TIME, mask))
		mcfg->dot11MeshHWMPnetDiameterTraversalTime = conf->dot11MeshHWMPnetDiameterTraversalTime;

	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_ROOTMODE, mask))
		mcfg->dot11MeshHWMPRootMode = conf->dot11MeshHWMPRootMode;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	if (chk_mesh_attr(NL80211_MESHCONF_GATE_ANNOUNCEMENTS, mask))
		mcfg->dot11MeshGateAnnouncementProtocol = conf->dot11MeshGateAnnouncementProtocol;
	/* our current gate annc implementation rides on root annc with gate annc bit in PREQ flags */
	if (mcfg->dot11MeshGateAnnouncementProtocol
		&& mcfg->dot11MeshHWMPRootMode <= RTW_IEEE80211_ROOTMODE_ROOT
	) {
		mcfg->dot11MeshHWMPRootMode = RTW_IEEE80211_PROACTIVE_RANN;
		RTW_INFO(ADPT_FMT" enable PROACTIVE_RANN becaue gate annc is needed\n", ADPT_ARG(adapter));
	}
	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_RANN_INTERVAL, mask))
		mcfg->dot11MeshHWMPRannInterval = conf->dot11MeshHWMPRannInterval;
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 4, 0))
	if (chk_mesh_attr(NL80211_MESHCONF_FORWARDING, mask))
		mcfg->dot11MeshForwarding = conf->dot11MeshForwarding;

	if (chk_mesh_attr(NL80211_MESHCONF_RSSI_THRESHOLD, mask))
		mcfg->rssi_threshold = conf->rssi_threshold;
#endif

#if 0 /* controlled by driver */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	if (chk_mesh_attr(NL80211_MESHCONF_HT_OPMODE, mask));
#endif
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_PATH_TO_ROOT_TIMEOUT, mask))
		mcfg->dot11MeshHWMPactivePathToRootTimeout = conf->dot11MeshHWMPactivePathToRootTimeout;
	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_ROOT_INTERVAL, mask))
		mcfg->dot11MeshHWMProotInterval = conf->dot11MeshHWMProotInterval;
	if (chk_mesh_attr(NL80211_MESHCONF_HWMP_CONFIRMATION_INTERVAL, mask))
		mcfg->dot11MeshHWMPconfirmationInterval = conf->dot11MeshHWMPconfirmationInterval;
#endif

#if 0 /* TBD */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
	if (chk_mesh_attr(NL80211_MESHCONF_POWER_MODE, mask));
	if (chk_mesh_attr(NL80211_MESHCONF_AWAKE_WINDOW, mask));
#endif
#endif

#if 0 /* driver MPM */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	if (chk_mesh_attr(NL80211_MESHCONF_PLINK_TIMEOUT, mask));
#endif
#endif
}

u8 *rtw_cfg80211_construct_mesh_beacon_ies(struct wiphy *wiphy, _adapter *adapter
	, const struct mesh_config *conf, const struct mesh_setup *setup
	, uint *ies_len)
{
	struct rtw_mesh_info *minfo = &adapter->mesh_info;
	struct rtw_mesh_cfg *mcfg = &adapter->mesh_cfg;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	struct cfg80211_chan_def *chdef = (struct cfg80211_chan_def *)(&setup->chandef);
#endif
	struct ieee80211_channel *chan;
	u8 ch, bw, offset;
#endif
	uint len;
	u8 n_bitrates;
	u8 ht = 0;
	u8 vht = 0;
	u8 *rsn_ie = NULL;
	sint rsn_ie_len = 0;
	u8 *ies = NULL, *c;
	u8 supported_rates[RTW_G_RATES_NUM] = {0};
	int i;

	*ies_len = 0;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	chan = (struct ieee80211_channel *)chdef->chan;
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	chan = (struct ieee80211_channel *)setup->channel;
#endif

	n_bitrates = wiphy->bands[chan->band]->n_bitrates;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	rtw_get_chbw_from_cfg80211_chan_def(chdef, &ht, &ch, &bw, &offset);
#else
	rtw_get_chbw_from_nl80211_channel_type(chan, setup->channel_type, &ht, &ch, &bw, &offset);
#endif
	if (!ch)
		goto exit;

#if defined(CONFIG_80211AC_VHT) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	vht = ht && ch > 14 && bw >= CHANNEL_WIDTH_80; /* VHT40/VHT20? */
#endif

	RTW_INFO(FUNC_ADPT_FMT" => ch:%u,%u,%u, ht:%u, vht:%u\n"
		, FUNC_ADPT_ARG(adapter), ch, bw, offset, ht, vht);
#endif

	rsn_ie = rtw_get_ie(setup->ie, WLAN_EID_RSN, &rsn_ie_len, setup->ie_len);
	if (rsn_ie && !rsn_ie_len) {
		rtw_warn_on(1);
		rsn_ie = NULL;
	}

	len = _BEACON_IE_OFFSET_
		+ 2 /* 0-length SSID */
		+ (n_bitrates >= 8 ? 8 : n_bitrates) + 2 /* Supported Rates */
		+ 3 /* DS parameter set */
		+ 6 /* TIM  */
		+ (n_bitrates > 8 ? n_bitrates - 8 + 2 : 0) /* Extended Supported Rates */
		+ (rsn_ie ? rsn_ie_len + 2 : 0) /* RSN */
		#if defined(CONFIG_80211N_HT)
		+ (ht ? HT_CAP_IE_LEN + 2 + HT_OP_IE_LEN + 2 : 0) /* HT */
		#endif
		#if defined(CONFIG_80211AC_VHT) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
		+ (vht ? VHT_CAP_IE_LEN + 2 + VHT_OP_IE_LEN + 2 : 0) /* VHT */
		#endif
		+ minfo->mesh_id_len + 2 /* Mesh ID */
		+ 9 /* Mesh configuration */
		;

	ies = rtw_zmalloc(len);
	if (!ies)
		goto exit;

	/* timestamp */
	c = ies + 8;

	/* beacon interval */
	RTW_PUT_LE16(c , setup->beacon_interval);
	c += 2;

	/* capability */
	if (rsn_ie)
		*((u16 *)c) |= cpu_to_le16(cap_Privacy);
	c += 2;

	/* SSID */
	c = rtw_set_ie(c, WLAN_EID_SSID, 0, NULL, NULL);

	/* Supported Rates */
	for (i = 0; i < n_bitrates; i++) {
		supported_rates[i] = wiphy->bands[chan->band]->bitrates[i].bitrate / 5;
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
		if (setup->basic_rates & BIT(i))
		#else
		if (rtw_is_basic_rate_mix(supported_rates[i]))
		#endif
			supported_rates[i] |= IEEE80211_BASIC_RATE_MASK;
	}
	c = rtw_set_ie(c, WLAN_EID_SUPP_RATES, (n_bitrates >= 8 ? 8 : n_bitrates), supported_rates, NULL);

	/* DS parameter set */
	c = rtw_set_ie(c, WLAN_EID_DS_PARAMS, 1, &ch, NULL);

	/* TIM */
	*c = WLAN_EID_TIM;
	*(c + 1) = 4;
	c += 6;
	//c = rtw_set_ie(c, _TIM_IE_, 4, NULL, NULL);

	/* Extended Supported Rates */
	if (n_bitrates > 8)
		c = rtw_set_ie(c, WLAN_EID_EXT_SUPP_RATES, n_bitrates - 8, supported_rates + 8, NULL);

	/* RSN */
	if (rsn_ie)
		c = rtw_set_ie(c, WLAN_EID_RSN, rsn_ie_len, rsn_ie + 2, NULL);

#if defined(CONFIG_80211N_HT)
	if (ht) {
		struct ieee80211_sta_ht_cap *sta_ht_cap = &wiphy->bands[chan->band]->ht_cap;
		u8 ht_cap[HT_CAP_IE_LEN];
		u8 ht_op[HT_OP_IE_LEN];

		_rtw_memset(ht_cap, 0, HT_CAP_IE_LEN);
		_rtw_memset(ht_op, 0, HT_OP_IE_LEN);

		/* WLAN_EID_HT_CAP */
		RTW_PUT_LE16(HT_CAP_ELE_CAP_INFO(ht_cap), sta_ht_cap->cap);
		SET_HT_CAP_ELE_MAX_AMPDU_LEN_EXP(ht_cap, sta_ht_cap->ampdu_factor);
		SET_HT_CAP_ELE_MIN_MPDU_S_SPACE(ht_cap, sta_ht_cap->ampdu_density);
		_rtw_memcpy(HT_CAP_ELE_SUP_MCS_SET(ht_cap), &sta_ht_cap->mcs, 16);
		c = rtw_set_ie(c, WLAN_EID_HT_CAP, HT_CAP_IE_LEN, ht_cap, NULL);

		/* WLAN_EID_HT_OPERATION */
		SET_HT_OP_ELE_PRI_CHL(ht_op, ch);
		switch (offset) {
		case HAL_PRIME_CHNL_OFFSET_LOWER:
			SET_HT_OP_ELE_2ND_CHL_OFFSET(ht_op, SCA);
			break;
		case HAL_PRIME_CHNL_OFFSET_UPPER:
			SET_HT_OP_ELE_2ND_CHL_OFFSET(ht_op, SCB);
			break;
		case HAL_PRIME_CHNL_OFFSET_DONT_CARE:
		default:
			SET_HT_OP_ELE_2ND_CHL_OFFSET(ht_op, SCN);
			break;
		}
		if (bw >= CHANNEL_WIDTH_40)
			SET_HT_OP_ELE_STA_CHL_WIDTH(ht_op, 1);
		else
			SET_HT_OP_ELE_STA_CHL_WIDTH(ht_op, 0);
		c = rtw_set_ie(c, WLAN_EID_HT_OPERATION, HT_OP_IE_LEN, ht_op, NULL);
	}
#endif /* defined(CONFIG_80211N_HT) */

#if defined(CONFIG_80211AC_VHT) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	if (vht) {
		struct ieee80211_sta_vht_cap *sta_vht_cap = &wiphy->bands[chan->band]->vht_cap;
		u8 vht_cap[VHT_CAP_IE_LEN];
		u8 vht_op[VHT_OP_IE_LEN];
		u8 cch = rtw_get_center_ch(ch, bw, offset);

		_rtw_memset(vht_op, 0, VHT_OP_IE_LEN);

		/* WLAN_EID_VHT_CAPABILITY */
		_rtw_memcpy(vht_cap, &sta_vht_cap->cap, 4);
		_rtw_memcpy(vht_cap + 4, &sta_vht_cap->vht_mcs, 8);
		c = rtw_set_ie(c, WLAN_EID_VHT_CAPABILITY, VHT_CAP_IE_LEN, vht_cap, NULL);

		/* WLAN_EID_VHT_OPERATION */
		if (bw < CHANNEL_WIDTH_80) {
			SET_VHT_OPERATION_ELE_CHL_WIDTH(vht_op, 0);
			SET_VHT_OPERATION_ELE_CHL_CENTER_FREQ1(vht_op, 0);
			SET_VHT_OPERATION_ELE_CHL_CENTER_FREQ2(vht_op, 0);
		} else if (bw == CHANNEL_WIDTH_80) {
			SET_VHT_OPERATION_ELE_CHL_WIDTH(vht_op, 1);
			SET_VHT_OPERATION_ELE_CHL_CENTER_FREQ1(vht_op, cch);
			SET_VHT_OPERATION_ELE_CHL_CENTER_FREQ2(vht_op, 0);
		} else {
			RTW_ERR(FUNC_ADPT_FMT" unsupported BW:%u\n", FUNC_ADPT_ARG(adapter), bw);
			rtw_warn_on(1);
			rtw_mfree(ies, len);
			goto exit;
		}

		/* Hard code 1 stream, MCS0-7 is a min Basic VHT MCS rates */
		vht_op[3] = 0xfc;
		vht_op[4] = 0xff;
		c = rtw_set_ie(c, WLAN_EID_VHT_OPERATION, VHT_OP_IE_LEN, vht_op, NULL);
	}
#endif /* defined(CONFIG_80211AC_VHT) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0)) */

	/* Mesh ID */
	c = rtw_set_ie_mesh_id(c, NULL, minfo->mesh_id, minfo->mesh_id_len);

	/* Mesh configuration */
	c = rtw_set_ie_mesh_config(c, NULL
		, minfo->mesh_pp_id
		, minfo->mesh_pm_id
		, minfo->mesh_cc_id
		, minfo->mesh_sp_id
		, minfo->mesh_auth_id
		, 0, 0, 0
		, 1
		, 0, 0
		, mcfg->dot11MeshForwarding
		, 0, 0, 0
	);

#if DBG_RTW_CFG80211_MESH_CONF
	RTW_INFO(FUNC_ADPT_FMT" ies_len:%u\n", FUNC_ADPT_ARG(adapter), len);
	dump_ies(RTW_DBGDUMP, ies + _BEACON_IE_OFFSET_, len - _BEACON_IE_OFFSET_);
#endif

exit:
	if (ies)
		*ies_len = len;
	return ies;
}

static int cfg80211_rtw_get_mesh_config(struct wiphy *wiphy, struct net_device *dev
	, struct mesh_config *conf)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	struct rtw_mesh_cfg *mesh_cfg = &adapter->mesh_cfg;
	int ret = 0;

	RTW_INFO(FUNC_ADPT_FMT"\n", FUNC_ADPT_ARG(adapter));

	/* driver MPM */
	conf->dot11MeshRetryTimeout = 0;
	conf->dot11MeshConfirmTimeout = 0;
	conf->dot11MeshHoldingTimeout = 0;
	conf->dot11MeshMaxPeerLinks = mesh_cfg->max_peer_links;
	conf->dot11MeshMaxRetries = 0;

	conf->dot11MeshTTL = mesh_cfg->dot11MeshTTL;
	conf->element_ttl = mesh_cfg->element_ttl;

	/* driver MPM */
	conf->auto_open_plinks = 0;

	/* TBD: synchronization */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	conf->dot11MeshNbrOffsetMaxNeighbor = 0;
#endif

	conf->dot11MeshHWMPmaxPREQretries = mesh_cfg->dot11MeshHWMPmaxPREQretries;
	conf->path_refresh_time = mesh_cfg->path_refresh_time;
	conf->min_discovery_timeout = mesh_cfg->min_discovery_timeout;
	conf->dot11MeshHWMPactivePathTimeout = mesh_cfg->dot11MeshHWMPactivePathTimeout;
	conf->dot11MeshHWMPpreqMinInterval = mesh_cfg->dot11MeshHWMPpreqMinInterval;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 3, 0))
	conf->dot11MeshHWMPperrMinInterval = mesh_cfg->dot11MeshHWMPperrMinInterval;
#endif
	conf->dot11MeshHWMPnetDiameterTraversalTime = mesh_cfg->dot11MeshHWMPnetDiameterTraversalTime;
	conf->dot11MeshHWMPRootMode = mesh_cfg->dot11MeshHWMPRootMode;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	conf->dot11MeshHWMPRannInterval = mesh_cfg->dot11MeshHWMPRannInterval;
#endif
	conf->dot11MeshGateAnnouncementProtocol = mesh_cfg->dot11MeshGateAnnouncementProtocol;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 4, 0))
	conf->dot11MeshForwarding = mesh_cfg->dot11MeshForwarding;
	conf->rssi_threshold = mesh_cfg->rssi_threshold;
#endif

	/* TBD */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	conf->ht_opmode = 0xffff;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	conf->dot11MeshHWMPactivePathToRootTimeout = mesh_cfg->dot11MeshHWMPactivePathToRootTimeout;
	conf->dot11MeshHWMProotInterval = mesh_cfg->dot11MeshHWMProotInterval;
	conf->dot11MeshHWMPconfirmationInterval = mesh_cfg->dot11MeshHWMPconfirmationInterval;
#endif

	/* TBD: power save */
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
	conf->power_mode = NL80211_MESH_POWER_ACTIVE;
	conf->dot11MeshAwakeWindowDuration = 0;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	conf->plink_timeout = mesh_cfg->plink_timeout;
#endif

	return ret;
}

static void rtw_mbss_info_change_notify(_adapter *adapter, bool minfo_changed, bool need_work)
{
	if (need_work)
		rtw_mesh_work(&adapter->mesh_work);
}

static int cfg80211_rtw_update_mesh_config(struct wiphy *wiphy, struct net_device *dev
	, u32 mask, const struct mesh_config *nconf)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	int ret = 0;
	bool minfo_changed = _FALSE, need_work = _FALSE;

	RTW_INFO(FUNC_ADPT_FMT" mask:0x%08x\n", FUNC_ADPT_ARG(adapter), mask);

	rtw_cfg80211_mesh_cfg_set(adapter, nconf, mask);
	update_beacon(adapter, WLAN_EID_MESH_CONFIG, NULL, _TRUE, 0);
#if CONFIG_RTW_MESH_CTO_MGATE_CARRIER
	if (rtw_mesh_cto_mgate_required(adapter))
		rtw_netif_carrier_off(adapter->pnetdev);
	else
		rtw_netif_carrier_on(adapter->pnetdev);
#endif
	need_work = rtw_ieee80211_mesh_root_setup(adapter);

	rtw_mbss_info_change_notify(adapter, minfo_changed, need_work);

	return ret;
}

static int cfg80211_rtw_join_mesh(struct wiphy *wiphy, struct net_device *dev,
	const struct mesh_config *conf, const struct mesh_setup *setup)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	u8 *ies = NULL;
	uint ies_len;
	int ret = 0;

	RTW_INFO(FUNC_ADPT_FMT"\n", FUNC_ADPT_ARG(adapter));

#if DBG_RTW_CFG80211_MESH_CONF
	RTW_INFO(FUNC_ADPT_FMT" mesh_setup:\n", FUNC_ADPT_ARG(adapter));
	dump_mesh_setup(RTW_DBGDUMP, wiphy, setup);
	RTW_INFO(FUNC_ADPT_FMT" mesh_config:\n", FUNC_ADPT_ARG(adapter));
	dump_mesh_config(RTW_DBGDUMP, conf);
#endif

	if (rtw_cfg80211_sync_iftype(adapter) != _SUCCESS) {
		ret = -ENOTSUPP;
		goto exit;
	}

	/* initialization */
	rtw_mesh_init_mesh_info(adapter);

	/* apply cfg80211 settings*/
	rtw_cfg80211_mesh_info_set_profile(&adapter->mesh_info, setup);
	rtw_cfg80211_mesh_cfg_set(adapter, conf, 0xFFFFFFFF);

	/* apply cfg80211 settings (join only) */
	rtw_mesh_cfg_init_max_peer_links(adapter, conf->dot11MeshMaxPeerLinks);
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0))
	rtw_mesh_cfg_init_plink_timeout(adapter, conf->plink_timeout);
	#endif

	rtw_ieee80211_mesh_root_setup(adapter);

	ies = rtw_cfg80211_construct_mesh_beacon_ies(wiphy, adapter, conf, setup, &ies_len);
	if (!ies) {
		ret = -EINVAL;
		goto exit;
	}

	/* start mbss */
	if (rtw_check_beacon_data(adapter, ies,  ies_len) != _SUCCESS) {
		ret = -EINVAL;
		goto exit;
	}

	rtw_mesh_work(&adapter->mesh_work);

exit:
	if (ies)
		rtw_mfree(ies, ies_len);
	if (ret)
		rtw_mesh_deinit_mesh_info(adapter);

	return ret;
}

static int cfg80211_rtw_leave_mesh(struct wiphy *wiphy, struct net_device *dev)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	int ret = 0;

	RTW_INFO(FUNC_ADPT_FMT"\n", FUNC_ADPT_ARG(adapter));

	rtw_mesh_deinit_mesh_info(adapter);

	/* the mesh is stopped by the command thread, as an AP is: rtw_leave_ap_mode() */
	if (!rtw_leave_ap_mode(adapter, Ndis802_11Infrastructure))
		return -EBUSY;

	rtw_set_802_11_infrastructure_mode(adapter, Ndis802_11Infrastructure, 0);
	rtw_setopmode_cmd(adapter, Ndis802_11Infrastructure, RTW_CMDF_WAIT_ACK);

	return ret;
}

static int cfg80211_rtw_add_mpath(struct wiphy *wiphy, struct net_device *dev
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 16, 0))
	, const u8 *dst, const u8 *next_hop
	#else
	, u8 *dst, u8 *next_hop
	#endif
)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	struct sta_priv *stapriv = &adapter->stapriv;
	struct sta_info *sta;
	struct rtw_mesh_path *mpath;
	int ret = 0;

	rtw_rcu_read_lock();

	sta = rtw_get_stainfo(stapriv, next_hop);
	if (!sta) {
		ret = -ENOENT;
		goto exit;
	}

	mpath = rtw_mesh_path_add(adapter, dst);
	if (!mpath) {
		ret = -ENOENT;
		goto exit;
	}

	rtw_mesh_path_fix_nexthop(mpath, sta);

exit:
	rtw_rcu_read_unlock();

	return ret;
}

static int cfg80211_rtw_del_mpath(struct wiphy *wiphy, struct net_device *dev
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 16, 0))
	, const u8 *dst
	#else
	, u8 *dst
	#endif
)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	int ret = 0;

	if (dst) {
		if (rtw_mesh_path_del(adapter, dst)) {
			ret = -ENOENT;
			goto exit;
		}
	} else {
		rtw_mesh_path_flush_by_iface(adapter);
	}

exit:
	return ret;
}

static int cfg80211_rtw_change_mpath(struct wiphy *wiphy, struct net_device *dev
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 16, 0))
	, const u8 *dst, const u8 *next_hop
	#else
	, u8 *dst, u8 *next_hop
	#endif
)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	struct sta_priv *stapriv = &adapter->stapriv;
	struct sta_info *sta;
	struct rtw_mesh_path *mpath;
	int ret = 0;

	rtw_rcu_read_lock();

	sta = rtw_get_stainfo(stapriv, next_hop);
	if (!sta) {
		ret = -ENOENT;
		goto exit;
	}

	mpath = rtw_mesh_path_lookup(adapter, dst);
	if (!mpath) {
		ret = -ENOENT;
		goto exit;
	}

	rtw_mesh_path_fix_nexthop(mpath, sta);

exit:
	rtw_rcu_read_unlock();

	return ret;
}

static void rtw_cfg80211_mpath_set_pinfo(struct rtw_mesh_path *mpath, u8 *next_hop, struct mpath_info *pinfo)
{
	struct sta_info *next_hop_sta = rtw_rcu_dereference(mpath->next_hop);

	if (next_hop_sta)
		_rtw_memcpy(next_hop, next_hop_sta->cmn.mac_addr, ETH_ALEN);
	else
		_rtw_memset(next_hop, 0, ETH_ALEN);

	_rtw_memset(pinfo, 0, sizeof(*pinfo));

	pinfo->generation = mpath->adapter->mesh_info.mesh_paths_generation;

	pinfo->filled = 0
		| MPATH_INFO_FRAME_QLEN
		| MPATH_INFO_SN
		| MPATH_INFO_METRIC
		| MPATH_INFO_EXPTIME
		| MPATH_INFO_DISCOVERY_TIMEOUT
		| MPATH_INFO_DISCOVERY_RETRIES
		| MPATH_INFO_FLAGS
		;

	pinfo->frame_qlen = mpath->frame_queue_len;
	pinfo->sn = mpath->sn;
	pinfo->metric = mpath->metric;
	if (rtw_time_after(mpath->exp_time, rtw_get_current_time()))
		pinfo->exptime = rtw_get_remaining_time_ms(mpath->exp_time);
	pinfo->discovery_timeout = rtw_systime_to_ms(mpath->discovery_timeout);
	pinfo->discovery_retries = mpath->discovery_retries;
	if (mpath->flags & RTW_MESH_PATH_ACTIVE)
		pinfo->flags |= NL80211_MPATH_FLAG_ACTIVE;
	if (mpath->flags & RTW_MESH_PATH_RESOLVING)
		pinfo->flags |= NL80211_MPATH_FLAG_RESOLVING;
	if (mpath->flags & RTW_MESH_PATH_SN_VALID)
		pinfo->flags |= NL80211_MPATH_FLAG_SN_VALID;
	if (mpath->flags & RTW_MESH_PATH_FIXED)
		pinfo->flags |= NL80211_MPATH_FLAG_FIXED;
	if (mpath->flags & RTW_MESH_PATH_RESOLVED)
		pinfo->flags |= NL80211_MPATH_FLAG_RESOLVED;
}

static int cfg80211_rtw_get_mpath(struct wiphy *wiphy, struct net_device *dev, u8 *dst, u8 *next_hop, struct mpath_info *pinfo)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	struct rtw_mesh_path *mpath;
	int ret = 0;

	rtw_rcu_read_lock();

	mpath = rtw_mesh_path_lookup(adapter, dst);
	if (!mpath) {
		ret = -ENOENT;
		goto exit;
	}

	rtw_cfg80211_mpath_set_pinfo(mpath, next_hop, pinfo);

exit:
	rtw_rcu_read_unlock();

	return ret;
}

static int cfg80211_rtw_dump_mpath(struct wiphy *wiphy, struct net_device *dev, int idx, u8 *dst, u8 *next_hop, struct mpath_info *pinfo)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	struct rtw_mesh_path *mpath;
	int ret = 0;

	rtw_rcu_read_lock();

	mpath = rtw_mesh_path_lookup_by_idx(adapter, idx);
	if (!mpath) {
		ret = -ENOENT;
		goto exit;
	}

	_rtw_memcpy(dst, mpath->dst, ETH_ALEN);
	rtw_cfg80211_mpath_set_pinfo(mpath, next_hop, pinfo);

exit:
	rtw_rcu_read_unlock();

	return ret;
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 19, 0))
static void rtw_cfg80211_mpp_set_pinfo(struct rtw_mesh_path *mpath, u8 *mpp, struct mpath_info *pinfo)
{
	_rtw_memcpy(mpp, mpath->mpp, ETH_ALEN);

	_rtw_memset(pinfo, 0, sizeof(*pinfo));
	pinfo->generation = mpath->adapter->mesh_info.mpp_paths_generation;
}

static int cfg80211_rtw_get_mpp(struct wiphy *wiphy, struct net_device *dev, u8 *dst, u8 *mpp, struct mpath_info *pinfo)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	struct rtw_mesh_path *mpath;
	int ret = 0;

	rtw_rcu_read_lock();

	mpath = rtw_mpp_path_lookup(adapter, dst);
	if (!mpath) {
		ret = -ENOENT;
		goto exit;
	}

	rtw_cfg80211_mpp_set_pinfo(mpath, mpp, pinfo);

exit:
	rtw_rcu_read_unlock();

	return ret;
}

static int cfg80211_rtw_dump_mpp(struct wiphy *wiphy, struct net_device *dev, int idx, u8 *dst, u8 *mpp, struct mpath_info *pinfo)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(dev);
	struct rtw_mesh_path *mpath;
	int ret = 0;

	rtw_rcu_read_lock();

	mpath = rtw_mpp_path_lookup_by_idx(adapter, idx);
	if (!mpath) {
		ret = -ENOENT;
		goto exit;
	}

	_rtw_memcpy(dst, mpath->dst, ETH_ALEN);
	rtw_cfg80211_mpp_set_pinfo(mpath, mpp, pinfo);

exit:
	rtw_rcu_read_unlock();

	return ret;
}
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 19, 0)) */

#endif /* defined(CONFIG_RTW_MESH) */

#if defined(CONFIG_PNO_SUPPORT) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
static int cfg80211_rtw_sched_scan_start(struct wiphy *wiphy,
		struct net_device *dev,
		struct cfg80211_sched_scan_request *request)
{

	_adapter *padapter = (_adapter *)rtw_netdev_priv(dev);
	struct	mlme_priv	*pmlmepriv = &(padapter->mlmepriv);
	struct cfg80211_ssid *ssids;
	int n_ssids = 0;
	int interval = 0;
	int i = 0;
	u8 ret;

	if (padapter->bup == _FALSE) {
		RTW_INFO("%s: net device is down.\n", __func__);
		return -EIO;
	}

	if (check_fwstate(pmlmepriv, _FW_UNDER_SURVEY) == _TRUE ||
		check_fwstate(pmlmepriv, _FW_LINKED) == _TRUE  ||
		check_fwstate(pmlmepriv, _FW_UNDER_LINKING) == _TRUE) {
		RTW_INFO("%s: device is busy.\n", __func__);
		rtw_scan_abort(padapter);
	}

	if (request == NULL) {
		RTW_INFO("%s: invalid cfg80211_requests parameters.\n", __func__);
		return -EINVAL;
	}
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0)

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 4, 0)
	interval = request->scan_plans->interval;
#else
	interval = request->interval;
#endif
	n_ssids = request->n_match_sets;
	ssids = (struct cfg80211_ssid *)rtw_zmalloc(n_ssids * sizeof(struct cfg80211_ssid));
	if(ssids == NULL) {
		RTW_ERR("Fail to allocate ssids for PNO\n");
		return -ENOMEM;
	}
	for (i=0;i<request->n_match_sets;i++) {
			ssids[i].ssid_len = request->match_sets[i].ssid.ssid_len;
			memcpy(ssids[i].ssid, request->match_sets[i].ssid.ssid,
					request->match_sets[i].ssid.ssid_len);
	}
#else
	interval = request->interval;
	n_ssids = request->n_ssids;
	ssids = request->ssids;
#endif
ret = rtw_android_cfg80211_pno_setup(dev, ssids,
			n_ssids, interval);
	if (ret < 0) {
		RTW_INFO("%s ret: %d\n", __func__, ret);
		goto exit;
	}

	ret = rtw_android_pno_enable(dev, _TRUE);
	if (ret < 0) {
		RTW_INFO("%s ret: %d\n", __func__, ret);
		goto exit;
	}
exit:
	return ret;
}

static int cfg80211_rtw_sched_scan_stop(struct wiphy *wiphy,
		struct net_device *dev)
{
	return rtw_android_pno_enable(dev, _FALSE);
}

int	cfg80211_rtw_suspend(struct wiphy *wiphy, struct cfg80211_wowlan *wow) {
	RTW_DBG("==> %s\n",__func__);
	RTW_DBG("<== %s\n",__func__);
	return 0;
}

int	cfg80211_rtw_resume(struct wiphy *wiphy) {

	_adapter *padapter;
	struct pwrctrl_priv *pwrpriv;
	struct mlme_priv *pmlmepriv;
	padapter = wiphy_to_adapter(wiphy);
	pwrpriv = adapter_to_pwrctl(padapter);
	pmlmepriv = &padapter->mlmepriv;
	struct sitesurvey_parm parm;
	int i, len;


	RTW_DBG("==> %s\n",__func__);
	if (pwrpriv->wowlan_last_wake_reason == RX_PNO) {

		struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);
		_irqL irqL;
		int PNOWakeupScanWaitCnt = 0;

		rtw_cfg80211_disconnected(padapter->rtw_wdev, 0, NULL, 0, 1, GFP_ATOMIC);

		rtw_init_sitesurvey_parm(padapter, &parm);
		for (i=0;i<pwrpriv->pnlo_info->ssid_num && i < RTW_SSID_SCAN_AMOUNT; i++) {
			len = pwrpriv->pno_ssid_list->node[i].SSID_len;
			_rtw_memcpy(&parm.ssid[i].Ssid, pwrpriv->pno_ssid_list->node[i].SSID, len);
			parm.ssid[i].SsidLength = len;
		}
		parm.ssid_num = pwrpriv->pnlo_info->ssid_num;

		_enter_critical_bh(&pmlmepriv->lock, &irqL);
		//This modification fix PNO wakeup reconnect issue with hidden SSID AP.
		//rtw_sitesurvey_cmd(padapter, NULL);
		rtw_sitesurvey_cmd(padapter, &parm);
		_exit_critical_bh(&pmlmepriv->lock, &irqL);

		for (PNOWakeupScanWaitCnt = 0; PNOWakeupScanWaitCnt < 10; PNOWakeupScanWaitCnt++) {
			if(check_fwstate(pmlmepriv, _FW_UNDER_SURVEY) == _FALSE)
				break;
			rtw_msleep_os(1000);
		}

		_enter_critical_bh(&pmlmepriv->lock, &irqL);
		cfg80211_sched_scan_results(padapter->rtw_wdev->wiphy);
		_exit_critical_bh(&pmlmepriv->lock, &irqL);

	}
	RTW_DBG("<== %s\n",__func__);
	return 0;

}
#endif /* CONFIG_PNO_SUPPORT */

static int rtw_cfg80211_set_beacon_wpsp2pie(struct net_device *ndev, char *buf, int len)
{
	int ret = 0;
	uint wps_ielen = 0;
	u8 *wps_ie;
	u32	p2p_ielen = 0;
	u8 wps_oui[8] = {0x0, 0x50, 0xf2, 0x04};
	u8 *p2p_ie;
	u32	wfd_ielen = 0;
	u8 *wfd_ie;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(ndev);
	struct mlme_priv *pmlmepriv = &(padapter->mlmepriv);
	struct mlme_ext_priv *pmlmeext = &(padapter->mlmeextpriv);

	RTW_INFO(FUNC_NDEV_FMT" ielen=%d\n", FUNC_NDEV_ARG(ndev), len);

	if (len > 0) {
		wps_ie = rtw_get_wps_ie(buf, len, NULL, &wps_ielen);
		if (wps_ie) {
			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("bcn_wps_ielen=%d\n", wps_ielen);
			#endif

			if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_WPS_BEACON, wps_ie, wps_ielen) != _SUCCESS) {
				RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
				return -EINVAL;
			}

			update_beacon(padapter, _VENDOR_SPECIFIC_IE_, wps_oui, _TRUE, RTW_CMDF_WAIT_ACK);

		}

		/* buf += wps_ielen; */
		/* len -= wps_ielen; */

		#ifdef CONFIG_P2P
		p2p_ie = rtw_get_p2p_ie(buf, len, NULL, &p2p_ielen);
		if (p2p_ie) {
			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("bcn_p2p_ielen=%d\n", p2p_ielen);
			#endif

			if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_P2P_BEACON, p2p_ie, p2p_ielen) != _SUCCESS) {
				RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
				return -EINVAL;
			}

		}
		#endif /* CONFIG_P2P */


		#ifdef CONFIG_WFD
		wfd_ie = rtw_get_wfd_ie(buf, len, NULL, &wfd_ielen);
		if (wfd_ie) {
			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("bcn_wfd_ielen=%d\n", wfd_ielen);
			#endif

			if (rtw_mlme_update_wfd_ie_data(pmlmepriv, MLME_BEACON_IE, wfd_ie, wfd_ielen) != _SUCCESS)
				return -EINVAL;
		}
		#endif /* CONFIG_WFD */

		pmlmeext->bstart_bss = _TRUE;

	}

	return ret;

}

static int rtw_cfg80211_set_probe_resp_wpsp2pie(struct net_device *net, char *buf, int len)
{
	int ret = 0;
	uint wps_ielen = 0;
	u8 *wps_ie;
	u32	p2p_ielen = 0;
	u8 *p2p_ie;
	u32	wfd_ielen = 0;
	u8 *wfd_ie;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(net);
	struct mlme_priv *pmlmepriv = &(padapter->mlmepriv);

#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO("%s, ielen=%d\n", __func__, len);
#endif

	if (len > 0) {
		wps_ie = rtw_get_wps_ie(buf, len, NULL, &wps_ielen);
		if (wps_ie) {
			uint	attr_contentlen = 0;
			u8 *config_method;
			/* the element as the caller wrote it, or the driver's copy of it */
			const u8 *wps_set = wps_ie;
			u8 wps_copy[2 + 255];

			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("probe_resp_wps_ielen=%d\n", wps_ielen);
			#endif

			if (check_fwstate(pmlmepriv, WIFI_UNDER_WPS)) {
				u8 sr = 0;
				rtw_get_wps_attr_content(wps_ie,  wps_ielen, WPS_ATTR_SELECTED_REGISTRAR, (u8 *)(&sr), NULL);

				if (sr != 0)
					RTW_INFO("%s, got sr\n", __func__);
				else {
					RTW_INFO("GO mode process WPS under site-survey,  sr no set\n");
					return ret;
				}
			}

			/*
			 * A group owner's probe response offers no push button. The
			 * bit is cleared in the driver's copy of the element, never in
			 * the caller's buffer, and only from an attribute of two bytes:
			 * the getter hands out a pointer for a shorter one too, and it
			 * then points at what follows the attribute.
			 */
			config_method = rtw_get_wps_attr_content(wps_ie, wps_ielen, WPS_ATTR_CONF_METHOD, NULL, &attr_contentlen);
			if (config_method != NULL) {
				struct wireless_dev *wdev = padapter->rtw_wdev;

				#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
				/* for WIFI-DIRECT LOGO 4.2.2, AUTO GO can't set PUSH_BUTTON flags */
				if (wdev->iftype == NL80211_IFTYPE_P2P_GO
				    && rtw_wps_ie_copy_clear_cm(wps_copy, sizeof(wps_copy), wps_ie, wps_ielen,
								config_method, attr_contentlen, WPS_CM_PUSH_BUTTON))
					wps_set = wps_copy;
				#endif
			}

			if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_WPS_PROBE_RESP, wps_set, wps_ielen) != _SUCCESS) {
				RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
				return -EINVAL;
			}

		}

		/* buf += wps_ielen; */
		/* len -= wps_ielen; */

		#ifdef CONFIG_P2P
		p2p_ie = rtw_get_p2p_ie(buf, len, NULL, &p2p_ielen);
		if (p2p_ie) {
			u8 is_GO = _FALSE;
			u32 attr_contentlen = 0;
			u16 cap_attr = 0;

			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("probe_resp_p2p_ielen=%d\n", p2p_ielen);
			#endif

			/* Check P2P Capability ATTR */
			if (rtw_get_p2p_attr_content(p2p_ie, p2p_ielen, P2P_ATTR_CAPABILITY, (u8 *)&cap_attr, (uint *) &attr_contentlen)) {
				u8 grp_cap = 0;
				/* RTW_INFO( "[%s] Got P2P Capability Attr!!\n", __FUNCTION__ ); */
				cap_attr = le16_to_cpu(cap_attr);
				grp_cap = (u8)((cap_attr >> 8) & 0xff);

				is_GO = (grp_cap & BIT(0)) ? _TRUE : _FALSE;

				if (is_GO)
					RTW_INFO("Got P2P Capability Attr, grp_cap=0x%x, is_GO\n", grp_cap);
			}

			if (is_GO == _FALSE) {
				if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_P2P_PROBE_RESP, p2p_ie, p2p_ielen) != _SUCCESS) {
					RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
					return -EINVAL;
				}
			} else {
				if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_P2P_GO_PROBE_RESP, p2p_ie, p2p_ielen) != _SUCCESS) {
					RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
					return -EINVAL;
				}
			}

		}
		#endif /* CONFIG_P2P */


		#ifdef CONFIG_WFD
		wfd_ie = rtw_get_wfd_ie(buf, len, NULL, &wfd_ielen);
		if (wfd_ie) {
			#ifdef CONFIG_DEBUG_CFG80211
			RTW_INFO("probe_resp_wfd_ielen=%d\n", wfd_ielen);
			#endif

			if (rtw_mlme_update_wfd_ie_data(pmlmepriv, MLME_PROBE_RESP_IE, wfd_ie, wfd_ielen) != _SUCCESS)
				return -EINVAL;
		}
		#endif /* CONFIG_WFD */

	}

	return ret;

}

static int rtw_cfg80211_set_assoc_resp_wpsp2pie(struct net_device *net, char *buf, int len)
{
	int ret = 0;
	_adapter *padapter = (_adapter *)rtw_netdev_priv(net);
	struct mlme_priv *pmlmepriv = &(padapter->mlmepriv);
	u8 *ie;
	u32 ie_len;

	RTW_INFO("%s, ielen=%d\n", __func__, len);

	if (len <= 0)
		goto exit;

	ie = rtw_get_wps_ie(buf, len, NULL, &ie_len);
	if (ie && ie_len) {
		if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_WPS_ASSOC_RESP, ie, ie_len) != _SUCCESS) {
			RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
			return -EINVAL;
		}
	}

	ie = rtw_get_p2p_ie(buf, len, NULL, &ie_len);
	if (ie && ie_len) {
		if (rtw_mlme_set_ie(pmlmepriv, RTW_MLME_IE_P2P_ASSOC_RESP, ie, ie_len) != _SUCCESS) {
			RTW_INFO("%s()-%d: rtw_malloc() ERROR!\n", __FUNCTION__, __LINE__);
			return -EINVAL;
		}
	}

#ifdef CONFIG_WFD
	ie = rtw_get_wfd_ie(buf, len, NULL, &ie_len);
	if (rtw_mlme_update_wfd_ie_data(pmlmepriv, MLME_ASSOC_RESP_IE, ie, ie_len) != _SUCCESS)
		return -EINVAL;
#endif

exit:
	return ret;
}

int rtw_cfg80211_set_mgnt_wpsp2pie(struct net_device *net, char *buf, int len,
	int type)
{
	int ret = 0;
	uint wps_ielen = 0;
	u32	p2p_ielen = 0;

#ifdef CONFIG_DEBUG_CFG80211
	RTW_INFO("%s, ielen=%d\n", __func__, len);
#endif

	if ((rtw_get_wps_ie(buf, len, NULL, &wps_ielen) && (wps_ielen > 0))
		#ifdef CONFIG_P2P
		|| (rtw_get_p2p_ie(buf, len, NULL, &p2p_ielen) && (p2p_ielen > 0))
		#endif
	) {
		if (net != NULL) {
			switch (type) {
			case 0x1: /* BEACON */
				ret = rtw_cfg80211_set_beacon_wpsp2pie(net, buf, len);
				break;
			case 0x2: /* PROBE_RESP */
				ret = rtw_cfg80211_set_probe_resp_wpsp2pie(net, buf, len);
				#ifdef CONFIG_P2P
				if (ret == 0)
					adapter_wdev_data((_adapter *)rtw_netdev_priv(net))->probe_resp_ie_update_time = rtw_get_current_time();
				#endif
				break;
			case 0x4: /* ASSOC_RESP */
				ret = rtw_cfg80211_set_assoc_resp_wpsp2pie(net, buf, len);
				break;
			}
		}
	}

	return ret;

}

#ifdef CONFIG_80211N_HT
static void rtw_cfg80211_init_ht_capab_ex(_adapter *padapter
	, struct ieee80211_sta_ht_cap *ht_cap, BAND_TYPE band, u8 rf_type)
{
	struct registry_priv *pregistrypriv = &padapter->registrypriv;
	struct mlme_priv	*pmlmepriv = &padapter->mlmepriv;
	struct ht_priv		*phtpriv = &pmlmepriv->htpriv;
	u8 stbc_rx_enable = _FALSE;

	rtw_ht_use_default_setting(padapter);

	/* RX LDPC */
	if (TEST_FLAG(phtpriv->ldpc_cap, LDPC_HT_ENABLE_RX))
		ht_cap->cap |= IEEE80211_HT_CAP_LDPC_CODING;

	/* TX STBC */
	if (TEST_FLAG(phtpriv->stbc_cap, STBC_HT_ENABLE_TX))
		ht_cap->cap |= IEEE80211_HT_CAP_TX_STBC;

	/* RX STBC */
	if (TEST_FLAG(phtpriv->stbc_cap, STBC_HT_ENABLE_RX)) {
		/*rtw_rx_stbc 0: disable, bit(0):enable 2.4g, bit(1):enable 5g*/
		if (band == BAND_ON_2_4G)
			stbc_rx_enable = (pregistrypriv->rx_stbc & BIT(0)) ? _TRUE : _FALSE;
		if (band == BAND_ON_5G)
			stbc_rx_enable = (pregistrypriv->rx_stbc & BIT(1)) ? _TRUE : _FALSE;

		if (stbc_rx_enable) {
			switch (rf_type) {
			case RF_1T1R:
				ht_cap->cap |= IEEE80211_HT_CAP_RX_STBC_1R;/*RX STBC One spatial stream*/
				break;

			case RF_2T2R:
			case RF_1T2R:
				ht_cap->cap |= IEEE80211_HT_CAP_RX_STBC_1R;/* Only one spatial-stream STBC RX is supported */
				break;
			case RF_3T3R:
			case RF_3T4R:
			case RF_4T4R:
				ht_cap->cap |= IEEE80211_HT_CAP_RX_STBC_1R;/* Only one spatial-stream STBC RX is supported */
				break;
			default:
				RTW_INFO("[warning] rf_type %d is not expected\n", rf_type);
				break;
			}
		}
	}
}

static void rtw_cfg80211_init_ht_capab(_adapter *padapter
	, struct ieee80211_sta_ht_cap *ht_cap, BAND_TYPE band, u8 rf_type)
{
	struct registry_priv *regsty = &padapter->registrypriv;
	u8 rx_nss = 0;

	if (!regsty->ht_enable || !is_supported_ht(regsty->wireless_mode))
		return;

	ht_cap->ht_supported = 1;

	ht_cap->cap = IEEE80211_HT_CAP_SUP_WIDTH_20_40 |
				IEEE80211_HT_CAP_SGI_40 | IEEE80211_HT_CAP_SGI_20 |
				IEEE80211_HT_CAP_DSSSCCK40 | IEEE80211_HT_CAP_MAX_AMSDU;
	rtw_cfg80211_init_ht_capab_ex(padapter, ht_cap, band, rf_type);

	/*
	 *Maximum length of AMPDU that the STA can receive.
	 *Length = 2 ^ (13 + max_ampdu_length_exp) - 1 (octets)
	 */
	ht_cap->ampdu_factor = IEEE80211_HT_MAX_AMPDU_64K;

	/*Minimum MPDU start spacing , */
	ht_cap->ampdu_density = IEEE80211_HT_MPDU_DENSITY_16;

	ht_cap->mcs.tx_params = IEEE80211_HT_MCS_TX_DEFINED;

	rx_nss = GET_HAL_RX_NSS(padapter);
	switch (rx_nss) {
	case 1:
		ht_cap->mcs.rx_mask[0] = 0xFF;
		break;
	case 2:
		ht_cap->mcs.rx_mask[0] = 0xFF;
		ht_cap->mcs.rx_mask[1] = 0xFF;
		break;
	case 3:
		ht_cap->mcs.rx_mask[0] = 0xFF;
		ht_cap->mcs.rx_mask[1] = 0xFF;
		ht_cap->mcs.rx_mask[2] = 0xFF;
		break;
	case 4:
		ht_cap->mcs.rx_mask[0] = 0xFF;
		ht_cap->mcs.rx_mask[1] = 0xFF;
		ht_cap->mcs.rx_mask[2] = 0xFF;
		ht_cap->mcs.rx_mask[3] = 0xFF;
		break;
	default:
		rtw_warn_on(1);
		RTW_INFO("%s, error rf_type=%d, rx_nss=%d\n", __func__, rf_type, rx_nss);
	};

	ht_cap->mcs.rx_highest = cpu_to_le16(
		rtw_ht_mcs_rate(hal_is_bw_support(padapter, CHANNEL_WIDTH_40)
			, hal_is_bw_support(padapter, CHANNEL_WIDTH_40) ? ht_cap->cap & IEEE80211_HT_CAP_SGI_40 : ht_cap->cap & IEEE80211_HT_CAP_SGI_20
			, ht_cap->mcs.rx_mask) / 10);
}
#endif /* CONFIG_80211N_HT */

#if defined(CONFIG_80211AC_VHT) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
static void rtw_cfg80211_init_vht_capab(_adapter *padapter
	, struct ieee80211_sta_vht_cap *sta_vht_cap, BAND_TYPE band, u8 rf_type)
{
	struct registry_priv *regsty = &padapter->registrypriv;
	u8 vht_cap_ie[2 + 12] = {0};

	if (!REGSTY_IS_11AC_ENABLE(regsty) || !is_supported_vht(regsty->wireless_mode))
		return;

	rtw_vht_use_default_setting(padapter);
	rtw_build_vht_cap_ie(padapter, vht_cap_ie);

	sta_vht_cap->vht_supported = 1;

	_rtw_memcpy(&sta_vht_cap->cap, vht_cap_ie + 2, 4);
	_rtw_memcpy(&sta_vht_cap->vht_mcs, vht_cap_ie + 2 + 4, 8);
}
#endif /* defined(CONFIG_80211AC_VHT) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0)) */

void rtw_cfg80211_init_wdev_data(_adapter *padapter)
{
#ifdef CONFIG_CONCURRENT_MODE
	struct rtw_wdev_priv *pwdev_priv = adapter_wdev_data(padapter);

	ATOMIC_SET(&pwdev_priv->switch_ch_to, 1);
#endif
}

void rtw_cfg80211_init_wiphy(_adapter *padapter)
{
	u8 rf_type;
	struct ieee80211_supported_band *band;
	struct wireless_dev *pwdev = padapter->rtw_wdev;
	struct wiphy *wiphy = pwdev->wiphy;

	rf_type = GET_HAL_RFPATH(padapter);
	RTW_INFO("%s:rf_type=%d\n", __func__, rf_type);

	if (IsSupported24G(padapter->registrypriv.wireless_mode)) {
		band = wiphy->bands[NL80211_BAND_2GHZ];
		if (band) {
			#if defined(CONFIG_80211N_HT)
			rtw_cfg80211_init_ht_capab(padapter, &band->ht_cap, BAND_ON_2_4G, rf_type);
			#endif
		}
	}
#ifdef CONFIG_IEEE80211_BAND_5GHZ
	if (is_supported_5g(padapter->registrypriv.wireless_mode)) {
		band = wiphy->bands[NL80211_BAND_5GHZ];
		if (band) {
			#if defined(CONFIG_80211N_HT)
			rtw_cfg80211_init_ht_capab(padapter, &band->ht_cap, BAND_ON_5G, rf_type);
			#endif
			#if defined(CONFIG_80211AC_VHT) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
			rtw_cfg80211_init_vht_capab(padapter, &band->vht_cap, BAND_ON_5G, rf_type);
			#endif
		}
	}
#endif

	/* copy mac_addr to wiphy */
	_rtw_memcpy(wiphy->perm_addr, adapter_mac_addr(padapter), ETH_ALEN);

}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
struct ieee80211_iface_limit rtw_limits[] = {
	{
		.max = 2,
		.types = BIT(NL80211_IFTYPE_STATION)
			#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
			| BIT(NL80211_IFTYPE_P2P_CLIENT)
			#endif
	},
	#ifdef CONFIG_AP_MODE
	{
		.max = 1,
		.types = BIT(NL80211_IFTYPE_AP)
			#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
			| BIT(NL80211_IFTYPE_P2P_GO)
			#endif
	},
	#endif
	#if defined(RTW_DEDICATED_P2P_DEVICE)
	{
		.max = 1,
		.types = BIT(NL80211_IFTYPE_P2P_DEVICE)
	},
	#endif
	#if defined(CONFIG_RTW_MESH)
	{
		.max = 1,
		.types = BIT(NL80211_IFTYPE_MESH_POINT)
	},
	#endif
};

struct ieee80211_iface_combination rtw_combinations[] = {
	{
		.limits = rtw_limits,
		.n_limits = ARRAY_SIZE(rtw_limits),
		#if defined(RTW_DEDICATED_P2P_DEVICE)
		.max_interfaces = 3,
		#else
		.max_interfaces = 2,
		#endif
		.num_different_channels = 1,
	},
};
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0)) */

static void rtw_cfg80211_preinit_wiphy(_adapter *adapter, struct wiphy *wiphy)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	struct registry_priv *regsty = dvobj_to_regsty(dvobj);

	wiphy->signal_type = CFG80211_SIGNAL_TYPE_MBM;

	wiphy->max_scan_ssids = RTW_SSID_SCAN_AMOUNT;
	wiphy->max_scan_ie_len = RTW_SCAN_IE_LEN_MAX;
	wiphy->max_num_pmkids = RTW_MAX_NUM_PMKIDS;

	/* the retry limit and RTS threshold in force, not cfg80211's defaults */
	wiphy->retry_short = rtw_retry_limit_pick(dvobj->retry_user_short, RL_VAL_STA);
	wiphy->retry_long = rtw_retry_limit_pick(dvobj->retry_user_long, RL_VAL_STA);
	wiphy->rts_threshold = rtw_rts_thresh_to_wiphy(adapter->registrypriv.rts_thresh, MAX_FRAG_THRESHOLD);

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
	/*
	 * No MAC access list is offered to the daemon: one that sees a number
	 * here stops checking its own lists at each association, sends the
	 * driver only the first BSS's list, and sends none that is longer than
	 * the number, so a longer list was applied nowhere. At 0 the daemon
	 * applies its own lists. The driver's own list, set through its private
	 * interfaces, still refuses a station (rtw_access_ctrl()).
	 */
	wiphy->max_acl_mac_addrs = 0;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38)) || defined(COMPAT_KERNEL_RELEASE)
	wiphy->max_remain_on_channel_duration = RTW_MAX_REMAIN_ON_CHANNEL_DURATION;
#endif

	wiphy->interface_modes =	BIT(NL80211_IFTYPE_STATION)
								| BIT(NL80211_IFTYPE_ADHOC)
#ifdef CONFIG_AP_MODE
								| BIT(NL80211_IFTYPE_AP)
								#ifdef CONFIG_WIFI_MONITOR
								| BIT(NL80211_IFTYPE_MONITOR)
								#endif
#endif
#if defined(CONFIG_P2P) && ((LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE))
								| BIT(NL80211_IFTYPE_P2P_CLIENT)
								| BIT(NL80211_IFTYPE_P2P_GO)
								#if defined(RTW_DEDICATED_P2P_DEVICE)
								| BIT(NL80211_IFTYPE_P2P_DEVICE)
								#endif
#endif
#ifdef CONFIG_RTW_MESH
								| BIT(NL80211_IFTYPE_MESH_POINT) /* 2.6.26 */
#endif
								;

#if defined(CONFIG_ANDROID) && !defined(RTW_SINGLE_WIPHY)
        if (is_primary_adapter(adapter)) {
                wiphy->interface_modes &= ~(BIT(NL80211_IFTYPE_P2P_GO) | BIT(NL80211_IFTYPE_P2P_CLIENT));
                RTW_INFO("%s primary- don't set p2p capability\n", __func__);
        }
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
#ifdef CONFIG_AP_MODE
	wiphy->mgmt_stypes = rtw_cfg80211_default_mgmt_stypes;
#endif /* CONFIG_AP_MODE */
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
	#ifdef CONFIG_WIFI_MONITOR
	wiphy->software_iftypes |= BIT(NL80211_IFTYPE_MONITOR);
	#endif
#endif

#if defined(RTW_SINGLE_WIPHY) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
	wiphy->iface_combinations = rtw_combinations;
	wiphy->n_iface_combinations = ARRAY_SIZE(rtw_combinations);
#endif

	wiphy->cipher_suites = rtw_cipher_suites;
	wiphy->n_cipher_suites = ARRAY_SIZE(rtw_cipher_suites);

	if (IsSupported24G(adapter->registrypriv.wireless_mode))
		wiphy->bands[NL80211_BAND_2GHZ] = rtw_spt_band_alloc(BAND_ON_2_4G);

#ifdef CONFIG_IEEE80211_BAND_5GHZ
	if (is_supported_5g(adapter->registrypriv.wireless_mode))
		wiphy->bands[NL80211_BAND_5GHZ] = rtw_spt_band_alloc(BAND_ON_5G);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38) && LINUX_VERSION_CODE < KERNEL_VERSION(3, 0, 0))
	wiphy->flags |= WIPHY_FLAG_SUPPORTS_SEPARATE_DEFAULT_KEYS;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 3, 0))
	wiphy->flags |= WIPHY_FLAG_HAS_REMAIN_ON_CHANNEL;
	wiphy->flags |= WIPHY_FLAG_HAVE_AP_SME;
	/* remove WIPHY_FLAG_OFFCHAN_TX, because we not support this feature */
	/* wiphy->flags |= WIPHY_FLAG_OFFCHAN_TX | WIPHY_FLAG_HAVE_AP_SME; */
#endif

#if defined(CONFIG_PM) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0) && \
			   LINUX_VERSION_CODE < KERNEL_VERSION(4, 12, 0))
	wiphy->flags |= WIPHY_FLAG_SUPPORTS_SCHED_SCAN;
#ifdef CONFIG_PNO_SUPPORT
	wiphy->max_sched_scan_ssids = MAX_PNO_LIST_COUNT;
#if LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0)
	wiphy->max_match_sets = MAX_PNO_LIST_COUNT;
#endif
#endif
#endif

#if defined(CONFIG_PM) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 11, 0))
	wiphy->wowlan = wowlan_stub;
#else
	wiphy->wowlan = &wowlan_stub;
#endif
#endif

#if defined(CONFIG_TDLS) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	wiphy->flags |= WIPHY_FLAG_SUPPORTS_TDLS;
#ifndef CONFIG_TDLS_DRIVER_SETUP
	wiphy->flags |= WIPHY_FLAG_TDLS_EXTERNAL_SETUP;	/* Driver handles key exchange */
	wiphy->flags |= NL80211_ATTR_HT_CAPABILITY;
#endif /* CONFIG_TDLS_DRIVER_SETUP */
#endif /* CONFIG_TDLS */

	/*
	 * cfg80211 starts an interface's power save state from this flag (and a
	 * kernel with CONFIG_CFG80211_DEFAULT_PS sets it before this runs): on by
	 * default only where the build can sleep and was loaded to
	 */
	if (rtw_cfg80211_has_lps() && regsty->power_mgnt != PS_MODE_ACTIVE)
		wiphy->flags |= WIPHY_FLAG_PS_ON_BY_DEFAULT;
	else
		wiphy->flags &= ~WIPHY_FLAG_PS_ON_BY_DEFAULT;

#ifdef CONFIG_NET_NS
	/*
	 * Set before the wiphy is registered, so that "iw phy set netns" works
	 * on a freshly loaded adapter. It was set when the first scan result
	 * was reported, and the move was refused until then.
	 */
	wiphy->flags |= WIPHY_FLAG_NETNS_OK;
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	/* wiphy->flags |= WIPHY_FLAG_SUPPORTS_FW_ROAM; */
#endif

#ifdef CONFIG_RTW_MESH
	wiphy->flags |= 0
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37))
		| WIPHY_FLAG_IBSS_RSN
		#endif
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
		| WIPHY_FLAG_MESH_AUTH
		#endif
		;

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 3, 0))
	wiphy->features |= 0
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 10, 0))
		| NL80211_FEATURE_USERSPACE_MPM
		#endif
		;
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 3, 0)) */
#endif /* CONFIG_RTW_MESH */

#if (KERNEL_VERSION(3, 8, 0) <= LINUX_VERSION_CODE)
	wiphy->features |= NL80211_FEATURE_SAE;
#endif

#if RTW_SCAN_REQUEST_HAS_DURATION
	/* a scan request's dwell per channel is taken (cfg80211_rtw_scan()): only where the survey runs for it */
#ifndef CONFIG_ATMEL_RC_PATCH
	wiphy_ext_feature_set(wiphy, NL80211_EXT_FEATURE_SET_SCAN_DWELL);
#endif
#endif
}

#ifdef CONFIG_RFKILL_POLL
void rtw_cfg80211_init_rfkill(struct wiphy *wiphy)
{
	wiphy_rfkill_set_hw_state(wiphy, 0);
	wiphy_rfkill_start_polling(wiphy);
}

void rtw_cfg80211_deinit_rfkill(struct wiphy *wiphy)
{
	wiphy_rfkill_stop_polling(wiphy);
}

static void cfg80211_rtw_rfkill_poll(struct wiphy *wiphy)
{
	_adapter *padapter = NULL;
	bool blocked = _FALSE;
	u8 valid = 0;

	padapter = wiphy_to_adapter(wiphy);

	if (adapter_to_dvobj(padapter)->processing_dev_remove == _TRUE) {
		/*RTW_INFO("cfg80211_rtw_rfkill_poll: device is removed!\n");*/
		return;
	}

	blocked = rtw_hal_rfkill_poll(padapter, &valid);
	/*RTW_INFO("cfg80211_rtw_rfkill_poll: valid=%d, blocked=%d\n",
			valid, blocked);*/

	if (valid)
		wiphy_rfkill_set_hw_state(wiphy, blocked);
}
#endif

#if defined(CONFIG_RTW_HOSTAPD_ACS) && (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 33))

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) && (LINUX_VERSION_CODE < KERNEL_VERSION(4, 0, 0))
#define SURVEY_INFO_TIME			SURVEY_INFO_CHANNEL_TIME
#define SURVEY_INFO_TIME_BUSY		SURVEY_INFO_CHANNEL_TIME_BUSY
#define SURVEY_INFO_TIME_EXT_BUSY	SURVEY_INFO_CHANNEL_TIME_EXT_BUSY
#define SURVEY_INFO_TIME_RX			SURVEY_INFO_CHANNEL_TIME_RX
#define SURVEY_INFO_TIME_TX			SURVEY_INFO_CHANNEL_TIME_TX
#endif

#ifdef CONFIG_FIND_BEST_CHANNEL
static void rtw_cfg80211_set_survey_info_with_find_best_channel(struct wiphy *wiphy
	, struct net_device *netdev, int idx, struct survey_info *info)
{
	_adapter *adapter = (_adapter *)rtw_netdev_priv(netdev);
	struct rf_ctl_t *rfctl = adapter_to_rfctl(adapter);
	RT_CHANNEL_INFO *ch_set = rfctl->channel_set;
	u8 ch_num = rfctl->max_chan_nums;
	u32 total_rx_cnt = 0;
	int i;

	s8 noise = -50;		/*channel noise in dBm. This and all following fields are optional */
	u64 time = 100;		/*amount of time in ms the radio was turn on (on the channel)*/
	u64 time_busy = 0;	/*amount of time the primary channel was sensed busy*/

	info->filled  = SURVEY_INFO_NOISE_DBM
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37))
		| SURVEY_INFO_TIME | SURVEY_INFO_TIME_BUSY
		#endif
		;

	for (i = 0; i < ch_num; i++)
		total_rx_cnt += ch_set[i].rx_count;

	/* nothing counted on any channel: no busy time, the noise stays at its start value */
	if (total_rx_cnt != 0) {
		time_busy = rtw_division64(ch_set[idx].rx_count * time, total_rx_cnt);
		noise += ch_set[idx].rx_count * 50 / total_rx_cnt;
	}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37))
	#if (LINUX_VERSION_CODE < KERNEL_VERSION(4, 0, 0))
	info->channel_time = time;
	info->channel_time_busy = time_busy;
	#else
	info->time = time;
	info->time_busy = time_busy;
	#endif
#endif
	info->noise = noise;

	/* reset if final channel is got */
	if (idx == ch_num - 1) {
		for (i = 0; i < ch_num; i++)
			ch_set[i].rx_count = 0;
	}
}
#endif /* CONFIG_FIND_BEST_CHANNEL */

#if defined(CONFIG_RTW_ACS) && defined(CONFIG_BACKGROUND_NOISE_MONITOR)
static void rtw_cfg80211_set_survey_info_with_clm(PADAPTER padapter, int idx, struct survey_info *pinfo)
{
	s8 noise = -50;			/*channel noise in dBm. This and all following fields are optional */
	u64 time = SURVEY_TO;	/*amount of time in ms the radio was turn on (on the channel)*/
	u64 time_busy = 0;		/*amount of time the primary channel was sensed busy*/
	u8 chan = (u8)idx;

	if ((idx < 0) || (pinfo == NULL))
		return;

	pinfo->filled  = SURVEY_INFO_NOISE_DBM
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37))
		| SURVEY_INFO_TIME | SURVEY_INFO_TIME_BUSY
		#endif
		;

	time_busy = rtw_acs_get_clm_ratio_by_ch_idx(padapter, chan);
	noise = rtw_noise_query_by_chan_idx(padapter, chan);
	/* RTW_INFO("%s: ch-idx:%d time=%llu(ms), time_busy=%llu(ms), noise=%d(dbm)\n", __func__, idx, time, time_busy, noise); */

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37))
	#if (LINUX_VERSION_CODE < KERNEL_VERSION(4, 0, 0))
	pinfo->channel_time = time;
	pinfo->channel_time_busy = time_busy;
	#else
	pinfo->time = time;
	pinfo->time_busy = time_busy;
	#endif
#endif
	pinfo->noise = noise;
}
#endif

int rtw_hostapd_acs_dump_survey(struct wiphy *wiphy, struct net_device *netdev, int idx, struct survey_info *info)
{
	PADAPTER padapter = (_adapter *)rtw_netdev_priv(netdev);
	struct rf_ctl_t *rfctl = adapter_to_rfctl(padapter);
	RT_CHANNEL_INFO *pch_set = rfctl->channel_set;
	u8 max_chan_nums = rfctl->max_chan_nums;
	u32 freq = 0;
	u8 ret = 0;
	u16 channel = 0;

	if (!netdev || !info) {
		RTW_INFO("%s: invial parameters.\n", __func__);
		return -EINVAL;
	}

	_rtw_memset(info, 0, sizeof(struct survey_info));
	if (padapter->bup == _FALSE) {
		RTW_INFO("%s: net device is down.\n", __func__);
		return -EIO;
	}

	if (idx >= max_chan_nums)
		return -ENOENT;

	channel = pch_set[idx].ChannelNum;
	freq = rtw_ch2freq(channel);
	info->channel = ieee80211_get_channel(wiphy, freq);
	/* RTW_INFO("%s: channel %d, freq %d\n", __func__, channel, freq); */

	if (!info->channel)
		return -EINVAL;

	if (info->channel->flags == IEEE80211_CHAN_DISABLED)
		return ret;

#ifdef CONFIG_FIND_BEST_CHANNEL
	rtw_cfg80211_set_survey_info_with_find_best_channel(wiphy, netdev, idx, info);
#elif defined(CONFIG_RTW_ACS) && defined(CONFIG_BACKGROUND_NOISE_MONITOR)
	rtw_cfg80211_set_survey_info_with_clm(padapter, idx, info);
#else
	RTW_ERR("%s: unknown acs operation!\n", __func__);
#endif

	return ret;
}
#endif /* defined(CONFIG_RTW_HOSTAPD_ACS) && (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 33)) */

#if (KERNEL_VERSION(4, 17, 0) <= LINUX_VERSION_CODE)
int cfg80211_rtw_external_auth(struct wiphy *wiphy, struct net_device *dev,
	struct cfg80211_external_auth_params *params)
{
	struct rtw_external_auth_params p;

	/* the result of an authentication is for the interface that authenticates, never the vif */
	if (rtw_cfg80211_ndev_is_mon_vif(dev))
		return -EOPNOTSUPP;

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(dev));

	_rtw_memset(&p, 0, sizeof(p));
	p.action = (enum external_auth_action)params->action;
	_rtw_memcpy(p.bssid, params->bssid, ETH_ALEN);
	p.ssid = params->ssid;
	p.key_mgmt_suite = params->key_mgmt_suite;
	p.status = params->status;
#if RTW_EXT_AUTH_HAS_PMKID
	if (params->pmkid) {
		_rtw_memcpy(p.pmkid, params->pmkid, PMKID_LEN);
		p.has_pmkid = _TRUE;
	}
#endif

	rtw_cfg80211_external_auth_status(wiphy, dev, &p);

	return 0;
}
#endif

void rtw_cfg80211_external_auth_status(struct wiphy *wiphy, struct net_device *dev,
	struct rtw_external_auth_params *params)
{
	PADAPTER padapter = (_adapter *)rtw_netdev_priv(dev);
	struct security_priv *psecuritypriv = &padapter->securitypriv;
	struct sta_priv *pstapriv = &padapter->stapriv;
	struct sta_info	*psta = NULL;
	u8 *buf = NULL;
	u32 len = 0;
	u64 cookie = 0;
	u32 session = 0;
	_irqL irqL;

	RTW_INFO(FUNC_NDEV_FMT"\n", FUNC_NDEV_ARG(dev));

	RTW_INFO("SAE: action: %u, status: %u\n", params->action, params->status);
	if (params->status == WLAN_STATUS_SUCCESS) {
		RTW_INFO("bssid: "MAC_FMT"\n", MAC_ARG(params->bssid));
		/* by its length: an SSID that fills the field has no terminator */
		RTW_INFO("SSID: [%.*s]\n", (int)params->ssid.ssid_len, (char *)params->ssid.ssid);
		RTW_INFO("suite: 0x%08x\n", params->key_mgmt_suite);
	}

	/*
	 * The branch is the interface's mode, not the table's contents:
	 * joined as a station, the joined BSS's own entry is in the table
	 * (a re-SAE keeps it, update_bmc_sta()), and a status naming that
	 * address is still the join's, not an exchange with that station.
	 */
	if (MLME_IS_AP(padapter)) {
		struct mlme_ext_priv *pmlmeext = &(padapter->mlmeextpriv);
		u8 tx_ret = _FAIL;

		psta = rtw_get_stainfo_session(pstapriv, params->bssid, &session);
		if (!psta) {
			RTW_INFO("SAE: status %u for "MAC_FMT", no station: dropped\n",
				 params->status, MAC_ARG(params->bssid));
			return;
		}

		/*
		 * The Confirm this exchange holds (rtw_sae_preprocess()) is its
		 * token: taken out, and the entry moved, only for the session the
		 * lookup found (an entry freed and handed out again is another
		 * exchange's, and what the lookup read may be stale by the lock).
		 * A status with none held changes nothing: nl80211 names an
		 * exchange by this address alone, so the held frame is all there
		 * is to answer. A failure takes the held frame out too, with its
		 * TX status back negative: hostapd waits on that verdict, and
		 * nothing else sends the frame; it used to wait until the entry
		 * ended.
		 */
		_enter_critical_bh(&psta->lock, &irqL);
		if (rtw_sta_session_same(READ_ONCE(psta->session), session)) {
			if ((psta->auth_len != 0) && (psta->pauth_frame != NULL)) {
				buf = psta->pauth_frame;
				len = psta->auth_len;
				cookie = psta->auth_cookie;
				psta->pauth_frame = NULL;
				psta->auth_len = 0;
			}
			if (buf && (params->status == WLAN_STATUS_SUCCESS)) {
				psta->state &= ~WIFI_FW_AUTH_NULL;
				psta->state |= WIFI_FW_AUTH_SUCCESS;
				psta->expire_to = padapter->stapriv.assoc_to;

				/*
				 * hostapd ran SAE with it. An entry kept on the
				 * association list still names the algorithm of its
				 * association (OnAuth()), and open system there would
				 * take its association request with the SAE AKM for
				 * PMKSA caching (rtw_ap_parse_sta_security_ie()).
				 */
				psta->authalg = WLAN_AUTH_SAE;
			}
		}
		_exit_critical_bh(&psta->lock, &irqL);

		if (!buf) {
			RTW_INFO("SAE: status %u for "MAC_FMT", no Confirm held for this exchange: nothing changed\n",
				 params->status, MAC_ARG(params->bssid));
			return;
		}

		if ((params->status == WLAN_STATUS_SUCCESS) && params->has_pmkid)
			_rtw_set_pmksa(dev, params->bssid, params->pmkid);

		if (params->status == WLAN_STATUS_SUCCESS) {
			/* send the SAE auth Confirm */
			rtw_ps_deny(padapter, PS_DENY_MGNT_TX);
			if (_SUCCESS == rtw_pwr_wakeup(padapter)) {
				rtw_mi_set_scan_deny(padapter, 1000);
				rtw_mi_scan_abort(padapter, _TRUE);

				RTW_INFO("SAE: Tx auth Confirm\n");
				tx_ret = rtw_mgnt_tx_cmd(padapter, pmlmeext->cur_channel, 1, buf, len, 0, RTW_CMDF_DIRECTLY, NULL);

			}
			rtw_ps_deny_cancel(padapter, PS_DENY_MGNT_TX);
		}

		/* its TX status, held since cfg80211_rtw_mgmt_tx() took it: the verdict */
		rtw_cfg80211_mgmt_tx_verdict(padapter->rtw_wdev, cookie, buf, len, tx_ret == _SUCCESS, GFP_KERNEL);
		rtw_mfree(buf, len);
		buf = NULL;
		len = 0;
	} else {
		/* STA mode */
		struct mlme_ext_info *pmlmeinfo = &padapter->mlmeextpriv.mlmext_info;
		_irqL irqL;
		int for_request;

		/*
		 * The answer to an earlier request, of a join that is over, is
		 * dropped. The look and the two stores are one step against
		 * start_clnt_auth(), which forgets the status of the request
		 * before its own under the same lock: a status found to be for
		 * the join that was running is not stored behind the next
		 * request's clearing. One that arrives late for a new join to
		 * the same BSS still passes the look: nl80211 names the request
		 * a status answers by its BSS alone.
		 */
		_enter_critical_bh(&padapter->security_key_mutex, &irqL);
		for_request = rtw_sae_status_for_request(params->bssid, get_my_bssid(&pmlmeinfo->network));
		if (for_request) {
			_rtw_memcpy(psecuritypriv->extauth_bssid, params->bssid, ETH_ALEN);
			psecuritypriv->extauth_status = params->status;
		}
		_exit_critical_bh(&padapter->security_key_mutex, &irqL);
		if (!for_request) {
			RTW_INFO(FUNC_NDEV_FMT" SAE status %u for "MAC_FMT", not the BSS being joined: dropped\n"
				, FUNC_NDEV_ARG(dev), params->status, MAC_ARG(params->bssid));
			return;
		}
		rtw_cfg80211_sae_assoc_when_done(padapter);
		rtw_cfg80211_sae_fail_when_done(padapter, params->status);
	}
}

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
/*
 * get_channel - report the operating channel to cfg80211.
 *
 * Exposing the channel through get_channel lets nl80211 readers
 * (`iw dev <if> info`) see it; without this op the channel reads blank, most
 * visibly in monitor mode.
 *
 * A monitor interface (the adapter in monitor mode, or a monitor vif added
 * with `iw phy ... interface add`, which shares its parent's adapter) follows
 * the radio, so report what set_channel_bwmode last tuned. A linked
 * interface (associated STA, started AP, joined IBSS) reports its own link
 * channel, not a scan or off-channel tune in progress. Anything else has no
 * channel to report.
 */
static int cfg80211_rtw_get_channel(struct wiphy *wiphy
	, struct wireless_dev *wdev
#if RTW_GET_CHANNEL_HAS_LINK_ID
	, unsigned int link_id
#endif
	, struct cfg80211_chan_def *chandef)
{
	struct net_device *ndev = wdev_to_ndev(wdev);
	_adapter *padapter;
	u8 ch, bw, offset, ht = 0;

	if (!ndev)
		return -ENODATA;

	padapter = (_adapter *)rtw_netdev_priv(ndev);

	if (MLME_IS_MONITOR(padapter) || wdev->iftype == NL80211_IFTYPE_MONITOR) {
		struct dvobj_priv *dvobj = adapter_to_dvobj(padapter);

		/* set_channel_bwmode stores the three under this mutex */
		if (_enter_critical_mutex(&dvobj->setch_mutex, NULL))
			return -ENODATA;
		ch = rtw_get_oper_ch(padapter);
		bw = rtw_get_oper_bw(padapter);
		offset = rtw_get_oper_choffset(padapter);
		_exit_critical_mutex(&dvobj->setch_mutex, NULL);
		/* monitor mode keeps no HT state: report the channel as no-HT */
	} else if (MLME_IS_ASOC(padapter)) {
		struct mlme_ext_priv *pmlmeext = &padapter->mlmeextpriv;

		ch = pmlmeext->cur_channel;
		bw = pmlmeext->cur_bwmode;
		offset = pmlmeext->cur_ch_offset;
#ifdef CONFIG_80211N_HT
		ht = padapter->mlmepriv.htpriv.ht_option;
#endif
	} else
		return -ENODATA;

	/* rtw_get_center_ch() only knows 20/40/80 MHz */
	if (bw != CHANNEL_WIDTH_20 && bw != CHANNEL_WIDTH_40 && bw != CHANNEL_WIDTH_80)
		return -ENODATA;

	if (rtw_chbw_to_cfg80211_chan_def(wiphy, chandef, ch, bw, offset, ht) != _SUCCESS)
		return -ENODATA;

	/* nl80211_send_chandef() WARNs on an invalid chandef */
	if (!cfg80211_chandef_valid(chandef))
		return -ENODATA;

	return 0;
}
#endif /* (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0)) */

/*
 * Kernels where an op takes the wireless_dev instead of the net_device (mainline
 * 7.1, RHEL 9.x) get a wrapper with the kernel's exact prototype around the
 * net_device implementation. A wireless_dev without a net_device (a P2P device)
 * has no keys or stations here.
 */
#if (RTW_ADD_KEY_TAKES_WDEV || RTW_GET_KEY_TAKES_WDEV || RTW_DEL_KEY_TAKES_WDEV \
	|| RTW_SET_DEFAULT_MGMT_KEY_TAKES_WDEV) && !RTW_KEY_OPS_HAVE_LINK_ID
#error "key ops that take a wireless_dev are expected to take a link_id"
#endif

#if RTW_ADD_KEY_TAKES_WDEV
static int cfg80211_rtw_add_key_wdev(struct wiphy *wiphy, struct wireless_dev *wdev,
	int link_id, u8 key_index, bool pairwise, const u8 *mac_addr, struct key_params *params)
{
	if (!wdev->netdev)
		return -EOPNOTSUPP;
	return cfg80211_rtw_add_key(wiphy, wdev->netdev, link_id, key_index, pairwise, mac_addr, params);
}
#define RTW_OP_ADD_KEY cfg80211_rtw_add_key_wdev
#else
#define RTW_OP_ADD_KEY cfg80211_rtw_add_key
#endif

#if RTW_GET_KEY_TAKES_WDEV
static int cfg80211_rtw_get_key_wdev(struct wiphy *wiphy, struct wireless_dev *wdev,
	int link_id, u8 key_index, bool pairwise, const u8 *mac_addr, void *cookie,
	void (*callback)(void *cookie, struct key_params *))
{
	if (!wdev->netdev)
		return -EOPNOTSUPP;
	return cfg80211_rtw_get_key(wiphy, wdev->netdev, link_id, key_index, pairwise, mac_addr, cookie, callback);
}
#define RTW_OP_GET_KEY cfg80211_rtw_get_key_wdev
#else
#define RTW_OP_GET_KEY cfg80211_rtw_get_key
#endif

#if RTW_DEL_KEY_TAKES_WDEV
static int cfg80211_rtw_del_key_wdev(struct wiphy *wiphy, struct wireless_dev *wdev,
	int link_id, u8 key_index, bool pairwise, const u8 *mac_addr)
{
	if (!wdev->netdev)
		return -EOPNOTSUPP;
	return cfg80211_rtw_del_key(wiphy, wdev->netdev, link_id, key_index, pairwise, mac_addr);
}
#define RTW_OP_DEL_KEY cfg80211_rtw_del_key_wdev
#else
#define RTW_OP_DEL_KEY cfg80211_rtw_del_key
#endif

#if RTW_SET_DEFAULT_MGMT_KEY_TAKES_WDEV
static int cfg80211_rtw_set_default_mgmt_key_wdev(struct wiphy *wiphy, struct wireless_dev *wdev,
	int link_id, u8 key_index)
{
	if (!wdev->netdev)
		return -EOPNOTSUPP;
	return cfg80211_rtw_set_default_mgmt_key(wiphy, wdev->netdev, link_id, key_index);
}
#define RTW_OP_SET_DEFAULT_MGMT_KEY cfg80211_rtw_set_default_mgmt_key_wdev
#else
#define RTW_OP_SET_DEFAULT_MGMT_KEY cfg80211_rtw_set_default_mgmt_key
#endif

#if RTW_GET_STATION_TAKES_WDEV
static int cfg80211_rtw_get_station_wdev(struct wiphy *wiphy, struct wireless_dev *wdev,
	const u8 *mac, struct station_info *sinfo)
{
	if (!wdev->netdev)
		return -EOPNOTSUPP;
	return cfg80211_rtw_get_station(wiphy, wdev->netdev, mac, sinfo);
}
#define RTW_OP_GET_STATION cfg80211_rtw_get_station_wdev
#else
#define RTW_OP_GET_STATION cfg80211_rtw_get_station
#endif

#ifdef CONFIG_AP_MODE
#if RTW_ADD_STATION_TAKES_WDEV
static int cfg80211_rtw_add_station_wdev(struct wiphy *wiphy, struct wireless_dev *wdev,
	const u8 *mac, struct station_parameters *params)
{
	if (!wdev->netdev)
		return -EOPNOTSUPP;
	return cfg80211_rtw_add_station(wiphy, wdev->netdev, mac, params);
}
#define RTW_OP_ADD_STATION cfg80211_rtw_add_station_wdev
#else
#define RTW_OP_ADD_STATION cfg80211_rtw_add_station
#endif

#if RTW_DEL_STATION_TAKES_WDEV
static int cfg80211_rtw_del_station_wdev(struct wiphy *wiphy, struct wireless_dev *wdev,
	struct station_del_parameters *params)
{
	if (!wdev->netdev)
		return -EOPNOTSUPP;
	return cfg80211_rtw_del_station(wiphy, wdev->netdev, params);
}
#define RTW_OP_DEL_STATION cfg80211_rtw_del_station_wdev
#else
#define RTW_OP_DEL_STATION cfg80211_rtw_del_station
#endif

#if RTW_CHANGE_STATION_TAKES_WDEV
static int cfg80211_rtw_change_station_wdev(struct wiphy *wiphy, struct wireless_dev *wdev,
	const u8 *mac, struct station_parameters *params)
{
	if (!wdev->netdev)
		return -EOPNOTSUPP;
	return cfg80211_rtw_change_station(wiphy, wdev->netdev, mac, params);
}
#define RTW_OP_CHANGE_STATION cfg80211_rtw_change_station_wdev
#else
#define RTW_OP_CHANGE_STATION cfg80211_rtw_change_station
#endif

#if RTW_DUMP_STATION_TAKES_WDEV
static int cfg80211_rtw_dump_station_wdev(struct wiphy *wiphy, struct wireless_dev *wdev,
	int idx, u8 *mac, struct station_info *sinfo)
{
	if (!wdev->netdev)
		return -EOPNOTSUPP;
	return cfg80211_rtw_dump_station(wiphy, wdev->netdev, idx, mac, sinfo);
}
#define RTW_OP_DUMP_STATION cfg80211_rtw_dump_station_wdev
#else
#define RTW_OP_DUMP_STATION cfg80211_rtw_dump_station
#endif
#endif /* CONFIG_AP_MODE */

static struct cfg80211_ops rtw_cfg80211_ops = {
	.change_virtual_intf = cfg80211_rtw_change_iface,
	.add_key = RTW_OP_ADD_KEY,
	.get_key = RTW_OP_GET_KEY,
	.del_key = RTW_OP_DEL_KEY,
	.set_default_key = cfg80211_rtw_set_default_key,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 30))
	.set_default_mgmt_key = RTW_OP_SET_DEFAULT_MGMT_KEY,
#endif
#if defined(CONFIG_GTK_OL) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 1, 0))
	.set_rekey_data = cfg80211_rtw_set_rekey_data,
#endif /*CONFIG_GTK_OL*/
	.get_station = RTW_OP_GET_STATION,
	.scan = cfg80211_rtw_scan,
	.set_wiphy_params = cfg80211_rtw_set_wiphy_params,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(4, 0, 0))
	.set_bitrate_mask = cfg80211_rtw_set_bitrate_mask,
#endif
	.connect = cfg80211_rtw_connect,
	.disconnect = cfg80211_rtw_disconnect,
	.join_ibss = cfg80211_rtw_join_ibss,
	.leave_ibss = cfg80211_rtw_leave_ibss,
	.set_tx_power = cfg80211_rtw_set_txpower,
	.get_tx_power = cfg80211_rtw_get_txpower,
	.set_power_mgmt = cfg80211_rtw_set_power_mgmt,
	.set_pmksa = cfg80211_rtw_set_pmksa,
	.del_pmksa = cfg80211_rtw_del_pmksa,
	.flush_pmksa = cfg80211_rtw_flush_pmksa,

#ifdef CONFIG_AP_MODE
	.add_virtual_intf = cfg80211_rtw_add_virtual_intf,
	.del_virtual_intf = cfg80211_rtw_del_virtual_intf,

#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 4, 0)) && !defined(COMPAT_KERNEL_RELEASE)
	.add_beacon = cfg80211_rtw_add_beacon,
	.set_beacon = cfg80211_rtw_set_beacon,
	.del_beacon = cfg80211_rtw_del_beacon,
#else
	.start_ap = cfg80211_rtw_start_ap,
	.change_beacon = cfg80211_rtw_change_beacon,
	.stop_ap = cfg80211_rtw_stop_ap,
#endif

#if CONFIG_RTW_MACADDR_ACL && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 9, 0))
	.set_mac_acl = cfg80211_rtw_set_mac_acl,
#endif

	.add_station = RTW_OP_ADD_STATION,
	.del_station = RTW_OP_DEL_STATION,
	.change_station = RTW_OP_CHANGE_STATION,
	.dump_station = RTW_OP_DUMP_STATION,
	.change_bss = cfg80211_rtw_change_bss,
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 29))
	.set_txq_params = cfg80211_rtw_set_txq_params,
#endif
#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 6, 0))
	.set_channel = cfg80211_rtw_set_channel,
#endif
	/* .auth = cfg80211_rtw_auth, */
	/* .assoc = cfg80211_rtw_assoc,	 */
#endif /* CONFIG_AP_MODE */

#if defined(CONFIG_RTW_MESH) && (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 38))
	.get_mesh_config = cfg80211_rtw_get_mesh_config,
	.update_mesh_config = cfg80211_rtw_update_mesh_config,
	.join_mesh = cfg80211_rtw_join_mesh,
	.leave_mesh = cfg80211_rtw_leave_mesh,
	.add_mpath = cfg80211_rtw_add_mpath,
	.del_mpath = cfg80211_rtw_del_mpath,
	.change_mpath = cfg80211_rtw_change_mpath,
	.get_mpath = cfg80211_rtw_get_mpath,
	.dump_mpath = cfg80211_rtw_dump_mpath,
	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 19, 0))
	.get_mpp = cfg80211_rtw_get_mpp,
	.dump_mpp = cfg80211_rtw_dump_mpp,
	#endif
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 6, 0))
	.set_monitor_channel = cfg80211_rtw_set_monitor_channel,
#endif
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 8, 0))
	.get_channel = cfg80211_rtw_get_channel,
#endif

#ifdef CONFIG_P2P
	.remain_on_channel = cfg80211_rtw_remain_on_channel,
	.cancel_remain_on_channel = cfg80211_rtw_cancel_remain_on_channel,
	#if defined(RTW_DEDICATED_P2P_DEVICE)
	.start_p2p_device = cfg80211_rtw_start_p2p_device,
	.stop_p2p_device = cfg80211_rtw_stop_p2p_device,
	#endif
#endif /* CONFIG_P2P */

#ifdef CONFIG_RTW_80211R
	.update_ft_ies = cfg80211_rtw_update_ft_ies,
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 37)) || defined(COMPAT_KERNEL_RELEASE)
	.mgmt_tx = cfg80211_rtw_mgmt_tx,
#if RTW_HAS_UPDATE_MGMT_FRAME_REGISTRATIONS
		.update_mgmt_frame_registrations = cfg80211_rtw_update_mgmt_frame_register,
#else
		.mgmt_frame_register = cfg80211_rtw_mgmt_frame_register,
#endif
#elif (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 34) && LINUX_VERSION_CODE <= KERNEL_VERSION(2, 6, 35))
	.action = cfg80211_rtw_mgmt_tx,
#endif

#if defined(CONFIG_TDLS) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 2, 0))
	.tdls_mgmt = cfg80211_rtw_tdls_mgmt,
	.tdls_oper = cfg80211_rtw_tdls_oper,
#endif /* CONFIG_TDLS */

#if defined(CONFIG_PNO_SUPPORT) && (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 0, 0))
	.sched_scan_start = cfg80211_rtw_sched_scan_start,
	.sched_scan_stop = cfg80211_rtw_sched_scan_stop,
	.suspend = cfg80211_rtw_suspend,
	.resume = cfg80211_rtw_resume,
#endif /* CONFIG_PNO_SUPPORT */
#ifdef CONFIG_RFKILL_POLL
	.rfkill_poll = cfg80211_rtw_rfkill_poll,
#endif
#if defined(CONFIG_RTW_HOSTAPD_ACS) && (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 33))
	.dump_survey = rtw_hostapd_acs_dump_survey,
#endif
#if (KERNEL_VERSION(4, 17, 0) <= LINUX_VERSION_CODE)
	.external_auth = cfg80211_rtw_external_auth,
#endif
};

struct wiphy *rtw_wiphy_alloc(_adapter *padapter, struct device *dev)
{
	struct wiphy *wiphy;
	struct rtw_wiphy_data *wiphy_data;

	/* wiphy */
	wiphy = wiphy_new(&rtw_cfg80211_ops, sizeof(struct rtw_wiphy_data));
	if (!wiphy) {
		RTW_INFO("Couldn't allocate wiphy device\n");
		goto exit;
	}
	set_wiphy_dev(wiphy, dev);

	/* wiphy_data */
	wiphy_data = rtw_wiphy_priv(wiphy);
	wiphy_data->dvobj = adapter_to_dvobj(padapter);
#ifndef RTW_SINGLE_WIPHY
	wiphy_data->adapter = padapter;
#endif

	rtw_cfg80211_preinit_wiphy(padapter, wiphy);

	RTW_INFO(FUNC_WIPHY_FMT"\n", FUNC_WIPHY_ARG(wiphy));

exit:
	return wiphy;
}

void rtw_wiphy_free(struct wiphy *wiphy)
{
	if (!wiphy)
		return;

	RTW_INFO(FUNC_WIPHY_FMT"\n", FUNC_WIPHY_ARG(wiphy));

	if (wiphy->bands[NL80211_BAND_2GHZ]) {
		rtw_spt_band_free(wiphy->bands[NL80211_BAND_2GHZ]);
		wiphy->bands[NL80211_BAND_2GHZ] = NULL;
	}
	if (wiphy->bands[NL80211_BAND_5GHZ]) {
		rtw_spt_band_free(wiphy->bands[NL80211_BAND_5GHZ]);
		wiphy->bands[NL80211_BAND_5GHZ] = NULL;
	}

	wiphy_free(wiphy);
}

/*
 * Let go of the wiphy in @slot and free it. The work that writes the
 * channel flags reads the wiphy through this slot under RTNL
 * (rtw_regd_flags_work(), wifi_regd.c), so the slot is emptied under RTNL
 * first: a wiphy that wiphy_register() refused late (its rfkill_register()
 * failed, and it unregistered the wiphy itself) is freed without
 * rtw_wiphy_unregister(), which is what stops the work otherwise. A caller
 * inside a cfg80211 op already holds RTNL (rtw_rtnl_lock_needed()).
 */
static void rtw_cfg80211_wiphy_put(struct dvobj_priv *dvobj, struct wiphy **slot)
{
	struct wiphy *wiphy = *slot;
	u8 rtnl_lock_needed = rtw_rtnl_lock_needed(dvobj);

	if (rtnl_lock_needed)
		rtnl_lock();
	*slot = NULL;
	if (rtnl_lock_needed)
		rtnl_unlock();

	rtw_wiphy_free(wiphy);
}

int rtw_wiphy_register(struct wiphy *wiphy)
{
	RTW_INFO(FUNC_WIPHY_FMT"\n", FUNC_WIPHY_ARG(wiphy));

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 14, 0)) || defined(RTW_VENDOR_EXT_SUPPORT)
	rtw_cfgvendor_attach(wiphy);
#endif

	rtw_regd_init(wiphy);

	return wiphy_register(wiphy);
}

void rtw_wiphy_unregister(struct wiphy *wiphy)
{
	RTW_INFO(FUNC_WIPHY_FMT"\n", FUNC_WIPHY_ARG(wiphy));

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 14, 0)) || defined(RTW_VENDOR_EXT_SUPPORT)
	rtw_cfgvendor_detach(wiphy);
#endif

	#if defined(RTW_DEDICATED_P2P_DEVICE)
	rtw_pd_iface_free(wiphy);
	#endif

	/* before the wiphy goes: the work that writes its channel flags stops, and no caller of this holds RTNL */
	rtw_regd_flags_stop(dvobj_to_rfctl(wiphy_to_dvobj(wiphy)));

	return wiphy_unregister(wiphy);
}

int rtw_wdev_alloc(_adapter *padapter, struct wiphy *wiphy)
{
	int ret = 0;
	struct net_device *pnetdev = padapter->pnetdev;
	struct wireless_dev *wdev;
	struct rtw_wdev_priv *pwdev_priv;

	RTW_INFO("%s(padapter=%p)\n", __func__, padapter);

	/*  wdev */
	wdev = (struct wireless_dev *)rtw_zmalloc(sizeof(struct wireless_dev));
	if (!wdev) {
		RTW_INFO("Couldn't allocate wireless device\n");
		ret = -ENOMEM;
		goto exit;
	}
	wdev->wiphy = wiphy;
	wdev->netdev = pnetdev;
	wdev->iftype = NL80211_IFTYPE_STATION;
	padapter->rtw_wdev = wdev;
	pnetdev->ieee80211_ptr = wdev;

	/* init pwdev_priv */
	pwdev_priv = adapter_wdev_data(padapter);
	pwdev_priv->rtw_wdev = wdev;
	RCU_INIT_POINTER(pwdev_priv->pmon_ndev, NULL);
	pwdev_priv->mon_vif_closed = false;
	pwdev_priv->ifname_mon[0] = '\0';
	pwdev_priv->padapter = padapter;
	pwdev_priv->scan_request = NULL;
	pwdev_priv->scan_req_gen = 0;
	_rtw_spinlock_init(&pwdev_priv->scan_req_lock);
	pwdev_priv->deferred_scan_req = NULL;
	INIT_DELAYED_WORK(&pwdev_priv->scan_done_work, rtw_cfg80211_deferred_scan_done);
	pwdev_priv->connect_req = NULL;
	_rtw_spinlock_init(&pwdev_priv->connect_req_lock);

	pwdev_priv->p2p_enabled = _FALSE;
	pwdev_priv->probe_resp_ie_update_time = rtw_get_current_time();
	pwdev_priv->provdisc_req_issued = _FALSE;
	rtw_wdev_invit_info_init(&pwdev_priv->invit_info);
	rtw_wdev_nego_info_init(&pwdev_priv->nego_info);
	rtw_p2p_sent_clear(&pwdev_priv->nego_req);
	rtw_p2p_sent_clear(&pwdev_priv->nego_resp);
	rtw_p2p_sent_clear(&pwdev_priv->invit_req);
	rtw_p2p_sent_clear(&pwdev_priv->pd_req);

	pwdev_priv->bandroid_scan = _FALSE;

	if (padapter->registrypriv.power_mgnt != PS_MODE_ACTIVE)
		pwdev_priv->power_mgmt = _TRUE;
	else
		pwdev_priv->power_mgmt = _FALSE;

	_rtw_mutex_init(&pwdev_priv->roch_mutex);

#ifdef CONFIG_CONCURRENT_MODE
	ATOMIC_SET(&pwdev_priv->switch_ch_to, 1);
#endif

#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	rtw_cfg80211_ch_switch_notify_init(pwdev_priv);
#endif

#ifdef CONFIG_RTW_CFGVEDNOR_RSSIMONITOR
        pwdev_priv->rssi_monitor_enable = 0;
        pwdev_priv->rssi_monitor_max = 0;
        pwdev_priv->rssi_monitor_min = 0;
#endif


exit:
	return ret;
}

void rtw_wdev_free(struct wireless_dev *wdev)
{
	if (!wdev)
		return;

	RTW_INFO("%s(wdev=%p)\n", __func__, wdev);

	if (wdev_to_ndev(wdev)) {
		_adapter *adapter = (_adapter *)rtw_netdev_priv(wdev_to_ndev(wdev));
		struct rtw_wdev_priv *wdev_priv = adapter_wdev_data(adapter);
		_irqL irqL;

		_rtw_spinlock_free(&wdev_priv->scan_req_lock);

		_enter_critical_bh(&wdev_priv->connect_req_lock, &irqL);
		rtw_wdev_free_connect_req(wdev_priv);
		_exit_critical_bh(&wdev_priv->connect_req_lock, &irqL);
		_rtw_spinlock_free(&wdev_priv->connect_req_lock);

		_rtw_mutex_free(&wdev_priv->roch_mutex);
	}

	rtw_mfree((u8 *)wdev, sizeof(struct wireless_dev));
}

void rtw_wdev_unregister(struct wireless_dev *wdev)
{
	struct net_device *ndev;
	struct net_device *mon_ndev;
	_adapter *adapter;
	struct rtw_wdev_priv *pwdev_priv;
	struct dvobj_priv *dvobj;
	bool rtnl_held;

	if (!wdev)
		return;

	RTW_INFO("%s(wdev=%p)\n", __func__, wdev);

	ndev = wdev_to_ndev(wdev);
	if (!ndev)
		return;

	adapter = (_adapter *)rtw_netdev_priv(ndev);
	pwdev_priv = adapter_wdev_data(adapter);
	dvobj = adapter_to_dvobj(adapter);

	cancel_delayed_work_sync(&pwdev_priv->scan_done_work);
	rtw_cfg80211_indicate_scan_done(adapter, _TRUE);

	#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 11, 0)) || defined(COMPAT_KERNEL_RELEASE)
	#if RTW_WDEV_HAS_LINKS
	if (wdev->links[0].client.current_bss) {
	#else
	if (wdev->current_bss) {
	#endif
		RTW_INFO(FUNC_ADPT_FMT" clear current_bss by cfg80211_disconnected\n", FUNC_ADPT_ARG(adapter));
		rtw_cfg80211_indicate_disconnect(adapter, 0, 1);
	}
	#endif

	/*
	 * The monitor vif goes with the interface it was added to. Its delete
	 * through nl80211 reads pmon_ndev, clears it and unregisters the
	 * netdev under RTNL. This does the same under RTNL, or both could
	 * unregister the one netdev, the second after it was freed. A USB
	 * disconnect comes here without RTNL and takes it; the delete of an
	 * interface comes here inside its cfg80211 request, as the thread on
	 * record as the holder. Only as that thread is rtnl_holder_has_wiphy
	 * this thread's own: any request sets it while it runs.
	 *
	 * The wiphy outlives this call by a moment and still takes requests,
	 * one of which can add a vif. An add runs under RTNL from its start to
	 * its end. So the pointer is not looked at before the lock, and under
	 * the lock the interface is first closed to new vifs: an add that came
	 * before has its vif found here and taken down, one that comes after
	 * is refused (rtw_cfg80211_add_monitor_if()). Either way no vif is
	 * left registered with an adapter that is freed next. Every caller
	 * holds RTNL as the thread on record or not at all (it unregistered
	 * the interface's own netdev the same way a moment ago).
	 */
	rtnl_held = !rtw_rtnl_lock_needed(dvobj);
	if (!rtnl_held)
		rtnl_lock();
	pwdev_priv->mon_vif_closed = true;
	mon_ndev = rtnl_dereference(pwdev_priv->pmon_ndev);
	if (mon_ndev) {
		RTW_INFO("%s, unregister monitor interface\n", __func__);
		/* cleared first: rtw_mon_vif_rx() reads it under RCU, unregistering waits for it */
		RCU_INIT_POINTER(pwdev_priv->pmon_ndev, NULL);
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(5, 12, 0))
		if (rtnl_held && dvobj->rtnl_holder_has_wiphy)
			cfg80211_unregister_netdevice(mon_ndev);
		else
#endif
			unregister_netdevice(mon_ndev);
		/* its destructor frees the ndev and wdev once RTNL is released */
		pwdev_priv->ifname_mon[0] = '\0';
		rtw_cfg80211_mon_fcsfail(adapter, RTW_MON_FCSFAIL_VIF, false, true, false, 0);
	}
	if (!rtnl_held)
		rtnl_unlock();
}

int rtw_cfg80211_ndev_res_alloc(_adapter *adapter)
{
	int ret = _FAIL;

#if !defined(RTW_SINGLE_WIPHY)
	struct wiphy *wiphy;
	struct device *dev = dvobj_to_dev(adapter_to_dvobj(adapter));

	wiphy = rtw_wiphy_alloc(adapter, dev);
	if (wiphy == NULL)
		goto exit;

	adapter->wiphy = wiphy;
#endif

	if (rtw_wdev_alloc(adapter, adapter_to_wiphy(adapter)) == 0)
		ret = _SUCCESS;

#if !defined(RTW_SINGLE_WIPHY)
	if (ret != _SUCCESS)
		rtw_cfg80211_wiphy_put(adapter_to_dvobj(adapter), &adapter->wiphy);

exit:
#endif
	return ret;
}

void rtw_cfg80211_ndev_res_free(_adapter *adapter)
{
	rtw_wdev_free(adapter->rtw_wdev);
	adapter->rtw_wdev = NULL;
#if !defined(RTW_SINGLE_WIPHY)
	rtw_cfg80211_wiphy_put(adapter_to_dvobj(adapter), &adapter->wiphy);
#endif
}

int rtw_cfg80211_ndev_res_register(_adapter *adapter)
{
#if !defined(RTW_SINGLE_WIPHY)
	if (rtw_wiphy_register(adapter_to_wiphy(adapter)) < 0) {
		RTW_INFO("%s rtw_wiphy_register fail for if%d\n", __func__, (adapter->iface_id + 1));
		return _FAIL;
	}

#ifdef CONFIG_RFKILL_POLL
	rtw_cfg80211_init_rfkill(adapter_to_wiphy(adapter));
#endif
#endif

	return _SUCCESS;
}

void rtw_cfg80211_ndev_res_unregister(_adapter *adapter)
{
	rtw_wdev_unregister(adapter->rtw_wdev);
}

int rtw_cfg80211_dev_res_alloc(struct dvobj_priv *dvobj)
{
	int ret = _FAIL;

#if defined(RTW_SINGLE_WIPHY)
	struct wiphy *wiphy;
	struct device *dev = dvobj_to_dev(dvobj);

	wiphy = rtw_wiphy_alloc(dvobj_get_primary_adapter(dvobj), dev);
	if (wiphy == NULL)
		return ret;

	dvobj->wiphy = wiphy;
#endif

	ret = _SUCCESS;
	return ret;
}

void rtw_cfg80211_dev_res_free(struct dvobj_priv *dvobj)
{
#if defined(RTW_SINGLE_WIPHY)
	rtw_cfg80211_wiphy_put(dvobj, &dvobj->wiphy);
#endif
}

int rtw_cfg80211_dev_res_register(struct dvobj_priv *dvobj)
{
	int ret = _FAIL;

#if defined(RTW_SINGLE_WIPHY)
	if (rtw_wiphy_register(dvobj_to_wiphy(dvobj)) != 0)
		return ret;

#ifdef CONFIG_RFKILL_POLL
	rtw_cfg80211_init_rfkill(dvobj_to_wiphy(dvobj));
#endif
#endif

	ret = _SUCCESS;

	return ret;
}

void rtw_cfg80211_dev_res_unregister(struct dvobj_priv *dvobj)
{
#if defined(RTW_SINGLE_WIPHY)
#ifdef CONFIG_RFKILL_POLL
	rtw_cfg80211_deinit_rfkill(dvobj_to_wiphy(dvobj));
#endif
	rtw_wiphy_unregister(dvobj_to_wiphy(dvobj));
#endif
}

#endif /* CONFIG_IOCTL_CFG80211 */
