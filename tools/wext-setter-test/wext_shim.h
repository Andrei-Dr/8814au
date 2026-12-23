/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the WEXT setters, the scan event builder and the legacy hostapd
 * set-key of os_dep/linux/ioctl_linux.c need from the kernel and the driver, for the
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

#undef RTW_WARN
#define RTW_WARN(...)	t_info(__VA_ARGS__)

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

#define MLME_IS_MESH(a)		check_fwstate(&(a)->mlmepriv, WIFI_MESH_STATE)

/* include/rtw_mlme_ext.h */
struct mlme_ext_priv {
	unsigned char bstart_bss;
};

/* include/rtw_security.h: the members the handlers write */
union Keytype {
	u8 skey[16];
	u32 lkey[4];
};
union pn48 {
	u64 val;
};
struct security_priv {
	u32 dot11AuthAlgrthm;
	u32 dot11PrivacyAlgrthm;
	u32 dot11PrivacyKeyIndex;
	union Keytype dot11DefKey[6];
	u32 dot11DefKeylen[6];
	u8 key_mask;
	u32 dot118021XGrpPrivacy;
	u32 dot118021XGrpKeyid;
	union Keytype dot118021XGrpKey[6];
	union Keytype dot118021XGrptxmickey[6];
	union Keytype dot118021XGrprxmickey[6];
	u8 grp_key_in_place;
	u8 binstallGrpkey;
	/* an AP: the ciphers of the WPA and RSN elements of its beacon */
	unsigned int wpa_group_cipher;
	unsigned int wpa2_group_cipher;
	unsigned int wpa_pairwise_cipher;
	unsigned int wpa2_pairwise_cipher;
	u8 busetkipkey;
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

/*
 * include/rtw_xmit.h: the station's key lock, the one a group-addressed frame
 * draws its number under (core/rtw_xmit.c, rtw_tx_key_group_pn_set()). The
 * model keeps what the extracted code can get wrong: the lock is taken and
 * released in pairs and never twice, and every take is counted, so the tests
 * see that the number was written under it.
 */
struct sta_xmit_priv {
	_lock tx_key_lock;
};
static unsigned int t_tx_key_lock_takes;
#define spin_lock_irqsave(l, f) \
	do { \
		if (*(l)) { \
			fprintf(stderr, "tx_key_lock taken while held\n"); \
			abort(); \
		} \
		*(l) = 1; \
		(f) = 0; \
		t_tx_key_lock_takes++; \
	} while (0)
#define spin_unlock_irqrestore(l, f) \
	do { \
		if (!*(l)) { \
			fprintf(stderr, "tx_key_lock released while free\n"); \
			abort(); \
		} \
		(void)(f); \
		*(l) = 0; \
	} while (0)

/* include/sta_info.h: the members the legacy set-key handler writes for a station */
struct sta_info {
	struct {
		u8 mac_addr[ETH_ALEN];
	} cmn;
	union Keytype dot118021x_UncstKey;
	union Keytype dot11tkiptxmickey;
	union Keytype dot11tkiprxmickey;
	u32 dot118021XPrivacy;
	union pn48 dot11txpn;
	union pn48 dot11rxpn;
	struct sta_xmit_priv sta_xmitpriv;
	u8 ieee8021x_blocked;
	u8 bpairwise_key_installed;
	u32 state;
};
struct sta_priv {
	int unused;
};

/* the CAM commands for a deleted key (rtw_shared_key_cam_remove_cmd()), in order */
#define T_MAX_CAM	16
struct t_cam_remove {
	sint keyid;
	u8 algorithm;	/* the group key's cipher, _NO_PRIVACY_ for none */
	bool wep;	/* a WEP default key goes */
};

/* the set-key commands rtw_set_key() made, in order */
struct t_set_key {
	sint keyid;
	u8 set_tx;
	u8 algorithm;	/* the cipher of the key the key ID holds (rtw_shared_key_cam_cipher()) */
};

typedef struct _adapter {
	struct security_priv securitypriv;
	struct mlme_priv mlmepriv;
	struct mlme_ext_priv mlmeextpriv;
	struct sta_priv stapriv;
	struct sta_info *bcmc_sta;	/* the broadcast station's entry, NULL for none */
	struct rtw_sec_epoch sec_epoch;
	_lock security_key_mutex;
	struct pwrctrl_priv pwrctl;
	/* what the stand-ins below saw */
	unsigned int state_resets;
	unsigned int rcr_am_off;
	unsigned int add_wep_calls;
	unsigned int set_key_calls;
	/* rtw_wep_tx_key_refresh(): how often, and the TX key ID and cipher in force at the last call */
	unsigned int tx_key_refreshes;
	u32 tx_key_refresh_idx;
	u32 tx_key_refresh_alg;
	unsigned int keys_set;
	struct t_set_key key_set[T_MAX_CAM];
	unsigned int rx_key_removes;
	unsigned int cam_removes;
	struct t_cam_remove cam[T_MAX_CAM];
	/* the next CAM command is not made (no memory for it) */
	bool cam_cmd_fails;
} _adapter;

struct net_device {
	_adapter priv;
};
#define rtw_netdev_priv(dev)		(&(dev)->priv)
#define adapter_to_pwrctl(a)		(&(a)->pwrctl)

#define _enter_critical_bh(l, i)	do { (void)(l); (void)(i); } while (0)
#define _exit_critical_bh(l, i)		do { (void)(l); (void)(i); } while (0)

/* the AP's broadcast CAM entry follows the TX key ID (core/rtw_mlme.c): the call is recorded with the state it saw */
static inline void rtw_wep_tx_key_refresh(_adapter *a)
{
	a->tx_key_refreshes++;
	a->tx_key_refresh_idx = a->securitypriv.dot11PrivacyKeyIndex;
	a->tx_key_refresh_alg = a->securitypriv.dot11PrivacyAlgrthm;
}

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

/* the clear of RCR_AM a WPA connect queues (rtw_rcr_am_off_cmd(), rtw_cmd.c): counted as the register write was */
static inline u8 rtw_rcr_am_off_cmd(_adapter *a)
{
	a->rcr_am_off++;
	return _SUCCESS;
}

static inline u8 rtw_set_802_11_add_wep(_adapter *a, NDIS_802_11_WEP *wep)
{
	(void)wep;
	a->add_wep_calls++;
	return _TRUE;
}

/*
 * The legacy hostapd set-key handler (rtw_set_encryption()): a default key
 * (broadcast address) only. A station named by address is never found, so
 * the pairwise steps below are not reached; they are here to compile.
 */
static inline struct sta_info *rtw_get_stainfo_session(struct sta_priv *p, const u8 *addr, u32 *session)
{
	(void)p;
	(void)addr;
	*session = 0;
	return NULL;
}
static inline struct sta_info *rtw_get_bcmc_stainfo(_adapter *a)
{
	return a->bcmc_sta;
}
static inline void rtw_ap_group_port_open(_adapter *a, struct sta_info *sta)
{
	(void)a;
	sta->ieee8021x_blocked = _FALSE;
}
/*
 * core/rtw_mlme.c: the command for the key key ID keyid holds, in its own
 * cipher (rtw_shared_key_cam_cipher(), the driver's, setters_extract.h); a
 * key ID that holds none gets no command, and the call fails. A WEP key is
 * marked in the mask of keys to restore when its command is made.
 */
u8 rtw_shared_key_cam_cipher(const struct security_priv *sec, u32 idx);
static inline sint rtw_set_key(_adapter *a, struct security_priv *sec, sint keyid, u8 set_tx, bool enqueue)
{
	u8 alg;

	(void)enqueue;
	a->set_key_calls++;
	if (keyid < 0 || keyid > 3)
		return _FAIL;
	alg = rtw_shared_key_cam_cipher(sec, (u32)keyid);
	if (alg == _NO_PRIVACY_)
		return _FAIL;
	if (is_wep_enc(alg))
		sec->key_mask |= BIT(keyid);
	if (a->keys_set < T_MAX_CAM)
		a->key_set[a->keys_set] = (struct t_set_key){ keyid, set_tx, alg };
	a->keys_set++;
	return _SUCCESS;
}
/* core/rtw_security.c: a key ID given a key other than the one it has is marked as holding one, "none" as empty */
static inline bool rtw_group_key_reinstall(struct security_priv *sec, u32 idx, u8 cipher, const u8 *key, u32 key_len)
{
	(void)key;
	(void)key_len;
	if (idx >= 4)
		return false;
	if (cipher == _NO_PRIVACY_)
		sec->grp_key_in_place &= (u8)~BIT(idx);
	else
		sec->grp_key_in_place |= (u8)BIT(idx);
	return false;
}
static inline bool rtw_pairwise_key_reinstall(struct sta_info *psta, u8 cipher, const u8 *key, u32 key_len)
{
	(void)psta;
	(void)cipher;
	(void)key;
	(void)key_len;
	return false;
}
static inline struct sta_info *rtw_tx_key_handover_begin(_adapter *a, struct sta_info *sta, u32 session, bool has_key)
{
	(void)a;
	(void)session;
	(void)has_key;
	return sta;
}
static inline void rtw_tx_key_handover_end(_adapter *a, struct sta_info *sta)
{
	(void)a;
	(void)sta;
}
static inline u64 rtw_tx_key_first_pn(u64 seq, u64 old_pn)
{
	(void)old_pn;
	return seq;
}
static inline int rtw_tx_key_ap_blocked(int has_key, int uses_8021x)
{
	return !has_key && uses_8021x;
}
static inline bool rtw_rx_key_install_sta(_adapter *a, struct sta_info *sta, u32 session, bool keyed, u64 rsc)
{
	(void)a;
	(void)sta;
	(void)session;
	(void)keyed;
	(void)rsc;
	return true;
}
static inline u8 rtw_ap_set_pairwise_key_session(_adapter *a, struct sta_info *sta, u32 session)
{
	(void)a;
	(void)sta;
	(void)session;
	return _SUCCESS;
}
/* rtw_sta_key_removed() (rtw_sta_mgt.c): the association stands here, so the key is out when its command was made */
static inline bool rtw_sta_key_removed(struct sta_priv *p, struct sta_info *sta, u32 session, bool made)
{
	(void)p;
	(void)sta;
	(void)session;
	return made;
}

#define smp_wmb()	__atomic_thread_fence(__ATOMIC_RELEASE)	/* rtw_shared_key_remove() orders the flag before the bytes */

/*
 * A group key and its TKIP RX MIC key (core/rtw_recv.c): the bytes are
 * copied in and the key ID is marked in place; the RX walk hold and the key
 * ID's RX key state are left out.
 */
static inline void rtw_rx_group_key_install(_adapter *a, u8 idx, u8 cipher, u64 rsc, const u8 *key, u32 key_len,
					    const u8 *mic, bool rx_state)
{
	(void)cipher;
	(void)rsc;
	(void)rx_state;
	if (idx >= 4)
		return;
	memcpy(a->securitypriv.dot118021XGrpKey[idx].skey, key, key_len > 16 ? 16 : key_len);
	if (mic)
		memcpy(a->securitypriv.dot118021XGrprxmickey[idx].skey, mic, 8);
	a->securitypriv.grp_key_in_place |= 1u << idx;
}

/*
 * The removal of a deleted group or WEP default key: from the table with the
 * RX walk held (core/rtw_recv.c; the table part is the driver's own
 * rtw_shared_key_remove(), cut out of core/rtw_security.c), and the command
 * that takes it out of the CAM (core/rtw_mlme.c), recorded.
 */
void rtw_shared_key_remove(struct security_priv *sec, u32 idx);
static inline void rtw_rx_shared_key_remove(_adapter *a, u32 idx)
{
	a->rx_key_removes++;
	rtw_shared_key_remove(&a->securitypriv, idx);
}
static inline sint rtw_shared_key_cam_remove_cmd(_adapter *a, sint keyid, u8 grp_algorithm, bool wep)
{
	if (a->cam_cmd_fails)
		return _FAIL;
	if (a->cam_removes < T_MAX_CAM) {
		a->cam[a->cam_removes].keyid = keyid;
		a->cam[a->cam_removes].algorithm = grp_algorithm;
		a->cam[a->cam_removes].wep = wep;
	}
	a->cam_removes++;
	return _SUCCESS;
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
