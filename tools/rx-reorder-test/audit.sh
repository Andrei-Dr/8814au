#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the reorder entry of core/rtw_recv.c stops standing on the rule
# of include/rtw_rx_reorder.h. The host test proves the rule; this audit
# holds the driver to calling it the way the proof assumes:
#   1. check_indicate_seq() takes its verdict from rtw_rx_win_frame() on the
#      TID's own start and size, and writes the start nowhere itself;
#   2. recv_indicatepkt_reorder() hands it rtw_rx_frame_stale() of the frame,
#      before the frame is queued, and a stale frame is counted as a replay
#      and leaves without touching the queue;
#   3. rtw_rx_frame_stale() is the test the delivery makes
#      (rtw_rx_replay_check()): rtw_rx_pn_fresh() on the frame's own key and
#      the slot of its TID;
#   4. the window's start is written in the places this list knows and no
#      others (on arrival only through 1): the forced release and the
#      in-order release, the start of a session, its end, a block ack
#      request, and the two notes of the last number delivered on a TID
#      that has no session (recv_set_iseq_before_mpdu_process() and
#      recv_set_iseq_after_mpdu_process(), around a delivery that did not go
#      through the window).
#
# Environment: ROOT (the driver source tree, default ../..), so that the
# negative tests can run the audit on scratch trees.
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2

# the text of one function of a file: from its first line to the closing brace in column one
body() {
	awk -v f="$2" '$0 ~ ("^(static )?[a-z_ ]+[ *]" f "\\(") && !/;$/ { p = 1 } p { print } p && /^}/ { exit }' "$1"
}

audit() {
	root=$1
	bad=0
	recv=$root/core/rtw_recv.c

	# 1. the rule, on the TID's own window, and no other write of the start there
	b=$(body "$recv" check_indicate_seq)
	echo "$b" | grep -Fq 'act = rtw_rx_win_frame(&preorder_ctrl->indicate_seq, preorder_ctrl->wsize_b, stale, seq_num);' || {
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
	echo "$b" | grep -Fq 'act = check_indicate_seq(preorder_ctrl, rtw_rx_frame_stale(prframe), pattrib->seq_num);' || {
		echo "recv_indicatepkt_reorder() must hand check_indicate_seq() rtw_rx_frame_stale() of the frame"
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
	[ "$n" = 7 ] || {
		echo "the window's start is written in $n places of rtw_recv.c, this audit knows 7"
		bad=1
	}
	for w in 'preorder_ctrl->indicate_seq = pattrib->seq_num;' \
		'preorder_ctrl->indicate_seq = (preorder_ctrl->indicate_seq + 1) & 0xFFF;' \
		'preorder_ctrl->indicate_seq = 0xFFFF;' \
		'preorder_ctrl->indicate_seq = 0xffff;' \
		'preorder_ctrl->indicate_seq = start_seq;' \
		'reorder_ctrl->indicate_seq = seq_num;' \
		'reorder_ctrl->indicate_seq = (reorder_ctrl->indicate_seq + 1) % 4096;'; do
		grep -Fq "$w" "$recv" || {
			echo "a writer of the window's start this audit knows is gone: $w"
			bad=1
		}
	done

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

negative() {
	name=$1 subst=$2
	total=$((total + 1))
	rm -rf "$tmp/t" && mkdir -p "$tmp/t/core" || exit 2
	cp "$src/core/rtw_recv.c" "$tmp/t/core/"
	perl -0pi -e "$subst" "$tmp/t/core/rtw_recv.c"
	if cmp -s "$src/core/rtw_recv.c" "$tmp/t/core/rtw_recv.c"; then
		echo "STALE    $name: the pattern does not match rtw_recv.c"
		fail=$((fail + 1))
		return
	fi
	if audit "$tmp/t" >/dev/null 2>&1; then
		echo "PASSED   $name"
		fail=$((fail + 1))
	fi
}

negative "no frame is ever stale for the window" \
	's/check_indicate_seq\(preorder_ctrl, rtw_rx_frame_stale\(prframe\), /check_indicate_seq(preorder_ctrl, 0, /'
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
	's/act = rtw_rx_win_frame\(&preorder_ctrl->indicate_seq, preorder_ctrl->wsize_b, stale, seq_num\);/act = RTW_RX_WIN_IN;/'
negative "the rule runs with no frame ever stale" \
	's/(act = rtw_rx_win_frame\(&preorder_ctrl->indicate_seq, preorder_ctrl->wsize_b, )stale(, seq_num\);)/${1}0$2/'
negative "check_indicate_seq() moves the start itself" \
	's/(\treturn act;\n\}\n\nstatic int enqueue_reorder_recvframe)/\tpreorder_ctrl->indicate_seq = seq_num;\n$1/'
negative "the stale test comes after the queue" \
	's/(\tact = check_indicate_seq\(preorder_ctrl, rtw_rx_frame_stale\(prframe\), pattrib->seq_num\);\n)(.*?)(\tif \(!enqueue_reorder_recvframe\(preorder_ctrl, prframe\)\) \{\n.*?\n\t\}\n)/$3$1$2/s'
negative "another place writes the window's start" \
	's/(\tif \(!enqueue_reorder_recvframe\(preorder_ctrl, prframe\)\) \{\n)/\tpreorder_ctrl->indicate_seq \&= 0xfff;\n$1/'

echo "rx-reorder audit: $((total - fail)) of $total negative tests fail the audit"
[ "$fail" = 0 ]
