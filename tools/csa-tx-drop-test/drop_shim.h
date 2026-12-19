/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the drop at the tail of a channel switch needs of the driver to
 * compile on the host (drop_test.c): the types and calls it names, as far as
 * they matter to what the switch does with the frames the chip holds. The
 * functions themselves -- rtw_csa_tx_drop_other(), rtw_csa_tx_drop_run(),
 * rtw_dfs_ch_switch_fallback_ch() and rtw_dfs_ch_switch_hdl() -- are cut out
 * of core/rtw_cmd.c whole (see the Makefile), not copied, and the choice of
 * a channel out of core/rtw_mlme_ext.c.
 *
 * Configuration as the default build has it: CONFIG_DFS, CONFIG_IPS,
 * CONFIG_AP_MODE and CONFIG_IOCTL_CFG80211 (the Makefile sets it), no
 * CONFIG_DFS_MASTER (no channel waits, no radar detection of our own).
 *
 * The power save cycle is modeled on what _ips_enter() and _ips_leave()
 * (core/rtw_pwrctrl.c) actually key on: _ips_enter() powers the chip down
 * only when change_rfpwrstate says rf_off -- the instruction the caller sets
 * -- and it does that whatever the current state is; _ips_leave() comes up
 * only from rf_off and not while a transition is in flight, and it is the
 * leave's rtw_reset_drv_sw() that enables TX again before the re-init that
 * can fail (os_dep/linux/os_intfs.c). The events the model books
 * (urb_cancel, ips_enter, ips_leave) are what the test orders.
 */
#ifndef DROP_SHIM_H
#define DROP_SHIM_H

#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "rtw_chplan_rules.h"

#define CONFIG_DFS 1
#define CONFIG_IPS 1
#define CONFIG_AP_MODE 1
#define CONFIG_IOCTL_CFG80211 1

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef short s16;
typedef int s32;
typedef unsigned long _irqL;
typedef unsigned long systime;

#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define _FAIL 0
#define BIT0 0x01
#define BIT1 0x02
#define BIT2 0x04
#define BIT3 0x08
#define BIT4 0x10
#define BIT5 0x20
#define BIT6 0x40
#define BIT7 0x80
#define BIT(x) (1 << (x))

#define MAX_CHANNEL_NUM 16
#define CHANNEL_WIDTH_20 0
#define CHANNEL_WIDTH_MAX 5
#define HAL_PRIME_CHNL_OFFSET_DONT_CARE 0
#define HAL_PRIME_CHNL_OFFSET_LOWER 1
#define HAL_PRIME_CHNL_OFFSET_UPPER 2
#define SUPPORTED_24G_NETTYPE_MSK 0x0f
#define WIRELESS_11BG_24N 0x0b
#define WIRELESS_11_5AC 0x40
#define IsSupported24G(NetType) ((NetType) & SUPPORTED_24G_NETTYPE_MSK ? _TRUE : _FALSE)

#define REQ_CH_NONE (-1)
#define REQ_BW_ORI (-2)
#define REQ_OFFSET_NONE 0
#define RTW_CMDF_DIRECTLY 0
#define MLME_OPCH_SWITCH 1

/* the fwstate bits the drop's predicate reads, plus one for "this interface
 * is a station" that the real MLME_IS_STA takes from the network type */
#define WIFI_ASOC_STATE 0x0001
#define WIFI_UNDER_LINKING 0x0002
#define WIFI_UNDER_WPS 0x0004
#define WIFI_SITE_MONITOR 0x0008
#define WIFI_MONITOR_STATE 0x0010
#define WIFI_ADHOC_STATE 0x0020
#define WIFI_ADHOC_MASTER_STATE 0x0040
#define WIFI_AP_STATE 0x0080
#define WIFI_MESH_STATE 0x0100
#define WIFI_OP_CH_SWITCHING 0x0200
#define SHIM_STA 0x8000

typedef enum { SCAN_PASSIVE = 0, SCAN_ACTIVE } RT_SCAN_TYPE;
typedef struct { u8 ChannelNum; RT_SCAN_TYPE ScanType; } RT_CHANNEL_INFO;

struct mlmepriv { u32 state; };

struct rf_ctl_t {
	RT_CHANNEL_INFO channel_set[MAX_CHANNEL_NUM];
	RT_CHANNEL_INFO choose_chset[MAX_CHANNEL_NUM];
	int chset_lock;
	int choose_chset_mutex;
	u8 non_ocp[MAX_CHANNEL_NUM];	/* by index of channel_set: in its non-occupancy time */
	u8 csa_ch;
};

struct registry_priv { u8 wireless_mode; };

enum rt_rf_power_state { rf_off, rf_on };

struct pwrctrl_priv {
	int lock;
	bool bips_processing;
	enum rt_rf_power_state rf_pwrstate;
	enum rt_rf_power_state change_rfpwrstate;
};

struct _adapter;

struct dvobj_priv {
	struct rf_ctl_t rfctl;	/* first: rfctl_to_dvobj() */
	struct registry_priv regsty;
	int iface_nums;
	struct _adapter *padapters[8];
	struct pwrctrl_priv pwr;
	u8 oper_ch;	/* the channel the chip is on */
};

typedef struct _adapter _adapter;
struct _adapter {
	int iface_id;
	struct mlmepriv mlmepriv;
	struct dvobj_priv *dvobj;
	bool mon_vif_running;	/* the cfg80211 monitor vif of this interface, up */
};

#define REGSTY_BW_2G(regsty) CHANNEL_WIDTH_20
#define REGSTY_BW_5G(regsty) CHANNEL_WIDTH_20

#define dvobj_to_rfctl(d) (&(d)->rfctl)
#define rfctl_to_dvobj(r) ((struct dvobj_priv *)(r))
#define dvobj_to_regsty(d) (&(d)->regsty)
#define adapter_to_dvobj(a) ((a)->dvobj)
#define adapter_to_rfctl(a) dvobj_to_rfctl((a)->dvobj)
#define adapter_to_pwrctl(a) (&(a)->dvobj->pwr)
#define dvobj_get_primary_adapter(d) ((d)->padapters[0])
#define GET_PRIMARY_ADAPTER(a) ((a)->dvobj->padapters[0])
#define CHK_MLME_STATE(adapter, state) check_fwstate(&((adapter)->mlmepriv), (state))
#define MLME_IS_STA(a) ((a)->mlmepriv.state & SHIM_STA)
#define MLME_IS_ASOC(a) ((a)->mlmepriv.state & WIFI_ASOC_STATE)

static inline bool check_fwstate(struct mlmepriv *p, u32 state)
{
	return (p->state & state) != 0;
}

#define set_fwstate(p, s) ((p)->state |= (u32)(s))
#define _clr_fwstate_(p, s) ((p)->state &= ~(u32)(s))

/* ---- the trace: what happened, in order; and the log lines ---- */

static char evs[128][48];
static int nev;
static char logs[64][256];
static int nlog;
static int failures, checks;

static void ev(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(evs[nev], sizeof(evs[0]), fmt, ap);
	va_end(ap);
	nev++;
}

static void logline(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(logs[nlog], sizeof(logs[0]), fmt, ap);
	va_end(ap);
	nlog++;
}

#define RTW_INFO(...) logline(__VA_ARGS__)
#define RTW_WARN(...) logline(__VA_ARGS__)
#define RTW_ERR(...) logline(__VA_ARGS__)

static int ev_count(const char *what)
{
	int i, n = 0;

	for (i = 0; i < nev; i++)
		if (strcmp(evs[i], what) == 0)
			n++;
	return n;
}

static int ev_at(const char *what)
{
	int i;

	for (i = 0; i < nev; i++)
		if (strcmp(evs[i], what) == 0)
			return i;
	return -1;
}

static int ev_at_last(const char *what)
{
	int i, r = -1;

	for (i = 0; i < nev; i++)
		if (strcmp(evs[i], what) == 0)
			r = i;
	return r;
}

static int log_count(const char *needle)
{
	int i, n = 0;

	for (i = 0; i < nlog; i++)
		if (strstr(logs[i], needle))
			n++;
	return n;
}

#define CHECK(cond, ...) do { \
	checks++; \
	if (!(cond)) { \
		failures++; \
		printf("FAIL "); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

/* ---- the module parameter the switch reads, once, at its decision ---- */

int rtw_csa_tx_drop = 1;
static int param_reads;

#define READ_ONCE(v) (param_reads++, (v))
#define WRITE_ONCE(v, x) ((v) = (x))

/* ---- the channel plan: the real choice of a channel is extracted ---- */

static struct dvobj_priv *test_dvobj;

#define _enter_critical_bh(l, i) ((void)(l), (void)(i))
#define _exit_critical_bh(l, i) ((void)(l), (void)(i))
#define _enter_critical_mutex_lock(m, x) ((void)(m))
#define _exit_critical_mutex(m, x) ((void)(m))
#define rtw_warn_on(x) ((void)(x))

static inline bool hal_is_bw_support(void *adapter, u8 bw)
{
	(void)adapter;
	return bw == CHANNEL_WIDTH_20;
}

static inline bool rtw_get_offset_by_chbw(u8 ch, u8 bw, u8 *offset)
{
	(void)ch;
	(void)bw;
	*offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
	return true;
}

static inline u8 rtw_get_center_ch(u8 ch, u8 bw, u8 offset)
{
	(void)bw;
	(void)offset;
	return ch;
}

static u8 op_ch_buf;
static inline bool rtw_get_op_chs_by_cch_bw(u8 cch, u8 bw, u8 **op_chs, u8 *op_ch_num)
{
	if (bw != CHANNEL_WIDTH_20)
		return false;
	op_ch_buf = cch;
	*op_chs = &op_ch_buf;
	*op_ch_num = 1;
	return true;
}

static inline bool rtw_is_dfs_ch(u8 ch)
{
	return ch >= 52 && ch <= 144;
}

static inline bool rtw_is_dfs_chbw(u8 ch, u8 bw, u8 offset)
{
	(void)bw;
	(void)offset;
	return rtw_is_dfs_ch(ch);
}

static inline bool rtw_is_long_cac_ch(u8 ch, u8 bw, u8 offset, u8 domain)
{
	(void)ch;
	(void)bw;
	(void)offset;
	(void)domain;
	return false;
}

#define rtw_odm_get_dfs_domain(d) 0

static inline bool rtw_is_same_band(u8 a, u8 b)
{
	return (a <= 14) == (b <= 14);
}

int rtw_chset_search_ch(RT_CHANNEL_INFO *ch_set, const u32 ch);
unsigned int rtw_chset_ch_rule(struct dvobj_priv *dvobj, u8 ch, bool in_set, bool passive);
bool rtw_rfctl_chset_can_beacon(struct rf_ctl_t *rfctl, u8 ch, u8 bw, u8 offset);

static inline u8 rtw_chset_is_chbw_valid(RT_CHANNEL_INFO *chset, u8 ch, u8 bw, u8 offset)
{
	(void)bw;
	(void)offset;
	return rtw_chset_search_ch(chset, ch) >= 0;
}

static inline bool rtw_chset_is_chbw_non_ocp(RT_CHANNEL_INFO *chset, u8 ch, u8 bw, u8 offset)
{
	int i = rtw_chset_search_ch(test_dvobj->rfctl.channel_set, ch);

	(void)chset;
	(void)bw;
	(void)offset;
	return i >= 0 && test_dvobj->rfctl.non_ocp[i];
}

static inline bool rtw_chset_is_ch_non_ocp(RT_CHANNEL_INFO *chset, u8 ch)
{
	return rtw_chset_is_chbw_non_ocp(chset, ch, CHANNEL_WIDTH_20, HAL_PRIME_CHNL_OFFSET_DONT_CARE);
}

static inline bool rtw_rfctl_chset_has_ch(struct rf_ctl_t *rfctl, u8 ch)
{
	return rtw_chset_search_ch(rfctl->channel_set, ch) >= 0;
}

static inline u8 rtw_rfctl_chset_snapshot(struct rf_ctl_t *rfctl, RT_CHANNEL_INFO *out)
{
	u8 n = 0;

	memcpy(out, rfctl->channel_set, sizeof(rfctl->channel_set));
	while (n < MAX_CHANNEL_NUM && out[n].ChannelNum)
		n++;
	return n;
}

/* ---- the calls of the switch: who was told, and when ---- */

static inline u8 rtw_mi_get_ld_sta_ifbmp(_adapter *adapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	u8 ifbmp = 0;
	int i;

	for (i = 0; i < dvobj->iface_nums; i++) {
		_adapter *iface = dvobj->padapters[i];

		if (iface && MLME_IS_STA(iface) && MLME_IS_ASOC(iface))
			ifbmp |= BIT(iface->iface_id);
	}
	return ifbmp;
}

static inline u8 rtw_mi_get_ap_mesh_ifbmp(_adapter *adapter)
{
	struct dvobj_priv *dvobj = adapter_to_dvobj(adapter);
	u8 ifbmp = 0;
	int i;

	for (i = 0; i < dvobj->iface_nums; i++) {
		_adapter *iface = dvobj->padapters[i];

		if (iface && CHK_MLME_STATE(iface, WIFI_AP_STATE | WIFI_MESH_STATE) && MLME_IS_ASOC(iface))
			ifbmp |= BIT(iface->iface_id);
	}
	return ifbmp;
}

static void rtw_hal_macid_sleep_all_used(_adapter *a) { (void)a; ev("sleep_all"); }
static void rtw_hal_macid_wakeup_all_used(_adapter *a) { (void)a; ev("wake_all"); }
static void rtw_mi_os_xmit_schedule(_adapter *a) { (void)a; }
static u8 rtw_get_oper_ch(_adapter *a) { return a->dvobj->oper_ch; }
static void rtw_change_bss_chbw_cmd(_adapter *a, u8 d, u8 m, u8 s, s16 ch, s16 bw, s16 off)
{
	(void)a; (void)d; (void)m; (void)s; (void)bw; (void)off;
	ev("ap_sel%d", (int)ch);
}
static void rtw_disassoc_cmd(_adapter *a, u32 r, u8 d) { (void)r; (void)d; ev("dis%d", a->iface_id); }
static void rtw_indicate_disconnect(_adapter *a, u16 t, bool e) { (void)t; (void)e; ev("ind%d", a->iface_id); }
static void rtw_free_assoc_resources(_adapter *a, bool d) { (void)d; ev("free%d", a->iface_id); }
static void rtw_free_network_queue(_adapter *a, bool d) { (void)d; (void)a; }
static bool rtw_cfg80211_mon_vif_running(_adapter *a) { return a->mon_vif_running; }

static void set_channel_bwmode(_adapter *a, u8 ch, u8 off, u8 bw)
{
	(void)a; (void)off; (void)bw;
	ev("tune%u", ch);
	a->dvobj->oper_ch = ch;
}

/* ---- the power save cycle: the model, and its proofs ---- */

/* what the model saw that a correct caller never causes */
static int enter_without_request;	/* _ips_enter without change_rfpwrstate == rf_off: no power down */
static int enter_on_down;	/* _ips_enter while the chip was already powered down */
static int cycle_outside_lock;	/* the pair outside the lock the power paths take */
static int tx_enabled;		/* DF_TX_BIT: off with the canceled URBs, back on the leave's rtw_reset_drv_sw */
static int pwr_depth;
static int fail_next_leave;	/* the leave's re-init fails once */
static int tick;

static systime rtw_get_current_time(void) { return (systime)tick; }
static unsigned int rtw_get_passing_time_ms(systime from) { return (unsigned int)(tick - from); }

static void _enter_pwrlock(int *l)
{
	(void)l;
	pwr_depth++;
}

static void _exit_pwrlock(int *l)
{
	(void)l;
	pwr_depth--;
}

static void _ips_enter(_adapter *a)
{
	struct pwrctrl_priv *pwrpriv = adapter_to_pwrctl(a);

	ev("ips_enter");
	if (pwr_depth != 1)
		cycle_outside_lock++;
	if (pwrpriv->rf_pwrstate == rf_off)
		enter_on_down++;
	if (pwrpriv->change_rfpwrstate != rf_off) {/* what _ips_enter() really keys on: no power down */
		enter_without_request++;
		return;
	}
	pwrpriv->rf_pwrstate = rf_off;
	ev("urb_cancel");	/* rtw_write_port_cancel(): the bulk-out URBs, and TX off until the leave */
	tx_enabled = 0;
}

static int _ips_leave(_adapter *a)
{
	struct pwrctrl_priv *pwrpriv = adapter_to_pwrctl(a);

	ev("ips_leave");
	if (pwr_depth != 1)
		cycle_outside_lock++;
	if (pwrpriv->rf_pwrstate != rf_off || pwrpriv->bips_processing)
		return _SUCCESS;	/* nothing to do, as in the real _ips_leave() */
	pwrpriv->change_rfpwrstate = rf_on;
	tx_enabled = 1;	/* rtw_reset_drv_sw() enables TX before the re-init */
	if (fail_next_leave) {
		fail_next_leave = 0;
		ev("leave_fail");
		return _FAIL;	/* the re-init failed: rf_pwrstate stays rf_off, as in rtw_ips_pwr_up() */
	}
	pwrpriv->rf_pwrstate = rf_on;
	ev("chip_up");
	return _SUCCESS;
}

/* a fresh device: @n ifaces, if0 the primary; a 5 GHz plan of @set unless told */

static struct dvobj_priv env_dvobj;
static _adapter env_ifaces[8];

static void env_reset(const RT_CHANNEL_INFO *set, int n, u8 wireless_mode, u8 csa_ch)
{
	int i;

	memset(&env_dvobj, 0, sizeof(env_dvobj));
	memcpy(env_dvobj.rfctl.channel_set, set, n * sizeof(*set));
	env_dvobj.regsty.wireless_mode = wireless_mode;
	env_dvobj.rfctl.csa_ch = csa_ch;
	env_dvobj.iface_nums = 0;
	env_dvobj.oper_ch = 44;
	env_dvobj.pwr.rf_pwrstate = rf_on;
	env_dvobj.pwr.change_rfpwrstate = rf_on;
	for (i = 0; i < 8; i++) {
		memset(&env_ifaces[i], 0, sizeof(env_ifaces[i]));
		env_ifaces[i].iface_id = i;
		env_ifaces[i].dvobj = &env_dvobj;
	}
	nev = nlog = 0;
	param_reads = 0;
	enter_without_request = enter_on_down = cycle_outside_lock = 0;
	tx_enabled = 1;
	fail_next_leave = 0;
	pwr_depth = 0;
	tick = 0;
	test_dvobj = &env_dvobj;
	rtw_csa_tx_drop = 1;
}

static _adapter *env_iface(int i)
{
	while (env_dvobj.iface_nums <= i) {
		int k = env_dvobj.iface_nums;

		env_dvobj.padapters[k] = &env_ifaces[k];
		env_dvobj.iface_nums++;
	}
	return &env_ifaces[i];
}

/* a station with a link: counted by rtw_mi_get_ld_sta_ifbmp(), ended by the switch */
static void iface_linked_sta(int i)
{
	_adapter *a = env_iface(i);

	a->mlmepriv.state = SHIM_STA | WIFI_ASOC_STATE;
}

#endif /* DROP_SHIM_H */
