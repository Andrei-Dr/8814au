#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the cut-out code of core/rtw_cmd.c --
# or, for the two facts that live in the modeled open, the model in
# drop_shim.h -- one way at a time in a scratch copy, rebuild, and require
# the test run to fail. A mutant that survives means the tail's rule it
# breaks is not tested; a pattern that no longer matches the source is an
# error too, so this list cannot silently rot.
#
# Each entry: name [file] | perl substitution applied to the whole scratch
# copy of that file (default core/rtw_cmd.c).
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (CHECK of drop_shim.h:276,
# which expect() of drop_test.c:46 uses too, prints "FAIL ..."), or a
# sanitizer report, which names the fault (the test is built with -fsanitize,
# Makefile:26 and :28)
MV_FAIL='^FAIL '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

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
	name=$1
	file=core/rtw_cmd.c
	if [ "$2" = "-f" ]; then file=$3; shift 2; fi
	subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/$file"
	case $file in
	core/*) orig="$core/${file#core/}" ;;
	*) orig="$PWD/$file" ;;
	esac
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	run
	mv_judge "$name" "$?" "$tmp/build.log" "$tmp/run.log"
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

# the monitor vif opened through cfg80211 stops being a reason to skip: only
# the fwstate monitor is seen, and a sniffer vif over the station the switch
# ends no longer holds the cycle off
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
	's/if \(rtw_set_csa_cmd\(pri, _TRUE\) != _SUCCESS\)/if (false)/'

# the debug request is not gated: a write lands while a real switch is on
# its way and its forced tail would take that switch from its channel
mutant request-no-busy-check \
	's/\tif \(rfctl->csa_ch\)\n\t\treturn _FAIL;/\tif (false)\n\t\treturn _FAIL;/'

# the request queues without marking -- two quick writes queue two
# forced switches, and a real CSA announces itself over the waiting forced
# command: the write that asks is what puts the switch on its way
mutant request-forgets-the-mark \
	's/\trfctl->csa_ch = CSA_TX_DROP_CH;\n\n\tif \(rtw_set_csa_cmd\(pri, _TRUE\) != _SUCCESS\)/\tif (rtw_set_csa_cmd(pri, _TRUE) != _SUCCESS)/'

# the other half: the refused enqueue leaves the mark standing and kicks
# nothing -- every later write is -EBUSY for a command that was never
# queued, and the frames that queued behind the mark stay stranded
mutant request-leaves-the-mark-on-refused-enqueue \
	's/rtw_csa_ch_clear\(adapter\);(\n\t\treturn _FAIL;\t\/\* the command could not be queued)/$1/'

# the refused enqueue goes back to the bare clear: the mark is gone but
# the frames that queued behind it start only when something else kicks
# the queues
mutant request-bare-clear-no-kick \
	's/rtw_csa_ch_clear\(adapter\);(\n\t\treturn _FAIL;\t\/\* the command could not be queued)/rfctl->csa_ch = 0;$1/'

# the force is not taken from the command but worn by every switch: a switch
# that has a channel to go to is forced to the tail and the drop runs
mutant force-for-every-switch \
	's/if \(drop_force && req_ch != 0\)/if (req_ch != 0)/'

# the force is taken and forces nothing: the switch keeps the channel the
# fallback found and the drop never runs for the write that asked
mutant force-never-forces \
	's/\tif \(drop_force && req_ch != 0\) \{/\tif (false) {/'

# the forced run is not marked announced: its ending loop sends the
# deauthentications and the command thread waits an acknowledgement for
# each -- the radar run it otherwise matches sends none
mutant force-not-marked-announced \
	's/\tif \(drop_force && !rfctl->csa_ch\)\n\t\trfctl->csa_ch = CSA_TX_DROP_CH;/\tif (false)\n\t\trfctl->csa_ch = CSA_TX_DROP_CH;/'

# the sentinel outlives the loop: the "switch on its way" quiet would stay
# armed on the chip after the forced switch ended
mutant sentinel-outlives-the-loop \
	's/\trfctl->csa_ch = 0;\n/\tif (rfctl->csa_ch != CSA_TX_DROP_CH) rfctl->csa_ch = 0;\n/'

# the failed bring-up does not name its recovery to the open: the open's
# branch (its flag) can never fire and the chip has no way back
mutant failed-up-does-not-name-it \
	's/\t\tWRITE_ONCE\(pwrpriv->csa_tx_drop_down, 1\);//'

# the pause is put on only after the disconnect loop: every wake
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
# cycle takes the social-channel presence away from a listening device
mutant p2p-listen-not-checked \
	's/if \(rtw_p2p_chk_state\(&iface->wdinfo, P2P_STATE_LISTEN\)\)/if (false)/'

# the modeled open takes its branch on the bare two fields instead of the
# flag: in a power save build an IPS-off chip (adapter up, chip not
# initialized) is brought up behind power save's back, and the next leave
# brings it up a second time
mutant open-branch-ignores-the-flag -f drop_shim.h \
	's/\} else if \(pwr->csa_tx_drop_down && !hw_init\) \{/} else if (!hw_init) {/'

# the modeled open recovers without clearing the flag: a later IPS-off chip
# would find the branch armed for a failure long since recovered
mutant open-branch-forgets-to-clear-the-flag -f drop_shim.h \
	's/\t\tpwr->csa_tx_drop_down = 0;\n\t\tev\("recover_open"\);/\t\tev("recover_open");/'

# the decision to skip for another interface is not taken: the cycle runs
# with a monitor or a second BSS on the chip
mutant stay-ignores-the-predicate \
	's/\tif \(other\) \{/\tif (false) {/'

# the cycle runs without saying that it ran
mutant no-duration-log \
	's/\t\tRTW_INFO\("%s dropped what the chip held[^\n]*\n\s+__func__, rtw_get_passing_time_ms\(start\)\);/\t\t;/'

mv_summary
