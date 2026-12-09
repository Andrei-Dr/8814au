/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the power saving's readiness checks need from the driver, for the
 * host test: the types and fields they read, and stand-ins for the calls
 * they make, each answering from the test's own state. The functions
 * themselves are the module's, cut out of core/rtw_pwrctrl.c (extract.h)
 * and os_dep/linux/ioctl_cfg80211.c (extract_mon.h).
 */
#ifndef PS_MONITOR_SHIM_H
#define PS_MONITOR_SHIM_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef unsigned long systime;

#define _TRUE 1
#define _FALSE 0

/* checked against include/rtw_mlme.h by the Makefile */
#define WIFI_ASOC_STATE 0x00000001
#define WIFI_AP_STATE 0x00000010
#define WIFI_ADHOC_STATE 0x00000020
#define WIFI_ADHOC_MASTER_STATE 0x00000040
#define WIFI_UNDER_LINKING 0x00000080
#define WIFI_UNDER_WPS 0x00000100
#define WIFI_MESH_STATE 0x00000200
#define WIFI_SITE_MONITOR 0x00000800
#define WIFI_MONITOR_STATE 0x80000000

/* any distinct values do for these */
#define NR_XMITBUFF 128
#define NR_XMIT_EXTBUFF 32
#define dot11AuthAlgrthm_8021X 2
#define MP_DRIVER 0

#define IFACE_NUMS 2

struct mlme_priv { u32 fw_state; };
struct wifidirect_info { int unused; };
struct xmit_priv { int free_xmitbuf_cnt, free_xmit_extbuf_cnt; };
struct security_priv { u32 dot11AuthAlgrthm; u8 binstallGrpkey; };

struct pwrctrl_priv {
	u8 bpower_saving;
	u8 bInSuspend;
	systime ips_deny_time, lps_deny_time;
};

struct dvobj_priv;

typedef struct adapter {
	struct dvobj_priv *dvobj;
	struct mlme_priv mlmepriv;
	struct wifidirect_info wdinfo;
	struct xmit_priv xmitpriv;
	struct security_priv securitypriv;
	struct { u8 mp_mode; } registrypriv;
	u8 netif_up;
	/* the test's state behind the stand-ins */
	bool up, mon_vif_running, scan_deny, roch, pwr_mgmt;
} _adapter;

/* the monitor vif's netdev: its private data is the adapter it was added to */
struct net_device {
	_adapter *priv;
};

static inline void *rtw_netdev_priv(struct net_device *ndev) { return ndev->priv; }

struct dvobj_priv {
	u8 iface_nums;
	_adapter *padapters[IFACE_NUMS];
	struct pwrctrl_priv pwrctl_priv;
};

#define adapter_to_dvobj(a) ((a)->dvobj)
#define adapter_to_pwrctl(a) (&(a)->dvobj->pwrctl_priv)

static inline int check_fwstate(struct mlme_priv *m, u32 state) { return (m->fw_state & state) ? _TRUE : _FALSE; }

/* as include/rtw_mlme.h has them */
#define CHK_MLME_STATE(adapter, state) check_fwstate(&((adapter)->mlmepriv), (state))
#define MLME_IS_AP(adapter) CHK_MLME_STATE(adapter, WIFI_AP_STATE)
#define MLME_IS_MESH(adapter) CHK_MLME_STATE(adapter, WIFI_MESH_STATE)
#define MLME_IS_MONITOR(adapter) CHK_MLME_STATE(adapter, WIFI_MONITOR_STATE)

static inline systime rtw_get_current_time(void) { return 1000; }
static inline int rtw_time_after(systime a, systime b) { return (long)(b - a) < 0; }
static inline bool rtw_is_adapter_up(_adapter *a) { return a->up; }
static inline bool rtw_is_scan_deny(_adapter *a) { return a->scan_deny; }
static inline bool rtw_cfg80211_get_is_roch(_adapter *a) { return a->roch; }
static inline bool rtw_cfg80211_is_ro_ch_once(_adapter *a) { (void)a; return false; }
static inline u32 rtw_cfg80211_get_last_ro_ch_passing_ms(_adapter *a) { (void)a; return 0; }
static inline bool rtw_cfg80211_pwr_mgmt(_adapter *a) { return a->pwr_mgmt; }
static inline bool rtw_cfg80211_mon_vif_running(_adapter *a) { return a->mon_vif_running; }

#define RTW_PRINT(...) do { } while (0)
#define RTW_INFO(...) do { } while (0)

/*
 * The radio, for the monitor vif's open and close (extract_mon.h): powered
 * down by IPS, or dozing in LPS, and what the vif's calls find of it. The
 * test's main.c holds the state and defines the calls.
 */
struct radio {
	bool ips;		/* powered down: rtw_hal_deinit() ran, no command reaches the chip */
	bool lps;		/* dozing between beacons */
	int wakeups;		/* rtw_pwr_wakeup() calls */
	int cmds, cmds_refused;	/* commands asked of the chip, and the ones rtw_cmd_filter() refused */
};
extern struct radio radio;

/*
 * rtw_pwr_wakeup(): LeaveAllPowerSaveMode() leaves LPS, ips_leave() powers
 * the radio up (core/rtw_pwrctrl.c _rtw_pwr_wakeup()).
 */
int rtw_pwr_wakeup(_adapter *a);
/* the vif's only device work: a command, refused while the radio is down (core/rtw_cmd.c rtw_cmd_filter()) */
void rtw_cfg80211_mon_crc_err_sync(_adapter *a);
static inline void rtw_mon_vif_say(struct net_device *ndev, _adapter *a, bool monitor) { (void)ndev; (void)a; (void)monitor; }
static inline void rtw_netif_start_queue(struct net_device *ndev) { (void)ndev; }
static inline void rtw_mon_pend_purge(_adapter *a, struct net_device *ndev) { (void)a; (void)ndev; }

#endif
