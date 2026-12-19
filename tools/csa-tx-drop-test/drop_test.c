// SPDX-License-Identifier: GPL-2.0
/*
 * The tail of a channel switch that cannot follow the announced channel and
 * has no channel of the plan in force to go to (rtw_dfs_ch_switch_hdl(),
 * core/rtw_cmd.c), with the drop it runs there (rtw_csa_tx_drop_other(),
 * rtw_csa_tx_drop_run()), the choice of a channel with it -- all cut out of
 * the driver's own files (see the Makefile). What must hold: the drop runs
 * after the links were freed and before the MAC IDs wake, once; it is not
 * read again anywhere; with rtw_csa_tx_drop=0 nothing of the tail changes;
 * an interface that still uses the chip -- a monitor in either of its two
 * forms, another link, a BSS of ours, a scan, a link being made -- skips it
 * with one log line and the switch ends as it always did; an interface the
 * switch itself ends is not a reason to skip, and neither is the station's
 * own link; a chip already powered down is left alone; and a leave that
 * fails says so with the switch still waking what it wakes either way.
 */
#include "drop_shim.h"
#include "chf_extract.h"
#include "choose_extract.h"
#include "switch_extract.h"

/* a 5 GHz-only plan with nothing active the switch may go to: 36 passive,
 * 52 a radar channel -- rtw_dfs_ch_switch_fallback_ch() returns 0 for it */
static const RT_CHANNEL_INFO stay_plan[] = { { 36, SCAN_PASSIVE }, { 52, SCAN_ACTIVE } };
static const u8 g5 = WIRELESS_11_5AC, g24 = WIRELESS_11BG_24N | WIRELESS_11_5AC;

static const RT_CHANNEL_INFO go_plan[] = { { 36, SCAN_PASSIVE }, { 44, SCAN_ACTIVE }, { 52, SCAN_ACTIVE } };

#define STAY_PLAN() env_reset(stay_plan, 2, g5, 149)	/* 149: announced, not in the plan */
#define GO_PLAN() env_reset(go_plan, 3, g24, 44)	/* 44: announced and in the plan */

static void expect(const char *what, int ok)
{
	CHECK(ok, "%s", what);
}

/* the frames the chip holds end before the MAC IDs wake: enter, cancel,
 * leave, up -- and the wake after them, with one drop and one wake */
static void expect_cycle_after_disc_before_wake(const char *what)
{
	int enter = ev_at("ips_enter"), leave = ev_at("ips_leave"), wake = ev_at("wake_all");
	int disc = ev_at_last("free0");

	CHECK(ev_count("wake_all") == 1, "%s: one wake", what);
	expect(what, ev_count("ips_enter") == 1 && ev_count("ips_leave") == 1 && ev_count("wake_all") == 1);
	expect(what, disc >= 0 && enter > disc && leave > disc);
	expect(what, wake > leave);
	expect(what, ev_at("urb_cancel") > disc && ev_at("urb_cancel") < ev_at("ips_leave"));
	expect(what, ev_count("tune44") + ev_count("tune0") + ev_count("ap_sel-1") == 0);
	expect(what, tx_enabled == 1);
	expect(what, enter_without_request == 0 && enter_on_down == 0 && cycle_outside_lock == 0);
	expect(what, pwr_depth == 0);
	expect(what, log_count("power cycled in") == 1);
}

int main(void)
{
	/* 1. no channel to go to, the parameter on, one station the switch ends: the drop runs */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect_cycle_after_disc_before_wake("stay, param 1: the cycle runs once between the freeing and the wake");
		expect("stay, param 1: the choice is read once, at the decision", param_reads == 1);
		expect("stay, param 1: the chip stays on the link's channel", env_dvobj.oper_ch == 44);
		expect("stay, param 1: no other-interface log", log_count("still uses the chip") == 0);
		expect("stay, param 1: no powered-down skip log", log_count("already powered down") == 0);
	}

	/* 2. the parameter off: today's behavior exactly */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		rtw_csa_tx_drop = 0;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("param 0: no cycle", ev_count("ips_enter") == 0 && ev_count("ips_leave") == 0);
		expect("param 0: the switch ends as it did", ev_at("wake_all") > ev_at("free0"));
		expect("param 0: the choice was still read once", param_reads == 1);
		expect("param 0: one line about it, the warning of the stay", log_count("no channel of the plan") == 1);
		expect("param 0: no power-cycled log", log_count("power cycled in") == 0);
	}

	/* 3. an interface in monitor mode is not one the switch ends: no cycle, one log */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_MONITOR_STATE;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("monitor iface: no cycle", ev_count("ips_enter") == 0);
		expect("monitor iface: one log naming the skip", log_count("still uses the chip") == 1);
		expect("monitor iface: the switch ends as before", ev_at("wake_all") > ev_at("free0"));
	}

	/* 4. a monitor vif opened beside the station the switch ends (the shape a
	 * sniffer setup has: mon0 over the station's interface): no cycle --
	 * injection is never blocked, and the vif is not the station (the case
	 * the dfs review's H2 caught) */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(0)->mon_vif_running = true;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("monitor vif on the switched iface: no cycle", ev_count("ips_enter") == 0);
		expect("monitor vif on the switched iface: one log", log_count("still uses the chip") == 1);
		expect("monitor vif on the switched iface: the link ends either way", ev_at("free0") >= 0);
	}

	/* 5. a monitor vif on another interface: no cycle */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mon_vif_running = true;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("monitor vif beside: no cycle", ev_count("ips_enter") == 0);
		expect("monitor vif beside: one log", log_count("still uses the chip") == 1);
	}

	/* 6. an ad hoc BSS (a link the switch does not end): no cycle */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_ADHOC_STATE | WIFI_ASOC_STATE;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("ad hoc link: no cycle", ev_count("ips_enter") == 0);
		expect("ad hoc link: one log", log_count("still uses the chip") == 1);
	}

	/* 7. a scan on its way on another interface: no cycle */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_SITE_MONITOR;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("scan: no cycle", ev_count("ips_enter") == 0);
		expect("scan: one log", log_count("still uses the chip") == 1);
	}

	/* 8. WPS running on another interface: no cycle */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_UNDER_WPS;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("WPS: no cycle", ev_count("ips_enter") == 0);
		expect("WPS: one log", log_count("still uses the chip") == 1);
	}

	/* 9. two stations: the switch ends both, so neither is a reason to skip */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		iface_linked_sta(1);
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("two ended stations: both links end", ev_at("free1") >= 0);
		expect("two ended stations: the cycle runs after both end",
		       ev_at("ips_enter") > ev_at_last("free1"));
		expect("two ended stations: before the wake", ev_at("ips_leave") < ev_at("wake_all"));
		expect("two ended stations: one log at most, and none here", log_count("still uses the chip") == 0);
	}

	/* 10. an AP interface: the AP picks the channel (RTW_CH_NONE branch), no stay, no drop,
	 * and the choice was never read */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_AP_STATE | WIFI_ASOC_STATE;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("AP iface: the choice is not asked, so not read", param_reads == 0);
		expect("AP iface: no cycle", ev_count("ips_enter") == 0);
		expect("AP iface: the AP is asked", ev_count("ap_sel-1") == 1);
	}

	/* 11. a channel to go to: the retune is the end of it, and the choice was not read */
	{
		GO_PLAN();
		iface_linked_sta(0);
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("going: retuned", ev_count("tune44") == 1);
		expect("going: no cycle", ev_count("ips_enter") == 0);
		expect("going: the choice was not read", param_reads == 0);
		expect("going: the chip moved", env_dvobj.oper_ch == 44);
	}

	/* 12. the 2.4 GHz plan with an active channel: fallback found one, retune, no drop */
	{
		static const RT_CHANNEL_INFO plan[] = { { 1, SCAN_ACTIVE }, { 36, SCAN_PASSIVE } };

		env_reset(plan, 2, g24, 149);
		iface_linked_sta(0);
		env_dvobj.oper_ch = 1;	/* hmm: the chip is on the link's channel */
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("active 2.4 GHz fallback: retune, not stay", ev_at("tune1") >= 0);
		expect("active 2.4 GHz fallback: no cycle", ev_count("ips_enter") == 0);
	}

	/* 13. the chip already powered down (an idle device of its own accord):
	 * nothing is held, the cycle is skipped with one log */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_dvobj.pwr.rf_pwrstate = rf_off;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("already down: no cycle booked", ev_count("ips_enter") == 0);
		expect("already down: one log", log_count("already powered down") == 1);
		expect("already down: the switch ends as before", ev_at("wake_all") > ev_at("free0"));
		expect("already down: TX enable untouched", tx_enabled == 1);
	}

	/* 14. a power transition in flight: left to it */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_dvobj.pwr.bips_processing = true;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("transition in flight: no cycle booked", ev_count("ips_enter") == 0);
		expect("transition in flight: one log", log_count("already powered down") == 1);
	}

	/* 15. the leave fails: the failure is said, the wake still runs, and the
	 * flag says the next power state check will leave again (the model keeps
	 * rf_pwrstate at rf_off as rtw_ips_pwr_up() does) */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		fail_next_leave = 1;
		rtw_dfs_ch_switch_hdl(&env_dvobj);
		expect("leave fails: the cycle was tried", ev_at("ips_leave") > ev_at("free0"));
		expect("leave fails: it is said", log_count("did not come back") == 1);
		expect("leave fails: the wake still runs", ev_at("wake_all") > ev_at("leave_fail"));
		expect("leave fails: the chip stays down for the next check", env_dvobj.pwr.rf_pwrstate == rf_off);
		expect("leave fails: TX was enabled by the leave before the re-init that failed", tx_enabled == 1);
		expect("leave fails: one duration log, it did run", log_count("power cycled in") == 1);
	}

	printf("csa tx drop: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
