// SPDX-License-Identifier: GPL-2.0
/*
 * The tail of a channel switch that cannot follow the announced channel and
 * has no channel of the plan in force to go to (rtw_dfs_ch_switch_hdl(),
 * core/rtw_cmd.c), with the drop it runs there (rtw_csa_tx_drop_other(),
 * rtw_csa_tx_drop_run(), rtw_dfs_end_links()), its debug request
 * (rtw_csa_tx_drop_request()) and the choice of a channel with it -- all cut
 * out of the driver's own files (see the Makefile). What must hold: the
 * decision and the chip's TX pause come before the first disconnect (the
 * disconnect wakes the link's MAC ID -- a wake with the pause off sends the
 * held frames on the stay channel, which is the whole bug this ordering
 * prevents); the cycle runs after the links were freed and before the MAC
 * IDs wake, once; the pause is released by the up's power-on and no release
 * is by hand; with rtw_csa_tx_drop=0 nothing of the tail changes and those
 * frames leave as they always did; an interface that still uses the chip --
 * a monitor in either form, another link, a BSS of ours, a scan, a link
 * being made, a P2P device listening -- skips the cycle with one log line
 * and no pause; the parameter is read once, at the decision; a chip already
 * powered down is left alone (its skip releases the pause the switch put
 * on); a bring-up that fails leaves the adapter definedly down, runs no
 * wake (the MAC IDs went with the chip), and is recovered by the
 * _netdev_open this build compiles -- and that open takes the branch only
 * for the flag that failed bring-up set, never for a chip power save left
 * down in the same two fields; and the debug request only enqueues the
 * shipped command with the force in the command's own parameter -- a
 * command dropped instead of run leaves nothing armed -- which the handler
 * takes once, before anything acts on the channel, forcing the no-channel
 * tail without ever selecting a channel and marking the switch announced,
 * so the forced run is as quiet as the radar run it matches.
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

/* the frames the chip holds end before the MAC IDs wake: pause, disconnect
 * under the pause (nothing leaks), down, cancel, up (which releases the
 * pause), wake -- one cycle, one wake, no power save field the cycle
 * changed */
static void expect_cycle_after_disc_before_wake(const char *what)
{
	int down = ev_at("pwr_down"), up = ev_at("pwr_up"), wake = ev_at("wake_all");
	int disc = ev_at_last("free0");

	CHECK(ev_count("wake_all") == 1, "%s: one wake", what);
	expect(what, ev_count("pwr_down") == 1 && ev_count("pwr_up") == 1 && ev_count("wake_all") == 1);
	expect(what, disc >= 0 && down > disc && up > disc);
	expect(what, up > down);
	expect(what, wake > up);
	expect(what, ev_at("urb_cancel") > disc && ev_at("urb_cancel") < ev_at("pwr_up"));
	expect(what, ev_count("tune44") + ev_count("tune0") + ev_count("ap_sel-1") == 0);
	expect(what, tx_enabled == 1 && hw_init == 1 && env_ifaces[0].net_closed == false);
	/* the decision holds the pause before the first disconnect, and the
	 * disconnects run under it: nothing left on the stay channel */
	expect(what, ev_at("txpauseff") >= 0 && ev_at("txpauseff") < ev_at("dis0"));
	expect(what, frames_leaked == 0);
	/* the up's power-on released the pause; nothing released it by hand */
	expect(what, tx_paused == 0 && ev_count("txpause00") == 0);
	/* no power save bookkeeping: the pair leaves nothing of it changed */
	expect(what, env_dvobj.pwr.change_rfpwrstate == rf_on && env_dvobj.pwr.rf_pwrstate == rf_on);
	expect(what, env_dvobj.pwr.bips_processing == false);
	expect(what, env_dvobj.pwr.csa_tx_drop_down == 0);
	expect(what, down_on_down == 0 && cycle_outside_lock == 0);
	expect(what, pwr_depth == 0);
	expect(what, log_count("power cycled in") == 1);
	expect(what, log_count("did not come back") == 0);
}

int main(void)
{
	/* 1. no channel to go to, the parameter on, one station the switch ends: the drop runs */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect_cycle_after_disc_before_wake("stay, param 1: the cycle runs once between the freeing and the wake");
		expect("stay, param 1: the choice is read once, at the decision", param_reads == 1);
		expect("stay, param 1: the chip stays on the link's channel", env_dvobj.oper_ch == 44);
		expect("stay, param 1: no other-interface log", log_count("still uses the chip") == 0);
		expect("stay, param 1: the disconnects ran under the announced channel (quiet, as the radar run)",
		       csa_ch_at_disc == 149);
		expect("stay, param 1: no powered-down skip log", log_count("already powered down") == 0);
	}

	/* 2. the parameter off: today's behavior exactly -- no pause, and the
	 * frames of the ended link leave on the stay channel as they always did */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		rtw_csa_tx_drop = 0;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("param 0: no cycle", ev_count("pwr_down") == 0 && ev_count("pwr_up") == 0);
		expect("param 0: no pause written", ev_count("txpauseff") == 0);
		expect("param 0: the link's frames leave as they always did", frames_leaked == 1);
		expect("param 0: the switch ends as it did", ev_at("wake_all") > ev_at("free0"));
		expect("param 0: the choice was still read once", param_reads == 1);
		expect("param 0: one line about it, the warning of the stay", log_count("no channel of the plan") == 1);
		expect("param 0: no power-cycled log", log_count("power cycled in") == 0);
	}

	/* 3. an interface in monitor mode is not one the switch ends: no cycle,
	 * no pause, one log */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_MONITOR_STATE;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("monitor iface: no cycle", ev_count("pwr_down") == 0);
		expect("monitor iface: no pause on a skip", ev_count("txpauseff") == 0);
		expect("monitor iface: one log naming the skip", log_count("still uses the chip") == 1);
		expect("monitor iface: the switch ends as before", ev_at("wake_all") > ev_at("free0"));
	}

	/* 4. a monitor vif opened beside the station the switch ends (the shape a
	 * sniffer setup has: mon0 over the station's interface): no cycle --
	 * injection is never blocked, and the vif is not the station: the
	 * switch asks about it apart from the station it ends */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(0)->mon_vif_running = true;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("monitor vif on the switched iface: no cycle", ev_count("pwr_down") == 0);
		expect("monitor vif on the switched iface: one log", log_count("still uses the chip") == 1);
		expect("monitor vif on the switched iface: the link ends either way", ev_at("free0") >= 0);
	}

	/* 5. a monitor vif on another interface: no cycle */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mon_vif_running = true;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("monitor vif beside: no cycle", ev_count("pwr_down") == 0);
		expect("monitor vif beside: one log", log_count("still uses the chip") == 1);
	}

	/* 6. an ad hoc BSS (a link the switch does not end): no cycle */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_ADHOC_STATE | WIFI_ASOC_STATE;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("ad hoc link: no cycle", ev_count("pwr_down") == 0);
		expect("ad hoc link: one log", log_count("still uses the chip") == 1);
	}

	/* 7. a scan on its way on another interface: no cycle */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_SITE_MONITOR;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("scan: no cycle", ev_count("pwr_down") == 0);
		expect("scan: one log", log_count("still uses the chip") == 1);
	}

	/* 8. WPS running on another interface: no cycle */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_UNDER_WPS;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("WPS: no cycle", ev_count("pwr_down") == 0);
		expect("WPS: one log", log_count("still uses the chip") == 1);
	}

	/* 8b. a P2P device listening (the listen state carries no fwstate
	 * bit, and its social-channel presence is what the cycle would take
	 * away from it): no cycle */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		iface_p2p_listen(1);
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("P2P listen: no cycle", ev_count("pwr_down") == 0);
		expect("P2P listen: no pause", ev_count("txpauseff") == 0);
		expect("P2P listen: one log", log_count("still uses the chip") == 1);
	}

	/* 9. two stations: the switch ends both, so neither is a reason to skip */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		iface_linked_sta(1);
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("two ended stations: both links end", ev_at("free1") >= 0);
		expect("two ended stations: the pause precedes both disconnects",
		       ev_at("txpauseff") < ev_at("dis0") && ev_at("txpauseff") < ev_at("dis1"));
		expect("two ended stations: nothing leaked under the pause", frames_leaked == 0);
		expect("two ended stations: the cycle runs after both end",
		       ev_at("pwr_down") > ev_at_last("free1"));
		expect("two ended stations: before the wake", ev_at("pwr_up") < ev_at("wake_all"));
		expect("two ended stations: one log at most, and none here", log_count("still uses the chip") == 0);
	}

	/* 10. an AP interface: the AP picks the channel (RTW_CH_NONE branch), no stay, no drop,
	 * and the choice was never read */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_iface(1)->mlmepriv.state = WIFI_AP_STATE | WIFI_ASOC_STATE;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("AP iface: the choice is not asked, so not read", param_reads == 0);
		expect("AP iface: no cycle", ev_count("pwr_down") == 0);
		expect("AP iface: the AP is asked", ev_count("ap_sel-1") == 1);
	}

	/* 11. a channel to go to: the retune is the end of it, and the choice was not read */
	{
		GO_PLAN();
		iface_linked_sta(0);
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("going: retuned", ev_count("tune44") == 1);
		expect("going: no cycle", ev_count("pwr_down") == 0);
		expect("going: no pause", ev_count("txpauseff") == 0);
		expect("going: the choice was not read", param_reads == 0);
		expect("going: the chip moved", env_dvobj.oper_ch == 44);
	}

	/* 12. the 2.4 GHz plan with an active channel: fallback found one, retune, no drop */
	{
		static const RT_CHANNEL_INFO plan[] = { { 1, SCAN_ACTIVE }, { 36, SCAN_PASSIVE } };

		env_reset(plan, 2, g24, 149);
		iface_linked_sta(0);
		env_dvobj.oper_ch = 1;	/* hmm: the chip is on the link's channel */
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("active 2.4 GHz fallback: retune, not stay", ev_at("tune1") >= 0);
		expect("active 2.4 GHz fallback: no cycle", ev_count("pwr_down") == 0);
	}

	/* 13. the chip already powered down (the power save of a build that has
	 * it left it down): nothing is held, the cycle is skipped with one log,
	 * and the skip releases the pause the switch put on before the loop */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_dvobj.pwr.rf_pwrstate = rf_off;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("already down: no cycle booked", ev_count("pwr_down") == 0);
		expect("already down: one log", log_count("already powered down") == 1);
		expect("already down: the pause was held for the loop and released by the skip",
		       ev_at("txpauseff") >= 0 && ev_at("txpauseff") < ev_at("dis0") &&
		       ev_at("txpause00") >= 0 && ev_at("txpause00") < ev_at("wake_all"));
		expect("already down: the switch ends as before", ev_at("wake_all") > ev_at("free0"));
		expect("already down: TX enable untouched", tx_enabled == 1);
		expect("already down: no second power down", down_on_down == 0);
	}

	/* 14. a power transition in flight: left to it, pause released the same */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_dvobj.pwr.bips_processing = true;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("transition in flight: no cycle booked", ev_count("pwr_down") == 0);
		expect("transition in flight: one log", log_count("already powered down") == 1);
		expect("transition in flight: the skip released the pause", ev_at("txpause00") >= 0);
	}

	/* 15. the bring-up fails: the failure is said once, the adapter is left
	 * down in the defined way -- chip powered down (MAC uninitialized), TX
	 * off for the device, interface closed -- and NO wake runs: the MAC IDs
	 * went with the chip. The pause stays held with the chip down. */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		fail_next_up = 1;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("up fails: the cycle was tried", ev_at("pwr_up") > ev_at("free0"));
		expect("up fails: it is said", log_count("did not come back") == 1);
		expect("up fails: once", log_count("did not come back") == 1);
		expect("up fails: no wake on a chip that is down", ev_count("wake_all") == 0);
		expect("up fails: definedly down: MAC uninitialized", hw_init == 0);
		expect("up fails: definedly down: TX off for the device", tx_enabled == 0);
		expect("up fails: definedly down: the interface closed again", env_ifaces[0].net_closed == true);
		expect("up fails: the pause stays held with the chip", tx_paused == 0xff);
		expect("up fails: no success log", log_count("power cycled in") == 0);
		expect("up fails: the pair ran under the lock and left it", pwr_depth == 0 && cycle_outside_lock == 0);
		expect("up fails: the failure names its recovery to the open (the flag)",
		       env_dvobj.pwr.csa_tx_drop_down == 1);

		/* the recovery the failure names -- bringing the interface
		 * down and up again -- runs the _netdev_open this build
		 * compiles: the adapter is up (bup stayed true), the chip is
		 * not, and the new branch of the open brings both back without
		 * starting the driver threads a second time */
		expect("up fails: the adapter is still marked up", env_ifaces[0].bup == true);
		mock_netdev_open(&env_ifaces[0]);
		expect("recovery: the open took the recovery branch, not the full init",
		       ev_at("recover_open") >= 0 && ev_count("full_open") == 0);
		expect("recovery: no second start of the driver threads", thread_starts == 1);
		expect("recovery: the chip is back, TX on, pause released, interface open",
		       hw_init == 1 && tx_enabled == 1 && tx_paused == 0 && env_ifaces[0].net_closed == false);
		expect("recovery: the open succeeds", open_rc == 0);
		expect("recovery: the flag the failure set is cleared with the recovery", env_dvobj.pwr.csa_tx_drop_down == 0);

		/* and if the recovery's own bring-up fails, the adapter stays
		 * as it was: still recoverable by the same open */
		STAY_PLAN();
		iface_linked_sta(0);
		fail_next_up = 1;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		fail_next_recover = 1;
		mock_netdev_open(&env_ifaces[0]);
		expect("recovery fail: the open said so", open_rc == -1 && ev_at("recover_fail") >= 0);
		expect("recovery fail: the chip stays down, the open can be retried", hw_init == 0);
		expect("recovery fail: the flag stays set for the retry", env_dvobj.pwr.csa_tx_drop_down == 1);
		fail_next_recover = 0;
		mock_netdev_open(&env_ifaces[0]);
		expect("recovery retry after a failed one works", hw_init == 1 && open_rc == 0);
		expect("recovery retry: the flag is cleared by the good recovery", env_dvobj.pwr.csa_tx_drop_down == 0);
	}

	/* 15b. the two fields alone, without the flag: a power save build has
	 * IPS leave the chip in exactly this state -- adapter up, chip not
	 * initialized, rf_off -- and that chip belongs to the next power save
	 * leave, not to the open: the branch must not fire (a branch keyed on
	 * the bare two fields brings that chip up behind power save's back,
	 * and the next leave brings it up a second time) */
	{
		STAY_PLAN();
		env_ifaces[0].mlmepriv.state = 0;	/* association ended, idle: IPS took the chip down */
		hw_init = 0;
		tx_enabled = 0;
		env_dvobj.pwr.rf_pwrstate = rf_off;
		env_dvobj.pwr.csa_tx_drop_down = 0;
		mock_netdev_open(&env_ifaces[0]);
		expect("ips chip: the open took neither branch",
		       ev_count("recover_open") == 0 && ev_count("full_open") == 0);
		expect("ips chip: the chip is left to the next power save leave", hw_init == 0 && tx_enabled == 0);
		expect("ips chip: the open otherwise completes as the vendor's", open_rc == 0 && env_ifaces[0].net_closed == false);
		expect("ips chip: no thread start either", thread_starts == 1);
		/* and the same state WITH the flag -- the drop's own failed
		 * bring-up in a power save build -- does take it: the flag names
		 * the failure, not the power state */
		env_dvobj.pwr.csa_tx_drop_down = 1;
		mock_netdev_open(&env_ifaces[0]);
		expect("ips state with the flag: the recovery runs", hw_init == 1 && ev_at("recover_open") >= 0);
		expect("ips state with the flag: the flag is cleared", env_dvobj.pwr.csa_tx_drop_down == 0);
	}

	/* 16. the debug request: it enqueues the shipped channel-switch command
	 * with the force in the command's own parameter and runs nothing of the
	 * tail itself; the parameter is not its gate (the write asked); it marks
	 * the switch announced at the write, so a second write while the command
	 * waits in the queue is refused too -- and the mark lives exactly as
	 * long as the command does: the run clears it, a command dropped at the
	 * queue filter clears it, a refused enqueue never leaves it; a real
	 * switch on its way refuses the write; a failed enqueue is reported */
	{
		STAY_PLAN();
		iface_linked_sta(0);
		env_dvobj.rfctl.csa_ch = 0;	/* no switch on its way: the request is what creates one */
		rtw_csa_tx_drop = 0;
		expect("request: accepted", rtw_csa_tx_drop_request(&env_ifaces[0]) == _SUCCESS);
		expect("request: it enqueued the command, carrying the force",
		       ev_count("csa_cmd") == 1 && csa_cmd_force == 1);
		expect("request: nothing of the tail ran", nev == 1);
		expect("request: it marks the switch on its way at the write, not at the run",
		       env_dvobj.rfctl.csa_ch == CSA_TX_DROP_CH);
		expect("request: a second write while the command waits in the queue is refused",
		       rtw_csa_tx_drop_request(&env_ifaces[0]) == _FAIL && csa_cmd_enq == 1);
	}
	{
		/* the regression this guards: the command was dropped at the
		 * queue filter instead of run (rtw_cmd_not_run(): it clears the
		 * announcement it had stamped and nothing else). A force armed
		 * when the write is made would have stood set through it: every
		 * later write -EBUSY, the next real switch forced to the tail.
		 * The force rides in the command, which the filter freed */
		STAY_PLAN();
		env_dvobj.rfctl.csa_ch = 0;
		expect("dropped: a request was made", rtw_csa_tx_drop_request(&env_ifaces[0]) == _SUCCESS);
		expect("dropped: the request had marked the switch",
		       env_dvobj.rfctl.csa_ch == CSA_TX_DROP_CH);
		env_dvobj.rfctl.csa_ch = 0;	/* rtw_csa_ch_clear() of the dropped command */
		GO_PLAN();			/* the next, real switch: it has a channel to go to */
		iface_linked_sta(0);
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);	/* its command carries no force */
		expect("dropped: the next real switch tunes as usual", ev_count("tune44") == 1);
		expect("dropped: it was not forced", log_count("no channel to go to") == 0);
		expect("dropped: no cycle came with it", ev_count("pwr_down") == 0);
		/* the request enqueued before GO_PLAN reset the counts: one
		 * command since -- the mark of the dropped one is gone */
		expect("dropped: with the mark cleared by the dropped command, the write works again",
		       rtw_csa_tx_drop_request(&env_ifaces[0]) == _SUCCESS && csa_cmd_enq == 1);
	}
	{
		STAY_PLAN();
		env_dvobj.rfctl.csa_ch = 149;	/* a real switch is already on its way */
		expect("request: refused while a switch is on its way",
		       rtw_csa_tx_drop_request(&env_ifaces[0]) == _FAIL && ev_count("csa_cmd") == 0);
	}
	{
		STAY_PLAN();
		env_dvobj.rfctl.csa_ch = 0;	/* reach the enqueue: no switch on its way */
		csa_cmd_fail = 1;
		expect("request: a failed enqueue is reported", rtw_csa_tx_drop_request(&env_ifaces[0]) == _FAIL);
		expect("request: a failed enqueue un-marks the switch", env_dvobj.rfctl.csa_ch == 0);
		expect("request: a failed enqueue starts the frames that queued behind the mark",
		       csa_clears == 1 && xmit_scheds == 1);
		expect("request: a failed enqueue armed nothing to linger: up again works",
		       rtw_csa_tx_drop_request(&env_ifaces[0]) == _SUCCESS);
	}

	/* 17. the force the command carries, taken by the handler: it forces the
	 * no-channel tail on a switch that HAD a channel to go to -- no retune,
	 * the full drop tail -- selecting no channel itself, and the run is as
	 * quiet as the radar run: through the ending loop the switch carried an
	 * announced channel (a sentinel of every plan), which the end of the
	 * loop clears as it clears a real announcement */
	{
		GO_PLAN();
		iface_linked_sta(0);
		env_dvobj.rfctl.csa_ch = 0;	/* the request creates the switch; the fallback will find 44 */
		expect("forced: request accepted", rtw_csa_tx_drop_request(&env_ifaces[0]) == _SUCCESS);
		expect("forced: the command carries the force", csa_cmd_force == 1);
		rtw_dfs_ch_switch_hdl(&env_dvobj, csa_cmd_force);
		expect("forced: the announced channel was dropped, no retune", ev_count("tune44") == 0);
		expect("forced: the full tail ran: pause before the disconnects, cycle, wake",
		       ev_at("txpauseff") < ev_at("dis0") && ev_at("pwr_down") > ev_at("free0") &&
		       ev_at("wake_all") > ev_at("pwr_up") && frames_leaked == 0);
		expect("forced: the chip never left the stay channel", env_dvobj.oper_ch == 44);
		expect("forced: the handler said it once", log_count("no channel to go to") == 1);
		expect("forced: through the ending loop the switch carried the sentinel channel",
		       csa_ch_at_disc == CSA_TX_DROP_CH);
		expect("forced: the sentinel is cleared with the announced channel at the loop's end",
		       env_dvobj.rfctl.csa_ch == 0);
		expect("forced: the parameter read once at the decision", param_reads == 1);

		/* the next switch behaves normally again: the force was in the
		 * command object, and it went with it */
		env_dvobj.rfctl.csa_ch = 44;
		rtw_dfs_ch_switch_hdl(&env_dvobj, 0);
		expect("forced: the next switch tunes as usual", ev_count("tune44") == 1);
		expect("forced: no second forced log", log_count("no channel to go to") == 1);
		expect("forced: no second cycle", ev_count("pwr_down") == 1);

		/* the defensive half: the mark was cleared while the command
		 * waited (an interface went down and rtw_csa_ch_clear() went
		 * through) -- the handler restores it before the ending loop,
		 * so the forced run keeps the announcement's quiet */
		env_dvobj.rfctl.csa_ch = 0;
		iface_linked_sta(0);
		expect("re-marked: request accepted", rtw_csa_tx_drop_request(&env_ifaces[0]) == _SUCCESS);
		env_dvobj.rfctl.csa_ch = 0;	/* cleared while the command waited */
		csa_ch_at_disc = 0;
		rtw_dfs_ch_switch_hdl(&env_dvobj, csa_cmd_force);
		expect("re-marked: the handler restored the sentinel before the ending loop",
		       csa_ch_at_disc == CSA_TX_DROP_CH);
		expect("re-marked: forced again and cleared after, as ever",
		       log_count("no channel to go to") == 2 && env_dvobj.rfctl.csa_ch == 0);
	}

	printf("csa tx drop: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
