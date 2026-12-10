#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# asoc_list_lock, the AP's list of associated stations, is a spinlock taken
# with the bottom halves off (../lock-reach.awk):
#
# 1. Nothing called while it is held takes it again, itself or through what it
#    calls. A frame the AP delivers with a multicast destination goes back out
#    to the BSS, a copy per station (rtw_mlcst2unicst(), a taker of the lock),
#    so the end of a station's receive reordering, which delivers what waits
#    in its queues, does not run while the lock is held.
# 2. Nothing called while it is held takes a reorder queue lock: the receive
#    path holds that lock while it delivers (recv_indicatepkts_in_order()), and
#    through the delivery takes asoc_list_lock (1.): two CPUs that take the two
#    locks in both orders wait for each other.
#
# Calls the rule does not follow, each pinned by the argument its callers pass
# (the gate: a call with another value fails, see ../lock-reach.awk):
#   report_del_sta_event() -> rtw_stadel_event_callback(): made only when the
#     event is not to be queued (enqueue false, core/rtw_mlme_ext.c);
#     ap_free_sta() and ap_free_sta_locked() pass their own enqueue on.
#   set_tx_beacon_cmd() -> rtw_cmd_wait(): made only with RTW_CMDF_WAIT_ACK
#     in its flags; _update_beacon() passes that only when its own flags are
#     that (core/rtw_ap.c), and update_beacon() is _update_beacon().
#
# 3. A station removed under the lock (ap_free_sta_locked()) has its receive
#    side's DELBA sent there, before the deauthentication, and the end of the
#    reordering it was sent for after the lock (ap_free_sta_rx_end()): only
#    while the entry is still the association the DELBA went to (the session
#    ap_free_sta_locked() took under the lock, which rtw_rx_reorder_stop_ba()
#    checks under the queue lock). A sta_info is a pool entry: once the lock
#    is let go it may be freed and given to another station.
# 4. Every function that has ap_free_sta_locked() fill in an rx_end ends it
#    (ap_free_sta_rx_end()) after it lets asoc_list_lock go.
#
# Usage: rules.sh [tree root], default ../.. (the tree this tool sits in).
cd "$(dirname "$0")" || exit 2
root=${1:-../..}
fail=0
no() { echo "asoc_list_lock: $*"; fail=1; }

# the definition of function $2 in file $1, up to its closing brace
body() {
	awk -v f="$2" '!p && $0 ~ "^[A-Za-z_].*[ *]" f "\\(" && $0 !~ /;$/ { p = 1 } p { print } p && /^}/ { exit }' "$1"
}

# 1. and 2.
srcs=$(find "$root/core" "$root/os_dep" "$root/hal" "$root/platform" "$root/include" \( -name '*.c' -o -name '*.h' \) -print 2>/dev/null | sort)
[ -n "$srcs" ] || { no "no source under $root"; exit 2; }
csrcs=$(echo "$srcs" | awk '/\.c$/')
# one awk for the whole tree: xargs would hand a long list over in parts
awk -v lock=asoc_list_lock -v floor="${FLOOR:-28}" \
	-v outer='_enter_critical_bh(_lazy)?[(]&(ppending_recvframe_queue->lock|[A-Za-z_][A-Za-z0-9_]*->pending_recvframe_queue[.]lock),' \
	-v outer_name='a reorder queue lock' -v outer_floor="${OFLOOR:-9}" \
	-v cut='report_del_sta_event>rtw_stadel_event_callback set_tx_beacon_cmd>rtw_cmd_wait' \
	-v gate='report_del_sta_event:4:_TRUE|1 ap_free_sta:5:_TRUE|1 ap_free_sta_locked:5:_TRUE|1 set_tx_beacon_cmd:2:0 _update_beacon:5:0 update_beacon:5:0' \
	-f ../strip-comments.awk -f ../lock-reach.awk $srcs 2>&1 >/dev/null ||
	no "what runs while it is held takes it, or a reorder queue lock (above)"

# 3.
body "$root/core/rtw_ap.c" ap_free_sta_locked | awk '
	/^\t+rx_end->session = READ_ONCE\(psta->session\);$/ { s = NR }
	/^\t+rx_end->tids = send_delba_rx_frames\(padapter, psta\);$/ { t = NR }
	/rtw_rx_reorder_stop|send_delba_rx\(|send_delba_sta_tid|send_delba_rx_end\(/ { x = 1 }
	END { exit !(s && t && s < t && !x) }' ||
	no "ap_free_sta_locked() must take the station's session (rx_end->session) before it sends the receive side's DELBA (send_delba_rx_frames()), and end no reordering itself"
body "$root/core/rtw_mlme_ext.c" send_delba_rx_end | awk '
	NR == 1 && /, u32 session, u16 tids\)$/ { h = 1 }
	/^\t+rtw_rx_reorder_ba_of\(sta, tid, &s, &gen\);$/ { g = NR }
	/rtw_rx_reorder_stop_ba\(/ { n++; if ($0 ~ /^\t+rtw_rx_reorder_stop_ba\(adapter, sta, tid, session, gen, 1\);$/) e = NR }
	/session =|[^&]s = / { x = 1 }
	END { exit !(h && g && e && g < e && n == 1 && !x) }' ||
	no "send_delba_rx_end() must end each TID's reordering only for the session it is given (rtw_rx_reorder_stop_ba(.., session, gen, 1)), with the agreement taken after the lock (rtw_rx_reorder_ba_of())"

# 4.
awk '
	FNR == 1 { want = "" }
	/ap_free_sta_locked\(.*, &[A-Za-z_][A-Za-z0-9_]*\);$/ {
		v = $0; sub(/.*, &/, "", v); sub(/\);$/, "", v)
		want = v; at = FILENAME ":" FNR; let = 0
	}
	want != "" && /_exit_critical_bh\(&[A-Za-z_][A-Za-z0-9_]*->asoc_list_lock/ { let = 1 }
	want != "" && let && $0 ~ "ap_free_sta_rx_end\\([A-Za-z_][A-Za-z0-9_]*, &" want "\\);$" { want = "" }
	/^}/ && want != "" { print at ": the rx_end ap_free_sta_locked() filled in is not ended (ap_free_sta_rx_end()) after asoc_list_lock is let go"; bad = 1; want = "" }
	END { exit bad }' $csrcs ||
	no "a station removed under the lock keeps its receive reordering (above)"
n=$(awk '/ap_free_sta_rx_end\(/ { n++ } END { print n + 0 }' $csrcs)
[ "$n" -ge 3 ] || no "only $n calls of ap_free_sta_rx_end(): the AP's deletions under the lock (cfg80211, wext, SA Query timeout) are not read"

[ "$fail" -eq 0 ] && echo "asoc_list_lock: ok"
exit "$fail"
