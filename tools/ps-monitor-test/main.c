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
 *     associated) is held off by the same, for the interface it checks.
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
#pragma GCC diagnostic pop

static int failures, cases;

#define CHECK(c, ...) do { cases++; if (!(c)) { failures++; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static struct dvobj_priv dvobj;
static _adapter ifs[IFACE_NUMS];

/* two interfaces up, station mode, idle; nothing to transmit; power management on */
static void reset(void)
{
	int i;

	memset(&dvobj, 0, sizeof(dvobj));
	memset(ifs, 0, sizeof(ifs));
	dvobj.iface_nums = IFACE_NUMS;
	for (i = 0; i < IFACE_NUMS; i++) {
		ifs[i].dvobj = &dvobj;
		ifs[i].up = true;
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

int main(void)
{
	test_ips();
	test_lps();

	if (failures) {
		printf("ps-monitor-test: %d of %d checks failed\n", failures, cases);
		return 1;
	}
	printf("ps-monitor-test: %d checks of IPS and LPS against an interface in monitor mode and a monitor vif, CONFIG_POWER_SAVING = y: ok\n",
	       cases);
	return 0;
}
