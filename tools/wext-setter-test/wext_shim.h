/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the WEXT setters and the scan event builder of
 * os_dep/linux/ioctl_linux.c need from the kernel and the driver, for the
 * host build of setters_extract.h. Every constant whose value matters is
 * cut out of the header that defines it (setters_defs.h, see the Makefile);
 * what is here is the kernel's side, and the parts of the driver's structs
 * the handlers touch.
 */
#ifndef __WEXT_SHIM_H__
#define __WEXT_SHIM_H__

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include "getters_shim.h"
#include "getters_extract.h"
#include "setters_defs.h"
#include "rtw_sec_epoch.h"

#define FIELD_OFFSET(s, field)	offsetof(s, field)
#define BUILD_BUG_ON(cond)	_Static_assert(!(cond), #cond)

/*
 * The driver's log lines are formatted, so every byte they name is read:
 * a log line that reads outside its buffer is caught like any other read.
 */
static inline void t_info(const char *fmt, ...)
{
	char line[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
}
#undef RTW_INFO
#define RTW_INFO(...)	t_info(__VA_ARGS__)

static inline void t_info_dump(const char *prefix, const u8 *buf, size_t len)
{
	volatile u8 sink = 0;
	size_t i;

	(void)prefix;
	for (i = 0; i < len; i++)
		sink ^= buf[i];
	(void)sink;
}
#define RTW_INFO_DUMP(prefix, buf, len)	t_info_dump((prefix), (const u8 *)(buf), (len))

#define FUNC_ADPT_FMT		"%s"
#define FUNC_ADPT_ARG(a)	__func__

/* the allocations are exactly as large as asked for: a read behind one is caught */
static inline void *rtw_zmalloc(size_t n)
{
	return calloc(1, n);
}
static inline void *rtw_malloc(size_t n)
{
	return malloc(n);
}
static inline void rtw_mfree(void *p, size_t n)
{
	(void)n;
	free(p);
}

/* linux/wireless.h (uapi) */
#define IW_ENCODE_INDEX		0x00FF
#define IW_ENCODE_DISABLED	0x8000
#define IW_ENCODE_RESTRICTED	0x4000
#define IW_ENCODE_OPEN		0x2000
#define IWEVGENIE		0x8C05

struct iw_point {
	void *pointer;
	u16 length;
	u16 flags;
};
union iwreq_data {
	struct iw_point encoding;
	struct iw_point data;
};
struct iw_request_info {
	u16 cmd;
	u16 flags;
};
struct iw_event {
	u16 len;
	u16 cmd;
	union {
		struct iw_point data;
	} u;
};

/* include/rtw_mlme.h */
struct mlme_priv {
	u32 fw_state;
};
#define set_fwstate(m, s)	((m)->fw_state |= (s))
#define _clr_fwstate_(m, s)	((m)->fw_state &= ~(u32)(s))
#define check_fwstate(m, s)	(((m)->fw_state & (s)) ? _TRUE : _FALSE)

/* include/rtw_security.h: the members the handlers write */
struct security_priv {
	u32 dot11AuthAlgrthm;
	u32 dot11PrivacyAlgrthm;
	u32 dot11PrivacyKeyIndex;
	u32 dot11DefKeylen[6];
	u32 dot118021XGrpPrivacy;
	u8 mfp_opt;
	u8 wps_ie[MAX_WPS_IE_LEN];
	int wps_ie_len;
	u32 assoc_req_user_ie_len;
	u32 ndisauthtype;
	u32 ndisencryptstatus;
	u8 supplicant_ie[2 + 255];
};

struct pwrctrl_priv {
	rt_rf_power_state rf_pwrstate;
};

/* include/wlan_bssdef.h: the members the scan event builder reads, the elements last */
typedef struct _WLAN_BSSID_EX {
	u8 Reserved[2];
	u32 IELength;
	u8 IEs[MAX_IE_SZ];
} WLAN_BSSID_EX;
struct wlan_network {
	WLAN_BSSID_EX network;
};

typedef int _irqL;
typedef int _lock;

typedef struct _adapter {
	struct security_priv securitypriv;
	struct mlme_priv mlmepriv;
	struct rtw_sec_epoch sec_epoch;
	_lock security_key_mutex;
	struct pwrctrl_priv pwrctl;
	/* what the stand-ins below saw */
	unsigned int state_resets;
	unsigned int rcr_am_off;
	unsigned int add_wep_calls;
} _adapter;

struct net_device {
	_adapter priv;
};
#define rtw_netdev_priv(dev)		(&(dev)->priv)
#define adapter_to_pwrctl(a)		(&(a)->pwrctl)

#define _enter_critical_bh(l, i)	do { (void)(l); (void)(i); } while (0)
#define _exit_critical_bh(l, i)		do { (void)(l); (void)(i); } while (0)

/* the clear of the security state (mlme_linux.c): counted, and the members the tests look at zeroed */
static inline void rtw_sec_state_reset(_adapter *a)
{
	a->state_resets++;
	a->securitypriv.dot11AuthAlgrthm = 0;
	a->securitypriv.dot11PrivacyAlgrthm = 0;
	a->securitypriv.dot118021XGrpPrivacy = 0;
	a->securitypriv.ndisauthtype = 0;
	a->securitypriv.ndisencryptstatus = 0;
	a->securitypriv.mfp_opt = 0;
	a->securitypriv.wps_ie_len = 0;
}

#define HW_VAR_OFF_RCR_AM	1
static inline void rtw_hal_set_hwreg(_adapter *a, int var, u8 *val)
{
	(void)val;
	if (var == HW_VAR_OFF_RCR_AM)
		a->rcr_am_off++;
}

static inline u8 rtw_set_802_11_add_wep(_adapter *a, NDIS_802_11_WEP *wep)
{
	(void)wep;
	a->add_wep_calls++;
	return _TRUE;
}

/* net/iw_handler.h: the scan event builder's output, recorded */
#define T_MAX_POINTS	16
struct t_point {
	const u8 *at;
	u16 len;
};
extern struct t_point t_points[T_MAX_POINTS];
extern unsigned int t_npoints;
static inline char *iwe_stream_add_point(struct iw_request_info *info, char *start, char *stop,
					 struct iw_event *iwe, const void *extra)
{
	(void)info;
	(void)stop;
	if (t_npoints < T_MAX_POINTS) {
		t_points[t_npoints].at = extra;
		t_points[t_npoints].len = iwe->u.data.length;
	}
	t_npoints++;
	return start;
}

#endif /* __WEXT_SHIM_H__ */
