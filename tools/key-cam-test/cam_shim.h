/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the removal of a deleted key needs from the kernel and the driver, for
 * the host build of cam_extract.h: rtw_shared_key_delete() and its command
 * (core/rtw_mlme.c), the table side (core/rtw_security.c, rtw_security.h),
 * setkey_remove() (core/rtw_mlme_ext.c) and the CAM cache's allocation and
 * search (core/rtw_wlan_util.c). Every constant whose value matters, and the
 * structs of the CAM cache and of the set-key command, are cut out of the
 * header that defines them (cam_defs.h, see the Makefile); what is here is
 * the kernel's side, and the parts of the driver's structs the code touches.
 */
#ifndef __CAM_SHIM_H__
#define __CAM_SHIM_H__

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int sint;

#define _TRUE		1	/* include/osdep_service.h */
#define _FALSE		0
#define _FAIL		0
#define _SUCCESS	1
#define BIT(x)		(1UL << (x))	/* the kernel's (linux/bits.h), ahead of include/osdep_service.h's */
#define ETH_ALEN	6

#define CONFIG_IEEE80211W	/* the Makefile builds the driver with it */

/* a spinlock: never taken twice, always let go (the checks below count both) */
typedef int _lock;
typedef int _irqL;
typedef int _mutex;
extern unsigned int t_lock_errors;
static inline void _enter_critical_bh(_lock *l, _irqL *irq)
{
	(void)irq;
	if (*l)
		t_lock_errors++;
	*l = 1;
}
static inline void _exit_critical_bh(_lock *l, _irqL *irq)
{
	(void)irq;
	if (!*l)
		t_lock_errors++;
	*l = 0;
}

#define _rtw_memset(d, c, n)	memset((d), (c), (n))
#define _rtw_memcpy(d, s, n)	memcpy((d), (s), (n))
#define _rtw_memcmp(a, b, n)	(memcmp((a), (b), (n)) == 0 ? _TRUE : _FALSE)
#define smp_wmb()	__atomic_thread_fence(__ATOMIC_RELEASE)	/* rtw_shared_key_remove() orders the flag before the bytes */

extern unsigned int t_warnings;
#define rtw_warn_on(c)	do { if (c) t_warnings++; } while (0)

/*
 * include/rtw_debug.h: the level of the driver's lines, at the default
 * build's (the Makefile's CONFIG_RTW_LOG_LEVEL = 1, _DRV_ALWAYS_);
 * linux/ratelimit.h: a burst per interval, on a clock the test moves. A
 * window ends when the clock is past its start plus the interval.
 */
enum { _DRV_NONE_ = 0, _DRV_ALWAYS_ = 1 };
static unsigned int rtw_drv_log_level = _DRV_ALWAYS_;
#define HZ	100
static unsigned long t_jiffies = 1;
struct ratelimit_state {
	unsigned long begin, interval;
	int burst, printed;
};
#define DEFINE_RATELIMIT_STATE(name, i, b)	struct ratelimit_state name = { 0, (i), (b), 0 }
static inline int __ratelimit(struct ratelimit_state *rs)
{
	if (!rs->begin)
		rs->begin = t_jiffies;
	if (t_jiffies > rs->begin + rs->interval) {
		rs->begin = t_jiffies;
		rs->printed = 0;
	}
	if (rs->printed >= rs->burst)
		return 0;
	rs->printed++;
	return 1;
}

/* lines that say a key found no room in the CAM */
static unsigned int t_no_room;

/* the driver's log lines are formatted, so every byte they name is read */
static inline void t_print(const char *fmt, ...)
{
	char line[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (strstr(line, "no room"))
		t_no_room++;
}
#define RTW_PRINT(...)	t_print(__VA_ARGS__)
#define RTW_INFO(...)	t_print(__VA_ARGS__)
#define FUNC_ADPT_FMT		"%s"
#define FUNC_ADPT_ARG(a)	__func__

#include "cam_defs.h"

/* include/rtw_mlme.h: an enum, which the cut of the constants (cam_defs.h) does not take; its order */
enum dot11AuthAlgrthmNum {
	dot11AuthAlgrthm_Open = 0,
	dot11AuthAlgrthm_Shared,
	dot11AuthAlgrthm_8021X,
	dot11AuthAlgrthm_Auto,
};

/* include/rtw_rx_pn.h: the RX key state of a group key ID, as far as the set-key request reads it */
struct rtw_rx_key {
	u8 gen;
	u8 pending;
};
static inline u8 rtw_rx_key_cmd_gen(const struct rtw_rx_key *key)
{
	return key->pending ? key->gen : 0;
}

/* include/rtw_security.h: the members the removal reads and writes */
union Keytype {
	u8 skey[16];
	u32 lkey[4];
};
struct security_priv {
	u32 dot11AuthAlgrthm;
	u32 dot11PrivacyAlgrthm;
	u32 dot11PrivacyKeyIndex;
	union Keytype dot11DefKey[4];
	u32 dot11DefKeylen[4];
	u8 key_mask;
	u32 dot118021XGrpPrivacy;
	u32 dot118021XGrpKeyid;
	union Keytype dot118021XGrpKey[6];
	union Keytype dot118021XGrptxmickey[6];
	union Keytype dot118021XGrprxmickey[6];
	union Keytype dot11wBIPKey[6];
	u32 dot11wBIPKeyid;
	u8 binstallBIPkey;
	u8 grp_key_in_place;
	u8 binstallGrpkey;
	u8 group_key_in_hw;
	/* CONFIG_CONCURRENT_MODE: the entry an AP's group-addressed frames are sent with (setkey_hdl()) */
	u8 dot11Def_camid[4];
	u8 dot118021x_bmc_cam_id;
	struct rtw_rx_key grp_rx_key[4];
};

/* include/rtw_mlme.h: the BSSID is the current network's address */
struct wlan_bssid_ex {
	u8 MacAddress[ETH_ALEN];
};
struct wlan_network {
	struct wlan_bssid_ex network;
};
struct mlme_priv {
	struct wlan_network cur_network;
};
static inline u8 *get_bssid(struct mlme_priv *pmlmepriv)
{
	return pmlmepriv->cur_network.network.MacAddress;
}

/* include/rtw_mlme_ext.h */
struct mlme_ext_info {
	u32 state;
	u8 key_index;
};
struct mlme_ext_priv {
	struct mlme_ext_info mlmext_info;
	u8 ap_stopping;
};

/* include/sta_info.h */
struct sta_info {
	struct {
		u8 mac_addr[ETH_ALEN];
		u8 mac_id;
	} cmn;
};

#ifdef CONFIG_CONCURRENT_MODE
/* include/drv_conf.h: two interfaces; include/drv_types.h: the macids, as far as their allocation reads them */
#define CONFIG_IFACE_NUMBER	2
#define T_MACID_NUM		32	/* MACID_NUM_SW_LIMIT */
struct macid_bmp {
	u32 m0;
};
struct macid_ctl_t {
	_lock lock;
	u8 num;
	struct macid_bmp used;
	struct macid_bmp bmc;
	struct macid_bmp if_g[CONFIG_IFACE_NUMBER];
	struct macid_bmp ch_g[2];
	u8 iface_bmc[CONFIG_IFACE_NUMBER];
	struct sta_info *sta[T_MACID_NUM];
};
/* include/sta_info.h: not read here */
struct sta_priv {
	u8 unused;
};
#endif

/* include/drv_types.h: the CAM cache */
struct dvobj_priv {
	struct cam_ctl_t cam_ctl;
#ifdef CONFIG_CONCURRENT_MODE
	struct macid_ctl_t macid_ctl;
#endif
	struct sec_cam_ent cam_cache[SEC_CAM_ENT_NUM_SW_LIMIT];
};

/* include/rtw_cmd.h: a command, and the queue the command thread takes it from */
#define _SetKey_CMD_	20
#define _SetStaKey_CMD_	21
typedef struct { void *next, *prev; } _list;
struct cmd_obj {
	u16 cmdcode;
	u8 *parmbuf;
	u32 cmdsz;
	u8 *rsp;
	u32 rspsz;
	_list list;
};
#define T_MAX_CMD	16
struct cmd_priv {
	struct cmd_obj *queued[T_MAX_CMD];
	unsigned int n;
};
static inline void _rtw_init_listhead(_list *l)
{
	l->next = l->prev = l;
}

typedef struct _adapter {
	struct security_priv securitypriv;
	struct mlme_priv mlmepriv;
	struct mlme_ext_priv mlmeextpriv;
	struct cmd_priv cmdpriv;
	u8 iface_id;
#ifdef CONFIG_CONCURRENT_MODE
	struct sta_priv stapriv;
#endif
	struct dvobj_priv *dvobj;
	u8 mac_addr[ETH_ALEN];
	/* what the stand-ins below saw */
	struct sta_info bcmc_sta;
	unsigned int group_leaves;
	unsigned int cam_clears;		/* entries cleared so far */
	unsigned int group_leave_clears;	/* cam_clears when the group key last left the MAC */
	unsigned int rx_key_removes;
	unsigned int rx_switch_ends;
	unsigned int setkey_direct;
	/* the next allocation fails */
	bool alloc_fails;
} _adapter;

#define adapter_to_dvobj(adapter)	((adapter)->dvobj)
#define adapter_mac_addr(adapter)	((adapter)->mac_addr)

/* the allocations are exactly as large as asked for: a read behind one is caught */
extern _adapter *t_adapter;
static inline void *rtw_zmalloc(size_t n)
{
	if (t_adapter && t_adapter->alloc_fails)
		return NULL;
	return calloc(1, n);
}
static inline void rtw_mfree(void *p, size_t n)
{
	(void)n;
	free(p);
}

/* queued, not run: the command thread runs it later (t_cmd_run(), main.c) */
static inline sint rtw_enqueue_cmd(struct cmd_priv *pcmdpriv, struct cmd_obj *obj)
{
	if (pcmdpriv->n >= T_MAX_CMD) {
		t_warnings++;
		return _FAIL;
	}
	pcmdpriv->queued[pcmdpriv->n++] = obj;
	return _SUCCESS;
}

/* core/rtw_wlan_util.c: the entry leaves the hardware and the cache */
static inline void clear_cam_entry(_adapter *adapter, u8 id)
{
	memset(&adapter_to_dvobj(adapter)->cam_cache[id], 0, sizeof(struct sec_cam_ent));
	adapter->cam_clears++;
}

static inline struct sta_info *rtw_get_bcmc_stainfo(_adapter *adapter)
{
	return &adapter->bcmc_sta;
}
static inline void rtw_tx_key_group_leave_hw(struct sta_info *sta)
{
	(void)sta;
	t_adapter->group_leaves++;
	t_adapter->group_leave_clears = t_adapter->cam_clears;
}

/* core/rtw_recv.c: a group key's RX replacement that no command will carry ends here */
static inline void rtw_rx_key_switch_end(_adapter *adapter, struct sta_info *psta, struct rtw_rx_key *key, u8 gen)
{
	(void)psta;
	(void)key;
	(void)gen;
	adapter->rx_switch_ends++;
}

#ifdef CONFIG_CONCURRENT_MODE
/* core/rtw_mlme_ext.c: the handler itself (key_cam_mi_test) */
u8 setkey_hdl(_adapter *padapter, u8 *pbuf);
#else
/* core/rtw_mlme_ext.c: the set-key handler run in place of a queued command (not modeled) */
static inline u8 setkey_hdl(_adapter *adapter, u8 *pbuf)
{
	(void)pbuf;
	adapter->setkey_direct++;
	return H2C_SUCCESS;
}
#endif

/* core/rtw_recv.c: the table side, with the RX walk held (not modeled) */
void rtw_shared_key_remove(struct security_priv *sec, u32 idx);
static inline void rtw_rx_shared_key_remove(_adapter *adapter, u32 idx)
{
	adapter->rx_key_removes++;
	rtw_shared_key_remove(&adapter->securitypriv, idx);
}

#endif
