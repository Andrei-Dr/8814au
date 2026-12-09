// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the rule that power saving leaves the radio on while a
 * monitor interface is up. The checks under test are the module's own
 * (extract.h, cut out of core/rtw_pwrctrl.c), built with the configuration
 * of CONFIG_POWER_SAVING = y:
 *   - rtw_pwr_unassociated_idle(): IPS (rtw_ps_processor() powers the radio
 *     down through rtw_hal_deinit()) is held off by an interface that is up
 *     and in monitor mode, or whose monitor vif is up, on either interface,
 *     as by an association, a scan or an AP;
 *   - PS_RDY_CHECK(): LPS (the radio dozing between beacons while
 *     associated) is held off by the same, for the interface it checks;
 *   - the monitor vif's open (extract_mon.h, cut out of
 *     os_dep/linux/ioctl_cfg80211.c) leaves IPS and LPS that were entered
 *     before it came up, and its close leaves nothing holding them off.
 * Each case also runs with no monitor interface up, where the answer must
 * be the one the other states give.
 */
#include <stdio.h>
#include <stdlib.h>

#include "shim.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "extract.h"
#include "extract_mon.h"
#pragma GCC diagnostic pop

static int failures, cases;

#define CHECK(c, ...) do { cases++; if (!(c)) { failures++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static struct dvobj_priv dvobj;
static _adapter ifs[IFACE_NUMS];
struct radio radio;

/* two interfaces up, station mode, idle; nothing to transmit; power management on; the radio on */
static void reset(void)
{
	int i;

	memset(&dvobj, 0, sizeof(dvobj));
	memset(ifs, 0, sizeof(ifs));
	memset(&radio, 0, sizeof(radio));
	dvobj.iface_nums = IFACE_NUMS;
	for (i = 0; i < IFACE_NUMS; i++) {
		ifs[i].dvobj = &dvobj;
		ifs[i].up = true;
		ifs[i].netif_up = _TRUE;
		ifs[i].pwr_mgmt = true;
		ifs[i].xmitpriv.free_xmitbuf_cnt = NR_XMITBUFF;
		ifs[i].xmitpriv.free_xmit_extbuf_cnt = NR_XMIT_EXTBUFF;
		dvobj.padapters[i] = &ifs[i];
	}
}

enum mon { MON_NONE, MON_MODE, MON_VIF };
static const char *const mon_name[] = { "no monitor interface", "in monitor mode", "its monitor vif up" };

static void set_mon(_adapter *a, enum mon m)
{
	if (m == MON_MODE)
		a->mlmepriv.fw_state = WIFI_MONITOR_STATE;
	else if (m == MON_VIF)
		a->mon_vif_running = true;
}

static void test_ips(void)
{
	int on, m;

	for (on = 0; on < IFACE_NUMS; on++)
		for (m = MON_NONE; m <= MON_VIF; m++) {
			reset();
			set_mon(&ifs[on], (enum mon)m);
			CHECK(rtw_pwr_unassociated_idle(&ifs[0]) == (m == MON_NONE),
			      "IPS, interface %d %s: the idle check answers %d", on, mon_name[m],
			      rtw_pwr_unassociated_idle(&ifs[0]));
		}

	/* an interface that is down takes no frames, monitor or not (the vendor's loop skips it) */
	for (m = MON_MODE; m <= MON_VIF; m++) {
		reset();
		set_mon(&ifs[1], (enum mon)m);
		ifs[1].up = false;
		CHECK(rtw_pwr_unassociated_idle(&ifs[0]) == _TRUE, "IPS, interface 1 down, %s: not idle", mon_name[m]);
	}

	/* the other holds stay */
	reset();
	ifs[1].mlmepriv.fw_state = WIFI_ASOC_STATE;
	CHECK(rtw_pwr_unassociated_idle(&ifs[0]) == _FALSE, "IPS, interface 1 associated: idle");
	reset();
	ifs[0].mlmepriv.fw_state = WIFI_AP_STATE;
	CHECK(rtw_pwr_unassociated_idle(&ifs[0]) == _FALSE, "IPS, interface 0 an AP: idle");
	reset();
	ifs[0].xmitpriv.free_xmitbuf_cnt--;
	CHECK(rtw_pwr_unassociated_idle(&ifs[0]) == _FALSE, "IPS, a frame to transmit: idle");
	reset();
	dvobj.pwrctl_priv.bpower_saving = _TRUE;
	CHECK(rtw_pwr_unassociated_idle(&ifs[0]) == _FALSE, "IPS, already power saving: idle");
}

static void test_lps(void)
{
	int m;

	for (m = MON_NONE; m <= MON_VIF; m++) {
		reset();
		ifs[0].mlmepriv.fw_state = WIFI_ASOC_STATE;
		set_mon(&ifs[0], (enum mon)m);
		CHECK(PS_RDY_CHECK(&ifs[0]) == (m == MON_NONE), "LPS, associated, %s: ready %d", mon_name[m],
		      PS_RDY_CHECK(&ifs[0]));
	}

	/* the other holds stay */
	reset();
	ifs[0].mlmepriv.fw_state = WIFI_ASOC_STATE | WIFI_SITE_MONITOR;
	CHECK(PS_RDY_CHECK(&ifs[0]) == _FALSE, "LPS, scanning: ready");
	reset();
	ifs[0].mlmepriv.fw_state = WIFI_ASOC_STATE;
	ifs[0].pwr_mgmt = false;
	CHECK(PS_RDY_CHECK(&ifs[0]) == _FALSE, "LPS, power management off: ready");
	reset();
	ifs[0].mlmepriv.fw_state = WIFI_ASOC_STATE;
	dvobj.pwrctl_priv.bInSuspend = _TRUE;
	CHECK(PS_RDY_CHECK(&ifs[0]) == _FALSE, "LPS, in suspend: ready");
}

/*
 * The monitor vif's open and close (extract_mon.h) against the radio they
 * find. rtw_ps_processor() enters IPS when the idle check says so, LPS_Enter()
 * dozes when PS_RDY_CHECK() says so. The kernel sets netif_running() before
 * ndo_open and clears it before ndo_stop: the checks see the vif up from its
 * open on (rtw_cfg80211_mon_vif_running()).
 */
static struct net_device mon;

int rtw_pwr_wakeup(_adapter *a)
{
	(void)a;
	radio.wakeups++;
	radio.lps = false;
	radio.ips = false;
	dvobj.pwrctl_priv.bpower_saving = _FALSE;
	return _TRUE;
}

void rtw_cfg80211_mon_crc_err_sync(_adapter *a)
{
	(void)a;
	radio.cmds++;
	if (radio.ips)
		radio.cmds_refused++;
}

static void ps_processor(void)
{
	if (rtw_pwr_unassociated_idle(&ifs[0])) {
		radio.ips = true;
		dvobj.pwrctl_priv.bpower_saving = _TRUE;
	}
}

static void lps_enter(_adapter *a)
{
	if (PS_RDY_CHECK(a))
		radio.lps = true;
}

static int vif_up(_adapter *a)
{
	mon.priv = a;
	a->mon_vif_running = true;
	return rtw_cfg80211_monitor_if_open(&mon);
}

static int vif_down(_adapter *a)
{
	a->mon_vif_running = false;
	return rtw_cfg80211_monitor_if_close(&mon);
}

static void test_vif_ips(void)
{
	int on;

	for (on = 0; on < IFACE_NUMS; on++) {
		reset();
		ps_processor();
		CHECK(radio.ips, "vif on interface %d: the idle interfaces did not enter IPS", on);
		CHECK(vif_up(&ifs[on]) == 0, "vif on interface %d: the open failed", on);
		CHECK(!radio.ips, "vif on interface %d brought up under IPS: the radio stays powered down", on);
		CHECK(radio.cmds == 1 && radio.cmds_refused == 0,
		      "vif on interface %d brought up under IPS: %d of its %d commands refused", on,
		      radio.cmds_refused, radio.cmds);
		ps_processor();
		CHECK(!radio.ips, "vif on interface %d up: IPS entered", on);
		CHECK(vif_down(&ifs[on]) == 0, "vif on interface %d: the close failed", on);
		ps_processor();
		CHECK(radio.ips, "vif on interface %d down: IPS held off", on);
	}

	/* a vif of an interface that is down takes no frames: it does not power the radio up */
	reset();
	ifs[1].netif_up = _FALSE;
	ifs[1].up = false;
	ps_processor();
	vif_up(&ifs[1]);
	CHECK(radio.ips && radio.wakeups == 0, "vif on interface 1, which is down: the radio powered up");
}

static void test_vif_lps(void)
{
	reset();
	ifs[0].mlmepriv.fw_state = WIFI_ASOC_STATE;
	lps_enter(&ifs[0]);
	CHECK(radio.lps, "associated, idle: LPS not entered");
	vif_up(&ifs[0]);
	CHECK(!radio.lps, "vif brought up in LPS: the radio stays dozing");
	lps_enter(&ifs[0]);
	CHECK(!radio.lps, "vif up: LPS entered");
	vif_down(&ifs[0]);
	lps_enter(&ifs[0]);
	CHECK(radio.lps, "vif down: LPS held off");
}

int main(void)
{
	test_ips();
	test_lps();
	test_vif_ips();
	test_vif_lps();

	if (failures) {
		printf("ps-monitor-test: %d of %d checks failed\n", failures, cases);
		return 1;
	}
	printf("ps-monitor-test: %d checks of IPS and LPS against an interface in monitor mode and a monitor vif, and of a vif brought up under them, CONFIG_POWER_SAVING = y: ok\n",
	       cases);
	return 0;
}
