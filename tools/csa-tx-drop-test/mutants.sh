#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the cut-out code of core/rtw_cmd.c one
# way at a time in a scratch copy, rebuild, and require the test run to fail.
# A mutant that survives means the tail's rule it breaks is not tested; a
# pattern that no longer matches the source is an error too, so this list
# cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole scratch copy of
# core/rtw_cmd.c.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
fail=0 total=0

run() {
	make -s -C "$tmp" INC=. CORE=core WARN=-w csa_tx_drop_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/csa_tx_drop_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/core" &&
		cp Makefile drop_test.c drop_shim.h "$inc/rtw_chplan_rules.h" "$inc/rtw_mlme_ext.h" "$tmp"/ || exit 2
	cp "$core"/rtw_cmd.c "$core"/rtw_mlme_ext.c "$tmp/core"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	fresh
	perl -0pi -e "$subst" "$tmp/core/rtw_cmd.c"
	if cmp -s "$core/rtw_cmd.c" "$tmp/core/rtw_cmd.c"; then
		echo "STALE    $name: the pattern does not match core/rtw_cmd.c"
		fail=$((fail + 1))
		return
	fi
	if run; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

# the wake in front of the drop: the frames leave while the cycle still runs
mutant wake-before-drop \
	's/(\tif \(req_ch == 0 && READ_ONCE\(rtw_csa_tx_drop\)\))/\trtw_hal_macid_wakeup_all_used(pri_adapter);\n$1/'

# the drop can never run
mutant drop-never \
	's/req_ch == 0 && READ_ONCE\(rtw_csa_tx_drop\)/0 && READ_ONCE(rtw_csa_tx_drop)/'

# the drop runs whatever the parameter says, and the parameter is not read
mutant param-ignored \
	's/req_ch == 0 && READ_ONCE\(rtw_csa_tx_drop\)/req_ch == 0/'

# the monitor vif opened through cfg80211 stops being a reason to skip (the
# dfs review's H2: only the fwstate monitor was seen)
mutant no-monitor-vif-check \
	's/if \(rtw_cfg80211_mon_vif_running\(iface\)\)/if (false)/'

# an interface the switch itself ends counts as a user, and the drop never
# runs for the one link that is the whole reason for it
mutant switched-iface-counts \
	's/if \(switched_ifbmp & BIT\(iface->iface_id\)\)/if (false)/'

# the cycle runs on a chip already powered down: the state machine takes the
# power down twice
mutant no-already-down-check \
	's/pwrpriv->bips_processing \|\| pwrpriv->rf_pwrstate == rf_off/pwrpriv->bips_processing/'

# the chip is never powered down: what it holds is never cleared, the wake
# finds it all there
mutant no-power-down \
	's/\trtw_ips_pwr_down\(pri\);/\t;/'

# the up that failed leaves TX enabled for a device whose chip stayed down:
# a later path can transmit from a powered-down adapter
mutant failed-up-leaves-tx-on \
	's/\t\tRTW_DISABLE_FUNC\(pri, DF_TX_BIT\);//'

# the up that failed leaves the interface marked open on a closed adapter
mutant failed-up-forgets-net-closed \
	's/\t\tpri->net_closed = _TRUE;//'

# the pair runs outside the lock the power save transitions take
mutant cycle-without-the-power-lock \
	's/\t_enter_pwrlock\(&pwrpriv->lock\);(\n\n\tif \(pwrpriv->bips_processing)/\t;$1/'

# the debug request enqueues nothing: the write reports success and the
# shipped command never runs, so no tail ever happens
mutant request-no-enqueue \
	's/if \(rtw_set_csa_cmd\(pri\) != _SUCCESS\)/if (false)/'

# the debug request is not gated: two writes enqueue two switches and the
# second overwrites the one-shot of the first
mutant request-no-busy-check \
	's/if \(rfctl->csa_ch \|\| READ_ONCE\(rfctl->dbg_csa_tx_drop_once\)\)/if (false)/'

# a failed enqueue leaves the one-shot standing: the NEXT real switch is
# forced by a write whose command was never queued
mutant request-keeps-flag-on-enqueue-fail \
	's/!= _SUCCESS\) \{\n\t\tWRITE_ONCE\(rfctl->dbg_csa_tx_drop_once, 0\);/!= _SUCCESS) {\n\t\t;/'

# the handler never consumes the one-shot: every later switch is forced too
mutant force-not-consumed \
	's/\t\tWRITE_ONCE\(rfctl->dbg_csa_tx_drop_once, 0\);(\n\t\})/\t\t;$1/'

# the one-shot is consumed but forces nothing: the switch keeps the channel
# the fallback found and the drop never runs for the write that asked
mutant force-never-forces \
	's/\t\tif \(req_ch != 0\) \{/\t\tif (false) {/'

# the pause is put on after the disconnect loop (the H1 order): every wake
# inside the loop -- the disconnect wakes its own MAC ID -- sends the frames
# held for the link on the channel the chip stayed on
mutant pause-after-the-loop \
	's/\t\trtw_hal_set_hwreg\(pri_adapter, HW_VAR_TXPAUSE, &pause\);/\t\t;/; s/\trtw_dfs_end_links\(pri_adapter, ifbmp_s\);/\trtw_dfs_end_links(pri_adapter, ifbmp_s);\n\tif (drop) {\n\t\tu8 p2 = 0xff;\n\n\t\trtw_hal_set_hwreg(pri_adapter, HW_VAR_TXPAUSE, \&p2);\n\t}/'

# the decision never holds the chip's TX: the cycle clears the frames, but
# the disconnects before it already sent what they could
mutant pause-never-held \
	's/\t\trtw_hal_set_hwreg\(pri_adapter, HW_VAR_TXPAUSE, &pause\);/\t\t;/'

# the skip of a chip already down leaves the pause on: frames the chip holds
# are never sent and the next transition finds the pause held by nobody
mutant skip-leaves-the-pause-held \
	's/\t\trtw_hal_set_hwreg\(pri, HW_VAR_TXPAUSE, &go\);//'

# the wake runs after a failed bring-up: it writes the MAC ID registers of a
# powered-down MAC -- the IDs went down with the chip
mutant wake-on-failed-up \
	's/\t\treturn;(\n\n\trtw_hal_macid_wakeup_all_used\(pri_adapter\);)/$1/'

# the P2P listen state (no fwstate bit) stops being a reason to skip: the
# cycle takes the social-channel presence away from a listening device (L2)
mutant p2p-listen-not-checked \
	's/if \(rtw_p2p_chk_state\(&iface->wdinfo, P2P_STATE_LISTEN\)\)/if (false)/'

# the decision to skip for another interface is not taken: the cycle runs
# with a monitor or a second BSS on the chip
mutant stay-ignores-the-predicate \
	's/\tif \(other\) \{/\tif (false) {/'

# the cycle runs without saying that it ran
mutant no-duration-log \
	's/\t\tRTW_INFO\("%s dropped what the chip held[^\n]*\n\s+__func__, rtw_get_passing_time_ms\(start\)\);/\t\t;/'

echo "mutants: $total run, $fail survived or stale"
[ "$fail" -eq 0 ] || exit 1
