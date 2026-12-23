#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the reorder entry of core/rtw_recv.c stops standing on the rule
# of include/rtw_rx_reorder.h. The host test proves the rule; this audit
# holds the driver to calling it the way the proof assumes:
#   1. check_indicate_seq() takes its verdict from rtw_rx_win_frame() on the
#      TID's own start and size and the verdict on the frame's packet
#      number, and writes the start nowhere itself;
#   2. recv_indicatepkt_reorder() hands it rtw_rx_frame_pn() of the frame,
#      before the frame is queued, and a stale frame or a copy is counted as
#      a replay and leaves without touching the queue;
#   3. rtw_rx_frame_stale() is the test the delivery makes
#      (rtw_rx_replay_check()): rtw_rx_pn_fresh() on the frame's own key and
#      the slot of its TID;
#   4. the window's start is written in the places this list knows and no
#      others (on arrival only through 1): the forced release and the
#      in-order release, the end of a session, a block ack request, and the
#      start of a session through rtw_rx_win_begin(). The notes of the last
#      number delivered on a TID without a session
#      (recv_set_iseq_before_mpdu_process() and
#      recv_set_iseq_after_mpdu_process()) are written without the queue
#      lock and have a field of their own;
#   5. a frame that enters a TID's reorder queue is stamped with the time
#      (enqueue_reorder_recvframe()), and rtw_rx_reorder_wait_left() asks
#      rtw_rx_hole_wait_left() with the stamp of the frame that has waited
#      longest (a walk of every frame of the TID's queue from its head) and
#      the driver's reorder time;
#   6. the reorder timer gives a hole up only on that answer: it asks before
#      every forced release and, told to wait, asks again after the span it
#      was given. The two other forced releases empty the queue at the end
#      of a session or of its reordering;
#   7. the timer is set in one place, rtw_rx_reorder_arm(), with a span the
#      rule gave;
#   8. a session begins before its request is answered: add_ba_rsp_hdl()
#      (core/rtw_mlme_ext.c) calls rtw_rx_reorder_begin() with the request's
#      starting number, for an accepted request on a TID without a session,
#      under the queue lock, ahead of the call that sends the answer (two
#      in the text, one for a build with CONFIG_XMIT_ACK and one for a
#      build without); and
#      rtw_rx_reorder_begin() is the one place that turns reordering on:
#      rtw_rx_win_begin() on the TID's start, at rtw_rx_win_place() of the
#      request's number and the TID's note (15), then the store of enable;
#   9. a frame from before the session leaves recv_indicatepkt_reorder() the
#      way a frame of a TID without a session does: unlocked, not queued,
#      not counted as dropped;
#  10. a session the station ends itself is ended on the air first: both
#      places that send a DELBA for the receive side (_send_delba_sta_tid()
#      and rtw_delba_check(), core/rtw_mlme_ext.c) send it before they stop
#      the TID's reordering; they take the agreement (rtw_rx_reorder_ba_of():
#      the session and ba_gen, under the queue lock) before the DELBA, and
#      rtw_rx_reorder_stop_ba() stops it and forgets the size, only when the
#      DELBA went out (one that could not be sent ends nothing: the peer may
#      still aggregate under the agreement, which keeps its window and size)
#      and only while both are unchanged under the queue lock;
#      add_ba_rsp_hdl() moves ba_gen (the one place) for every request it
#      accepts, under the queue lock after its session check, and a refusal
#      stops only the agreement it took there;
#  11. a block ack request moves the start no further than the reach:
#      check_indicate_seq() raises preorder_ctrl->bar_reach with
#      rtw_rx_bar_reach() for every frame the window takes in (IN or SHIFT),
#      rtw_rx_reorder_bar() holds the request's number to it with
#      rtw_rx_bar_ssn() under the queue lock before rtw_rx_bar_moves_window(),
#      and the reach starts over where a session begins or ends and where a
#      station's TIDs are set up (core/rtw_sta_mgt.c);
#  12. rtw_rx_frame_pn() is the verdict on the packet number: none without a
#      key, bad when rtw_rx_frame_stale(); otherwise it walks the TID's whole
#      queue twice, under the queue lock, through rtw_rx_copy_scan() and
#      (when a twin was found) rtw_rx_copy_place() and rtw_rx_copy_verdict(),
#      with the packet numbers and span of every frame and whether its key is
#      the frame's; on RTW_RX_COPY_EVICT it counts the twin as a replay and
#      frees it; the answer is rtw_rx_pn_judge() with the next number of
#      the key on the frame's TID (the slot rtw_rx_frame_stale() reads);
#  13. a frame the window calls late goes to recv_process_mpdu() at once,
#      under the queue lock, before the queue, and is handled;
#  14. recv_func_posthandle() reads nothing of a frame after
#      recv_process_mpdu() delivered it outside a session (the delivery frees
#      it): the TID and number its notes need are taken before;
#  15. where a session begins: after the last frame of the peer that went up
#      without a session (trusted_seq, not the debug note plain_seq). Only
#      rtw_rx_reorder_note_trusted() notes it, after recv_process_mpdu()
#      delivered a frame (and its replay check passed), for a trusted frame
#      on a TID with no session running; rtw_rx_reorder_begin() reads it once
#      (READ_ONCE) into rtw_rx_win_place() and clears it before reordering is
#      on; the end of a session (rtw_rx_reorder_stop_locked()) and of the
#      association (rtw_rx_reorder_end_drop()) clear it, and a station's TIDs
#      begin without one (core/rtw_sta_mgt.c).
#
# Environment: ROOT (the driver source tree, default ../..), so that the
# negative tests can run the audit on scratch trees.
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2

# the text of one function of a file: from its first line to the closing brace in column one
body() {
	awk -v f="$2" '$0 ~ ("^(static )?[a-z0-9_ ]+[ *]" f "\\(") && !/;$/ { p = 1 } p { print } p && /^}/ { exit }' "$1"
}

audit() {
	root=$1
	bad=0
	recv=$root/core/rtw_recv.c
	mlme=$root/core/rtw_mlme_ext.c

	# 1. the rule, on the TID's own window, and no other write of the start there
	b=$(body "$recv" check_indicate_seq)
	echo "$b" | grep -Fq 'act = rtw_rx_win_frame(&preorder_ctrl->indicate_seq, &preorder_ctrl->started, preorder_ctrl->wsize_b, pnv, seq_num);' || {
		echo "check_indicate_seq() must take its verdict from rtw_rx_win_frame() on the TID's start and size"
		bad=1
	}
	echo "$b" | grep -Eq '^[[:space:]]*return act;' || {
		echo "check_indicate_seq() must return the rule's verdict"
		bad=1
	}
	n=$(echo "$b" | grep -Ec -e '->indicate_seq[[:space:]]*(=[^=]|\+\+|--|[-+|&^]=)')
	[ "$n" = 0 ] || {
		echo "check_indicate_seq() writes the window's start itself in $n place(s)"
		bad=1
	}
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$recv" | grep -Fc 'rtw_rx_win_frame(')
	[ "$n" = 1 ] || {
		echo "rtw_rx_win_frame() must be called in one place of rtw_recv.c, found $n"
		bad=1
	}

	# 2. stale is asked before the queue, counted as a replay, and leaves
	b=$(body "$recv" recv_indicatepkt_reorder)
	echo "$b" | grep -Fq 'act = check_indicate_seq(preorder_ctrl, rtw_rx_frame_pn(padapter, preorder_ctrl, prframe), pattrib->seq_num);' || {
		echo "recv_indicatepkt_reorder() must hand check_indicate_seq() rtw_rx_frame_pn() of the frame"
		bad=1
	}
	echo "$b" | awk '
		/check_indicate_seq\(/ { c = NR }
		/enqueue_reorder_recvframe\(/ { e = NR }
		/if \(act == RTW_RX_WIN_STALE\) \{/ { s = NR; in_s = 1 }
		in_s && /rtw_rx_drop\(precvpriv, RTW_RX_DROP_REPLAY\);/ { d = 1 }
		in_s && /goto _err_exit;/ { g = 1 }
		in_s && /^\t\}/ { in_s = 0 }
		END { exit !(c && e && s && c < s && s < e && d && g) }' || {
		echo "recv_indicatepkt_reorder(): a stale frame must be counted as RTW_RX_DROP_REPLAY and leave through _err_exit before the queue"
		bad=1
	}
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$recv" | grep -Fc 'check_indicate_seq(')
	[ "$n" = 2 ] || {
		echo "check_indicate_seq() must have one caller in rtw_recv.c, found $((n - 1))"
		bad=1
	}

	# 3. the delivery's own test
	b=$(body "$recv" rtw_rx_frame_stale)
	if ! echo "$b" | grep -Fq 'const struct rtw_rx_key *key = prframe->u.hdr.rx_key;' ||
		! echo "$b" | grep -Fq 'return key && !rtw_rx_pn_fresh(&key->pn, rtw_rx_pn_slot(pattrib->qos, pattrib->priority), pattrib->pn);'; then
		echo "rtw_rx_frame_stale() must be rtw_rx_pn_fresh() on the frame's key and the slot of its TID"
		bad=1
	fi
	grep -Fq 'slot = rtw_rx_pn_slot(pattrib->qos, pattrib->priority);' "$recv" || {
		echo "rtw_rx_replay_check() no longer takes its slot the way rtw_rx_frame_stale() does"
		bad=1
	}

	# 4. the writers of the start
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$recv" | grep -Ec -e '->indicate_seq[[:space:]]*(=[^=]|\+\+|--|[-+|&^]=)')
	[ "$n" = 4 ] || {
		echo "the window's start is written in $n places of rtw_recv.c, this audit knows 4"
		bad=1
	}
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$mlme" | grep -Ec -e '->indicate_seq[[:space:]]*(=[^=]|\+\+|--|[-+|&^]=)')
	[ "$n" = 0 ] || {
		echo "rtw_mlme_ext.c writes the window's start itself in $n place(s)"
		bad=1
	}
	for f in recv_set_iseq_before_mpdu_process recv_set_iseq_after_mpdu_process; do
		body "$recv" $f | grep -q 'indicate_seq' && {
			echo "$f() must leave the window's start alone (it runs without the queue lock)"
			bad=1
		}
	done
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$recv" | grep -Ec -e '->started[[:space:]]*=[^=]')
	[ "$n" = 1 ] || {
		echo "the session's first-frame flag is written in $n places of rtw_recv.c besides the rule, this audit knows 1 (the end of a session)"
		bad=1
	}
	for w in 'preorder_ctrl->indicate_seq = pattrib->seq_num;' \
		'preorder_ctrl->indicate_seq = (preorder_ctrl->indicate_seq + 1) & 0xFFF;' \
		'preorder_ctrl->indicate_seq = 0xffff;' \
		'preorder_ctrl->indicate_seq = start_seq;'; do
		grep -Fq "$w" "$recv" || {
			echo "a writer of the window's start this audit knows is gone: $w"
			bad=1
		}
	done

	# 5. the stamp, and the rule on the oldest of them
	body "$recv" enqueue_reorder_recvframe | grep -Fq 'prframe->u.hdr.reorder_since = rtw_get_current_time();' || {
		echo "enqueue_reorder_recvframe() must stamp the frame it queues"
		bad=1
	}
	b=$(body "$recv" rtw_rx_reorder_wait_left)
	if ! echo "$b" | grep -Fq 'if (now - prframe->u.hdr.reorder_since > now - oldest)' ||
		! echo "$b" | grep -Fq 'oldest = prframe->u.hdr.reorder_since;' ||
		! echo "$b" | grep -Fq 'return rtw_rx_hole_wait_left(now, oldest, rtw_ms_to_systime(REORDER_WAIT_TIME));'; then
		echo "rtw_rx_reorder_wait_left() must ask rtw_rx_hole_wait_left() with the oldest stamp of the queue and REORDER_WAIT_TIME"
		bad=1
	fi
	# the oldest of them all: the walk starts at the queue's head, from now, and visits every frame to the end
	echo "$b" | tr '\n' '~' | grep -Fq '	systime now = rtw_get_current_time(), oldest = now;~~	for (plist = get_next(phead); plist != phead; plist = get_next(plist)) {~		union recv_frame *prframe = LIST_CONTAINOR(plist, union recv_frame, u);~~		if (now - prframe->u.hdr.reorder_since > now - oldest)~			oldest = prframe->u.hdr.reorder_since;~	}~~	return rtw_rx_hole_wait_left(' || {
		echo "rtw_rx_reorder_wait_left() must walk the whole queue from its head, every frame, before it asks"
		bad=1
	}
	echo "$b" | grep -Fq '_list *phead = get_list_head(&preorder_ctrl->pending_recvframe_queue), *plist;' || {
		echo "rtw_rx_reorder_wait_left() must walk the TID's own queue"
		bad=1
	}

	# 6. the timer asks before it gives a hole up
	body "$recv" rtw_reordering_ctrl_timeout_handler | tr '\n' '~' | grep -Fq '	do {~		left = rtw_rx_reorder_wait_left(preorder_ctrl);~		if (left) {~			rtw_rx_reorder_arm(preorder_ctrl, left);~			break;~		}~	} while (recv_indicatepkts_in_order(padapter, preorder_ctrl, _TRUE) == _TRUE);~' || {
		echo "rtw_reordering_ctrl_timeout_handler() must ask rtw_rx_reorder_wait_left() before every forced release and wait when told to"
		bad=1
	}
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$recv" | grep -Ec 'recv_indicatepkts_in_order\([a-z]+, preorder_ctrl, _TRUE\)')
	[ "$n" = 3 ] || {
		echo "a forced release is asked for in $n places of rtw_recv.c, this audit knows 3 (the timer, the end of reordering, the end of a session)"
		bad=1
	}
	for f in rtw_rx_reorder_release rtw_rx_reorder_stop_locked; do
		body "$recv" $f | grep -Fq 'recv_indicatepkts_in_order(adapter, preorder_ctrl, _TRUE);' || {
			echo "$f() no longer empties the queue with a forced release"
			bad=1
		}
	done

	# 7. one place sets the timer, with the rule's span
	b=$(body "$recv" rtw_rx_reorder_arm)
	echo "$b" | grep -Fq '_set_timer(&preorder_ctrl->reordering_ctrl_timer, rtw_systime_to_ms(left));' || {
		echo "rtw_rx_reorder_arm() must set the timer to the span it was given"
		bad=1
	}
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$recv" | grep -Fc '_set_timer(&preorder_ctrl->reordering_ctrl_timer')
	[ "$n" = 2 ] || {
		echo "the reorder timer is set in $((n - 1)) place(s) of rtw_recv.c besides the one inside #if 0, this audit knows 1"
		bad=1
	}
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$recv" | grep -Fc 'rtw_rx_reorder_arm(preorder_ctrl, rtw_rx_reorder_wait_left(preorder_ctrl));')
	[ "$n" = 2 ] || {
		echo "frames that begin to wait must arm the timer with rtw_rx_reorder_wait_left() (2 places: a frame, a block ack request), found $n"
		bad=1
	}

	# 8. armed before the answer, in one place
	b=$(body "$mlme" add_ba_rsp_hdl)
	echo "$b" | awk '
		/_enter_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);/ && !l { l = NR }
		/if \(ans\.status == 0\) \{/ && !s { s = NR }
		/^\t\}$/ && s && !c { c = NR }
		/if \(preorder_ctrl->enable == _FALSE\)/ && !g { g = NR }
		/rtw_rx_reorder_begin\(preorder_ctrl, ans\.start_seq\);/ { b = NR; nb++ }
		/_exit_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);/ && b && !u { u = NR }
		/issue_addba_rsp(_wait_ack)?\(/ { if (!a) a = NR; na++ }
		END { exit !(nb == 1 && na == 2 && l && l < s && s < g && g + 1 == b && b < c && c < u && u < a) }' || {
		echo "add_ba_rsp_hdl() must begin an accepted session on a TID without one under the queue lock, before it sends the answer"
		bad=1
	}
	b=$(body "$recv" rtw_rx_reorder_begin)
	echo "$b" | tr '\n' '~' | grep -Fq '	rtw_rx_win_begin(&preorder_ctrl->indicate_seq, &preorder_ctrl->started, rtw_rx_win_place(ssn, READ_ONCE(preorder_ctrl->trusted_seq)));~' || {
		echo "rtw_rx_reorder_begin() must place the window with rtw_rx_win_begin() on the TID's start and flag, at rtw_rx_win_place() of the request's number and the TID's note"
		bad=1
	}
	echo "$b" | awk '/rtw_rx_win_begin\(/ { w = NR } /enable, _TRUE\)|enable = _TRUE/ && !e { e = NR } END { exit !(w && e && w < e) }' || {
		echo "rtw_rx_reorder_begin() must turn reordering on after the window is placed"
		bad=1
	}
	n=$(cat "$recv" "$mlme" | grep -v -E '^[[:space:]]*(/\*|\*)' | grep -Ec -e '->enable, _TRUE\)|(reorder_ctrl|reorder_ctl|recvreorder_ctrl\[[a-z]+\])(->|\.)enable[[:space:]]*=[[:space:]]*_TRUE')
	[ "$n" = 2 ] || {
		echo "reordering is turned on in $n lines of rtw_recv.c and rtw_mlme_ext.c, this audit knows 2 (the two builds of rtw_rx_reorder_begin())"
		bad=1
	}

	# 9. a frame from before the session
	body "$recv" recv_indicatepkt_reorder | tr '\n' '~' | grep -Eq '	if \(act == RTW_RX_WIN_BEFORE\) \{~(		/\*[^~]*\*/~)?		_exit_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);~		goto _success_exit;~	\}~' || {
		echo "recv_indicatepkt_reorder(): a frame from before the session must be unlocked and passed on (_success_exit)"
		bad=1
	}

	# 10. the DELBA before the stop
	b=$(body "$mlme" _send_delba_sta_tid)
	echo "$b" | awk '
		/if \(initiator == 0\) \{/ { r = NR }
		/else if \(initiator == 1\) \{/ { o = NR }
		r && !o && /^\t\t\trtw_rx_reorder_ba_of\(sta, tid, &session, &gen\);$/ { g = NR }
		r && !o && /issue_del_ba(_ex)?\(adapter, sta->cmn.mac_addr, tid, 37, initiator/ { d = NR; nd++ }
		r && !o && /^\t\t\tif \(ret != _FAIL\)$/ { getline; if ($0 ~ /^\t\t\t\trtw_rx_reorder_stop_ba\(adapter, sta, tid, session, gen, 1\);$/) { s = NR; ns++ } }
		r && !o && /rtw_rx_reorder_stop_ba\(/ { na++ }
		/rtw_rx_reorder_stop\(|ampdu_size = / { x = 1 }
		END { exit !(r && o && g && nd == 2 && ns == 1 && na == 1 && g < d && d < s && !x) }' || {
		echo "_send_delba_sta_tid() must take the agreement (rtw_rx_reorder_ba_of()) before it sends the DELBA of the receive side, and stop only that agreement, and forget its size, after it and only when it went out (ret != _FAIL)"
		bad=1
	}
	body "$mlme" rtw_delba_check | awk '
		/^\t+rtw_rx_reorder_ba_of\(psta, i, &session, &gen\);$/ { g = NR }
		/issue_del_ba(_ex)?\(padapter, +psta->cmn.mac_addr, i, 39, 0/ { d = NR; nd++ }
		/^\t+if \(ret != _FAIL\)$/ { getline; if ($0 ~ /^\t+rtw_rx_reorder_stop_ba\(padapter, psta, i, session, gen, 1\);$/) { s = NR; ns++ } }
		/rtw_rx_reorder_stop_ba\(/ { na++ }
		/rtw_rx_reorder_stop\(|ampdu_size = / { x = 1 }
		END { exit !(g && nd == 2 && ns == 1 && na == 1 && g < d && d < s && !x) }' || {
		echo "rtw_delba_check() must take the agreement before it sends its DELBA and stop only that agreement, and forget its size, after it and only when it went out (ret != _FAIL)"
		bad=1
	}
	body "$mlme" add_ba_rsp_hdl | awk '
		/_enter_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);/ { if (!l) l = NR }
		/if \(!rtw_sta_session_same\(READ_ONCE\(psta->session\), session\)\) \{/ { if (!c) c = NR }
		/^\tif \(ans\.status == 0\) \{$/ { a = NR; in_a = 1 }
		in_a && /^\t\tpreorder_ctrl->ba_gen\+\+;$/ { i = NR }
		in_a && /^\t\}$/ { in_a = 0 }
		/^\tgen = preorder_ctrl->ba_gen;$/ { g = NR }
		/_exit_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);/ { u = NR }
		/issue_addba_rsp(_wait_ack)?\(/ { w = NR }
		/^\tif \(ans\.status == 37\)$/ { r = NR; getline; if ($0 ~ /^\t\trtw_rx_reorder_stop_ba\(padapter, psta, pparm->tid, session, gen, 0\);$/) s = NR }
		/rtw_rx_reorder_stop\(/ { x = 1 }
		END { exit !(l && c && a && i && g && u && w && s && l < c && c < a && a < i && i < g && g < u && u < w && w < r && !x) }' || {
		echo "add_ba_rsp_hdl(): an accepted request must move the TID's agreement (ba_gen++) under the queue lock after the session check, take it for the answer, and a refusal must stop only that agreement (rtw_rx_reorder_stop_ba()) after the answer"
		bad=1
	}
	b=$(body "$recv" rtw_rx_reorder_stop_ba)
	echo "$b" | awk '
		/_enter_critical_bh\(&ppending_recvframe_queue->lock, &irql\);/ { if (!l) l = NR }
		/if \(!rtw_sta_session_same\(READ_ONCE\(sta->session\), session\) \|\| preorder_ctrl->ba_gen != gen\) \{/ { c = NR }
		c && !e && /return 0;/ { z = NR }
		/rtw_rx_reorder_stop_locked\(adapter, preorder_ctrl\);/ { e = NR }
		/^\tif \(forget_size\)$/ { if (!fs) fs = NR }
		/^\t\tpreorder_ctrl->ampdu_size = RX_AMPDU_SIZE_INVALID;$/ { if (!f) f = NR }
		e && /_exit_critical_bh\(&ppending_recvframe_queue->lock, &irql\);/ { if (!u) u = NR }
		END { exit !(l && c && z && e && f && u && fs && fs == f - 1 && l < c && c < z && z < e && e < f && f < u) }' || {
		echo "rtw_rx_reorder_stop_ba(): the session and the agreement must be checked under the queue lock, and the stop and the size cleared under it only when both are unchanged"
		bad=1
	}
	body "$recv" rtw_rx_reorder_ba_of | awk '
		/_enter_critical_bh\(&preorder_ctrl->pending_recvframe_queue.lock, &irql\);/ { l = NR }
		/\*session = READ_ONCE\(sta->session\);/ { s = NR }
		/\*gen = preorder_ctrl->ba_gen;/ { g = NR }
		/_exit_critical_bh\(&preorder_ctrl->pending_recvframe_queue.lock, &irql\);/ { u = NR }
		END { exit !(l && s && g && u && l < s && l < g && s < u && g < u) }' || {
		echo "rtw_rx_reorder_ba_of() must read the session and the agreement under the queue lock"
		bad=1
	}
	n=$(cat "$root"/core/*.c | grep -c 'ba_gen++')
	[ "$n" = 1 ] || {
		echo "the agreement must move in one place (add_ba_rsp_hdl()), found $n"
		bad=1
	}

	# 11. the reach of a block ack request
	body "$recv" check_indicate_seq | awk '
		/rtw_rx_win_frame\(/ { w = NR }
		/^\tif \(act == RTW_RX_WIN_IN \|\| act == RTW_RX_WIN_SHIFT\)$/ { i = NR }
		i && NR == i + 1 && /^\t\tpreorder_ctrl->bar_reach = rtw_rx_bar_reach\(preorder_ctrl->indicate_seq, preorder_ctrl->bar_reach, seq_num\);$/ { r = NR }
		END { exit !(w && i && r && w < i) }' || {
		echo "check_indicate_seq(): a frame the window takes in (IN or SHIFT) must raise the reach with rtw_rx_bar_reach(), after the window has judged it"
		bad=1
	}
	body "$recv" rtw_rx_reorder_bar | awk '
		/_enter_critical_bh\(&ppending_recvframe_queue->lock, &irql\);/ { if (!l) l = NR }
		/^\tstart_seq = rtw_rx_bar_ssn\(preorder_ctrl->indicate_seq, preorder_ctrl->bar_reach, start_seq\);$/ { s = NR }
		/rtw_rx_bar_moves_window\(preorder_ctrl->enable != _FALSE, preorder_ctrl->indicate_seq, start_seq\)/ { m = NR }
		END { exit !(l && s && m && l < s && s < m) }' || {
		echo "rtw_rx_reorder_bar(): the request's number must be held to the reach (rtw_rx_bar_ssn()) under the queue lock, before the window is moved"
		bad=1
	}
	body "$recv" rtw_rx_reorder_begin | grep -Fq 'preorder_ctrl->bar_reach = 0xffff;' &&
	body "$recv" rtw_rx_reorder_end_drop | grep -Fq 'preorder_ctrl->bar_reach = 0xffff;' &&
	grep -Fq 'preorder_ctrl->bar_reach = 0xffff;' "$root/core/rtw_sta_mgt.c" || {
		echo "the reach must start over (0xffff) where a session begins or ends and where a station's TIDs are set up"
		bad=1
	}
	n=$(grep -c 'bar_reach = ' "$recv")
	[ "$n" = 3 ] || {
		echo "rtw_recv.c must write bar_reach in three places (the window, begin, end_drop), found $n"
		bad=1
	}

	# 12. the verdict on the packet number: the stale test, then the copy walk over the whole queue of the TID by the header's rule, eviction under the lock
	b=$(body "$recv" rtw_rx_frame_pn)
	for want in \
		'const struct rtw_rx_key *key = prframe->u.hdr.rx_key;' \
		'_list *phead = get_list_head(&preorder_ctrl->pending_recvframe_queue), *plist;' \
		'enum rtw_rx_copy copy = RTW_RX_COPY_NONE;' \
		'rtw_rx_copy_begin(&w, pattrib->seq_num, pattrib->pn, pattrib->pn + pattrib->pn_span);' \
		'return rtw_rx_pn_judge(&w, copy, key->pn.next[rtw_rx_pn_slot(pattrib->qos, pattrib->priority)]);'; do
		echo "$b" | grep -Fq -- "$want" || {
			echo "rtw_rx_frame_pn() lacks: $want"
			bad=1
		}
	done
	echo "$b" | awk '
		/^\tif \(!key\)$/ { k = NR }
		k && NR == k + 1 && /^\t\treturn RTW_RX_PN_NONE;$/ { kr = NR }
		/^\tif \(rtw_rx_frame_stale\(prframe\)\)$/ { st = NR }
		st && NR == st + 1 && /^\t\treturn RTW_RX_PN_BAD;$/ { str = NR }
		/rtw_rx_copy_begin\(/ { bg = NR }
		/^\t*for \(plist = get_next\(phead\); plist != phead; plist = get_next\(plist\)\) \{$/ { lp[++nl] = NR }
		/^\t\tif \(rtw_rx_copy_scan\(&w, qa->seq_num, q->u\.hdr\.rx_key == key, qa->pn, qa->pn \+ qa->pn_span\)\)$/ { sc = NR }
		sc && NR == sc + 1 && /^\t\t\ttwin = q;$/ { tw = NR }
		/^\tif \(twin\) \{$/ { it = NR }
		/^\t\t\trtw_rx_copy_place\(&w, qa->seq_num, q->u\.hdr\.rx_key == key, qa->pn, qa->pn \+ qa->pn_span\);$/ { pl = NR }
		/^\t\tcopy = rtw_rx_copy_verdict\(&w\);$/ { v = NR }
		/^\tif \(copy == RTW_RX_COPY_EVICT\) \{$/ { e = NR; in_e = 1 }
		in_e && /^\t\trtw_rx_drop\(&padapter->recvpriv, RTW_RX_DROP_REPLAY\);$/ { d = 1 }
		in_e && /^\t\trtw_free_recvframe\(twin, &padapter->recvpriv\.free_recv_queue\);$/ { f = 1 }
		in_e && /^\t\}$/ { in_e = 0 }
		/^\treturn rtw_rx_pn_judge\(&w, copy, key->pn\.next\[rtw_rx_pn_slot\(pattrib->qos, pattrib->priority\)\]\);$/ { j = NR }
		END { exit !(kr && str && kr < str && str < bg && nl == 2 && lp[1] < sc && tw && tw < it && it < lp[2] && lp[2] < pl && pl < v && v < e && d && f && e < j) }' || {
		echo "rtw_rx_frame_pn(): a frame without a key has no verdict, a stale one is bad; every frame of the queue goes through rtw_rx_copy_scan() (span and key) and, when a twin was found, rtw_rx_copy_place() and rtw_rx_copy_verdict(); an evicted twin is counted as a replay and freed; the answer is rtw_rx_pn_judge() with the next number of the frame's key on its TID"
		bad=1
	}
	body "$recv" recv_indicatepkt_reorder | awk '
		/_enter_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);/ { if (!l) l = NR }
		/act = check_indicate_seq\(/ { c = NR }
		END { exit !(l && c && l < c) }' || {
		echo "recv_indicatepkt_reorder(): the verdict on the packet number (and its eviction) must be made under the queue lock"
		bad=1
	}
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$recv" | grep -Fc 'rtw_rx_frame_pn(')
	[ "$n" = 2 ] || {
		echo "rtw_rx_frame_pn() must have one caller in rtw_recv.c, found $((n - 1))"
		bad=1
	}

	# 13. a late frame is delivered at once, under the lock, and consumed
	body "$recv" recv_indicatepkt_reorder | awk '
		/act = check_indicate_seq\(/ { c = NR }
		/^\tif \(act == RTW_RX_WIN_LATE\) \{$/ { s = NR; in_s = 1 }
		in_s && /^\t\tif \(recv_process_mpdu\(padapter, prframe\) != _SUCCESS\)$/ { p = NR }
		in_s && /^\t\t_exit_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);$/ { x = NR }
		in_s && /^\t\treturn RTW_RX_HANDLED;$/ { r = NR }
		in_s && /goto|_FAIL/ { bad = 1 }
		in_s && /^\t\}$/ { in_s = 0 }
		/enqueue_reorder_recvframe\(/ { e = NR }
		END { exit !(c && s && c < s && p && x && r && p < x && x < r && s < e && !bad) }' || {
		echo "recv_indicatepkt_reorder(): a RTW_RX_WIN_LATE frame must go to recv_process_mpdu() under the queue lock, before the queue, and leave as RTW_RX_HANDLED"
		bad=1
	}

	# 14. a frame delivered outside a session is not read after the delivery freed it
	body "$recv" recv_func_posthandle | awk '
		/^\tpreorder_ctrl = prframe->u\.hdr\.preorder_ctrl;$/ && !c { c = NR }
		/^\tseq_num = pattrib->seq_num;$/ && !s { s = NR }
		/^\trecv_set_iseq_before_mpdu_process\(preorder_ctrl, seq_num, __func__\);$/ && !b { b = NR }
		/^\tret = recv_process_mpdu\(padapter, prframe\);$/ { p = NR; np++; after = 1; next }
		/^_exit_recv_func:$/ { after = 0 }
		after && /prframe|pattrib/ { bad = 1 }
		/^\trecv_set_iseq_after_mpdu_process\(preorder_ctrl, seq_num, __func__\);$/ && after { a = NR }
		END { exit !(c && s && b && np == 1 && c < b && s < b && b < p && p < a && !bad) }' || {
		echo "recv_func_posthandle(): the TID and number the notes need must be taken before recv_process_mpdu(), and nothing of the frame read after it (the delivery frees the frame)"
		bad=1
	}

	# 15. the note of where a session begins: written once after a delivery, read once by the begin, cleared at every end
	b=$(body "$recv" rtw_rx_reorder_note_trusted)
	echo "$b" | grep -Fq '	if (preorder_ctrl && trust == RTW_RX_TRUSTED && READ_ONCE(preorder_ctrl->enable) == _FALSE)' &&
	echo "$b" | grep -Fq '		WRITE_ONCE(preorder_ctrl->trusted_seq, (seq_num + 1) & 0xfff);' || {
		echo "rtw_rx_reorder_note_trusted() must note the number after a trusted frame, on a TID with no session running"
		bad=1
	}
	body "$recv" recv_func_posthandle | awk '
		/^\ttrust = prframe->u\.hdr\.trust;$/ && !t { t = NR }
		/^\tret = recv_process_mpdu\(padapter, prframe\);$/ { p = NR }
		/^\tif \(ret == _FAIL\)$/ && p && !f { f = NR }
		/^\t\tgoto _recv_data_drop;$/ && f && !g { g = NR }
		/rtw_rx_reorder_note_trusted\(/ { n++; if ($0 == "\trtw_rx_reorder_note_trusted(preorder_ctrl, trust, seq_num);") c = NR }
		END { exit !(t && p && t < p && f == p + 2 && g == f + 1 && n == 1 && c > g) }' || {
		echo "recv_func_posthandle(): the note of a trusted frame comes after recv_process_mpdu() delivered it, never for a frame it refused"
		bad=1
	}
	n=$(grep -v -E '^[[:space:]]*(/\*|\*)' "$recv" | grep -c 'rtw_rx_reorder_note_trusted(')
	[ "$n" = 2 ] || {
		echo "rtw_rx_reorder_note_trusted() must have one caller in rtw_recv.c, found $((n - 1))"
		bad=1
	}
	body "$recv" rtw_rx_reorder_begin | awk '
		/rtw_rx_win_place\(ssn, READ_ONCE\(preorder_ctrl->trusted_seq\)\)/ && !w { w = NR }
		/^\tWRITE_ONCE\(preorder_ctrl->trusted_seq, 0xffff\);$/ && !c { c = NR }
		/enable, _TRUE\)|enable = _TRUE/ && !e { e = NR }
		END { exit !(w && c && e && w < c && c < e) }' || {
		echo "rtw_rx_reorder_begin() must read the note into rtw_rx_win_place() and clear it before reordering is on"
		bad=1
	}
	for f in rtw_rx_reorder_end_drop rtw_rx_reorder_stop_locked; do
		body "$recv" $f | grep -Fq '	WRITE_ONCE(preorder_ctrl->trusted_seq, 0xffff);' || {
			echo "$f() must clear the note of where a session begins"
			bad=1
		}
	done
	grep -Fq '			preorder_ctrl->trusted_seq = 0xffff;' "$root/core/rtw_sta_mgt.c" || {
		echo "core/rtw_sta_mgt.c must set a station's TIDs up without a note of where a session begins"
		bad=1
	}
	n=$(cat "$recv" "$mlme" "$root/core/rtw_sta_mgt.c" | grep -v -E '^[[:space:]]*(/\*|\*)' | grep -Ec -e 'trusted_seq[[:space:]]*(=[^=]|\+\+|--|[-+|&^]=)|WRITE_ONCE\([^,]*trusted_seq,')
	[ "$n" = 5 ] || {
		echo "the note of where a session begins is written in $n places, this audit knows 5 (the note, the begin, the two ends, the station's setup)"
		bad=1
	}

	return $bad
}

if [ "${1:-}" != --selftest ]; then
	audit "${ROOT:-$here/../..}" || exit 1
	echo "rx-reorder audit: ok"
	exit 0
fi

# Negative tests: each breaks the caller one way; the audit must fail.
src=${ROOT:-$here/../..}
tmp=$(mktemp -d) || exit 2
trap 'rm -rf "$tmp"' EXIT
fail=0 total=0

# negative <name> <perl substitution> [file, default core/rtw_recv.c]
negative() {
	name=$1 subst=$2 file=${3:-core/rtw_recv.c}
	total=$((total + 1))
	rm -rf "$tmp/t" && mkdir -p "$tmp/t/core" || exit 2
	cp "$src/core/rtw_recv.c" "$src/core/rtw_mlme_ext.c" "$src/core/rtw_sta_mgt.c" "$tmp/t/core/"
	perl -0pi -e "$subst" "$tmp/t/$file"
	if cmp -s "$src/$file" "$tmp/t/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if audit "$tmp/t" >/dev/null 2>&1; then
		echo "PASSED   $name"
		fail=$((fail + 1))
	fi
}

negative "a request moves the window as far as it names" \
	's/\tstart_seq = rtw_rx_bar_ssn\(preorder_ctrl->indicate_seq, preorder_ctrl->bar_reach, start_seq\);\n//'
negative "the request is held to the reach after the window moved" \
	's/(\tstart_seq = rtw_rx_bar_ssn\([^\n]*\n)(.*?\tpreorder_ctrl->indicate_seq = start_seq;\n)/$2$1/s'
negative "the request is held to the reach outside the queue lock" \
	's/(\t_enter_critical_bh\(&ppending_recvframe_queue->lock, &irql\);\n\n)(\tstart_seq = rtw_rx_bar_ssn\([^\n]*\n)/$2$1/'
negative "no frame raises the reach" \
	's/\tif \(act == RTW_RX_WIN_IN \|\| act == RTW_RX_WIN_SHIFT\)\n\t\tpreorder_ctrl->bar_reach = [^\n]*\n//'
negative "a stale or old frame raises the reach" \
	's/\tif \(act == RTW_RX_WIN_IN \|\| act == RTW_RX_WIN_SHIFT\)\n(\t\tpreorder_ctrl->bar_reach = )/\tif (act != RTW_RX_WIN_STALE)\n$1/'
negative "a shift does not raise the reach" \
	's/if \(act == RTW_RX_WIN_IN \|\| act == RTW_RX_WIN_SHIFT\)/if (act == RTW_RX_WIN_IN)/'
negative "the reach is raised before the window judged the frame" \
	's/(\tact = rtw_rx_win_frame\([^\n]*\n)(\tif \(act == RTW_RX_WIN_IN \|\| act == RTW_RX_WIN_SHIFT\)\n\t\tpreorder_ctrl->bar_reach = [^\n]*\n)/$2$1/'
negative "a new session keeps the old reach" \
	's/(\trtw_rx_win_begin\(&preorder_ctrl->indicate_seq, &preorder_ctrl->started, rtw_rx_win_place\(ssn, READ_ONCE\(preorder_ctrl->trusted_seq\)\)\);\n\tWRITE_ONCE\(preorder_ctrl->trusted_seq, 0xffff\);\n)\tpreorder_ctrl->bar_reach = 0xffff;\n/$1/'
negative "an ended session keeps its reach" \
	's/(\tpreorder_ctrl->plain_seq = 0xffff;\n\tWRITE_ONCE\(preorder_ctrl->trusted_seq, 0xffff\);\n)\tpreorder_ctrl->bar_reach = 0xffff;\n/$1/'
negative "a new station's TIDs keep a reach from before" \
	's/\t\t\tpreorder_ctrl->bar_reach = 0xffff;\n//' core/rtw_sta_mgt.c
negative "another place writes the reach" \
	's/(\tpreorder_ctrl->indicate_seq = start_seq;\n)/$1\tpreorder_ctrl->bar_reach = start_seq;\n/'
negative "no frame is ever stale for the window" \
	's/check_indicate_seq\(preorder_ctrl, rtw_rx_frame_pn\(padapter, preorder_ctrl, prframe\), /check_indicate_seq(preorder_ctrl, RTW_RX_PN_NONE, /'
negative "a stale frame goes on into the queue" \
	's/(replay at the reorder window from "MAC_FMT"\\n"\n[^\n]*\n\t\t#endif\n)\t\tgoto _err_exit;\n/$1/'
negative "a stale frame is counted nowhere" \
	's/\t\trtw_rx_drop\(precvpriv, RTW_RX_DROP_REPLAY\);\n(\t\t#ifdef DBG_RX_DROP_FRAME\n\t\tRTW_INFO\("DBG_RX_DROP_FRAME "FUNC_ADPT_FMT" replay at)/$1/'
negative "the stale test answers no" \
	's/return key && !rtw_rx_pn_fresh\(&key->pn, rtw_rx_pn_slot\(pattrib->qos, pattrib->priority\), pattrib->pn\);/return 0;/'
negative "the stale test is turned round" \
	's/return key && !rtw_rx_pn_fresh\(&key->pn, rtw_rx_pn_slot/return key \&\& rtw_rx_pn_fresh(\&key->pn, rtw_rx_pn_slot/'
negative "the stale test reads another slot" \
	's/(return key && !rtw_rx_pn_fresh\(&key->pn, )rtw_rx_pn_slot\(pattrib->qos, pattrib->priority\)/$1RTW_RX_PN_SLOT_NONQOS/'
negative "the window is judged without the rule" \
	's/act = rtw_rx_win_frame\(&preorder_ctrl->indicate_seq, &preorder_ctrl->started, preorder_ctrl->wsize_b, pnv, seq_num\);/act = RTW_RX_WIN_IN;/'
negative "the rule runs with no frame ever stale" \
	's/(act = rtw_rx_win_frame\(&preorder_ctrl->indicate_seq, &preorder_ctrl->started, preorder_ctrl->wsize_b, )pnv(, seq_num\);)/${1}RTW_RX_PN_OK$2/'
negative "check_indicate_seq() moves the start itself" \
	's/(\treturn act;\n\}\n\nstatic int enqueue_reorder_recvframe)/\tpreorder_ctrl->indicate_seq = seq_num;\n$1/'
negative "the stale test comes after the queue" \
	's/(\tact = check_indicate_seq\(preorder_ctrl, rtw_rx_frame_pn\([^\n]*\n)(.*?)(\tif \(!enqueue_reorder_recvframe\(preorder_ctrl, prframe\)\) \{\n.*?\n\t\}\n)/$3$1$2/s'
negative "another place writes the window's start" \
	's/(\tif \(!enqueue_reorder_recvframe\(preorder_ctrl, prframe\)\) \{\n)/\tpreorder_ctrl->indicate_seq \&= 0xfff;\n$1/'
negative "a queued frame is not stamped" \
	's/\tprframe->u.hdr.reorder_since = rtw_get_current_time\(\);\n//'
negative "the wait runs from the youngest frame" \
	's/if \(now - prframe->u.hdr.reorder_since > now - oldest\)/if (now - prframe->u.hdr.reorder_since < now - oldest)/'
negative "the wait runs from now" \
	's/\t\tif \(now - prframe->u.hdr.reorder_since > now - oldest\)\n\t\t\toldest = prframe->u.hdr.reorder_since;\n//'
negative "the wait is not the rule's" \
	's/return rtw_rx_hole_wait_left\(now, oldest, rtw_ms_to_systime\(REORDER_WAIT_TIME\)\);/return 0;/'
negative "the timer gives the hole up without asking" \
	's/\tdo \{\n\t\tleft = rtw_rx_reorder_wait_left\(preorder_ctrl\);\n\t\tif \(left\) \{\n\t\t\trtw_rx_reorder_arm\(preorder_ctrl, left\);\n\t\t\tbreak;\n\t\t\}\n\t\} while \((recv_indicatepkts_in_order\(padapter, preorder_ctrl, _TRUE\) == _TRUE)\);/\tif ($1)\n\t\trtw_rx_reorder_arm(preorder_ctrl, rtw_rx_reorder_wait_left(preorder_ctrl));/'
negative "the timer asks once and then gives up every hole" \
	's/(\tdo \{\n)(\t\tleft = rtw_rx_reorder_wait_left\(preorder_ctrl\);\n\t\tif \(left\) \{\n\t\t\trtw_rx_reorder_arm\(preorder_ctrl, left\);\n\t\t\tbreak;\n\t\t\}\n)(\t\} while)/$2$1$3/'
negative "told to wait, the timer does not ask again" \
	's/(\t\tif \(left\) \{\n)\t\t\trtw_rx_reorder_arm\(preorder_ctrl, left\);\n/$1/'
negative "the timer is set to the fixed time again" \
	's/_set_timer\(&preorder_ctrl->reordering_ctrl_timer, rtw_systime_to_ms\(left\)\);/_set_timer(\&preorder_ctrl->reordering_ctrl_timer, REORDER_WAIT_TIME);/'
negative "a frame that begins to wait sets the timer itself" \
	's/(\tif \(recv_indicatepkts_in_order\(padapter, preorder_ctrl, _FALSE\) == _TRUE\) \{\n\t\tif \(!preorder_ctrl->bReorderWaiting\)\n)\t\t\trtw_rx_reorder_arm\(preorder_ctrl, rtw_rx_reorder_wait_left\(preorder_ctrl\)\);/$1\t\t\t_set_timer(\&preorder_ctrl->reordering_ctrl_timer, REORDER_WAIT_TIME);/'
negative "another place forces a release" \
	's/(\tif \(!enqueue_reorder_recvframe\(preorder_ctrl, prframe\)\) \{\n)/\trecv_indicatepkts_in_order(padapter, preorder_ctrl, _TRUE);\n$1/'
negative "the answer is sent before the session begins" \
	's/(\tif \(ans\.status == 0\) \{\n.*?\tgen = preorder_ctrl->ba_gen;\n\t_exit_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);\n)(.*?)(#ifdef CONFIG_XMIT_ACK\n\tissue_addba_rsp_wait_ack\([^\n]*\n#else\n\tissue_addba_rsp\([^\n]*\n#endif\n)/$3\t_enter_critical_bh(\&ppending_recvframe_queue->lock, \&irqL);\n$1$2/s' core/rtw_mlme_ext.c
negative "the session begins outside the queue lock" \
	's/(\tif \(ans\.status == 0\) \{\n.*?\n\t\}\n\tgen = preorder_ctrl->ba_gen;\n)(\t_exit_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);\n)/$2$1/s' core/rtw_mlme_ext.c
negative "a request for a session that runs starts its window over" \
	's/\t\tif \(preorder_ctrl->enable == _FALSE\)\n\t\t\t(rtw_rx_reorder_begin\(preorder_ctrl, ans\.start_seq\);)/\t\t$1/' core/rtw_mlme_ext.c
negative "a refused request begins a session" \
	's/(\tif \(ans\.status == 0\) \{\n.*?\t\tpreorder_ctrl->ampdu_size = ans\.size;\n)(\t\tif \(preorder_ctrl->enable == _FALSE\)\n\t\t\trtw_rx_reorder_begin\(preorder_ctrl, ans\.start_seq\);\n)(\t\}\n)/$1$3$2/s' core/rtw_mlme_ext.c
negative "the session begins at a number of the driver's" \
	's/rtw_rx_reorder_begin\(preorder_ctrl, ans\.start_seq\);/rtw_rx_reorder_begin(preorder_ctrl, 0);/' core/rtw_mlme_ext.c
negative "the session never begins" \
	's/\t\tif \(preorder_ctrl->enable == _FALSE\)\n\t\t\trtw_rx_reorder_begin\(preorder_ctrl, ans\.start_seq\);\n//' core/rtw_mlme_ext.c
negative "the handler turns reordering on itself" \
	's/(\t\tif \(preorder_ctrl->enable == _FALSE\)\n\t\t\trtw_rx_reorder_begin\(preorder_ctrl, ans\.start_seq\);\n)/$1\t\tpreorder_ctrl->enable = _TRUE;\n/' core/rtw_mlme_ext.c
negative "the handler places the window itself" \
	's/(\t\tif \(preorder_ctrl->enable == _FALSE\)\n\t\t\trtw_rx_reorder_begin\(preorder_ctrl, ans\.start_seq\);\n)/$1\t\tpreorder_ctrl->indicate_seq = ans.start_seq;\n/' core/rtw_mlme_ext.c
negative "reordering is on before the window is placed" \
	's/(\trtw_rx_win_begin\(&preorder_ctrl->indicate_seq, &preorder_ctrl->started, rtw_rx_win_place\(ssn, READ_ONCE\(preorder_ctrl->trusted_seq\)\)\);\n)(.*?)(\tsmp_store_release\(&preorder_ctrl->enable, _TRUE\);\n)/$3$2$1/s'
negative "a session begins without a place for its window" \
	's/\trtw_rx_win_begin\(&preorder_ctrl->indicate_seq, &preorder_ctrl->started, rtw_rx_win_place\(ssn, READ_ONCE\(preorder_ctrl->trusted_seq\)\)\);\n//'
negative "a frame from before the session is dropped" \
	's/(\tif \(act == RTW_RX_WIN_BEFORE\) \{\n[^\n]*\n\t\t_exit_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);\n)\t\tgoto _success_exit;/$1\t\tgoto _err_exit;/'
negative "a frame from before the session goes on into the queue" \
	's/\tif \(act == RTW_RX_WIN_BEFORE\) \{\n[^\n]*\n\t\t_exit_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);\n\t\tgoto _success_exit;\n\t\}\n//'
negative "the note of a TID without a session writes the window's start" \
	's/reorder_ctrl->plain_seq = seq_num;/reorder_ctrl->indicate_seq = seq_num;/'
negative "a frame without a key is walked as a copy" \
	's/\tif \(!key\)\n\t\treturn RTW_RX_PN_NONE;\n//'
negative "the stale test is left out of the verdict" \
	's/\tif \(rtw_rx_frame_stale\(prframe\)\)\n\t\treturn RTW_RX_PN_BAD;\n//'
negative "the copy test leaves out the frame's span" \
	's/(rtw_rx_copy_begin\(&w, pattrib->seq_num, pattrib->pn, )pattrib->pn \+ pattrib->pn_span\);/$1pattrib->pn);/'
negative "the copy test leaves out the span of the frames that wait" \
	's/(if \(rtw_rx_copy_scan\(&w, qa->seq_num, q->u\.hdr\.rx_key == key, qa->pn, )qa->pn \+ qa->pn_span\)\)/$1qa->pn))/'
negative "the copy test compares frames of any key" \
	's/rtw_rx_copy_scan\(&w, qa->seq_num, q->u\.hdr\.rx_key == key,/rtw_rx_copy_scan(&w, qa->seq_num, 1,/'
negative "the neighbors are taken from frames of any key" \
	's/rtw_rx_copy_place\(&w, qa->seq_num, q->u\.hdr\.rx_key == key,/rtw_rx_copy_place(&w, qa->seq_num, 1,/'
negative "the second pass is left out" \
	's/\t+rtw_rx_copy_place\(&w, [^\n]*\n//'
negative "the copy test answers no" \
	's/\t\tcopy = rtw_rx_copy_verdict\(&w\);/\t\tcopy = RTW_RX_COPY_NONE;/'
negative "the copy test refuses whenever a twin waits" \
	's/\t\tcopy = rtw_rx_copy_verdict\(&w\);/\t\tcopy = RTW_RX_COPY_REFUSE;/'
negative "the verdict leaves the copy test out" \
	's/\treturn rtw_rx_pn_judge\(&w, copy, /\treturn rtw_rx_pn_judge(\&w, RTW_RX_COPY_NONE, /'
negative "the verdict reads the next number of another slot" \
	's/(rtw_rx_pn_judge\(&w, copy, key->pn\.next\[)rtw_rx_pn_slot\(pattrib->qos, pattrib->priority\)\]/$1RTW_RX_PN_SLOT_NONQOS]/'
negative "the verdict is given no next number" \
	's/rtw_rx_pn_judge\(&w, copy, key->pn\.next\[rtw_rx_pn_slot\(pattrib->qos, pattrib->priority\)\]\);/rtw_rx_pn_judge(\&w, copy, 0);/'
negative "an evicted copy is not freed" \
	's/\t\trtw_free_recvframe\(twin, &padapter->recvpriv\.free_recv_queue\);\n//'
negative "an evicted copy is counted nowhere" \
	's/(if \(copy == RTW_RX_COPY_EVICT\) \{\n[^\n]*\n)\t\trtw_rx_drop\(&padapter->recvpriv, RTW_RX_DROP_REPLAY\);\n/$1/'
negative "any twin is evicted" \
	's/\tif \(copy == RTW_RX_COPY_EVICT\) \{/\tif (twin) {/'
negative "the copy test runs before the queue lock" \
	's/(\t_enter_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);\n)(.*?)(\tact = check_indicate_seq\(preorder_ctrl, [^\n]*\n)/$2$3$1/s'
negative "the copy test has a second caller" \
	's/(\tact = check_indicate_seq\(preorder_ctrl, [^\n]*\n)/$1\t(void)rtw_rx_frame_pn(padapter, preorder_ctrl, prframe);\n/'
negative "a late frame goes on into the queue" \
	's/\tif \(act == RTW_RX_WIN_LATE\) \{\n.*?\n\t\}\n//s'
negative "a late frame is delivered after the lock is let go" \
	's/(\t\tif \(recv_process_mpdu\(padapter, prframe\) != _SUCCESS\)\n\t\t\tprecvpriv->dbg_rx_drop_count\+\+;\n)(\t\t_exit_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);\n)(\t\treturn RTW_RX_HANDLED;)/$2$1$3/'
negative "a late frame is freed again by the caller" \
	's/(\t\tif \(recv_process_mpdu\(padapter, prframe\) != _SUCCESS\)\n\t\t\tprecvpriv->dbg_rx_drop_count\+\+;\n\t\t_exit_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);\n)\t\treturn RTW_RX_HANDLED;/${1}\t\treturn _FAIL;/'
negative "a late frame is dropped" \
	's/(\tif \(act == RTW_RX_WIN_LATE\) \{\n.*?)\t\tif \(recv_process_mpdu\(padapter, prframe\) != _SUCCESS\)\n\t\t\tprecvpriv->dbg_rx_drop_count\+\+;\n\t\t_exit_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);\n\t\treturn RTW_RX_HANDLED;/$1\t\tgoto _err_exit;/s'

negative "a frame of the session is declared its first by hand" \
	's/(\tif \(!enqueue_reorder_recvframe\(preorder_ctrl, prframe\)\) \{\n)/\tpreorder_ctrl->started = 1;\n$1/'
negative "the station stops reordering before it sends its DELBA" \
	's/(\t\t\tif \(rtw_del_rx_ampdu_test_trigger_no_tx_fail\(\)\)\n.*?issue_del_ba\(adapter, sta->cmn.mac_addr, tid, 37, initiator\);\n\n)(\t\t\t\/\*\n\t\t\t \* as at a DELBA received:.*?\t\t\trtw_rx_reorder_stop_ba\([^\n]*\n)/$2$1/s' core/rtw_mlme_ext.c
negative "the DELBA stop ignores a new agreement" \
	's/ \|\| preorder_ctrl->ba_gen != gen\) \{/) {/'
negative "the DELBA stop ignores the association" \
	's/if \(!rtw_sta_session_same\(READ_ONCE\(sta->session\), session\) \|\| preorder_ctrl->ba_gen != gen\) \{/if (preorder_ctrl->ba_gen != gen) {/'
negative "the DELBA stop checks outside the queue lock" \
	's/(\t_enter_critical_bh\(&ppending_recvframe_queue->lock, &irql\);\n)(\tif \(!rtw_sta_session_same\(READ_ONCE\(sta->session\), session\) \|\| preorder_ctrl->ba_gen != gen\) \{\n\t\t_exit_critical_bh\(&ppending_recvframe_queue->lock, &irql\);\n\t\treturn 0;\n\t\}\n)/\tif (!rtw_sta_session_same(READ_ONCE(sta->session), session) || preorder_ctrl->ba_gen != gen)\n\t\treturn 0;\n$1/'
negative "the size is cleared whatever the DELBA did" \
	's/\tif \(forget_size\)\n(\t\tpreorder_ctrl->ampdu_size = RX_AMPDU_SIZE_INVALID;\n\t_exit_critical_bh)/$1/'
negative "the size is cleared outside the queue lock" \
	's/(\tif \(forget_size\)\n\t\tpreorder_ctrl->ampdu_size = RX_AMPDU_SIZE_INVALID;\n)(\t_exit_critical_bh\(&ppending_recvframe_queue->lock, &irql\);\n)/$2$1/'
negative "the DELBA clears the size it could not send" \
	's/\t\t\tif \(ret != _FAIL\)\n\t\t\t\trtw_rx_reorder_stop_ba\(adapter, sta, tid, session, gen, 1\);/\t\t\trtw_rx_reorder_stop_ba(adapter, sta, tid, session, gen, 1);/' core/rtw_mlme_ext.c
negative "a DELBA that could not be sent stops reordering and keeps the size (1eeba859)" \
	's/\t\t\tif \(ret != _FAIL\)\n\t\t\t\trtw_rx_reorder_stop_ba\(adapter, sta, tid, session, gen, 1\);/\t\t\trtw_rx_reorder_stop_ba(adapter, sta, tid, session, gen, ret != _FAIL);/' core/rtw_mlme_ext.c
negative "the station stops reordering only when its DELBA failed" \
	's/\t\t\tif \(ret != _FAIL\)\n(\t\t\t\trtw_rx_reorder_stop_ba\(adapter, )/\t\t\tif (ret == _FAIL)\n$1/' core/rtw_mlme_ext.c
negative "the station's DELBA keeps the size it ended" \
	's/rtw_rx_reorder_stop_ba\(adapter, sta, tid, session, gen, 1\);/rtw_rx_reorder_stop_ba(adapter, sta, tid, session, gen, 0);/' core/rtw_mlme_ext.c
negative "a second stop of the station's DELBA outside the check" \
	's/(\t\t\tif \(ret != _FAIL\)\n\t\t\t\trtw_rx_reorder_stop_ba\(adapter[^\n]*\n)/$1\t\t\trtw_rx_reorder_stop_ba(adapter, sta, tid, session, gen, 0);\n/' core/rtw_mlme_ext.c
negative "the idle check stops reordering on a DELBA it could not send" \
	's/(\t+)if \(ret != _FAIL\)\n\t+(rtw_rx_reorder_stop_ba\(padapter, psta, i, )/$1$2/' core/rtw_mlme_ext.c
negative "the idle check stops reordering only when its DELBA failed" \
	's/if \(ret != _FAIL\)\n(\t+rtw_rx_reorder_stop_ba\(padapter, psta, i, )/if (ret == _FAIL)\n$1/' core/rtw_mlme_ext.c
negative "the idle check's DELBA keeps the size it ended" \
	's/rtw_rx_reorder_stop_ba\(padapter, psta, i, session, gen, 1\);/rtw_rx_reorder_stop_ba(padapter, psta, i, session, gen, 0);/' core/rtw_mlme_ext.c
negative "a second stop of the idle check outside the check" \
	's/(\t+if \(ret != _FAIL\)\n\t+rtw_rx_reorder_stop_ba\(padapter, psta, i[^\n]*\n)/$1\t\t\t\t\t\trtw_rx_reorder_stop_ba(padapter, psta, i, session, gen, 0);\n/' core/rtw_mlme_ext.c
negative "the agreement is taken after the DELBA" \
	's/(\t\t\trtw_rx_reorder_ba_of\(sta, tid, &session, &gen\);\n)(.*?issue_del_ba\(adapter, sta->cmn.mac_addr, tid, 37, initiator\);\n)/$2$1/s' core/rtw_mlme_ext.c
negative "the station stops reordering with no agreement check" \
	's/\t\t\t\trtw_rx_reorder_stop_ba\(adapter, sta, tid, session, gen, 1\);/\t\t\t\trtw_rx_reorder_stop(adapter, \&sta->recvreorder_ctrl[tid]);/' core/rtw_mlme_ext.c
negative "the idle check stops reordering with no agreement check" \
	's/rtw_rx_reorder_stop_ba\(padapter, psta, i, session, gen, 1\);/rtw_rx_reorder_stop(padapter, \&psta->recvreorder_ctrl[i]);/' core/rtw_mlme_ext.c
negative "an accepted request leaves the agreement as it was" \
	's/\t\tpreorder_ctrl->ba_gen\+\+;\n//' core/rtw_mlme_ext.c
negative "the agreement moves outside the queue lock" \
	's/\t\tpreorder_ctrl->ba_gen\+\+;\n//; s/(\t_enter_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);\n\tif \(!rtw_sta_session_same)/\tpreorder_ctrl->ba_gen++;\n$1/' core/rtw_mlme_ext.c
negative "a refused request stops whatever runs (review3 L3)" \
	's/rtw_rx_reorder_stop_ba\(padapter, psta, pparm->tid, session, gen, 0\);/rtw_rx_reorder_stop(padapter, preorder_ctrl);/' core/rtw_mlme_ext.c
negative "the agreement is read without the queue lock" \
	's/(\t_enter_critical_bh\(&preorder_ctrl->pending_recvframe_queue.lock, &irql\);\n)(\t\*session = READ_ONCE\(sta->session\);\n\t\*gen = preorder_ctrl->ba_gen;\n)/$2$1/'
negative "the idle check stops reordering before it sends its DELBA" \
	's/(\t\t\t\t\t\tif \(!from_timer\)\n.*?issue_del_ba\(padapter,  psta->cmn.mac_addr, i, 39, 0\);\n)(\t\t\t\t\t\t\/\*\n\t\t\t\t\t\t \* as at a DELBA received:.*?\t\t\t\t\t\tif \(ret != _FAIL\)\n\t\t\t\t\t\t\trtw_rx_reorder_stop_ba\([^\n]*\n)/$2$1/s' core/rtw_mlme_ext.c
negative "the note after the delivery reads the frame's TID" \
	's/\trecv_set_iseq_after_mpdu_process\(preorder_ctrl, seq_num, __func__\);/\trecv_set_iseq_after_mpdu_process(prframe->u.hdr.preorder_ctrl, seq_num, __func__);/'
negative "the note after the delivery reads the frame's number" \
	's/\trecv_set_iseq_after_mpdu_process\(preorder_ctrl, seq_num, __func__\);/\trecv_set_iseq_after_mpdu_process(preorder_ctrl, pattrib->seq_num, __func__);/'
negative "the TID is taken after the delivery" \
	's/\tpreorder_ctrl = prframe->u\.hdr\.preorder_ctrl;\n(.*?\tret = recv_process_mpdu\(padapter, prframe\);\n)/$1\tpreorder_ctrl = prframe->u.hdr.preorder_ctrl;\n/s'
negative "the frame is counted after the delivery" \
	's/(\tret = recv_process_mpdu\(padapter, prframe\);\n)/$1\tcount_rx_stats(padapter, prframe, NULL);\n/'
negative "no note before the delivery" \
	's/\trecv_set_iseq_before_mpdu_process\(preorder_ctrl, seq_num, __func__\);\n//'

negative "a session begins at the request's number, the note unread (L1)" \
	's/rtw_rx_win_place\(ssn, READ_ONCE\(preorder_ctrl->trusted_seq\)\)\);/ssn);/'
negative "a session begins at the debug note" \
	's/rtw_rx_win_place\(ssn, READ_ONCE\(preorder_ctrl->trusted_seq\)\)\);/rtw_rx_win_place(ssn, preorder_ctrl->plain_seq));/'
negative "the begin reads the note as a plain load" \
	's/rtw_rx_win_place\(ssn, READ_ONCE\(preorder_ctrl->trusted_seq\)\)\);/rtw_rx_win_place(ssn, preorder_ctrl->trusted_seq));/'
negative "the begin keeps the note" \
	's/(\trtw_rx_win_begin\([^\n]*\n)\tWRITE_ONCE\(preorder_ctrl->trusted_seq, 0xffff\);\n/$1/'
negative "the begin clears the note after reordering is on" \
	's/(\trtw_rx_win_begin\([^\n]*\n)\tWRITE_ONCE\(preorder_ctrl->trusted_seq, 0xffff\);\n(.*?\tsmp_store_release\(&preorder_ctrl->enable, _TRUE\);\n)/$1$2\tWRITE_ONCE(preorder_ctrl->trusted_seq, 0xffff);\n/s'
negative "the end of the association keeps the note" \
	's/(\tpreorder_ctrl->plain_seq = 0xffff;\n)\tWRITE_ONCE\(preorder_ctrl->trusted_seq, 0xffff\);\n/$1/'
negative "the end of a session keeps the note" \
	's/\tWRITE_ONCE\(preorder_ctrl->trusted_seq, 0xffff\);\n(\t\/\* after the deliveries)/$1/'
negative "a new station's TIDs keep a note from before" \
	's/\t\t\tpreorder_ctrl->trusted_seq = 0xffff;\n//' core/rtw_sta_mgt.c
negative "an unvouched frame notes where a session begins" \
	's/if \(preorder_ctrl && trust == RTW_RX_TRUSTED && READ_ONCE/if (preorder_ctrl \&\& READ_ONCE/'
negative "a frame past a running session notes where the next begins" \
	's/if \(preorder_ctrl && trust == RTW_RX_TRUSTED && READ_ONCE\(preorder_ctrl->enable\) == _FALSE\)/if (preorder_ctrl \&\& trust == RTW_RX_TRUSTED)/'
negative "the note is the frame's own number" \
	's/WRITE_ONCE\(preorder_ctrl->trusted_seq, \(seq_num \+ 1\) & 0xfff\);/WRITE_ONCE(preorder_ctrl->trusted_seq, seq_num);/'
negative "a frame the delivery refused notes where a session begins" \
	's/(\tif \(ret == _FAIL\)\n\t\tgoto _recv_data_drop;\n)(\t\/\*[^\n]*\*\/\n)?(\trtw_rx_reorder_note_trusted\(preorder_ctrl, trust, seq_num\);\n)/$3$1/'
negative "the trust is read after the delivery" \
	's/\ttrust = prframe->u\.hdr\.trust;\n//; s/(\tret = recv_process_mpdu\(padapter, prframe\);\n)/$1\ttrust = prframe->u.hdr.trust;\n/'
negative "no frame notes where a session begins" \
	's/\trtw_rx_reorder_note_trusted\(preorder_ctrl, trust, seq_num\);\n//'
negative "another place writes the note" \
	's/(\t\treorder_ctrl->plain_seq = seq_num;\n)/$1\t\treorder_ctrl->trusted_seq = seq_num;\n/'
negative "the wait runs from the head only (review L3)" \
	's/(\t\tif \(now - prframe->u\.hdr\.reorder_since > now - oldest\)\n\t\t\toldest = prframe->u\.hdr\.reorder_since;\n)/$1\t\tbreak;\n/'
negative "the walk stops at the first frame older than now" \
	's/\t\tif \(now - prframe->u\.hdr\.reorder_since > now - oldest\)\n\t\t\toldest = prframe->u\.hdr\.reorder_since;\n/\t\tif (now - prframe->u.hdr.reorder_since > now - oldest) {\n\t\t\toldest = prframe->u.hdr.reorder_since;\n\t\t\tbreak;\n\t\t}\n/'
negative "the walk skips every other frame" \
	's/(oldest = now;\n\n\tfor \(plist = get_next\(phead\); plist != phead; plist = )get_next\(plist\)\)/$1get_next(get_next(plist)))/'
negative "the walk starts after the head" \
	's/(oldest = now;\n\n\tfor \(plist = )get_next\(phead\);/$1get_next(get_next(phead));/'
negative "the walk starts from a stamp older than any" \
	's/systime now = rtw_get_current_time\(\), oldest = now;/systime now = rtw_get_current_time(), oldest = 0;/'
negative "the walk reads the free queue" \
	's/(rtw_rx_reorder_wait_left\(struct recv_reorder_ctrl \*preorder_ctrl\)\n\{\n\t_list \*phead = get_list_head\()&preorder_ctrl->pending_recvframe_queue\)/$1\&preorder_ctrl->padapter->recvpriv.free_recv_queue)/'

echo "rx-reorder audit: $((total - fail)) of $total negative tests fail the audit"
[ "$fail" = 0 ]
