// SPDX-License-Identifier: GPL-2.0
/*
 * Which interfaces a system resume brings up: see the Makefile. The open
 * here leaves what _netdev_open() leaves on the interface it is given: marked
 * open to the driver, carrier on, queue awake, and the chip brought up when
 * the adapter was unloaded. With open_fails it leaves what the error path of
 * _netdev_open() leaves after a bring-up that failed: marked up (the mark is
 * set at entry and the error path does not take it back), not loaded, carrier
 * off, queue stopped, net_closed untouched. With a second interface (a
 * CONFIG_CONCURRENT_MODE device) the open of the primary also opens a second
 * interface that is not loaded, running or not, as _netdev_vir_if_open()
 * does: loaded, net_closed cleared, queue awake.
 */
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char u8;
#define _TRUE 1
#define _FALSE 0
#define _SUCCESS 1
#define CONFIG_IOCTL_CFG80211
#define RTW_MON_FCSFAIL_IF 1u
#define RTW_MON_FCSFAIL_VIF 2u

struct net_device { bool running, carrier, queue_on; };
struct pwrctrl_priv { u8 bkeepfwalive; };
struct debug_priv { int dbg_resume_error_cnt; };
typedef struct _ADAPTER _adapter;
struct dvobj_priv {
	struct debug_priv drv_dbg;
	_adapter *padapters[2];
	int iface_nums;
	struct pwrctrl_priv pwr;
};
struct mlme_priv { unsigned int fw_state; };
struct _ADAPTER {
	struct net_device *pnetdev;
	struct mlme_priv mlmepriv;
	int steps;
	struct dvobj_priv *dvobj;
	int net_closed;
	u8 netif_up;
	u8 bup;
	int pid[3];
	bool mon_vif_running;
};

#define adapter_to_pwrctl(a) (&(a)->dvobj->pwr)
#define adapter_to_dvobj(a) ((a)->dvobj)
#define RTW_INFO(...) do {} while (0)
#define RTW_PRINT(...) do {} while (0)
#define FUNC_ADPT_FMT "%s"
#define FUNC_ADPT_ARG(a) "x"
#define READ_ONCE(x) (x)
#define rcu_read_lock() do {} while (0)
#define rcu_read_unlock() do {} while (0)
#define netif_running(d) ((d)->running)
#define WIFI_STATION_STATE 1u
#define WIFI_AP_STATE 2u
#define WIFI_ADHOC_STATE 4u
#define check_fwstate(m, st) ((m)->fw_state & (st))
#define MLME_IS_AP(a) ((a)->mlmepriv.fw_state & WIFI_AP_STATE)
#define MLME_IS_MESH(a) 0
#define RTW_ROAM_ON_RESUME 2

static int bringups, opens, roams, mode_cmds, open_fails;

static bool rtw_cfg80211_mon_vif_running(_adapter *a) { return a->mon_vif_running; }
static void rtw_clr_surprise_removed(_adapter *a) { (void)a; }
static void rtw_hal_disable_interrupt(_adapter *a) { (void)a; }
static void rtw_mi_reset_drv_sw(_adapter *a) { (void)a; }
static void rtw_signal_process(int pid, int sig) { (void)pid; (void)sig; }
/* the per-interface step's two actions: a station's resume roam, an AP's mode command */
static int rtw_chk_roam_flags(_adapter *a, int flag) { (void)a; (void)flag; return 1; }
static void rtw_roaming(_adapter *a, void *tgt) { (void)tgt; roams++; a->steps++; }
static void rtw_ap_restore_network(_adapter *a) { mode_cmds++; a->steps++; }
static void rtw_netif_carrier_off(struct net_device *d) { d->carrier = false; }
static void rtw_netif_stop_queue(struct net_device *d) { d->queue_on = false; }
static void rtw_netif_carrier_on(struct net_device *d) { d->carrier = true; }
static void rtw_netif_start_queue(struct net_device *d) { d->queue_on = true; }
static u8 rtw_is_adapter_up(_adapter *a) { return a && a->bup; }

static void caron(_adapter *a, bool buddy_only)
{
	struct dvobj_priv *dv = a->dvobj;
	int i;

	for (i = 0; i < dv->iface_nums; i++) {
		if (buddy_only && dv->padapters[i] == a)
			continue;
		if (!rtw_is_adapter_up(dv->padapters[i]))
			continue;
		dv->padapters[i]->pnetdev->carrier = true;
		dv->padapters[i]->pnetdev->queue_on = true;
	}
}
static u8 rtw_mi_netif_caron_qstart(_adapter *a) { caron(a, false); return _TRUE; }
static u8 rtw_mi_buddy_netif_caron_qstart(_adapter *a) { caron(a, true); return _TRUE; }

/* _netdev_open() of the interface it is given, whatever the kernel's state of it */
static int pm_netdev_open(struct net_device *d, u8 normal)
{
	_adapter *a = NULL;
	static _adapter *all[2];
	extern _adapter *the_primary;

	(void)normal; (void)all;
	a = the_primary;
	opens++;
	a->netif_up = _TRUE;
	if (open_fails) {
		a->bup = _FALSE;
		d->carrier = false;
		d->queue_on = false;
		return -1;
	}
	if (!a->bup) {
		bringups++;
		a->bup = _TRUE;
	}
	a->net_closed = _FALSE;
	d->carrier = true;
	d->queue_on = true;
	if (a->dvobj->iface_nums > 1 && !a->dvobj->padapters[1]->bup) {
		_adapter *sec = a->dvobj->padapters[1];

		sec->bup = _TRUE;
		sec->net_closed = _FALSE;
		sec->pnetdev->queue_on = true;
	}
	return 0;
}
_adapter *the_primary;

#include "extract.h"

static int fails;
#define CHECK(c, what) do { if (!(c)) { fails++; printf("FAIL %s: %s\n", name, what); } } while (0)

struct rig {
	struct dvobj_priv dv;
	_adapter a[2];
	struct net_device nd[2];
};

/* a device after a suspend that unloaded it; interface 0 closed by netdev_close() unless it runs */
static void rig_init(struct rig *r, int ifaces, bool main_up, bool vif_up, bool second_up)
{
	int i;

	memset(r, 0, sizeof(*r));
	r->dv.iface_nums = ifaces;
	for (i = 0; i < ifaces; i++) {
		r->dv.padapters[i] = &r->a[i];
		r->a[i].pnetdev = &r->nd[i];
		r->a[i].dvobj = &r->dv;
		r->a[i].net_closed = _TRUE;
		r->a[i].mlmepriv.fw_state = WIFI_STATION_STATE;
	}
	r->nd[0].running = main_up;
	r->a[0].netif_up = main_up;
	r->a[0].net_closed = !main_up;
	r->a[0].mon_vif_running = vif_up;
	if (ifaces > 1) {
		r->nd[1].running = second_up;
		r->a[1].netif_up = second_up;
		r->a[1].net_closed = !second_up;
	}
	the_primary = &r->a[0];
	bringups = opens = roams = mode_cmds = open_fails = 0;
}

static void closed_as_before(const char *name, struct rig *r)
{
	CHECK(bringups == 1, "the chip is not brought up under the running netdev");
	CHECK(r->a[0].bup == _TRUE, "the adapter is not loaded");
	CHECK(r->a[0].netif_up == _FALSE, "netif_up is not what it was before the suspend");
	CHECK(r->a[0].net_closed == _TRUE, "net_closed is not what it was before the suspend");
	CHECK(!r->nd[0].carrier, "the carrier of the down interface is on");
	CHECK(!r->nd[0].queue_on, "the queue of the down interface is started");
	CHECK(r->a[0].steps == 0, "the per-interface resume step ran on the down interface");
}

int main(void)
{
	struct rig r;
	const char *name;

	name = "all down";
	rig_init(&r, 1, false, false, false);
	CHECK(rtw_resume_process_normal(&r.a[0]) == _SUCCESS, "the resume failed");
	CHECK(opens == 0 && bringups == 0, "a device with no running netdev is brought up");
	CHECK(r.a[0].netif_up == _FALSE && r.a[0].net_closed == _TRUE && !r.a[0].bup, "its marks changed");
	CHECK(!r.nd[0].carrier && !r.nd[0].queue_on, "its carrier or queue came on");

	name = "main up";
	rig_init(&r, 1, true, false, false);
	CHECK(rtw_resume_process_normal(&r.a[0]) == _SUCCESS, "the resume failed");
	CHECK(bringups == 1 && r.a[0].bup, "the chip is not brought up");
	CHECK(r.a[0].netif_up == _TRUE && r.a[0].net_closed == _FALSE, "the interface is not marked open");
	CHECK(r.nd[0].carrier && r.nd[0].queue_on, "its carrier and queue are not on");
	CHECK(roams == 1, "the interfaces' resume step did not run");

	name = "main up, vif up";
	rig_init(&r, 1, true, true, false);
	CHECK(rtw_resume_process_normal(&r.a[0]) == _SUCCESS, "the resume failed");
	CHECK(bringups == 1 && r.a[0].netif_up == _TRUE && r.a[0].net_closed == _FALSE, "not brought up and open");
	CHECK(r.nd[0].carrier && r.nd[0].queue_on, "its carrier and queue are not on");

	name = "main down, monitor vif up";
	rig_init(&r, 1, false, true, false);
	CHECK(rtw_resume_process_normal(&r.a[0]) == _SUCCESS, "the resume failed");
	closed_as_before(name, &r);

	name = "primary down, second interface up";
	rig_init(&r, 2, false, false, true);
	CHECK(rtw_resume_process_normal(&r.a[0]) == _SUCCESS, "the resume failed");
	closed_as_before(name, &r);
	CHECK(r.nd[1].carrier && r.nd[1].queue_on, "the running interface's carrier and queue are not on");
	CHECK(r.a[1].netif_up == _TRUE && r.a[1].net_closed == _FALSE, "the running interface is not marked open");
	CHECK(r.a[1].steps == 1, "the running interface did not get its resume step");

	name = "primary down, monitor vif up, second interface down";
	rig_init(&r, 2, false, true, false);
	CHECK(rtw_resume_process_normal(&r.a[0]) == _SUCCESS, "the resume failed");
	closed_as_before(name, &r);
	CHECK(r.a[1].netif_up == _FALSE, "netif_up of the down second interface is not what it was before the suspend");
	CHECK(r.a[1].net_closed == _TRUE, "net_closed of the down second interface is not what it was before the suspend");
	CHECK(!r.nd[1].carrier, "the carrier of the down second interface is on");
	CHECK(!r.nd[1].queue_on, "the queue of the down second interface is started");

	name = "two interfaces, all down";
	rig_init(&r, 2, false, false, false);
	CHECK(rtw_resume_process_normal(&r.a[0]) == _SUCCESS, "the resume failed");
	CHECK(opens == 0 && bringups == 0, "a device with no running netdev is brought up");

	name = "main down in AP mode, monitor vif up";
	rig_init(&r, 1, false, true, false);
	r.a[0].mlmepriv.fw_state = WIFI_AP_STATE;
	CHECK(rtw_resume_process_normal(&r.a[0]) == _SUCCESS, "the resume failed");
	closed_as_before(name, &r);
	CHECK(mode_cmds == 0, "the mode command is sent to the chip for an AP interface that is down");

	name = "main up in AP mode";
	rig_init(&r, 1, true, false, false);
	r.a[0].mlmepriv.fw_state = WIFI_AP_STATE;
	CHECK(rtw_resume_process_normal(&r.a[0]) == _SUCCESS, "the resume failed");
	CHECK(mode_cmds == 1 && r.a[0].steps == 1, "a running AP interface did not get its mode command");

	name = "main down, monitor vif up, the open fails";
	rig_init(&r, 1, false, true, false);
	open_fails = 1;
	CHECK(rtw_resume_process_normal(&r.a[0]) != _SUCCESS, "a resume whose open failed says it succeeded");
	CHECK(r.dv.drv_dbg.dbg_resume_error_cnt == 1, "the failed resume is not counted");
	CHECK(r.a[0].netif_up == _FALSE, "netif_up says up on an interface the kernel has down and the open failed for");
	CHECK(r.a[0].net_closed == _TRUE, "net_closed is not what it was before the suspend");
	CHECK(!r.a[0].bup, "the adapter is loaded after a failed open");
	CHECK(!r.nd[0].carrier && !r.nd[0].queue_on, "its carrier or queue came on");
	CHECK(roams == 0 && mode_cmds == 0, "the interfaces' resume step ran after a failed open");

	name = "main up, the open fails";
	rig_init(&r, 1, true, false, false);
	open_fails = 1;
	CHECK(rtw_resume_process_normal(&r.a[0]) != _SUCCESS, "a resume whose open failed says it succeeded");
	CHECK(r.a[0].netif_up == _TRUE && r.a[0].net_closed == _FALSE, "the marks of a running interface changed");
	CHECK(roams == 0 && mode_cmds == 0, "the interfaces' resume step ran after a failed open");

	if (fails) {
		printf("resume-down: %d checks FAILED\n", fails);
		return 1;
	}
	printf("resume-down: 11 cases passed\n");
	return 0;
}
