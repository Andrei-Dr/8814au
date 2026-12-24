#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when the RX path of core/rtw_recv.c stops standing on the rules of
# include/rtw_rx_trust.h. The host test proves the rules; this audit holds
# the driver to calling them the way the proof assumes:
#   1. recv_decache() takes its verdict from rtw_rx_dup(), on the memory of
#      the frame's class, with the frame's own Retry bit and the trust noted
#      in the frame, and writes that memory nowhere itself; nothing else in
#      the file writes it, and a new station starts with all four memories
#      empty (rtw_rx_dup_init(), core/rtw_sta_mgt.c). It logs the duplicates
#      it drops at debug level only (RTW_DBG): anyone can send them at will;
#   2. recv_func_posthandle() notes the frame's trust and is the one caller
#      of recv_decache(): after decryptor(), which is what makes a protected
#      frame one of the peer, and before reassembly (recvframe_chk_defrag());
#      a duplicate is freed and leaves. The frame header's validation, which
#      runs before decryption, does not look for duplicates, and the trust is
#      noted nowhere else;
#   3. the trust noted is rtw_rx_frame_trust() of the frame:
#      rtw_rx_trust() with, for a frame that was not protected, whether a
#      key is expected for it (rtw_rx_frame_key_expected(), which the
#      delivery gate asks too, over rtw_rx_key_expected()): on a protected
#      BSS a station's TDLS peer sends by the direct path only under a key,
#      held yet or not; else the link has a cipher
#      for the frame's kind (pairwise or group, by its receiver address), or
#      this is an AP's BSS with key management, where a station's entry has
#      no cipher until its key is set and one that never associated has
#      none at all; for a protected one, rtw_rx_frame_stale(), read
#      under the TID's queue lock while a block ack session runs;
#   4. recv_indicatepkt_reorder() asks rtw_rx_in_session() of that trust
#      before it takes the queue lock or lets the window judge the frame,
#      and a frame that is not in the session leaves as a frame of a TID
#      without one does: not queued, not dropped there;
#   5. recvframe_chk_defrag() asks rtw_rx_frag_joins() of that trust and of
#      what waits in the station's queue (recvframe_defrag_q_trusted(): the
#      trust of the first fragment queued), under the queue's lock, once
#      recvframe_defrag_q_expire() has dropped an MSDU past its time limit
#      (no fragment continues one, so what waits is an MSDU that can still
#      be completed), and before a first fragment may abandon the queue or
#      a later one is held against it; a fragment that does not join is
#      counted for what it is (a replay, or unprotected data) and freed, and
#      the queue is left;
#   6. after that and before a first fragment may abandon the queue, a
#      fragment that
#      recvframe_defrag_copy() finds to be a copy of one of the peer's MSDU
#      (rtw_rx_frag_copy() of the queue's last fragment, asked only for a
#      protected fragment, a trusted queue, the same key and the same packet
#      number slot) is counted as a replay and freed, and the queue is left.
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

# the lines of a file that are code: no comment lines
code() {
	grep -v -E '^[[:space:]]*(/\*|\*)' "$1"
}

audit() {
	root=$1
	bad=0
	recv=$root/core/rtw_recv.c
	sta=$root/core/rtw_sta_mgt.c

	# 1. the rule, on the class's memory, with the frame's Retry bit and the trust handed in
	b=$(body "$recv" recv_decache)
	echo "$b" | grep -Fq 'if (rtw_rx_dup(prxseq, precv_frame->u.hdr.trust, GetRetry(precv_frame->u.hdr.rx_data), seq_ctrl)) {' || {
		echo "recv_decache() must take its verdict from rtw_rx_dup(), with the frame's Retry bit and the trust noted in the frame"
		bad=1
	}
	for slot in 'bmc_tid_rxseq[pattrib->priority]' 'rxcache.tid_rxseq[pattrib->priority]' 'nonqos_bmc_rxseq' 'nonqos_rxseq'; do
		echo "$b" | grep -Fq "prxseq = &psta->sta_recvpriv.$slot;" || {
			echo "recv_decache() must choose the memory of the frame's class ($slot)"
			bad=1
		}
	done
	echo "$b" | grep -F 'RTW_INFO(' | grep -Fvq 'RTW_INFO("DBG_RX_DROP_FRAME ' && {
		echo "recv_decache() must log the duplicates it drops at debug level only (RTW_DBG), outside DBG_RX_DROP_FRAME"
		bad=1
	}
	echo "$b" | grep -Fq 'struct rtw_rx_dup *prxseq;' || {
		echo "recv_decache() must hold the memory as the rule's own structure"
		bad=1
	}
	n=$(code "$recv" | grep -Ec '(tid_rxseq(\[[^]]*\])?|nonqos_rxseq|nonqos_bmc_rxseq|\*prxseq|prxseq)(\.|->)(peer|anyone|has_peer|has_anyone)')
	[ "$n" = 0 ] || {
		echo "rtw_recv.c reaches into the duplicate memory outside rtw_rx_dup() in $n place(s)"
		bad=1
	}
	for slot in 'rxcache.tid_rxseq[i]' 'bmc_tid_rxseq[i]' 'nonqos_rxseq' 'nonqos_bmc_rxseq'; do
		code "$sta" | grep -Fq "rtw_rx_dup_init(&psta->sta_recvpriv.$slot);" || {
			echo "rtw_sta_mgt.c must start a new station with an empty duplicate memory ($slot)"
			bad=1
		}
	done
	n=$(code "$recv" | grep -Fc 'rtw_rx_dup(')
	[ "$n" = 1 ] || {
		echo "rtw_rx_dup() must be called in one place of rtw_recv.c, found $n"
		bad=1
	}

	# 2. one caller: after decryption, before reassembly; a duplicate is freed and leaves
	n=$(code "$recv" | grep -Fc 'recv_decache(')
	[ "$n" = 2 ] || {
		echo "recv_decache() must have one caller in rtw_recv.c, found $((n - 1))"
		bad=1
	}
	b=$(body "$recv" recv_func_posthandle)
	echo "$b" | awk '
		/prframe = decryptor\(padapter, prframe\);/ { d = NR }
		/prframe->u.hdr.trust = rtw_rx_frame_trust\(padapter, prframe\);/ { t = NR }
		/if \(recv_decache\(prframe\) == _FAIL\) \{/ { c = NR; in_c = 1 }
		in_c && /rtw_free_recvframe\(prframe, pfree_recv_queue\);/ { f = 1 }
		in_c && /ret = _FAIL;/ { r = 1 }
		in_c && /goto _exit_recv_func;/ { g = 1 }
		in_c && /^\t\}/ { in_c = 0 }
		/prframe = recvframe_chk_defrag\(padapter, prframe\);/ { m = NR }
		END { exit !(d && t && c && m && d < t && t < c && c < m && f && r && g) }' || {
		echo "recv_func_posthandle() must note the frame's trust after decryptor(), then look for a duplicate before recvframe_chk_defrag(), free it and leave"
		bad=1
	}
	n=$(code "$recv" | grep -Ec 'hdr\.trust[[:space:]]*(=[^=]|\+\+|--|[-+|&^]=)')
	[ "$n" = 1 ] || {
		echo "the frame's trust must be noted in one place of rtw_recv.c, found $n"
		bad=1
	}

	# 3. the trust: whether a key is expected for an unprotected frame (one helper, the delivery gate's too), the packet number for a protected one
	b=$(body "$recv" rtw_rx_frame_trust)
	echo "$b" | awk '
		/if \(pattrib->encrypt == _NO_PRIVACY_\) \{/ { u = NR; in_u = 1 }
		in_u && /return rtw_rx_trust\(0, rtw_rx_frame_key_expected\(adapter, prframe\), 0\);/ { t = 1 }
		in_u && /^\t\}/ { in_u = 0 }
		END { exit !(u && t) }' || {
		echo "rtw_rx_frame_trust(): a frame that was not protected must be judged by whether a key is expected for it (rtw_rx_frame_key_expected())"
		bad=1
	}
	k=$(body "$recv" rtw_rx_frame_key_expected)
	echo "$k" | awk '
		/GET_ENCRY_ALGO\(\(&adapter->securitypriv\), prframe->u.hdr.psta, cipher, IS_MCAST\(pattrib->ra\)\);/ { a = NR }
		/return rtw_rx_key_expected\(cipher != _NO_PRIVACY_ \|\| tdls_direct, rtw_ap_bss_keyed\(adapter\)\);/ { t = NR }
		END { exit !(a && t && a < t) }' || {
		echo "rtw_rx_frame_key_expected(): a frame that was not protected must be judged by the link's cipher for its kind, on an AP by the BSS's key management, and on a protected BSS by whether a station's TDLS peer sent it by the direct path"
		bad=1
	}
	echo "$k" | grep -Fq 'u8 cipher = _NO_PRIVACY_;' || {
		echo "rtw_rx_frame_key_expected(): the cipher must start as none (the macro leaves it alone for a mode it does not know)"
		bad=1
	}
	g=$(body "$recv" rtw_rx_gate)
	echo "$g" | grep -Fq 'key_set = rtw_rx_frame_key_expected(adapter, rframe);' || {
		echo "rtw_rx_gate(): a frame that was not protected must be judged by the helper its trust is judged by"
		bad=1
	}
	echo "$b" | awk '
		/if \(prframe->u.hdr.rx_key && preorder_ctrl && smp_load_acquire\(&preorder_ctrl->enable\) != _FALSE\) \{/ { s = NR }
		/_enter_critical_bh_lazy\(&preorder_ctrl->pending_recvframe_queue.lock, &irql\);/ { l = NR }
		/stale = rtw_rx_frame_stale\(prframe\);/ { if (!r1) r1 = NR; else r2 = NR }
		/_exit_critical_bh_lazy\(&preorder_ctrl->pending_recvframe_queue.lock, &irql\);/ { x = NR }
		/return rtw_rx_trust\(1, 1, stale\);/ { t = NR }
		END { exit !(s && l && r1 && x && r2 && t && s < l && l < r1 && r1 < x && x < r2 && r2 < t) }' || {
		echo "rtw_rx_frame_trust(): a protected frame must be judged by rtw_rx_frame_stale(), read under the queue lock while a session runs"
		bad=1
	}
	n=$(echo "$b" | grep -Ec 'return (RTW_RX_|rtw_rx_trust\()')
	[ "$n" = 3 ] || {
		echo "rtw_rx_frame_trust() must have its three ways out (mesh, not protected, protected), found $n"
		bad=1
	}

	# 4. the session is asked before the window is
	b=$(body "$recv" recv_indicatepkt_reorder)
	echo "$b" | awk '
		/^\tif \(!rtw_rx_in_session\(prframe->u.hdr.trust\)\)$/ { u = NR; getline; if ($0 ~ /^\t\tgoto _success_exit;$/) g = 1 }
		/_enter_critical_bh_lazy\(&ppending_recvframe_queue->lock, &irql\);/ { if (!l) l = NR }
		/check_indicate_seq\(/ { if (!c) c = NR }
		/enqueue_reorder_recvframe\(/ { if (!e) e = NR }
		END { exit !(u && g && l && c && e && u < l && l < c && c < e) }' || {
		echo "recv_indicatepkt_reorder(): a frame that is not in the session must leave through _success_exit before the queue lock and the window"
		bad=1
	}
	n=$(code "$recv" | grep -Fc 'rtw_rx_in_session(')
	[ "$n" = 1 ] || {
		echo "rtw_rx_in_session() must be asked in one place of rtw_recv.c, found $n"
		bad=1
	}

	# 5. reassembly: asked under the lock, behind the drop of an MSDU past
	#    its time limit, before a first fragment can abandon the queue
	b=$(body "$recv" recvframe_chk_defrag)
	echo "$b" | awk '
		/_enter_critical_bh\(&pdefrag_q->lock, &irqL\);/ { l = NR }
		/^\trecvframe_defrag_q_expire\(padapter, pdefrag_q, psta->sta_recvpriv\.defrag_start\);$/ { e = NR; ne++ }
		/if \(!rtw_rx_frag_joins\(pfhdr->trust, recvframe_defrag_q_trusted\(pdefrag_q\)\)\) \{/ { j = NR; in_j = 1 }
		in_j && /_exit_critical_bh\(&pdefrag_q->lock, &irqL\);/ { x = 1 }
		in_j && /rtw_rx_drop\(&padapter->recvpriv, pfhdr->trust == RTW_RX_STALE \? RTW_RX_DROP_REPLAY : RTW_RX_DROP_PLAINTEXT\);/ { d = 1 }
		in_j && /rtw_free_recvframe\(precv_frame, pfree_recv_queue\);/ { f = 1 }
		in_j && /return NULL;/ { r = 1 }
		in_j && /recvframe_defrag_q_drop\(/ { q = 1 }
		in_j && /^\t\}/ { in_j = 0 }
		/recvframe_defrag_q_drop\(padapter, pdefrag_q\);/ { if (!a) a = NR }
		/recvframe_defrag_continues\(/ { if (!c) c = NR }
		END { exit !(l && e && ne == 1 && j && a && c && l < e && e < j && j < a && j < c && x && d && f && r && !q) }' || {
		echo "recvframe_chk_defrag(): a fragment that does not join must be counted, freed and leave the queue alone, under the lock, behind the drop of an MSDU past its time limit and before a first fragment can abandon the queue"
		bad=1
	}
	b=$(body "$recv" recvframe_defrag_q_trusted)
	if ! echo "$b" | grep -Fq 'if (_rtw_queue_empty(defrag_q) == _TRUE)' ||
	   ! echo "$b" | grep -Fq 'return LIST_CONTAINOR(get_next(get_list_head(defrag_q)), union recv_frame, u)->u.hdr.trust == RTW_RX_TRUSTED;'; then
		echo "recvframe_defrag_q_trusted() must answer with the trust of the first fragment queued, and no for an empty queue"
		bad=1
	fi

	# 6. a copy of a fragment of the peer's MSDU: refused under the lock, the queue stays
	b=$(body "$recv" recvframe_chk_defrag)
	echo "$b" | awk '
		/if \(!rtw_rx_frag_joins\(/ { if (!j) j = NR }
		/^\tif \(recvframe_defrag_copy\(pdefrag_q, pfhdr, fragnum, psta->sta_recvpriv.defrag_start\)\) \{$/ { k = NR; in_k = 1; next }
		in_k && /^\t\t_exit_critical_bh\(&pdefrag_q->lock, &irqL\);$/ { x = 1 }
		in_k && /^\t\trtw_rx_drop\(&padapter->recvpriv, RTW_RX_DROP_REPLAY\);$/ { d = 1 }
		in_k && /^\t\trtw_free_recvframe\(precv_frame, pfree_recv_queue\);$/ { f = 1 }
		in_k && /^\t\treturn NULL;$/ { r = 1 }
		in_k && /recvframe_defrag_q_drop\(/ { q = 1 }
		in_k && /^\t\}$/ { in_k = 0 }
		/recvframe_defrag_q_drop\(padapter, pdefrag_q\);/ { if (!a) a = NR }
		/recvframe_defrag_continues\(/ { if (!c) c = NR }
		END { exit !(j && k && a && c && j < k && k < a && k < c && x && d && f && r && !q) }' || {
		echo "recvframe_chk_defrag(): a copy of a fragment of the peer's MSDU must be counted as a replay, freed and leave the queue alone, after the join check and before a first fragment can abandon the queue"
		bad=1
	}
	b=$(body "$recv" recvframe_defrag_copy)
	for want in \
		'if (!pfhdr->rx_key || !recvframe_defrag_q_trusted(defrag_q))' \
		'ptail = &LIST_CONTAINOR(get_list_head(defrag_q)->prev, union recv_frame, u)->u.hdr;' \
		'if (ptail->rx_key != pfhdr->rx_key' \
		'|| rtw_rx_pn_slot(ptail->attrib.qos, ptail->attrib.priority) != rtw_rx_pn_slot(pfhdr->attrib.qos, pfhdr->attrib.priority))' \
		'return rtw_rx_frag_copy(ptail->attrib.encrypt == _AES_, ptail->attrib.pn, pfhdr->attrib.pn, fragnum == 0,' \
		'fragnum != 0 && recvframe_defrag_continues(defrag_q, pfhdr, start));'; do
		echo "$b" | grep -Fq -- "$want" || {
			echo "recvframe_defrag_copy(): missing: $want"
			bad=1
		}
	done
	n=$(code "$recv" | grep -Fc 'rtw_rx_frag_copy(')
	[ "$n" = 1 ] || {
		echo "rtw_rx_frag_copy() must be asked in one place of rtw_recv.c, found $n"
		bad=1
	}

	return $bad
}

if [ "${1:-}" != --selftest ]; then
	audit "${ROOT:-$here/../..}" || exit 1
	echo "rx-trust audit: ok"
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
	cp "$src/core/rtw_recv.c" "$src/core/rtw_sta_mgt.c" "$tmp/t/core/"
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

call='\t\/\* a duplicate: freed like the frames the address filters turn away, and not a drop \*\/\n\tif \(recv_decache\(prframe\) == _FAIL\) \{\n\t\trtw_free_recvframe\(prframe, pfree_recv_queue\);\n\t\tret = _FAIL;\n\t\tgoto _exit_recv_func;\n\t\}\n\n'

negative "duplicates are not looked for" \
	"s/$call//"
negative "duplicates are looked for before decryption" \
	"s/(\tprframe = decryptor\(padapter, prframe\);\n.*?)($call)/\$2\$1/s"
negative "duplicates are looked for after reassembly" \
	"s/($call)(.*?\tpattrib = &prframe->u.hdr.attrib;\n\n)/\$2\$1/s"
negative "the header's validation looks for duplicates too" \
	's/(\tprecv_frame->u.hdr.rx_key = NULL;\n)/$1\tif (recv_decache(precv_frame) == _FAIL)\n\t\treturn _FAIL;\n/'
negative "every frame is trusted" \
	's/prframe->u.hdr.trust = rtw_rx_frame_trust\(padapter, prframe\);/prframe->u.hdr.trust = RTW_RX_TRUSTED;/'
negative "the trust is noted after the duplicates are looked for" \
	"s/(\tprframe->u.hdr.trust = rtw_rx_frame_trust\(padapter, prframe\);\n\n)($call)/\$2\$1/s"
negative "the trust is noted before decryption" \
	's/(\tprframe = decryptor\(padapter, prframe\);\n.*?)(\tprframe->u.hdr.trust = rtw_rx_frame_trust\(padapter, prframe\);\n)/$2$1/s'
negative "another place changes a frame'\''s trust" \
	's/(\tprecv_frame->u.hdr.rx_key = NULL;\n)/$1\tprecv_frame->u.hdr.trust = RTW_RX_TRUSTED;\n/'
negative "a duplicate goes on" \
	's/(\t\trtw_free_recvframe\(prframe, pfree_recv_queue\);\n\t\tret = _FAIL;\n)\t\tgoto _exit_recv_func;\n(\t\}\n\n#ifdef DBG_RX_BMC_FRAME)/$1$2/'
negative "a duplicate is not freed" \
	's/(== _FAIL\) \{\n)\t\trtw_free_recvframe\(prframe, pfree_recv_queue\);\n(\t\tret = _FAIL;\n\t\tgoto _exit_recv_func;)/$1$2/'
negative "the Retry bit is not read" \
	's/rtw_rx_dup\(prxseq, precv_frame->u.hdr.trust, GetRetry\(precv_frame->u.hdr.rx_data\), seq_ctrl\)/rtw_rx_dup(prxseq, precv_frame->u.hdr.trust, 1, seq_ctrl)/'
negative "the trust noted in the frame is not used" \
	's/rtw_rx_dup\(prxseq, precv_frame->u.hdr.trust, GetRetry/rtw_rx_dup(prxseq, RTW_RX_TRUSTED, GetRetry/'
negative "the memory is written by hand" \
	's/(\tif \(rtw_rx_dup\(prxseq, precv_frame->u.hdr.trust,)/\tprxseq->peer = seq_ctrl;\n$1/'
negative "another place writes the memory" \
	's/(\tprecv_frame->u.hdr.rx_key = NULL;\n)/$1\tpsta->sta_recvpriv.nonqos_rxseq.peer = pattrib->seq_num;\n/'
negative "the memory is marked empty by hand" \
	's/(\tif \(rtw_rx_dup\(prxseq, precv_frame->u.hdr.trust,)/\tprxseq->has_peer = 0;\n$1/'
negative "another place marks the memory empty" \
	's/(\tprecv_frame->u.hdr.rx_key = NULL;\n)/$1\tpsta->sta_recvpriv.rxcache.tid_rxseq[0].has_anyone = 0;\n/'
negative "a duplicate is logged at INFO level" \
	's/RTW_DBG\("%s: tid=%u seq=%d frag=%d\\n"/RTW_INFO("%s: tid=%u seq=%d frag=%d\\n"/'
negative "every duplicate is logged at INFO level" \
	's/(\t\tpsta->sta_stats.duplicate_cnt\+\+;\n)/$1\t\tRTW_INFO("dup\\n");\n/'
negative "the memory is compared by hand" \
	's/(\tif \(rtw_rx_dup\(prxseq, precv_frame->u.hdr.trust,)/\tif (prxseq->anyone == seq_ctrl)\n\t\treturn _FAIL;\n$1/'
negative "a new station'\''s non-QoS memory is left as allocated" \
	's/\trtw_rx_dup_init\(&psta->sta_recvpriv.nonqos_rxseq\);\n//' core/rtw_sta_mgt.c
negative "a new station'\''s per-TID memories are left as allocated" \
	's/\t\trtw_rx_dup_init\(&psta->sta_recvpriv.rxcache.tid_rxseq\[i\]\);\n//' core/rtw_sta_mgt.c
negative "group frames share the memory of unicast ones" \
	's/prxseq = &psta->sta_recvpriv.bmc_tid_rxseq\[pattrib->priority\];/prxseq = \&psta->sta_recvpriv.rxcache.tid_rxseq[pattrib->priority];/'
negative "an unprotected frame is trusted whatever the link" \
	's/return rtw_rx_trust\(0, rtw_rx_frame_key_expected\(adapter, prframe\), 0\);/return RTW_RX_TRUSTED;/'
negative "an unprotected frame is judged by its station entry'\''s cipher alone, which an AP'\''s station has only with its key" \
	's/return rtw_rx_key_expected\(cipher != _NO_PRIVACY_ \|\| tdls_direct, rtw_ap_bss_keyed\(adapter\)\);/return cipher != _NO_PRIVACY_ || tdls_direct;/'
negative "a direct-path frame of a station's TDLS peer is judged by its entry alone" \
	's/ \|\| tdls_direct, rtw_ap_bss_keyed/, rtw_ap_bss_keyed/'
negative "the delivery gate asks a question of its own" \
	's/key_set = rtw_rx_frame_key_expected\(adapter, rframe\);/key_set = 0;/'
negative "the link's cipher is not asked" \
	's/\tGET_ENCRY_ALGO\(\(&adapter->securitypriv\), prframe->u.hdr.psta, cipher, IS_MCAST\(pattrib->ra\)\);\n//'
negative "the cipher asked is always the pairwise one" \
	's/GET_ENCRY_ALGO\(\(&adapter->securitypriv\), prframe->u.hdr.psta, cipher, IS_MCAST\(pattrib->ra\)\);/GET_ENCRY_ALGO((\&adapter->securitypriv), prframe->u.hdr.psta, cipher, 0);/'
negative "no protected frame is stale" \
	's/return rtw_rx_trust\(1, 1, stale\);/return rtw_rx_trust(1, 1, 0);/'
negative "the packet number is read without the session's lock" \
	's/\t\t_enter_critical_bh_lazy\(&preorder_ctrl->pending_recvframe_queue.lock, &irql\);\n(\t\tstale = rtw_rx_frame_stale\(prframe\);\n)\t\t_exit_critical_bh_lazy\(&preorder_ctrl->pending_recvframe_queue.lock, &irql\);\n/$1/'
negative "the lock is given back before the packet number is read" \
	's/(\t\tstale = rtw_rx_frame_stale\(prframe\);\n)(\t\t_exit_critical_bh_lazy\(&preorder_ctrl->pending_recvframe_queue.lock, &irql\);\n)/$2$1/'
negative "a session that runs is not asked for" \
	's/if \(prframe->u.hdr.rx_key && preorder_ctrl && smp_load_acquire\(&preorder_ctrl->enable\) != _FALSE\) \{/if (0) {/'
negative "a frame that was not protected goes through the window" \
	's/\tif \(!rtw_rx_in_session\(prframe->u.hdr.trust\)\)\n\t\tgoto _success_exit;\n//'
negative "a frame that was not protected is dropped at the window" \
	's/(\tif \(!rtw_rx_in_session\(prframe->u.hdr.trust\)\)\n\t\tgoto) _success_exit;/$1 _err_exit;/'
negative "the session is asked after the window has judged the frame" \
	's/(\tif \(!rtw_rx_in_session\(prframe->u.hdr.trust\)\)\n\t\tgoto _success_exit;\n)(.*?\tact = check_indicate_seq\([^\n]*\n)/$2$1/s'
negative "the session is asked about a trust that is not the frame'\''s" \
	's/if \(!rtw_rx_in_session\(prframe->u.hdr.trust\)\)/if (!rtw_rx_in_session(RTW_RX_TRUSTED))/'
guard='\tif \(!rtw_rx_frag_joins\(pfhdr->trust, recvframe_defrag_q_trusted\(pdefrag_q\)\)\) \{\n\t\t_exit_critical_bh\(&pdefrag_q->lock, &irqL\);\n\t\trtw_rx_drop\([^\n]*\n\t\trtw_free_recvframe\(precv_frame, pfree_recv_queue\);\n\t\treturn NULL;\n\t\}\n\n'

negative "any fragment may end the MSDU being reassembled" \
	"s/$guard//"
negative "a first fragment abandons the queue before it is asked" \
	"s/($guard)(.*?)(\tif \(fragnum == 0\) \{\n.*?\n\t\}\n)/\$2\$3\$1/s"
negative "an MSDU past its time limit is kept for the join check" \
	's/\trecvframe_defrag_q_expire\(padapter, pdefrag_q, psta->sta_recvpriv\.defrag_start\);\n//'
negative "an MSDU past its time limit is dropped only behind the join check" \
	"s/(\trecvframe_defrag_q_expire\(padapter, [^\n]*\n)(.*?)($guard)/\$2\$3\$1/s"
negative "an MSDU past its time limit is dropped with the queue's lock given back" \
	's/(\t_enter_critical_bh\(&pdefrag_q->lock, &irqL\);\n)(.*?)(\trecvframe_defrag_q_expire\(padapter, [^\n]*\n)/$3$1$2/s'
negative "an MSDU past its time limit is dropped at two places" \
	's/(\trecvframe_defrag_q_expire\(padapter, [^\n]*\n)/$1$1/'
negative "a refused fragment takes the queue with it" \
	's/(recvframe_defrag_q_trusted\(pdefrag_q\)\)\) \{\n)/$1\t\trecvframe_defrag_q_drop(padapter, pdefrag_q);\n/'
negative "a refused fragment is counted nowhere" \
	's/\t\trtw_rx_drop\(&padapter->recvpriv, pfhdr->trust == RTW_RX_STALE \? RTW_RX_DROP_REPLAY : RTW_RX_DROP_PLAINTEXT\);\n//'
negative "a refused fragment is not freed" \
	's/(RTW_RX_DROP_REPLAY : RTW_RX_DROP_PLAINTEXT\);\n)\t\trtw_free_recvframe\(precv_frame, pfree_recv_queue\);\n/$1/'
negative "a refused fragment goes on into the queue" \
	's/(RTW_RX_DROP_REPLAY : RTW_RX_DROP_PLAINTEXT\);\n\t\trtw_free_recvframe\(precv_frame, pfree_recv_queue\);\n)\t\treturn NULL;\n/$1/'
negative "the queue is asked about with its lock given back" \
	's/(\tif \(!rtw_rx_frag_joins\(pfhdr->trust, recvframe_defrag_q_trusted\(pdefrag_q\)\)\) \{\n)(\t\t_exit_critical_bh\(&pdefrag_q->lock, &irqL\);\n)/$2$1/'
negative "the queue is never taken for the peer'\''s" \
	's/rtw_rx_frag_joins\(pfhdr->trust, recvframe_defrag_q_trusted\(pdefrag_q\)\)/rtw_rx_frag_joins(pfhdr->trust, 0)/'
negative "every fragment is taken for trusted" \
	's/rtw_rx_frag_joins\(pfhdr->trust, recvframe_defrag_q_trusted/rtw_rx_frag_joins(RTW_RX_TRUSTED, recvframe_defrag_q_trusted/'
negative "an empty queue is asked for its first fragment" \
	's/(static int recvframe_defrag_q_trusted\(_queue \*defrag_q\)\n\{\n)\tif \(_rtw_queue_empty\(defrag_q\) == _TRUE\)\n\t\treturn 0;\n\n/$1/'
negative "the queue is judged by its first fragment'\''s cipher, not its trust" \
	's/u.hdr.trust == RTW_RX_TRUSTED;/u.hdr.attrib.encrypt != _NO_PRIVACY_;/'
negative "a queue that began with a recorded fragment is taken for the peer'\''s" \
	's/u.hdr.trust == RTW_RX_TRUSTED;/u.hdr.trust != RTW_RX_UNVOUCHED;/'
copy='\tif \(recvframe_defrag_copy\(pdefrag_q, pfhdr, fragnum, psta->sta_recvpriv.defrag_start\)\) \{\n\t\t_exit_critical_bh\(&pdefrag_q->lock, &irqL\);\n\t\trtw_rx_drop\(&padapter->recvpriv, RTW_RX_DROP_REPLAY\);\n\t\trtw_free_recvframe\(precv_frame, pfree_recv_queue\);\n\t\treturn NULL;\n\t\}\n\n'
negative "a copy of a fragment of the peer's MSDU ends it" \
	"s/$copy//"
negative "a first fragment abandons the queue before the copy check" \
	"s/($copy)(\tif \(fragnum == 0\) \{\n.*?\n\t\}\n)/\$2\$1/s"
negative "a copy takes the queue with it" \
	's/(defrag_start\)\) \{\n)/$1\t\trecvframe_defrag_q_drop(padapter, pdefrag_q);\n/'
negative "a copy is counted as something else" \
	's/(defrag_start\)\) \{\n\t\t_exit_critical_bh\(&pdefrag_q->lock, &irqL\);\n\t\trtw_rx_drop\(&padapter->recvpriv,) RTW_RX_DROP_REPLAY\);/$1 RTW_RX_DROP_DEFRAG);/'
negative "a copy is not freed" \
	's/(RTW_RX_DROP_REPLAY\);\n)\t\trtw_free_recvframe\(precv_frame, pfree_recv_queue\);\n(\t\treturn NULL;\n\t\}\n\n\tif \(fragnum == 0\))/$1$2/'
negative "the copy check gives the lock back first" \
	's/(\tif \(recvframe_defrag_copy\([^\n]*\n)(\t\t_exit_critical_bh\(&pdefrag_q->lock, &irqL\);\n)/$2$1/'
negative "fragments of another key are held against the queue" \
	's/\tif \(ptail->rx_key != pfhdr->rx_key\n\t    \|\| /\tif (/'
negative "fragments of another slot are held against the queue" \
	's/\n\t    \|\| rtw_rx_pn_slot\(ptail->attrib.qos, ptail->attrib.priority\) != rtw_rx_pn_slot\(pfhdr->attrib.qos, pfhdr->attrib.priority\)\)/)/'
negative "a queue that is not the peer's is guarded" \
	's/if \(!pfhdr->rx_key \|\| !recvframe_defrag_q_trusted\(defrag_q\)\)/if (!pfhdr->rx_key)/'
negative "the copy check reads the first fragment, not the last" \
	's/(ptail = &LIST_CONTAINOR\(get_list_head\(defrag_q\))->prev(, union recv_frame, u\)->u.hdr;\n\tif \(ptail->rx_key != pfhdr)/$1->next$2/'
negative "every later fragment is said to continue" \
	's/fragnum != 0 && recvframe_defrag_continues\(defrag_q, pfhdr, start\)\);/fragnum != 0);/'

echo "rx-trust audit: $((total - fail)) of $total negative tests fail the audit"
[ "$fail" = 0 ]
