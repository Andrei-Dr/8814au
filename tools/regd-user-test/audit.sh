#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the places that let a user regulatory hint reach the channel plan
# stop using the rules of include/rtw_regd_user.h, or start waiting under
# RTNL (main.c tests the rules themselves):
#   1. cfg80211's notifier hands a hint of the user, and no other request, to
#      rtw_regd_follow_user(), and still rewrites the wiphy's channel flags
#      from the plan for every request;
#   2. rtw_regd_follow_user() decides by rtw_regd_user_act(), from the module
#      parameter, the EEPROM's lock, the country the user asked for last and
#      whether the driver has a plan for the country; it writes the country
#      the user asks for by rtw_regd_user_next(), only for a hint that asks
#      something new, and then lets rtw_regd_user_sync() carry it out, for
#      every hint; it queues and changes nothing itself;
#   3. rtw_regd_user_sync() asks rtw_regd_user_pending() and
#      rtw_regd_user_how(), behind a full barrier, with the state of the
#      command thread, its caller, whether the thread ever ran and whether
#      the adapter is suspended; it queues the change without waiting and
#      makes it itself only on the answer "here";
#      on the way of a hint os_dep/linux/wifi_regd.c waits for nothing and
#      takes no lock: no RTW_CMDF_WAIT_ACK, no wait for a completion, no
#      mutex, and no rtnl_lock() or wait for a work but the two of the work
#      that writes the wiphy's channel flags (tools/chplan-change-test);
#   4. where the command thread starts (rtw_start_drv_threads(), right behind
#      the wait for it), rtw_regd_user_cmdthd_started() records that it ran
#      and asks rtw_regd_user_sync() as "not the notifier";
#   5. the command (rtw_set_chplan_user_cmd()) names no plan, is never waited
#      for, and is carried out in the caller only with RTW_CMDF_DIRECTLY;
#   6. its handler (set_chplan_hdl()) takes the country the user asked for
#      last when it runs, or the plan the adapter was loaded with; a country
#      whose plan it cannot follow (none, or one that does not validate) it
#      refuses with a warning and records as settled, with a release
#      (set_chplan_user_refuse()), so that the change is not owed forever;
#      for every
#      change of the plan it writes the TX power indexes of the current
#      channel again, behind the new regulatory domain of the limits, under
#      the channel lock and only on a chip that is up; it records the country
#      as in force for the user behind that, with a release, and only for a
#      hint's command; then, for every change, it names the plan of the
#      channel set under the lock of the set, and schedules the wiphy's
#      channel flags last. Whoever writes those flags stores the plan of
#      the set they were made from behind them, with a release, as the
#      word ethtool -S reports (reg_chplan, reg_country), which is read
#      once per read of the statistics, with an acquire;
#   7. the plan the adapter was loaded with is chosen by the read of the chip
#      info (hal_com_config_channel_plan()), which writes the choice into the
#      HAL data and nothing in force, and is recorded, with no country of a
#      hint, by hal_com_record_channel_plan(), called once, by rtw_rfctl_init()
#      at probe, before the channel set is made from it; the MP test mode's
#      second read of the chip info (an efuse "update") changes nothing in
#      force. Nothing else writes the plan, the two numbers of the state or
#      the EEPROM's lock.
#
# Environment: ROOT (the driver source tree, default ../..), so that the
# negative tests can run the audit on scratch trees.
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2

audit() {
	root=$1
	bad=0
	regd=$root/os_dep/linux/wifi_regd.c
	halc=$root/hal/hal_com.c
	cmd=$root/core/rtw_cmd.c
	mlme=$root/core/rtw_mlme_ext.c
	intfs=$root/os_dep/linux/os_intfs.c
	stats=$root/include/rtw_ethtool_stats.h

	# 1. the notifier
	awk '/^static void rtw_reg_notifier\(struct wiphy \*wiphy, struct regulatory_request \*request\)$/ { p = 1; next }
	     p && /^\tcase NL80211_REGDOM_SET_BY_USER:$/ { u = NR }
	     p && /^\t\trtw_regd_follow_user\(wiphy, request->alpha2\);$/ { f = NR; nf++ }
	     p && u && !b && NR > u && /^\t\tbreak;$/ { b = NR }
	     p && /^\trtw_regd_apply_flags\(wiphy_to_dvobj\(wiphy\), wiphy\);$/ { a = NR }
	     p && /^\}/ { e = NR; exit }
	     END { exit !(u && f > u && b == f + 1 && nf == 1 && a > b && e == a + 1) }' "$regd" || {
		echo "wifi_regd.c: rtw_reg_notifier() must hand a hint of the user, and only that, to rtw_regd_follow_user(), and rewrite the channel flags last"
		bad=1
	}
	n=$(awk '/rtw_regd_follow_user\(/ { n++ } END { print n + 0 }' "$regd")
	[ "$n" = 2 ] || {
		echo "wifi_regd.c: rtw_regd_follow_user() must be called from the notifier user case only ($n uses, want its definition and one call)"
		bad=1
	}

	# 2. the hint
	awk '/^static void rtw_regd_follow_user\(struct wiphy \*wiphy, const char \*alpha2\)$/ { p = 1; next }
	     p && /^\tunsigned int user = rfctl->regd_user;$/ { u = NR }
	     p && /^\tif \(rtw_regd_alpha2_is_country\(alpha2\[0\], alpha2\[1\]\)\)$/ { c = NR }
	     p && /^\t\tent = rtw_get_chplan_from_country\(alpha2\);$/ { g = NR }
	     p && /^\tact = rtw_regd_user_act\(alpha2\[0\], alpha2\[1\], rtw_regd_user_hint != 0,$/ { r = NR }
	     p && /^\t\trtw_hal_is_disable_sw_channel_plan\(adapter\) == _TRUE, user, ent != NULL\);$/ { r2 = NR }
	     p && /^\tif \(act != RTW_REGD_USER_KEEP\) \{$/ { k = NR }
	     p && /^\t\tWRITE_ONCE\(rfctl->regd_user, rtw_regd_user_next\(act, alpha2\[0\], alpha2\[1\], user\)\);$/ { x = NR }
	     p && /regd_user(_done)? *=[^=]|WRITE_ONCE\(rfctl->regd_user/ { w++ }
	     p && /^\t\}$/ { kc = NR }
	     p && /^\trtw_regd_user_sync\(adapter, true\);$/ { s = NR; ns++ }
	     p && /rtw_set_chplan|rtw_set_country|set_chplan_hdl\(|RTW_CMDF_|cmdthd_running/ { cmds++ }
	     p && /^\}/ { e = NR; exit }
	     END { exit !(u && c > u && g == c + 1 && r > g && r2 == r + 1 && k == r2 + 1 && x > k && x < kc && w == 1 &&
			  s > kc && ns == 1 && e == s + 1 && !cmds) }' "$regd" || {
		echo "wifi_regd.c: rtw_regd_follow_user() must decide by rtw_regd_user_act(), write the country the user asks for by rtw_regd_user_next() only for a hint that asks something new, and leave the change to rtw_regd_user_sync(), for every hint"
		bad=1
	}

	# 3. how a change that is owed is carried out
	awk '/^static void rtw_regd_user_sync\(_adapter \*adapter, bool notifier\)$/ { p = 1; next }
	     p && /^\tsmp_mb\(\);$/ { m = NR }
	     p && /^\tpending = rtw_regd_user_pending\(READ_ONCE\(rfctl->regd_user\), READ_ONCE\(rfctl->regd_user_done\)\);$/ { q = NR }
	     p && /^\thow = rtw_regd_user_how\(pending, ATOMIC_READ\(&cmdpriv->cmdthd_running\) == _TRUE, notifier,$/ { h = NR }
	     p && /^\t\tREAD_ONCE\(rfctl->regd_cmdthd_seen\) != 0, adapter_to_pwrctl\(adapter\)->bInSuspend == _TRUE\);$/ { h2 = NR }
	     p && /^\tif \(how != RTW_REGD_USER_QUEUE && how != RTW_REGD_USER_HERE\)$/ { g = NR }
	     p && g && NR == g + 1 && /^\t\treturn;$/ { gr = NR }
	     p && /^\tif \(how == RTW_REGD_USER_QUEUE && test_and_set_bit\(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued\)\)$/ { ts = NR }
	     p && ts && NR == ts + 1 && /^\t\treturn;$/ { tr = NR }
	     p && /^\tif \(rtw_set_chplan_user_cmd\(adapter, how == RTW_REGD_USER_HERE \? RTW_CMDF_DIRECTLY : 0\) != _SUCCESS\) \{$/ { c = NR }
	     p && c && NR == c + 1 && /^\t\tif \(how == RTW_REGD_USER_QUEUE\)$/ { cq = NR }
	     p && cq && NR == cq + 1 && /^\t\t\tclear_bit\(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued\);$/ { cc = NR }
	     p && /rtw_set_chplan|set_chplan_hdl\(|rtw_set_country/ { nc++ }
	     p && /regd_user(_done)? *=[^=]|WRITE_ONCE/ { w++ }
	     p && /^\}/ { exit }
	     END { exit !(m && q == m + 1 && h == q + 1 && h2 == h + 1 && g == h2 + 1 && gr && ts == gr + 2 && tr && c > tr && cc && nc == 1 && !w) }' "$regd" || {
		echo "wifi_regd.c: rtw_regd_user_sync() must ask rtw_regd_user_pending() and rtw_regd_user_how() behind a full barrier, queue the change without waiting, make it itself only on the answer here, write no state, and queue none while one of a hint is queued (test_and_set_bit() of regd_user_queued; a refused command clears it)"
		bad=1
	}
	# regd_mutex guards the copies the flags are computed from, is held for a copy and the writing of the flags
	# only, and nothing that holds it waits for the command thread: its three takes are counted apart
	n=$(awk -f "$here/../strip-comments.awk" "$regd" | grep -Ev '^	_enter_critical_mutex_lock\(&rfctl->regd_mutex, NULL\);$' | grep -Ec 'RTW_CMDF_WAIT_ACK|rtw_sctx_wait|wait_for_completion|rtnl_lock|rtnl_trylock|wiphy_lock|mutex_lock|_enter_critical_mutex|msleep|rtw_msleep_os|schedule_timeout|flush_work|cancel_work_sync|rtw_set_country\(|rtw_set_channel_plan\(|rtw_set_chplan_cmd\(|(^|[^A-Za-z0-9_])(wait_event[A-Za-z_]*|_rtw_down_sema|down_interruptible|down_timeout|down|mdelay|udelay|usleep[A-Za-z_]*|ssleep|rtw_mdelay_os|rtw_usleep_os)[[:space:]]*\(')
	n2=$(awk -f "$here/../strip-comments.awk" "$regd" | grep -c '^	_enter_critical_mutex_lock(&rfctl->regd_mutex, NULL);$')
	[ "$n" = 2 ] && [ "$n2" = 3 ] || {
		echo "wifi_regd.c: $n line(s) wait, sleep or take a lock, want 2 (the rtnl_lock() of the work that writes the wiphys' channel flags and the cancel_work_sync() of its stop), and $n2 take(s) of regd_mutex, want 3 (the notifier's read of the kernel, the flags under RTNL, the flags of a wiphy's setup): cfg80211 calls the notifier under RTNL, and ops wait for the command thread under it"
		bad=1
	}
	n=$(grep -c 'rtw_regd_user_sync(' "$regd")
	[ "$n" = 3 ] || {
		echo "wifi_regd.c: rtw_regd_user_sync() must be called by the hint and by the start of the command thread only ($n uses, want its definition and two calls)"
		bad=1
	}

	# 4. the start of the command thread
	awk '/^void rtw_regd_user_cmdthd_started\(_adapter \*adapter\)$/ { p = 1; next }
	     p && /^\tclear_bit\(RTW_REGD_USER_QUEUED, &adapter_to_rfctl\(adapter\)->regd_user_queued\);$/ { cl = NR }
	     p && /^\tWRITE_ONCE\(adapter_to_rfctl\(adapter\)->regd_cmdthd_seen, 1\);$/ { s = NR }
	     p && /^\trtw_regd_user_sync\(adapter, false\);$/ { y = NR }
	     p && /^\}/ { e = NR; exit }
	     END { exit !(cl && s == cl + 1 && y == s + 1 && e == y + 1) }' "$regd" || {
		echo "wifi_regd.c: rtw_regd_user_cmdthd_started() must clear the mark of a queued command of a hint (one the stopping thread dropped), record that the command thread ran, then ask rtw_regd_user_sync() as not the notifier"
		bad=1
	}
	awk '/^u32 rtw_start_drv_threads\(_adapter \*padapter\)$/ { p = 1; next }
	     p && /_rtw_down_sema\(&padapter->cmdpriv\.start_cmdthread_sema\);/ { d = NR }
	     p && /^#ifdef CONFIG_IOCTL_CFG80211$/ && d && NR == d + 1 { i = NR }
	     p && /^\t\t\t\trtw_regd_user_cmdthd_started\(padapter\);$/ { c = NR; nc++ }
	     p && /^\}/ { exit }
	     END { exit !(d && i == d + 1 && c > i && c < i + 8 && nc == 1) }' "$intfs" || {
		echo "os_intfs.c: rtw_start_drv_threads() must call rtw_regd_user_cmdthd_started() right behind its wait for the command thread"
		bad=1
	}
	n=$(grep -rh 'rtw_regd_user_cmdthd_started(' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -c .)
	[ "$n" = 2 ] || {
		echo "rtw_regd_user_cmdthd_started() must be called where the command thread starts only ($n uses in the sources, want its definition and one call)"
		bad=1
	}

	# 5. the command
	awk '/^u8 rtw_set_chplan_user_cmd\(_adapter \*adapter, int flags\)$/ { p = 1; next }
	     p && /^\tparm->user_hint = 1;$/ { u = NR }
	     p && /^\tif \(flags & RTW_CMDF_DIRECTLY\) \{$/ { d = NR }
	     p && d && NR == d + 1 && /set_chplan_hdl\(adapter, \(u8 \*\)parm\)/ { h = NR }
	     p && /set_chplan_hdl\(/ { nh++ }
	     p && /init_h2fwcmd_w_parm_no_rsp\(cmdobj, parm, GEN_CMD_CODE\(_SetChannelPlan\)\);/ { i = NR }
	     p && /rtw_enqueue_cmd\(&adapter->cmdpriv, cmdobj\)/ { q = NR }
	     p && /RTW_CMDF_WAIT_ACK|sctx|parm->channel_plan|parm->country_ent/ { x++ }
	     p && /^\}/ { exit }
	     END { exit !(u && d > u && h && nh == 1 && i > h && q > i && !x) }' "$cmd" || {
		echo "rtw_cmd.c: rtw_set_chplan_user_cmd() must queue a command that names no plan, never wait for it, and carry it out itself only with RTW_CMDF_DIRECTLY"
		bad=1
	}

	# 6. the handler
	awk '/^u8 set_chplan_locked\(_adapter \*padapter, unsigned char \*pbuf\)$/ { p = 1; next }
	     p && /^\tif \(setChannelPlan_param->user_hint\) \{$/ { u = NR }
	     p && /^\t\tclear_bit\(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued\);$/ { qc = NR }
	     p && qc && NR == qc + 1 && /^\t\tsmp_mb__after_atomic\(\);$/ { qb = NR }
	     p && /^\t\tif \(!rtw_regd_user_pending\(user, READ_ONCE\(rfctl->regd_user_done\)\)\)$/ { ip = NR }
	     p && ip && NR == ip + 1 && /^\t\t\treturn H2C_SUCCESS;/ { ir = NR }
	     p && /^\t\tuser = READ_ONCE\(rfctl->regd_user\);$/ { r = NR }
	     p && /^\t\t\trtw_regd_code_alpha2\(user, alpha2\);$/ { a = NR }
	     p && /^\t\t\tcountry_ent = rtw_get_chplan_from_country\(alpha2\);$/ { g = NR }
	     p && g && NR == g + 1 && /^\t\t\tif \(!country_ent\)$/ { g1 = NR }
	     p && g1 && NR == g1 + 1 && /^\t\t\t\treturn set_chplan_user_refuse\(rfctl, user\);$/ { g2 = NR }
	     p && i2 && !v && /^\t\tif \(!rtw_is_channel_plan_valid\(chplan\)\)$/ { v = NR }
	     p && v && NR == v + 1 && /^\t\t\treturn set_chplan_user_refuse\(rfctl, user\);$/ { v1 = NR }
	     p && /set_chplan_user_refuse\(/ { nrf++ }
	     p && /^\t\t\tcountry_ent = rfctl->init_country_ent;$/ { i1 = NR }
	     p && /^\t\t\tchplan = rfctl->init_chplan;$/ { i2 = NR }
	     p && /^\trfctl->country_ent = country_ent;$/ { s1 = NR }
	     p && /^\trfctl->ChannelPlan = chplan;$/ { s2 = NR }
	     p && /^\trtw_txpwr_init_regd\(rfctl\);$/ { t = NR }
	     p && /^\t_enter_critical_mutex_lock\(&dvobj->setch_mutex, NULL\);$/ { l = NR }
	     p && /^\tif \(rtw_is_hw_init_completed\(padapter\)\)$/ { hw = NR }
	     p && /^\t\trtw_hal_set_tx_power_level\(padapter, GET_HAL_DATA\(padapter\)->current_channel\);$/ { pw = NR }
	     p && /rtw_hal_set_tx_power_level\(/ { npw++ }
	     p && /^\t_exit_critical_mutex\(&dvobj->setch_mutex, NULL\);$/ { ul = NR }
	     p && /^\tif \(setChannelPlan_param->user_hint\)$/ { d = NR }
	     p && /^\t\tsmp_store_release\(&rfctl->regd_user_done, user\);$/ { w = NR }
	     p && /regd_user_done/ { nd++ }
	     p && /^\trtw_regd_flags_follow\(rfctl\);$/ { ff = NR }
	     p && /^\trtw_rfctl_chset_plan\(rfctl, rtw_regd_applied\(chplan,$/ { ra = NR }
	     p && ra && NR == ra + 1 && /^\t\tcountry_ent \? rtw_regd_alpha2_code\(country_ent->alpha2\[0\], country_ent->alpha2\[1\]\) : 0\)\);$/ { rb = NR }
	     p && /reg_applied/ { nra++ }
	     p && /^#else$/ { el = NR }
	     p && /^\tsmp_store_release\(&rfctl->reg_applied, rtw_regd_applied\(chplan,$/ { rs = NR }
	     p && /^\treturn\tH2C_SUCCESS;$/ { ok = NR }
	     p && /^\}/ { exit }
	     END { exit !(u && qc > u && qb && r == qb + 1 && ip == r + 1 && ir && a > ir && g == a + 1 && g2 && i1 > g2 && i2 == i1 + 1 && v1 && nrf == 2 && s1 > v1 && s2 == s1 + 1 && t > s2 &&
			  l > t && hw == l + 1 && pw == hw + 1 && ul == pw + 1 && npw == 1 &&
			  d > ul && w == d + 1 && nd == 2 && ra > w && rb && ff > rb && el == ff + 1 && rs == el + 2 && nra == 1 && ok > rs) }' "$mlme" || {
		echo "rtw_mlme_ext.c: set_chplan_hdl() must take the country of a hint as of its run (or the loaded plan) behind clearing the mark of its queued command and a barrier, do nothing when no change is owed any more (rtw_regd_user_pending()), refuse one whose plan it cannot follow by set_chplan_user_refuse() (no plan; a plan that does not validate), write the TX power indexes of the current channel again behind rtw_txpwr_init_regd() under the channel lock on a chip that is up, record the country for a hint behind that with a release, then name the plan of the channel set, and schedule the wiphy's channel flags last (without a wiphy: report the plan itself)"
		bad=1
	}
	awk '/^static u8 set_chplan_user_refuse\(struct rf_ctl_t \*rfctl, unsigned int user\)$/ { p = 1; next }
	     p && /^\tRTW_WARN\(/ { w = NR }
	     p && /^\tsmp_store_release\(&rfctl->regd_user_done, user\);$/ { s = NR }
	     p && /regd_user_done/ { nd++ }
	     p && /^\treturn H2C_PARAMETERS_ERROR;$/ { r = NR }
	     p && /^\}/ { exit }
	     END { exit !(w && s > w && nd == 1 && r > s) }' "$mlme" || {
		echo "rtw_mlme_ext.c: set_chplan_user_refuse() must warn, record the country as settled with a release, and fail the command"
		bad=1
	}
	n=$(grep -c '^RTW_STAT(reg_chplan, gauge, device, code, policy, rtw_regd_applied_chplan(reg))	' "$stats")
	n2=$(grep -c '^RTW_STAT(reg_country, gauge, device, code, policy, rtw_regd_applied_country(reg))	' "$stats")
	n3=$(grep -c '^	unsigned int reg = smp_load_acquire(&adapter_to_rfctl(self)->reg_applied);$' "$intfs")
	[ "$n" = 1 ] && [ "$n2" = 1 ] && [ "$n3" = 1 ] || {
		echo "ethtool -S must report reg_chplan and reg_country in the unit code, from the one word that is written behind the wiphy's flags, read once per read of the statistics with an acquire (rows $n and $n2 of 1 each, reads $n3 of 1)"
		bad=1
	}

	n=$(grep -rh 'regd_user_queued' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))' | grep -c .)
	n2=$(grep -rhE '(test_and_set_bit|clear_bit)\(RTW_REGD_USER_QUEUED, ' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -c .)
	[ "$n" = 4 ] && [ "$n2" = 4 ] || {
		echo "the mark of a queued command of a hint must be set by rtw_regd_user_sync() and cleared by its refusal, the start of the command thread and the handler only ($n uses of regd_user_queued, $n2 bit operations, want 4 each)"
		bad=1
	}

	# 7. the plan the adapter was loaded with, and the writers of the state
	awk '/^void hal_com_record_channel_plan\(PADAPTER padapter\)$/ { p = 1 }
	     p && /^\tconst struct country_chplan \*country_ent = pHalData->chplan_load_country_ent;$/ { l1 = NR }
	     p && /^\tu8 chplan = pHalData->chplan_load;$/ { l2 = NR }
	     p && /^\trfctl->country_ent = country_ent;$/ { a = NR }
	     p && /^\trfctl->ChannelPlan = chplan;$/ { b = NR }
	     p && /^\trfctl->init_country_ent = country_ent;$/ { c = NR }
	     p && /^\trfctl->init_chplan = chplan;$/ { d = NR }
	     p && /^\trfctl->regd_user = 0;$/ { e = NR }
	     p && /^\trfctl->regd_user_done = 0;$/ { f = NR }
	     p && /^\trfctl->reg_applied = rtw_regd_applied\(chplan,$/ { g = NR }
	     p && g && NR == g + 1 && /^\t\tcountry_ent \? rtw_regd_alpha2_code\(country_ent->alpha2\[0\], country_ent->alpha2\[1\]\) : 0\);$/ { h = NR }
	     p && /^\trfctl->reg_plan = rfctl->reg_applied;$/ { rp = NR }
	     p && /^\tpHalData->bDisableSWChannelPlan = pHalData->chplan_load_by_hw;$/ { hw = NR }
	     p && /^\}/ { exit }
	     END { exit !(l1 && l2 == l1 + 1 && a > l2 && b == a + 1 && c > b && d == c + 1 && e == d + 1 && f == e + 1 && g == f + 1 && h && rp > h && hw > rp) }' "$halc" || {
		echo "hal_com.c: hal_com_record_channel_plan() must record the plan the read of the chip info chose as the plan in force and the one a hint of \"00\" brings back, with no country of a hint asked for or in force, and the EEPROM's lock"
		bad=1
	}
	awk '/^void hal_com_config_channel_plan\($/ { p = 1 }
	     p && /rfctl|bDisableSWChannelPlan/ { w++ }
	     p && /^\tpHalData->chplan_load_country_ent = country_ent;$/ { a = NR }
	     p && /^\tpHalData->chplan_load = chplan;$/ { b = NR }
	     p && /^\tpHalData->chplan_load_by_hw = force_hw_chplan;$/ { c = NR }
	     p && /^\}/ { e = NR; exit }
	     END { exit !(!w && a && b == a + 1 && c == b + 1 && e == c + 1) }' "$halc" || {
		echo "hal_com.c: hal_com_config_channel_plan() must only choose: the plan, its country and the EEPROM's lock into the HAL data, last, and nothing in force"
		bad=1
	}
	awk '/^void rtw_rfctl_init\(_adapter \*adapter\)$/ { p = 1 }
	     p && /^\thal_com_record_channel_plan\(adapter\);$/ { r = NR }
	     p && /^\trfctl->max_chan_nums = init_channel_set\(adapter, rfctl->ChannelPlan, rfctl->channel_set\);$/ { s = NR }
	     p && /^\}/ { exit }
	     END { exit !(r && s > r) }' "$mlme" || {
		echo "rtw_mlme_ext.c: rtw_rfctl_init() must record the plan the adapter is loaded with before it makes the channel set from it"
		bad=1
	}
	n=$(grep -rhE 'hal_com_record_channel_plan\(' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Evc '^[[:space:]]*(/\*|\*([[:space:]/]|$))|^void hal_com_record_channel_plan\(PADAPTER padapter\)$')
	n2=$(grep -rhE 'rtw_rfctl_init\(' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Evc '^[[:space:]]*(/\*|\*([[:space:]/]|$))|^void rtw_rfctl_init\(_adapter \*adapter\)$')
	n3=$(grep -rhE 'bDisableSWChannelPlan[[:space:]]*=[^=]' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Evc '^[[:space:]]*(/\*|\*([[:space:]/]|$))')
	[ "$n" = 1 ] && [ "$n2" = 1 ] && [ "$n3" = 1 ] || {
		echo "the plan of load time must be recorded once, at probe: hal_com_record_channel_plan() called $n times (want 1, by rtw_rfctl_init()), rtw_rfctl_init() $n2 (want 1, by rtw_init_drv_sw()), the EEPROM's lock written in $n3 places (want 1, the record)"
		bad=1
	}
	n=$(grep -rhE '(init_country_ent|init_chplan)[[:space:]]*=[^=]' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Evc '^[[:space:]]*(/\*|\*([[:space:]/]|$))')
	[ "$n" = 2 ] || {
		echo "the plan the adapter was loaded with is written in $n places, want 2 (both in hal_com_record_channel_plan())"
		bad=1
	}
	n=$(grep -rhE '(regd_user(_done)?[[:space:]]*=[^=]|WRITE_ONCE\([^,]*regd_user(_done)?,|smp_store_release\(&[^,]*regd_user(_done)?,)' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Evc '^[[:space:]]*(/\*|\*([[:space:]/]|$))|unsigned int user = rfctl->regd_user;|user = READ_ONCE\(rfctl->regd_user\);')
	[ "$n" = 5 ] || {
		echo "the state of the user hints is written in $n places, want 5 (both numbers in hal_com_record_channel_plan(), the country asked for in rtw_regd_follow_user(), the country in force in set_chplan_hdl(), a refused country in set_chplan_user_refuse())"
		bad=1
	}
	n=$(grep -rhE 'reg_applied[[:space:]]*=[^=]|WRITE_ONCE\([^,]*reg_applied,|smp_store_release\(&[^,]*reg_applied,' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Evc '^[[:space:]]*(/\*|\*([[:space:]/]|$))|unsigned int reg = READ_ONCE')
	[ "$n" = 3 ] || {
		echo "what ethtool -S reports of the plan is written in $n places, want 3 (hal_com_record_channel_plan(), rtw_regd_apply_flags(), and set_chplan_hdl() in a build without a wiphy)"
		bad=1
	}
	n=$(grep -rhE 'reg_plan[[:space:]]*=[^=]' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Evc '^[[:space:]]*(/\*|\*([[:space:]/]|$))')
	[ "$n" = 3 ] || {
		echo "the plan of the channel set is written in $n places, want 3 (hal_com_record_channel_plan(), rtw_rfctl_chset_plan(), and rtw_rfctl_chset_publish(), which unnames it with the set)"
		bad=1
	}
	awk '/^void rtw_rfctl_chset_plan\(struct rf_ctl_t \*rfctl, u32 plan\)$/ { p = 1; next }
	     p && /^\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);$/ { l = NR }
	     p && /^\trfctl->reg_plan = plan;$/ { w = NR }
	     p && /^\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);$/ { u = NR }
	     p && /^\}/ { exit }
	     END { exit !(l && w == l + 1 && u == w + 1) }' "$mlme" &&
	awk '/^void rtw_rfctl_chset_publish\(struct rf_ctl_t \*rfctl, struct rtw_chset_gen \*gen\)$/ { p = 1; next }
	     p && /^\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);$/ { l = NR }
	     p && /^\t_rtw_memcpy\(rfctl->channel_set, gen->set, sizeof\(rfctl->channel_set\)\);$/ { c = NR }
	     p && /^\trfctl->reg_plan = RTW_REGD_PLAN_UNNAMED;/ { w = NR }
	     p && /^\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);$/ { u = NR }
	     p && /^\}/ { exit }
	     END { exit !(l && c > l && w > l && u > c && u > w) }' "$mlme" &&
	awk '/^u8 rtw_rfctl_chset_snapshot_plan\(struct rf_ctl_t \*rfctl, RT_CHANNEL_INFO \*out, u32 \*plan\)$/ { p = 1; next }
	     p && /^\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);$/ { l = NR }
	     p && /^\t_rtw_memcpy\(out, rfctl->channel_set, sizeof\(rfctl->channel_set\)\);$/ { c = NR }
	     p && /^\t\*plan = rfctl->reg_plan;$/ { r = NR }
	     p && /^\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);$/ { u = NR }
	     p && /^\}/ { exit }
	     END { exit !(l && c > l && r > l && u > c && u > r) }' "$mlme" || {
		echo "rtw_mlme_ext.c: the plan of the channel set must be written, unnamed with each new set, and read together with the set, under the lock of the set"
		bad=1
	}
	awk '/^static void rtw_regd_apply_flags\(struct dvobj_priv \*dvobj, struct wiphy \*self\)$/ { p = 1; next }
	     p && /^\tnum = rtw_rfctl_chset_snapshot_plan\(rfctl, rfctl->regd_set, &plan\);$/ { s = NR }
	     p && /^\t\trtw_regd_flags_write\(wiphys\[i\], rfctl, num\);$/ { f = NR }
	     p && /^\t_exit_critical_mutex\(&rfctl->regd_mutex, NULL\);$/ { x = NR }
	     p && /^\tif \(rtw_regd_plan_named\(plan\)\)$/ { g = NR }
	     p && /^\t\tsmp_store_release\(&rfctl->reg_applied, plan\);$/ { r = NR }
	     p && /reg_applied/ { nra++ }
	     p && /^\}/ { e = NR; exit }
	     END { exit !(s && f > s && x > f && g > x && r == g + 1 && e == r + 1 && nra == 1) }' "$regd" || {
		echo "wifi_regd.c: rtw_regd_apply_flags() must take the channel set and its plan as one copy and store the plan for ethtool -S as its last step, behind the flags of every wiphy, with a release, and only a named one"
		bad=1
	}
	n=$(awk '/^static void rtw_regd_apply_flags_setup\(struct wiphy \*wiphy\)$/ { p = 1; next }
	     p && /reg_applied|reg_plan|snapshot_plan/ { n++ }
	     p && /^\}/ { exit }
	     END { print n + 0 }' "$regd")
	[ "$n" = 0 ] || {
		echo "wifi_regd.c: the flags of a wiphy's setup (rtw_regd_apply_flags_setup()) must report no plan for ethtool -S ($n line(s))"
		bad=1
	}
	n=$(grep -rhE 'regd_cmdthd_seen' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Evc '^[[:space:]]*(/\*|\*([[:space:]/]|$))')
	[ "$n" = 2 ] || {
		echo "regd_cmdthd_seen is used in $n places, want 2 (set where the command thread starts, read by rtw_regd_user_sync())"
		bad=1
	}

	# 8. the module parameter takes 0 or 1
	awk '/^static int rtw_regd_user_hint_set\(const char \*val, const struct kernel_param \*kp\)$/ { p = 1; next }
	     p && /^\tif \(!rtw_regd_user_hint_valid\(v\)\)$/ { c = NR }
	     p && c && NR == c + 1 && /^\t\treturn -EINVAL;$/ { r = NR }
	     p && /^\tWRITE_ONCE\(\*\(int \*\)kp->arg, \(int\)v\);$/ { w = NR }
	     p && /^\}/ { exit }
	     END { exit !(c && r && w > r) }' "$intfs" || {
		echo "os_intfs.c: a write of rtw_regd_user_hint must be refused unless rtw_regd_user_hint_valid() takes the value, before anything is stored"
		bad=1
	}
	n=$(grep -c '^module_param_cb(rtw_regd_user_hint, &rtw_regd_user_hint_ops, &rtw_regd_user_hint, 0644);$' "$intfs")
	n2=$(grep -c '^	\.set = rtw_regd_user_hint_set,$' "$intfs")
	[ "$n" = 1 ] && [ "$n2" = 1 ] || {
		echo "os_intfs.c: rtw_regd_user_hint must be a parameter whose writes go through rtw_regd_user_hint_set() ($n declarations, $n2 setters, want 1 each)"
		bad=1
	}

	# 9. the plan's own fields have two writers each: the choice at load time and the handler of a change
	n=$(grep -rhE 'rfctl->(ChannelPlan|country_ent)[[:space:]]*=[^=]' "$root/core" "$root/os_dep" "$root/hal" 2>/dev/null | grep -Evc '^[[:space:]]*(/\*|\*([[:space:]/]|$))')
	[ "$n" = 4 ] || {
		echo "the channel plan and its country are written in $n places, want 4 (both in hal_com_config_channel_plan() and in set_chplan_hdl()): a third writer would leave what a hint of 00 brings back, and what ethtool -S reports, behind"
		bad=1
	}

	return $bad
}

# Negative tests: each plants one defect in a scratch tree; the audit must fail.
selftest() {
	tmp=$here/audit.tmp
	fail=0 total=0
	files="os_dep/linux/wifi_regd.c hal/hal_com.c core/rtw_cmd.c core/rtw_mlme_ext.c os_dep/linux/os_intfs.c include/rtw_ethtool_stats.h os_dep/linux/ioctl_linux.c"

	fresh() {
		rm -rf "$tmp" && mkdir -p "$tmp/os_dep/linux" "$tmp/hal" "$tmp/core" "$tmp/include" || exit 2
		for f in $files; do
			cp "$here/../../$f" "$tmp/$f" || exit 2
		done
	}

	neg() { # neg <name> <file> <perl substitution over the whole file>
		total=$((total + 1))
		fresh
		perl -0pi -e "$3" "$tmp/$2"
		if cmp -s "$here/../../$2" "$tmp/$2"; then
			echo "STALE    $1: the pattern does not match $2"
			fail=$((fail + 1))
		elif audit "$tmp" >/dev/null 2>&1; then
			echo "MISSED   $1"
			fail=$((fail + 1))
		else
			echo "caught   $1"
		fi
	}

	fresh
	audit "$tmp" >/dev/null 2>&1 || { echo "the audit fails on an unchanged scratch tree"; rm -rf "$tmp"; exit 2; }

	r=os_dep/linux/wifi_regd.c
	neg "a hint of the user is dropped again" $r 's/\t\trtw_regd_follow_user\(wiphy, request->alpha2\);\n//'
	neg "a hint goes to the vendor set-country, which waits for the command thread" $r 's/\t\trtw_regd_follow_user\(wiphy, request->alpha2\);/\t\trtw_set_country(wiphy_to_adapter(wiphy), request->alpha2);/'
	neg "the core requests change the plan too" $r 's/(\t\tRTW_INFO\("%s: %s\\n", __func__, "NL80211_REGDOM_SET_BY_CORE"\);\n)/$1\t\trtw_regd_follow_user(wiphy, request->alpha2);\n/'
	neg "the notifier no longer rewrites the channel flags" $r 's/\n\trtw_regd_apply_flags\(wiphy_to_dvobj\(wiphy\), wiphy\);\n\}\n\n#if \(LINUX_VERSION_CODE < KERNEL_VERSION\(3, 9, 0\)\)/\n}\n\n#if (LINUX_VERSION_CODE < KERNEL_VERSION(3, 9, 0))/'
	neg "the module parameter is not asked" $r 's/rtw_regd_user_hint != 0,/true,/'
	neg "the EEPROM lock is not asked" $r 's/rtw_hal_is_disable_sw_channel_plan\(adapter\) == _TRUE, user, ent != NULL\);/false, user, ent != NULL);/'
	neg "the country the user asked for last is not asked" $r 's/== _TRUE, user, ent != NULL\);/== _TRUE, 0, ent != NULL);/'
	neg "a country without a plan counts as known" $r 's/== _TRUE, user, ent != NULL\);/== _TRUE, user, true);/'
	neg "the country the user asks for is not recorded" $r 's/\t\tWRITE_ONCE\(rfctl->regd_user, rtw_regd_user_next\(act, alpha2\[0\], alpha2\[1\], user\)\);\n//'
	neg "the country the user asks for is recorded without the rule" $r 's/WRITE_ONCE\(rfctl->regd_user, rtw_regd_user_next\(act, alpha2\[0\], alpha2\[1\], user\)\);/WRITE_ONCE(rfctl->regd_user, rtw_regd_alpha2_code(alpha2[0], alpha2[1]));/'
	neg "the country is recorded for a hint that asks nothing" $r 's/\tif \(act != RTW_REGD_USER_KEEP\) \{\n/\t{\n/'
	neg "the country is recorded behind the change, where a command that ran already would miss it" $r 's/(\t\tWRITE_ONCE\(rfctl->regd_user, rtw_regd_user_next\(act, alpha2\[0\], alpha2\[1\], user\)\);\n)(.*?)(\trtw_regd_user_sync\(adapter, true\);\n)/$2$3\tif (act != RTW_REGD_USER_KEEP)\n$1/s'
	neg "the hint records the country as in force itself" $r 's/(\t\tWRITE_ONCE\(rfctl->regd_user, rtw_regd_user_next\(act, alpha2\[0\], alpha2\[1\], user\)\);\n)/$1\t\trfctl->regd_user_done = rfctl->regd_user;\n/'
	neg "a hint that asks nothing new no longer tries a change that is owed" $r 's/\n\trtw_regd_user_sync\(adapter, true\);\n\}/\n\tif (act != RTW_REGD_USER_KEEP)\n\t\trtw_regd_user_sync(adapter, true);\n}/'
	neg "the hint queues the plan itself, with a wait" $r 's/(\n\trtw_regd_user_sync\(adapter, true\);\n\})/\n\trtw_set_chplan_cmd(adapter, RTW_CMDF_WAIT_ACK, rfctl->init_chplan, 1);$1/'
	neg "the hint counts as the start of the thread" $r 's/\trtw_regd_user_sync\(adapter, true\);/\trtw_regd_user_sync(adapter, false);/'
	neg "the change is waited for under RTNL" $r 's/how == RTW_REGD_USER_HERE \? RTW_CMDF_DIRECTLY : 0\)/how == RTW_REGD_USER_HERE ? RTW_CMDF_DIRECTLY : RTW_CMDF_WAIT_ACK)/'
	neg "the change is always made in the caller, across a scan" $r 's/how == RTW_REGD_USER_HERE \? RTW_CMDF_DIRECTLY : 0\)/RTW_CMDF_DIRECTLY)/'
	neg "a change that is to wait is made in the caller" $r 's/\tif \(how != RTW_REGD_USER_QUEUE && how != RTW_REGD_USER_HERE\)\n\t\treturn;\n/\tif (how == RTW_REGD_USER_NOTHING)\n\t\treturn;\n/'
	neg "the state of the thread is read ahead of the barrier" $r 's/\tsmp_mb\(\);\n(\tpending = [^\n]*\n\thow = [^\n]*\n[^\n]*\n)/$1\tsmp_mb();\n/'
	neg "no barrier between the write and the reads" $r 's/\tsmp_mb\(\);\n//'
	neg "whether the thread ever ran is not asked" $r 's/READ_ONCE\(rfctl->regd_cmdthd_seen\) != 0, adapter_to_pwrctl/false, adapter_to_pwrctl/'
	neg "the suspend is not asked" $r 's/adapter_to_pwrctl\(adapter\)->bInSuspend == _TRUE\);/false);/'
	neg "the caller is not asked" $r 's/== _TRUE, notifier,\n/== _TRUE, true,\n/'
	neg "the notifier takes RTNL again" $r 's/(\tif \(act != RTW_REGD_USER_KEEP\) \{\n)/\trtnl_lock();\n$1/'
	neg "the notifier sleeps until the plan is applied" $r 's/(\n\trtw_regd_user_sync\(adapter, true\);\n\})/$1\n\nstatic void wait_a_bit(void)\n{\n\trtw_msleep_os(100);\n}/'
	neg "the start of the thread does not record that it ran" $r 's/\tWRITE_ONCE\(adapter_to_rfctl\(adapter\)->regd_cmdthd_seen, 1\);\n//'
	neg "the start of the thread counts as the notifier" $r 's/\trtw_regd_user_sync\(adapter, false\);/\trtw_regd_user_sync(adapter, true);/'
	neg "the start of the thread asks before it records that the thread ran" $r 's/(\tWRITE_ONCE\(adapter_to_rfctl\(adapter\)->regd_cmdthd_seen, 1\);\n)(\trtw_regd_user_sync\(adapter, false\);\n)/$2$1/'
	neg "a hint queues a command while one of a hint is queued" $r 's/\t\/\* a command queued already[^\n]*\n\tif \(how == RTW_REGD_USER_QUEUE && test_and_set_bit\(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued\)\)\n\t\treturn;\n//'
	neg "a change made in the notifier sets the mark" $r 's/\tif \(how == RTW_REGD_USER_QUEUE && test_and_set_bit\(/\tif (test_and_set_bit(/'
	neg "a refused command leaves the mark set" $r 's/\t\tif \(how == RTW_REGD_USER_QUEUE\)\n\t\t\tclear_bit\(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued\);\n//'
	neg "the start of the thread keeps the mark of a dropped command" $r 's/\t\/\* a command of a hint the thread dropped[^\n]*\n\tclear_bit\(RTW_REGD_USER_QUEUED, &adapter_to_rfctl\(adapter\)->regd_user_queued\);\n//'
	neg "the start of the thread clears the mark behind its ask" $r 's/(\tclear_bit\(RTW_REGD_USER_QUEUED, &adapter_to_rfctl\(adapter\)->regd_user_queued\);\n)(\tWRITE_ONCE\(adapter_to_rfctl\(adapter\)->regd_cmdthd_seen, 1\);\n\trtw_regd_user_sync\(adapter, false\);\n)/$2$1/'

	i=os_dep/linux/os_intfs.c
	neg "the start of the command thread queues nothing that is owed" $i 's/#ifdef CONFIG_IOCTL_CFG80211\n(\t\t\t\t\/\*\n(\t\t\t\t \*[^\n]*\n)+)\t\t\t\trtw_regd_user_cmdthd_started\(padapter\);\n#endif\n//'
	neg "what is owed is queued before the thread runs" $i 's/(\t\t\telse \{\n)(\t\t\t\t_rtw_down_sema\(&padapter->cmdpriv\.start_cmdthread_sema\);[^\n]*\n)(#ifdef CONFIG_IOCTL_CFG80211\n(?:\t\t\t\t[^\n]*\n)+#endif\n)/$1$3$2/'

	c=core/rtw_cmd.c
	neg "the command of a hint names a plan" $c 's/\tparm->user_hint = 1;\n/\tparm->channel_plan = adapter_to_rfctl(adapter)->init_chplan;\n/'
	neg "the command of a hint is waited for" $c 's/(\tinit_h2fwcmd_w_parm_no_rsp\(cmdobj, parm, GEN_CMD_CODE\(_SetChannelPlan\)\);\n)(\n\t\/\* frees the command when it does not take it \*\/)/$1\tif (flags \& RTW_CMDF_WAIT_ACK)\n\t\tcmdobj->sctx = NULL;\n$2/'
	neg "the command of a hint is always carried out in the caller" $c 's/(u8 rtw_set_chplan_user_cmd\(_adapter \*adapter, int flags\)\n.*?)\tif \(flags & RTW_CMDF_DIRECTLY\) \{/$1\tif (1) {/s'

	m=core/rtw_mlme_ext.c
	neg "the handler of a hint keeps the mark" $m 's/\t\tclear_bit\(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued\);\n//'
	neg "the handler of a hint reads the country before it clears the mark" $m 's/(\t\tclear_bit\(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued\);\n\t\tsmp_mb__after_atomic\(\);\n)(\t\tuser = READ_ONCE\(rfctl->regd_user\);\n)/$2$1/'
	neg "no barrier between the clear of the mark and the read of the country" $m 's/(\t\tclear_bit\(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued\);\n)\t\tsmp_mb__after_atomic\(\);\n/$1/'
	neg "a command with nothing owed puts the plan in force again" $m 's/\t\tif \(!rtw_regd_user_pending\(user, READ_ONCE\(rfctl->regd_user_done\)\)\)\n\t\t\treturn H2C_SUCCESS;[^\n]*\n//'
	neg "a command with nothing owed fails" $m 's/(\t\tif \(!rtw_regd_user_pending\(user, READ_ONCE\(rfctl->regd_user_done\)\)\)\n)\t\t\treturn H2C_SUCCESS;/$1\t\t\treturn H2C_PARAMETERS_ERROR;/'
	neg "the mark is cleared by another function" $m 's/\z/\nvoid rtw_regd_user_unmark(struct rf_ctl_t *rfctl)\n{\n\tclear_bit(RTW_REGD_USER_QUEUED, &rfctl->regd_user_queued);\n}\n/'
	neg "the handler takes the country as of the time the command was queued" $m 's/\t\tuser = READ_ONCE\(rfctl->regd_user\);\n/\t\tuser = setChannelPlan_param->channel_plan;\n/'
	neg "no country asked for brings back no plan" $m 's/\t\t\tcountry_ent = rfctl->init_country_ent;\n\t\t\tchplan = rfctl->init_chplan;\n//'
	neg "the loaded plan comes back without its country" $m 's/\t\t\tcountry_ent = rfctl->init_country_ent;\n//'
	neg "the TX power is not written again with the plan" $m 's/\t_enter_critical_mutex_lock\(&dvobj->setch_mutex, NULL\);\n\tif \(rtw_is_hw_init_completed\(padapter\)\)\n\t\trtw_hal_set_tx_power_level\(padapter, GET_HAL_DATA\(padapter\)->current_channel\);\n\t_exit_critical_mutex\(&dvobj->setch_mutex, NULL\);\n//'
	neg "the TX power is written outside the channel lock" $m 's/\t_enter_critical_mutex_lock\(&dvobj->setch_mutex, NULL\);\n(\tif \(rtw_is_hw_init_completed\(padapter\)\)\n\t\trtw_hal_set_tx_power_level\(padapter, GET_HAL_DATA\(padapter\)->current_channel\);\n)\t_exit_critical_mutex\(&dvobj->setch_mutex, NULL\);\n/$1/'
	neg "the TX power is written to a chip that is not up" $m 's/\tif \(rtw_is_hw_init_completed\(padapter\)\)\n(\t\trtw_hal_set_tx_power_level\(padapter, GET_HAL_DATA\(padapter\)->current_channel\);\n)/$1/'
	neg "the TX power is written ahead of the new domain of the limits" $m 's/(#if CONFIG_TXPWR_LIMIT\n\trtw_txpwr_init_regd\(rfctl\);\n#endif\n)(.*?)(\t_enter_critical_mutex_lock\(&dvobj->setch_mutex, NULL\);\n\tif \(rtw_is_hw_init_completed\(padapter\)\)\n\t\trtw_hal_set_tx_power_level\(padapter, GET_HAL_DATA\(padapter\)->current_channel\);\n\t_exit_critical_mutex\(&dvobj->setch_mutex, NULL\);\n)/$3$1$2/s'
	neg "the TX power is written for another channel than the chip is on" $m 's/rtw_hal_set_tx_power_level\(padapter, GET_HAL_DATA\(padapter\)->current_channel\);/rtw_hal_set_tx_power_level(padapter, padapter->mlmeextpriv.cur_channel);/'
	neg "the country is not recorded as in force" $m 's/\tif \(setChannelPlan_param->user_hint\)\n\t\tsmp_store_release\(&rfctl->regd_user_done, user\);\n//'
	neg "a plan set through another interface of the driver counts as the user country" $m 's/\tif \(setChannelPlan_param->user_hint\)\n(\t\tsmp_store_release\(&rfctl->regd_user_done, user\);\n)/$1/'
	neg "the country is recorded as in force before the plan is" $m 's/(\tif \(!rtw_is_channel_plan_valid\(chplan\)\)\n\t\treturn H2C_PARAMETERS_ERROR;\n)(.*?)(\tif \(setChannelPlan_param->user_hint\)\n\t\tsmp_store_release\(&rfctl->regd_user_done, user\);\n)/$3$1$2/s'
	neg "the plan of the channel set is named before the power follows it" $m 's/(\tif \(!rtw_is_channel_plan_valid\(chplan\)\)\n\t\treturn H2C_PARAMETERS_ERROR;\n)(.*?)(\t\/\* the plan the channel set in force belongs to[^\n]*\n\trtw_rfctl_chset_plan\(rfctl, [^\n]*\n[^\n]*\n)/$1$3$2/s'
	neg "the plan of the channel set is not named after a change" $m 's/\t\/\* the plan the channel set in force belongs to[^\n]*\n\trtw_rfctl_chset_plan\(rfctl, [^\n]*\n[^\n]*\n//'
	neg "the plan is named only for the changes a hint makes" $m 's/(\t\/\* the plan the channel set in force belongs to[^\n]*\n)(\trtw_rfctl_chset_plan\(rfctl,)/$1\tif (setChannelPlan_param->user_hint)\n$2/'
	neg "the plan is named without its country" $m 's/(\trtw_rfctl_chset_plan\(rfctl, rtw_regd_applied\(chplan,\n)\t\tcountry_ent \? rtw_regd_alpha2_code\(country_ent->alpha2\[0\], country_ent->alpha2\[1\]\) : 0\)\);/$1\t\t0));/'
	neg "the handler reports the plan itself while the wiphy\x27s flags are still to come" $m 's/#else\n(\t\/\* no wiphy:[^\n]*\n\tsmp_store_release\(&rfctl->reg_applied, [^\n]*\n[^\n]*\n)#endif\n/#endif\n$1/'
	neg "the plan of the channel set is named outside the lock of the set" $m 's/(void rtw_rfctl_chset_plan\(struct rf_ctl_t \*rfctl, u32 plan\)\n\{\n\t_irqL irqL;\n\n)\t_enter_critical_bh\(&rfctl->chset_lock, &irqL\);\n(\trfctl->reg_plan = plan;\n)\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n/$1$2/'
	neg "the flag writer takes the plan after it let go of the set" $m 's/(\t\*plan = rfctl->reg_plan;\n)(\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n)/$2$1/'
	neg "the flag writer does not report the plan" $r 's/\tsmp_store_release\(&rfctl->reg_applied, plan\);\n//'
	neg "the flag writer reports the plan before it wrote the flags" $r 's/(\tnum = rtw_rfctl_chset_snapshot_plan\(rfctl, rfctl->regd_set, &plan\);\n)(.*?)(\tsmp_store_release\(&rfctl->reg_applied, plan\);\n)/$1$3$2/s'
	neg "the flag writer reports the plan with a plain store" $r 's/\tsmp_store_release\(&rfctl->reg_applied, plan\);/\tWRITE_ONCE(rfctl->reg_applied, plan);/'
	neg "the flag writer reports the plan under regd_mutex" $r 's/(\t_exit_critical_mutex\(&rfctl->regd_mutex, NULL\);\n)\n(\tif \(rtw_regd_plan_named\(plan\)\)\n\t\tsmp_store_release\(&rfctl->reg_applied, plan\);\n)/$2$1/'
	neg "the flag writer reports the plan behind each wiphy, before the last one" $r 's/(\tfor \(i = 0; i < n; i\+\+\)\n)(\t\trtw_regd_flags_write\(wiphys\[i\], rfctl, num\);\n)/$1\t{\n$2\t\tif (rtw_regd_plan_named(plan))\n\t\t\tsmp_store_release(&rfctl->reg_applied, plan);\n\t}\n/'
	neg "regd_mutex is taken a fourth time" $r 's/(void rtw_regd_flags_follow\(struct rf_ctl_t \*rfctl\)\n\{\n)/$1\t_enter_critical_mutex_lock(&rfctl->regd_mutex, NULL);\n\t_exit_critical_mutex(&rfctl->regd_mutex, NULL);\n/'
	neg "regd_mutex is taken by a wait a signal breaks" $r 's/(\n)\t_enter_critical_mutex_lock\(&rfctl->regd_mutex, NULL\);\n(\trtw_regd_kernel_read\(wiphy, request->initiator\);\n)/$1\tif (_enter_critical_mutex(&rfctl->regd_mutex, NULL))\n\t\treturn;\n$2/'
	neg "the setup of a wiphy reports a plan before its registration" $r 's/(\trtw_regd_flags_write\(wiphy, rfctl, num\);\n\t_exit_critical_mutex\(&rfctl->regd_mutex, NULL\);\n)/$1\tsmp_store_release(&rfctl->reg_applied, rfctl->reg_plan);\n/'
	neg "the country is recorded as in force with a plain store" $m 's/\t\tsmp_store_release\(&rfctl->regd_user_done, user\);/\t\tWRITE_ONCE(rfctl->regd_user_done, user);/'
	neg "the wiphy's channel flags are scheduled before the power is written" $m 's/(\t_enter_critical_mutex_lock\(&dvobj->setch_mutex, NULL\);\n)(.*?)\trtw_regd_flags_follow\(rfctl\);\n/\trtw_regd_flags_follow(rfctl);\n$1$2/s'
	neg "the country in force is the one asked for when it is recorded, not the one applied" $m 's/\t\tsmp_store_release\(&rfctl->regd_user_done, user\);/\t\tsmp_store_release(&rfctl->regd_user_done, READ_ONCE(rfctl->regd_user));/'
	neg "a country the driver has no plan for stays owed" $m 's/\t\t\t\treturn set_chplan_user_refuse\(rfctl, user\);/\t\t\t\treturn H2C_PARAMETERS_ERROR;/'
	neg "a plan of the user's country that does not validate stays owed" $m 's/(\t\tif \(!rtw_is_channel_plan_valid\(chplan\)\)\n)\t\t\treturn set_chplan_user_refuse\(rfctl, user\);/$1\t\t\treturn H2C_PARAMETERS_ERROR;/'
	neg "a refused country is not recorded as settled" $m 's/\tsmp_store_release\(&rfctl->regd_user_done, user\);\n(\treturn H2C_PARAMETERS_ERROR;)/$1/'
	neg "a refused country is recorded as settled with a plain store" $m 's/\n\tsmp_store_release\(&rfctl->regd_user_done, user\);\n(\treturn H2C_PARAMETERS_ERROR;)/\n\tWRITE_ONCE(rfctl->regd_user_done, user);\n$1/'
	neg "a refused country leaves no line in the log" $m 's/(static u8 set_chplan_user_refuse\(struct rf_ctl_t \*rfctl, unsigned int user\)\n\{\n.*?)\tRTW_WARN\(.*?\);\n/$1/s'

	neg "the parameter takes any number" $i 's/\tif \(!rtw_regd_user_hint_valid\(v\)\)\n\t\treturn -EINVAL;\n//'
	neg "a value that is refused is stored first" $i 's/(\tif \(!rtw_regd_user_hint_valid\(v\)\)\n\t\treturn -EINVAL;\n)(\tWRITE_ONCE\(\*\(int \*\)kp->arg, \(int\)v\);\n)/$2$1/'
	neg "the parameter is a plain int again, which takes any number" $i 's/module_param_cb\(rtw_regd_user_hint, &rtw_regd_user_hint_ops, &rtw_regd_user_hint, 0644\);/module_param(rtw_regd_user_hint, int, 0644);/'

	h=hal/hal_com.c
	neg "the channel plan is written by a third place" $h 's/(\tpHalData->bDisableSWChannelPlan = pHalData->chplan_load_by_hw;\n\}\n)/$1\nstatic void elsewhere(struct rf_ctl_t *rfctl)\n{\n\trfctl->ChannelPlan = 0x7f;\n}\n/'
	neg "the plan the adapter was loaded with is not recorded" $h 's/\trfctl->init_country_ent = country_ent;\n\trfctl->init_chplan = chplan;\n//'
	neg "the loaded plan is recorded without its country" $h 's/\trfctl->init_country_ent = country_ent;\n//'
	neg "a country of a hint survives a new choice of the plan" $h 's/\trfctl->regd_user = 0;\n//'
	neg "a country in force for the user survives a new choice of the plan" $h 's/\trfctl->regd_user_done = 0;\n//'
	neg "the loaded plan is overwritten elsewhere" $h 's/(\tpHalData->bDisableSWChannelPlan = pHalData->chplan_load_by_hw;\n\}\n)/$1\nstatic void elsewhere(struct rf_ctl_t *rfctl)\n{\n\trfctl->init_chplan = 0x7f;\n}\n/'
	neg "the channel set of the load-time plan has no plan named" $h 's/\t\/\* and the plan of the channel set that is made from it next[^\n]*\n\trfctl->reg_plan = rfctl->reg_applied;\n//'
	neg "ethtool -S reports no plan until the first change of it" $h 's/\trfctl->reg_applied = rtw_regd_applied\(chplan,\n[^\n]*\n//'
	neg "the country the user asked for is written elsewhere" $h 's/(\tpHalData->bDisableSWChannelPlan = pHalData->chplan_load_by_hw;\n\}\n)/$1\nstatic void elsewhere(struct rf_ctl_t *rfctl)\n{\n\tWRITE_ONCE(rfctl->regd_user, 0);\n}\n/'

	neg "the choice writes the plan in force again" $h 's/(\t\/\* the choice only: the probe records it[^\n]*\n)/$1\tadapter_to_rfctl(padapter)->ChannelPlan = chplan;\n/'
	neg "every read of the chip info sets the EEPROM's lock" $h 's/(\tpHalData->chplan_load_by_hw = force_hw_chplan;\n)/$1\tpHalData->bDisableSWChannelPlan = force_hw_chplan;\n/'
	neg "the record takes no country with the plan" $h 's/\tconst struct country_chplan \*country_ent = pHalData->chplan_load_country_ent;/\tconst struct country_chplan *country_ent = NULL;/'
	neg "the EEPROM's lock is not recorded" $h 's/\tpHalData->bDisableSWChannelPlan = pHalData->chplan_load_by_hw;\n//'
	neg "the probe does not record the plan" $m 's/\thal_com_record_channel_plan\(adapter\);\n//'
	neg "the probe records the plan after the set is made from it" $m 's/\thal_com_record_channel_plan\(adapter\);\n(.*?\trfctl->max_chan_nums = init_channel_set\(adapter, rfctl->ChannelPlan, rfctl->channel_set\);\n)/$1\thal_com_record_channel_plan(adapter);\n/s'
	neg "the efuse update records the new map's plan while the adapter runs" os_dep/linux/ioctl_linux.c 's/(\t\trtw_hal_read_chip_info\(padapter\);\n)(\t\t\/\* the plan is chosen at load)/$1\t\thal_com_record_channel_plan(padapter);\n$2/'
	s=include/rtw_ethtool_stats.h
	neg "reg_chplan reads the plan while it is being changed" $s 's/rtw_regd_applied_chplan\(reg\)\)/READ_ONCE(adapter_to_rfctl(self)->ChannelPlan))/'
	neg "reg_country reads the country while the plan is being changed" $s 's/rtw_regd_applied_country\(reg\)\)/rtw_regd_alpha2_code(adapter_to_rfctl(self)->country_ent->alpha2[0], adapter_to_rfctl(self)->country_ent->alpha2[1]))/'
	neg "the two rows read the word one after the other" $i 's/\tunsigned int reg = smp_load_acquire\(&adapter_to_rfctl\(self\)->reg_applied\);\n/\t#define reg smp_load_acquire(&adapter_to_rfctl(self)->reg_applied)\n/'
	neg "the read of the word does not wait for the stores before it" $i 's/smp_load_acquire\(&adapter_to_rfctl\(self\)->reg_applied\)/READ_ONCE(adapter_to_rfctl(self)->reg_applied)/'
	neg "reg_country is called a state" $s 's/^RTW_STAT\(reg_country, gauge, device, code, policy,/RTW_STAT(reg_country, gauge, device, state, policy,/m'

	neg "the country the user asked for is written elsewhere, by a statement that starts with a dereference" hal/hal_com.c 's/\z/\nstatic void elsewhere(struct rf_ctl_t *rfctl)\n{\n\t*&rfctl->regd_user = 0;\n}\n/'

	neg "a new channel set keeps the word of the plan before it" core/rtw_mlme_ext.c 's/\trfctl->reg_plan = RTW_REGD_PLAN_UNNAMED;[^\n]*\n//'
	neg "a new channel set unnames its plan outside the lock of the set" core/rtw_mlme_ext.c 's/(\trfctl->reg_plan = RTW_REGD_PLAN_UNNAMED;[^\n]*\n)(\t_exit_critical_bh\(&rfctl->chset_lock, &irqL\);\n)/$2$1/'
	neg "the flag writer reports a plan that is not named" os_dep/linux/wifi_regd.c 's/\tif \(rtw_regd_plan_named\(plan\)\)\n\t\tsmp_store_release/\tsmp_store_release/'

	# a wait or sleep the notifier can reach, under RTNL, in any spelling of the kernel and of the vendor layer
	for w in 'wait_event(q, c)' 'wait_event_interruptible(q, c)' 'wait_event_timeout(q, c, 1)' '_rtw_down_sema(&s)' 'down_interruptible(&s)' 'down_timeout(&s, 1)' 'down(&s)' 'mdelay(1)' 'udelay(1)' 'usleep_range(1, 2)' 'ssleep(1)' 'rtw_mdelay_os(1)' 'rtw_usleep_os(1)'; do
		neg "the notifier waits or sleeps with $w" $r "s/\\z/\\nstatic void rtw_regd_planted(void)\\n{\\n\\t$w;\\n}\\n/"
	done
	neg "a sleep after a comment is still code" $r 's/\z/\nstatic void rtw_regd_planted(void)\n{\n\t\/* a *\/ msleep(1);\n}\n/'
	rm -rf "$tmp"
	echo "regd-user-test audit: $((total - fail)) of $total negative tests caught"
	[ "$fail" -eq 0 ]
}

if [ "${1:-}" = "--selftest" ]; then
	selftest
	exit $?
fi

ROOT=$(cd "${ROOT:-$here/../..}" && pwd) || exit 2
if audit "$ROOT"; then
	echo "regd-user-test audit: a hint of the user reaches the channel plan by the rules, the TX power follows the plan, and nothing waits under RTNL"
else
	echo "regd-user-test audit: FAILED"
	exit 1
fi
