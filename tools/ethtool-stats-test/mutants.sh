#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the table one way at a time in a
# scratch copy, rebuild, and require the build or the test run to fail, in
# the build with every option and in the one with none. A mutant that
# survives means that rule is not tested; a pattern that no longer matches
# the table is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole table.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
tab=rtw_ethtool_stats.h
# a kill counts only with the test's failure line (main.c:122 prints
# "FAIL <function>:<line>: "), or a sanitizer report, which names the fault
# (the test is built with -fsanitize, Makefile:21 and :23); and the table's
# compile-time checks (main.c:54-66) stop the build with the compiler's error
# placed in the table itself, rtw_ethtool_stats.h, naming what they reject: a
# word the table does not define (an undeclared RTW_STAT_ identifier), a name
# twice (an enumerator STAT_ defined again), a name too long (the row's
# 1 / 0: not an integer constant, or a division by zero); any other error is
# a failed build and comes out ABORTED
MV_FAIL='^FAIL [A-Za-z_0-9]+:[0-9]+: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
MV_FAIL=$MV_FAIL'|^([^ ]*/)?rtw_ethtool_stats\.h:[0-9]+:[0-9]+: error: .*(RTW_STAT_(KIND|SCOPE|UNIT|DOMAIN)_|(redefinition|redeclaration) of enumerator [^ ]*STAT_|not an integer constant|division by zero)'
. ../lib/mutant-verdict.sh
mv_init

run() {
	for o in 7 0; do
		make -s -C "$tmp" INC=. WARN=-w ethtool_stats_test.$o >"$tmp/build.log" 2>&1 || return 1
		sh -c '"$0" >"$1" 2>&1' "$tmp/ethtool_stats_test.$o" "$tmp/run.log" 2>/dev/null || return 1
	done
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp Makefile main.c "$inc/$tab" "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/$tab"
	if cmp -s "$inc/$tab" "$tmp/$tab"; then
		mv_abort "$name" "STALE: the pattern does not match $tab"
		return
	fi
	run
	mv_judge "$name" "$?" "$tmp/build.log" "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "a name with a capital letter" \
	's/^RTW_STAT\(sta_tim_wake,/RTW_STAT(sta_TIM_wake,/m'
mutant "a name with a character ethtool scripts do not expect" \
	's/^RTW_STAT\(dig_igi,/RTW_STAT(dig\$igi,/m'
mutant "a name of 32 characters" \
	's/^RTW_STAT\(tx_key_drain_timeout,/RTW_STAT(tx_key_drain_timeout_of_hand_ove,/m'
mutant "a name twice" \
	's/^RTW_STAT\(tx_failed,/RTW_STAT(tx_acked,/m'
mutant "a kind the table does not define" \
	's/^RTW_STAT\(dig_bcn_loss_th, threshold,/RTW_STAT(dig_bcn_loss_th, limit,/m'
mutant "a scope the table does not define" \
	's/^RTW_STAT\(rfk_away, counter, device,/RTW_STAT(rfk_away, counter, adapter,/m'
mutant "a unit the table does not define" \
	's/^RTW_STAT\(dig_bcn, gauge, device, frames,/RTW_STAT(dig_bcn, gauge, device, beacons,/m'
mutant "a unit the table does not define, in a reason" \
	's/^RTW_STAT_RX_SKIP\(SEQ_GAP, seq_gap, interface, MPDUs,/RTW_STAT_RX_SKIP(SEQ_GAP, seq_gap, interface, mpdus,/m'
mutant "a domain the table does not define" \
	's/^RTW_STAT_RX_DROP\(RUNT, runt, primary, frames, air\)/RTW_STAT_RX_DROP(RUNT, runt, primary, frames, radio)/m'
mutant "a word of the table is gone" \
	's/^#define RTW_STAT_DOMAIN_firmware 1\n//m'
mutant "a reason whose name is not its ID" \
	's/^RTW_STAT_RX_DROP\(NO_SKB, no_skb,/RTW_STAT_RX_DROP(NO_SKB, no_recvframe2,/m'
mutant "a skip reason among the drop reasons" \
	's/^(RTW_STAT_RX_DROP\(MON_STOPPED,[^\n]*\n)(RTW_STAT_RX_SKIP\(SEQ_GAP,[^\n]*\n)/$2$1/m'
mutant "a statistic ahead of the reasons" \
	's/^(RTW_STAT_RX_DROP\(AGG_CHAIN,)/RTW_STAT(first, counter, device, events, host, 0)\t\/\* ahead \*\/\n$1/m'
mutant "a statistic among the reasons" \
	's/^(RTW_STAT_RX_SKIP\(C2H_QUEUE,)/RTW_STAT(between, counter, device, events, host, 0)\t\/\* between \*\/\n$1/m'
mutant "the drop reasons are gauges" \
	's/RTW_STAT\(rx_drop_##name, counter,/RTW_STAT(rx_drop_##name, gauge,/'
mutant "a scope the table does not define, in a reason" \
	's/^RTW_STAT_RX_DROP\(NO_KEY, no_key, interface,/RTW_STAT_RX_DROP(NO_KEY, no_key, station,/m'
mutant "a reason is the device's" \
	's/^RTW_STAT_RX_SKIP\(SEQ_GAP, seq_gap, interface,/RTW_STAT_RX_SKIP(SEQ_GAP, seq_gap, device,/m'
mutant "the scope of the skip reasons is fixed to the device's again" \
	's/RTW_STAT\(rx_skip_##name, counter, scope,/RTW_STAT(rx_skip_##name, counter, device,/'
mutant "the drop reasons are read from the device's receive side" \
	's/rtw_rx_drop_read\(rx, RTW_RX_DROP_##id\)/rtw_rx_drop_read(dev_rx, RTW_RX_DROP_##id)/'
mutant "a skip reason is read as the drop reason of its ID" \
	's/rtw_rx_drop_read\(rx, RTW_RX_SKIP_##id\)/rtw_rx_drop_read(rx, RTW_RX_DROP_##id)/'
mutant "the skip reasons are named as drop reasons" \
	's/RTW_STAT\(rx_skip_##name,/RTW_STAT(rx_drop_##name,/'
mutant "the URB counters are the interface's" \
	's/RTW_STAT\(rx_urb_##name, counter, device,/RTW_STAT(rx_urb_##name, counter, interface,/'
mutant "the URB counters are read from the interface's receive side" \
	's/ATOMIC_READ\(&dev_rx->rx_urb_stats\.name\)/ATOMIC_READ(&rx->rx_urb_stats.name)/'
mutant "the URB counters are named without their prefix" \
	's/RTW_STAT\(rx_urb_##name, counter,/RTW_STAT(name, counter,/'
mutant "an ICV error is the channel's again" \
	's/^RTW_STAT_RX_SKIP\(ICV_ERR, icv_err, primary, frames, policy\)/RTW_STAT_RX_SKIP(ICV_ERR, icv_err, primary, frames, air)/m'
mutant "the frames a peer acknowledged are the firmware's again" \
	's/^RTW_STAT\(tx_acked, counter, interface, frames, air,/RTW_STAT(tx_acked, counter, interface, frames, firmware,/m'
mutant "the retransmissions are the firmware's again" \
	's/^RTW_STAT\(tx_retries, counter, interface, frames, air,/RTW_STAT(tx_retries, counter, interface, frames, firmware,/m'
mutant "the frames given up on are the firmware's again" \
	's/^RTW_STAT\(tx_failed, counter, interface, frames, air,/RTW_STAT(tx_failed, counter, interface, frames, firmware,/m'
mutant "the requests for TX reports are the air's" \
	's/^RTW_STAT\(tx_report_requests, counter, device, events, firmware,/RTW_STAT(tx_report_requests, counter, device, events, air,/m'
mutant "a wake the AP caused is the driver's choice" \
	's/^RTW_STAT\(sta_tim_wake, counter, interface, events, air,/RTW_STAT(sta_tim_wake, counter, interface, events, policy,/m'
mutant "a keep-alive a silent flow caused is the driver's choice" \
	's/^RTW_STAT\(sta_flow_wake, counter, interface, events, air,/RTW_STAT(sta_flow_wake, counter, interface, events, policy,/m'
mutant "a gain drop missing beacons caused is the driver's choice again" \
	's/^RTW_STAT\(dig_bcn_loss, counter, device, events, air,/RTW_STAT(dig_bcn_loss, counter, device, events, policy,/m'
mutant "the aggregation setting is the bus's again" \
	's/^RTW_STAT\(rx_agg_state, gauge, device, state, policy,/RTW_STAT(rx_agg_state, gauge, device, state, usb,/m'
mutant "the changes of the aggregation setting are the bus's again" \
	's/^RTW_STAT\(rx_agg_switches, counter, device, events, policy,/RTW_STAT(rx_agg_switches, counter, device, events, usb,/m'
mutant "a flag that is a running count" \
	's/^RTW_STAT\(mon_fcsfail_if, gauge,/RTW_STAT(mon_fcsfail_if, counter,/m'
mutant "the URB counters are in a build without their option" \
	's/^#ifdef CONFIG_RTW_RX_URB_RECOVERY\n(.*?)^#endif\n/$1/ms'

rm -rf "$tmp"
mv_summary
