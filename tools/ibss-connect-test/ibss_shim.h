/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The smallest stand-in for what rtw_cfg80211_ibss_indicate_connect() of
 * os_dep/linux/ioctl_cfg80211.c reads around it. The BSS and scan entry
 * types are the driver's own (include/wlan_bssdef.h, compiled whole).
 */
#ifndef IBSS_SHIM_H
#define IBSS_SHIM_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int sint;
typedef unsigned int uint;
#define _TRUE	1
#define _FALSE	0
#define ETH_ALEN	6
struct list_head {
	struct list_head *next, *prev;
};
typedef struct list_head _list;
typedef u32 systime;
#define PLATFORM_LINUX
#include "wlan_bssdef.h"

/* include/rtw_mlme.h, the fields read */
struct mlme_priv {
	sint fw_state;
	struct wlan_network cur_network;
	struct wlan_network *cur_network_scanned;
};

/* include/linux/version.h: a kernel that tells the IBSS channel (3.15 on) */
#define KERNEL_VERSION(a, b, c)	(((a) << 16) + ((b) << 8) + (c))
#define LINUX_VERSION_CODE	KERNEL_VERSION(6, 1, 0)

/* include/net/cfg80211.h, the fields read */
enum nl80211_iftype { NL80211_IFTYPE_ADHOC = 1, NL80211_IFTYPE_STATION = 2 };
struct ieee80211_channel { int center_freq; };
struct wiphy { int unused; };
struct wireless_dev {
	struct wiphy *wiphy;
	enum nl80211_iftype iftype;
};
struct net_device { int unused; };
#define GFP_ATOMIC	0

/* include/drv_types.h, the fields read */
struct mlme_ext_info { WLAN_BSSID_EX network; };
struct mlme_ext_priv { struct mlme_ext_info mlmext_info; };
typedef struct _ADAPTER {
	struct mlme_priv mlmepriv;
	struct mlme_ext_priv mlmeextpriv;
	struct wireless_dev *rtw_wdev;
	struct net_device *pnetdev;
} _adapter;

#define READ_ONCE(x)	(*(const volatile __typeof__(x) *)&(x))
#define _rtw_memcpy(d, s, n)	memcpy((d), (s), (n))
#define _rtw_memcmp(a, b, n)	(memcmp((a), (b), (n)) == 0 ? _TRUE : _FALSE)

extern unsigned int t_warnings;
#define rtw_warn_on(c)	do { if (c) t_warnings++; } while (0)

/* the driver's log lines are formatted, so every byte they name is read */
static inline void t_print(const char *fmt, ...)
{
	char buf[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
}
#define RTW_INFO(...)	t_print(__VA_ARGS__)
#define RTW_PRINT(...)	t_print(__VA_ARGS__)
#define FUNC_ADPT_FMT	"%s"
#define FUNC_ADPT_ARG(a)	__func__

/* what cfg80211 is asked and told: each call is counted, and the test sets what they answer */
struct t_calls {
	unsigned int check_bss, inform, joined;
	struct wlan_network *informed;
	u8 joined_bssid[ETH_ALEN];
};
extern struct t_calls t_calls;
extern int t_bss_known;
extern struct ieee80211_channel t_chan;

static inline int rtw_cfg80211_check_bss(_adapter *a)
{
	t_calls.check_bss++;
	return t_bss_known;
}

static inline int rtw_cfg80211_inform_bss(_adapter *a, struct wlan_network *n)
{
	t_calls.inform++;
	t_calls.informed = n;
	return 1;
}

static inline int rtw_ch2freq(u32 ch)
{
	return ch == 14 ? 2484 : ch < 14 ? 2407 + 5 * (int)ch : 5000 + 5 * (int)ch;
}

static inline struct ieee80211_channel *ieee80211_get_channel(struct wiphy *w, int freq)
{
	t_chan.center_freq = freq;
	return &t_chan;
}

static inline void cfg80211_ibss_joined(struct net_device *dev, const u8 *bssid, struct ieee80211_channel *chan,
					int gfp)
{
	t_calls.joined++;
	memcpy(t_calls.joined_bssid, bssid, ETH_ALEN);
}

#endif
