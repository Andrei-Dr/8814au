#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Fail when a caller that waits for a queued command stops holding to the
# rules of include/rtw_cmd_rules.h (main.c tests the rules and the wait):
#   1. every function that queues a command with a submit context on its
#      stack waits for it by rtw_cmd_wait(), on the adapter whose command
#      private it queued to, and reports the verdict; none clears the context
#      of a command (which left a late command queued, to run after its caller
#      gave up), and no other function sets one. These are the fifteen;
#   2. rtw_cmd_wait() waits, reads the end under the caller adapter's
#      sctx_mutex, takes a late command back out of the queue there, waits
#      more only for one the thread has in hand, lets go of a taken back one
#      the way the thread lets go of one it never ran; on the command thread
#      itself it does not wait: it takes the command back and runs it there,
#      as the thread runs one (rtw_cmd_run_here()), so it is neither lost nor
#      waited for behind the handler that queued it;
#   3. rtw_cmd_wait_end() reads the end from the context, and
#      rtw_cmd_unqueue() looks in the queue the command was put in, under its
#      lock;
#   4. what a command holds beyond its parameters is let go in one place,
#      rtw_cmd_not_run(), for the three ways a queued command does not run
#      (the filter, the drain, the take back): a channel switch that is not
#      made is cleared, a buffer of its own is freed and forgotten;
#   5. the thread ends a context under its command's adapter's sctx_mutex,
#      and that adapter is the one rtw_enqueue_cmd() was given;
#   6. no command handler, event callback or function run in the thread can
#      reach RTNL or the wiphy mutex by direct calls: a waiting cfg80211 op
#      may hold them, and it waits for the handler of its command;
#   7. rtw_mgnt_tx_cmd() is given the caller's frame, which nl80211 frees
#      once the caller returns: it refuses to queue it without a wait, and
#      every caller waits or runs it directly.
#   8. a command the thread ran is freed once, by its callback where the
#      command code has one (rtw_cmd_callback[]), on every path of it.
#   9. the TX status of a frame user space hands to cfg80211_rtw_mgmt_tx() is
#      its verdict, reported once: after the tries with their result, or for an
#      SAE confirm the driver holds, when it is sent or dropped; a frame the
#      path does not send is refused, and nothing else reports a TX status.
#
# Environment: ROOT (the driver source tree, default ../..), so that the
# negative tests can run the audit on scratch trees.
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2

# the lines of a function's body: body <file> <regex of its first line>
body() {
	START=$2 awk '$0 ~ ENVIRON["START"] { p = 1; next } p && /^\}/ { exit } p { print }' "$1"
}

code() { # stdin without comment lines
	grep -Ev '^[[:space:]]*(/\*|\*([[:space:]/]|$))'
}

# the C files the waiters and the call graph are read from
sources() {
	find "$1/core" "$1/hal" "$1/os_dep" "$1/platform" -name '*.c' | sort
}

WAITERS="_p2p_roch_cmd _rtw_lps_ctrl_wk_cmd _rtw_set_chplan_cmd rtw_createbss_cmd rtw_ctrl_txss_wk_cmd rtw_customer_str_cmd
	rtw_disassoc_cmd rtw_flush_all_cam_cmd rtw_free_assoc_resources_cmd rtw_mgnt_tx_cmd rtw_mp_cmd rtw_set_chbw_cmd
	rtw_setopmode_cmd rtw_stop_ap_cmd set_tx_beacon_cmd"

# what can take RTNL or the wiphy mutex, or wait for one that does
SEEDS=rtnl_lock,rtnl_lock_killable,wiphy_lock,unregister_netdev,unregister_netdevice,cfg80211_unregister_netdevice,register_netdev,register_netdevice,wiphy_register,wiphy_unregister,cfg80211_unregister_wdev,rtw_regd_flags_stop

audit() {
	root=$1
	bad=0
	cmd=$root/core/rtw_cmd.c
	mlmeh=$root/include/rtw_mlme_ext.h
	cfg=$root/os_dep/linux/ioctl_cfg80211.c

	# 1. the waiters
	want=$(for f in $WAITERS; do echo "ok $f"; done | sort)
	got=$(sources "$root" | xargs awk -f "$here/waiters.awk" | sort)
	[ "$got" = "$want" ] || {
		echo "the callers that wait for a queued command must be exactly these, each waiting by rtw_cmd_wait() on its own adapter and reporting the verdict:"
		echo "$got" | grep -v '^ok ' | sed 's/^/	/'
		echo "$want" | while read -r ok f; do echo "$got" | grep -qx "ok $f" || echo "	missing $f"; done
		echo "$got" | while read -r ok f; do [ "$ok" = ok ] && ! echo "$want" | grep -qx "ok $f" && echo "	new $f"; done
		bad=1
	}
	sources "$root" | xargs grep -hE '[A-Za-z_][A-Za-z0-9_]*->sctx = ' | grep -vE '^[[:space:]]+[A-Za-z_][A-Za-z0-9_]*->sctx = &sctx;$' |
		grep -vxE '[[:space:]]+pxmitbuf->sctx = NULL;' | grep -vqx '	pcmd->sctx = NULL;' && {
		echo "only a waiter sets the submit context of a command, to its own (\"->sctx = &sctx;\"); a buffer's is not one"
		bad=1
	}
	[ "$(sources "$root" | xargs cat | grep -cx '	pcmd->sctx = NULL;')" -eq 1 ] || {
		echo "only rtw_cmd_run_here() clears the context of a command (its waiter is there)"
		bad=1
	}

	# 2. the wait
	body "$cmd" '^enum rtw_cmd_next rtw_cmd_wait\(_adapter \*adapter, struct cmd_obj \*obj, struct submit_ctx \*sctx, bool \*taken_back\)$' | code | awk '
		/^\tstruct cmd_priv \*pcmdpriv = &adapter->cmdpriv;$/ { p = NR }
		/^\tbool on_thread = GET_PRIMARY_ADAPTER\(adapter\)->cmdThread == current;$/ { t = NR }
		/^\tdo \{$/ { d = NR }
		/^\tif \(on_thread\) \{$/ { ot = NR }
		ot && NR == ot + 1 && /^\t\t_enter_critical_mutex_lock\(&pcmdpriv->sctx_mutex, NULL\);$/ { ol = NR }
		ol && NR == ol + 1 && /^\t\tunqueued = rtw_cmd_unqueue\(adapter, obj\);$/ { oq = NR }
		oq && NR == oq + 1 && /^\t\t_exit_critical_mutex\(&pcmdpriv->sctx_mutex, NULL\);$/ { ou = NR }
		/^\t\treturn rtw_cmd_run_here\(obj\) == H2C_SUCCESS \? RTW_CMD_MADE : RTW_CMD_NOT_MADE;$/ { rh = NR }
		d && NR == d + 1 && /^\t\trtw_sctx_wait\(sctx, __func__\);$/ { w = NR }
		w && NR == w + 1 && /^\t\t_enter_critical_mutex_lock\(&pcmdpriv->sctx_mutex, NULL\);$/ { l = NR }
		l && NR == l + 1 && /^\t\tend = rtw_cmd_wait_end\(sctx->status\);$/ { e = NR }
		e && NR == e + 1 && /^\t\tunqueued = end == RTW_CMD_WAIT_LATE && rtw_cmd_unqueue\(adapter, obj\);$/ { q = NR }
		q && NR == q + 1 && /^\t\t_exit_critical_mutex\(&pcmdpriv->sctx_mutex, NULL\);$/ { u = NR }
		u && NR == u + 1 && /^\t\tnext = rtw_cmd_after_wait\(end, unqueued\);$/ { n = NR }
		n && NR == n + 1 && /^\t\} while \(next == RTW_CMD_WAIT_MORE\);$/ { m = NR }
		/^\tif \(unqueued\) \{$/ { iu = NR }
		iu && NR == iu + 1 && /^\t\trtw_cmd_not_run\(obj\);$/ { nr = NR }
		nr && NR == nr + 1 && /^\t\trtw_free_cmd_obj\(obj\);$/ { fr = NR }
		/^\t\t\*taken_back = unqueued;$/ { tb = NR }
		/^\treturn next;$/ { r = NR }
		/sctx_mutex/ { ns++ }
		/rtw_sctx_wait\(/ { nw++ }
		/rtw_free_cmd_obj\(/ { nf++ }
		END { exit !(p && t && ou > t && rh > ou && d > rh && w && m && iu > m && fr && tb > fr && r > tb && ns == 4 && nw == 1 && nf == 1) }' || {
		echo "rtw_cmd.c: rtw_cmd_wait() must run a command waited for on the command thread there (rtw_cmd_run_here()), and otherwise wait, read the end and take a late command back under the caller adapter's sctx_mutex, wait more only for one the thread has in hand, and let go of a taken back one by rtw_cmd_not_run() before rtw_free_cmd_obj()"
		bad=1
	}

	body "$cmd" '^static u8 rtw_cmd_run_here\(struct cmd_obj \*pcmd\)$' | code | awk '
		/^\tstruct cmd_priv \*pcmdpriv = &GET_PRIMARY_ADAPTER\(pcmd->padapter\)->cmdpriv;$/ { p = NR }
		/^\tpcmd->sctx = NULL;$/ { s = NR }
		/^\t\tcmd_hdl = wlancmds\[pcmd->cmdcode\]\.h2cfuns;$/ { h = NR }
		/^\t\} else if \(_FAIL == rtw_cmd_filter\(pcmdpriv, pcmd\)\) \{$/ { f = NR }
		f && NR == f + 2 && /^\t\trtw_cmd_not_run\(pcmd\);$/ { nr = NR }
		/^\t\tres = cmd_hdl\(pcmd->padapter, pcmd->parmbuf\);$/ { x = NR }
		/^\t\tpcmd_callback = rtw_cmd_callback\[pcmd->cmdcode\]\.callback;$/ { c = NR }
		/^\t\tpcmd_callback\(pcmd->padapter, pcmd\);$/ { cb = NR }
		cb && NR == cb + 2 && /^\t\trtw_free_cmd_obj\(pcmd\);$/ { fr = NR }
		/cmd_buf|pcmdbuf/ { buf++ }
		END { exit !(p && s > p && h > s && nr > f && f > h && x > nr && c > x && fr && !buf) }' || {
		echo "rtw_cmd.c: rtw_cmd_run_here() must run the command as the thread does (filter, handler with its own parameters, callback or free), with no waiter on its context"
		bad=1
	}

	# 3. the end of the wait, and the take back
	body "$cmd" '^static enum rtw_cmd_wait_end rtw_cmd_wait_end\(int status\)$' | code | awk '
		/^\tcase [A-Z_]+:$/ { c = $2; sub(/:$/, "", c); next }
		/^\tdefault:$/ { c = "default"; next }
		c && /^\t\treturn RTW_CMD_WAIT_[A-Z]+;$/ { r = $2; sub(/;$/, "", r); m[c] = r; n++; c = ""; next }
		END { exit !(n == 4 && m["RTW_SCTX_SUBMITTED"] == "RTW_CMD_WAIT_LATE" &&
			m["RTW_SCTX_DONE_SUCCESS"] == "RTW_CMD_WAIT_DONE" &&
			m["RTW_SCTX_DONE_CMD_DROP"] == "RTW_CMD_WAIT_DROPPED" &&
			m["default"] == "RTW_CMD_WAIT_REFUSED") }' || {
		echo "rtw_cmd.c: rtw_cmd_wait_end() must read a command still submitted as late, a done one as made, a dropped one as dropped and every other end as refused"
		bad=1
	}
	body "$cmd" '^static bool rtw_cmd_unqueue\(_adapter \*adapter, struct cmd_obj \*obj\)$' | code | awk '
		/^\t_queue \*queue = &GET_PRIMARY_ADAPTER\(adapter\)->cmdpriv\.cmd_queue;$/ { p = NR }
		/^\t_enter_critical\(&queue->lock, &irqL\);$/ { l = NR }
		/^\t\tif \(LIST_CONTAINOR\(pos, struct cmd_obj, list\) == obj\) \{$/ { c = NR }
		c && NR == c + 1 && /^\t\t\trtw_list_delete\(pos\);$/ { d = NR }
		/^\t_exit_critical\(&queue->lock, &irqL\);$/ { u = NR }
		END { exit !(p && l > p && d > l && u > d) }' || {
		echo "rtw_cmd.c: rtw_cmd_unqueue() must take the command out of the queue it was put in (the primary adapter's), under that queue's lock"
		bad=1
	}

	# 4. a command that does not run
	n=$(sources "$root" | xargs cat | code | grep -c 'rtw_cmd_not_run(')
	nt=$(body "$cmd" '^thread_return rtw_cmd_thread\(thread_context context\)$' | code | grep -cE '^	+rtw_cmd_not_run\(pcmd\);$')
	nw=$(body "$cmd" '^enum rtw_cmd_next rtw_cmd_wait\(' | code | grep -c '^		rtw_cmd_not_run(obj);$')
	nh=$(body "$cmd" '^static u8 rtw_cmd_run_here\(' | code | grep -c '^		rtw_cmd_not_run(pcmd);$')
	[ "$n" -eq 5 ] && [ "$nt" -eq 2 ] && [ "$nw" -eq 1 ] && [ "$nh" -eq 1 ] || {
		echo "rtw_cmd.c: rtw_cmd_not_run() must be called by the thread's filter and drain, by rtw_cmd_wait()'s take back and by rtw_cmd_run_here()'s filter, and nowhere else (calls: $n with the definition, thread $nt, wait $nw, run here $nh)"
		bad=1
	}
	body "$cmd" '^static void rtw_cmd_not_run\(struct cmd_obj \*pcmd\)$' | code | awk '
		/^\tif \(pcmd->cmdcode == GEN_CMD_CODE\(_SetChannelSwitch\)\) \{$/ { s = NR }
		s && NR == s + 1 && /^\t\trtw_csa_ch_clear\(adapter\);$/ { c = NR }
		c && NR == c + 1 && /^\t\treturn;$/ { cr = NR }
		/^\tif \(!pcmd->parmbuf\)$/ { pb = NR }
		/^\tif \(pcmd->cmdcode == GEN_CMD_CODE\(_Set_Drv_Extra\)\) \{$/ { x = NR }
		/^\t\tif \(extra_parm->pbuf && extra_parm->size > 0\) \{$/ { b = NR }
		b && NR == b + 1 && /^\t\t\trtw_mfree\(extra_parm->pbuf, extra_parm->size\);$/ { f = NR }
		f && NR == f + 1 && /^\t\t\textra_parm->pbuf = NULL;$/ { z = NR }
		END { exit !(cr && pb > cr && x > pb && b > x && z) }' || {
		echo "rtw_cmd.c: rtw_cmd_not_run() must clear a channel switch that is not made, before it looks at the parameters, and free and forget a driver-extra command's own buffer"
		bad=1
	}
	body "$cmd" '^thread_return rtw_cmd_thread\(thread_context context\)$' | code | grep -qE -- '->pbuf|rtw_csa_ch_clear\(' && {
		echo "rtw_cmd.c: rtw_cmd_thread() must let go of a command it does not run by rtw_cmd_not_run() only"
		bad=1
	}

	# 5. the context is ended under the lock the waiter reads it under
	body "$cmd" '^thread_return rtw_cmd_thread\(thread_context context\)$' | code | awk '
		/sctx_mutex/ { n++ }
		/^\t\t_enter_critical_mutex_lock\(&\(pcmd->padapter->cmdpriv\.sctx_mutex\), NULL\);$/ { l++ }
		/^\t\t_exit_critical_mutex\(&\(pcmd->padapter->cmdpriv\.sctx_mutex\), NULL\);$/ { u++ }
		END { exit !(n == 4 && l == 2 && u == 2) }' || {
		echo "rtw_cmd.c: rtw_cmd_thread() must end a command's context under its adapter's sctx_mutex, where it runs it and where it drops it"
		bad=1
	}
	body "$cmd" '^u32 rtw_enqueue_cmd\(struct cmd_priv \*pcmdpriv, struct cmd_obj \*cmd_obj\)$' | code | awk '
		/^\tPADAPTER padapter = pcmdpriv->padapter;$/ { a = NR }
		/^\tcmd_obj->padapter = padapter;$/ { s = NR }
		/pcmdpriv = &\(GET_PRIMARY_ADAPTER\(padapter\)->cmdpriv\);/ { p = NR }
		END { exit !(a && s > a && p > s) }' || {
		echo "rtw_cmd.c: rtw_enqueue_cmd() must mark the command with the adapter it was given, before it queues it to the primary one"
		bad=1
	}

	# 6. nothing the thread runs takes RTNL or the wiphy mutex
	reach=$(sources "$root" | SEEDS=$SEEDS xargs awk -f "$here/reach.awk" | cut -d' ' -f1 | sort -u)
	roots=$( {
		awk '/^struct cmd_hdl wlancmds\[\] = \{$/ { p = 1; next } p && /^\};/ { exit } p' "$mlmeh" |
			sed -nE 's/^[[:space:]]*GEN_DRV_CMD_HANDLER\(.*, ([A-Za-z_][A-Za-z0-9_]*)\).*/\1_hdl/p; s/^[[:space:]]*GEN_MLME_EXT_HANDLER\(.*, ([A-Za-z_][A-Za-z0-9_]*)\).*/\1/p'
		awk '/^static struct fwevent wlanevents\[\] = \{$/ { p = 1; next } p && /^\};/ { exit } p' "$mlmeh" |
			sed -nE 's/^[[:space:]]*\{.*, &?([A-Za-z_][A-Za-z0-9_]*)\},.*/\1/p'
		sources "$root" | xargs perl -0ne 'while (/\b(?:rtw|phydm)_run_in_thread_cmd\(\s*[A-Za-z_][A-Za-z0-9_>.-]*\s*,\s*([A-Za-z_][A-Za-z0-9_]*)\s*,/g) { print "$1\n" }'
		echo rtw_cmd_thread
	} | grep -vxE 'NULL|NULL_hdl|func' | sort -u)
	nr=$(echo "$roots" | wc -l)
	echo "$roots" | grep -qx rtw_drvextra_cmd_hdl && echo "$roots" | grep -qx rtw_join_widen_hdl &&
		echo "$roots" | grep -qx rtw_surveydone_event_callback && [ "$nr" -ge 40 ] || {
		echo "the roots of the command thread (wlancmds, wlanevents, rtw_run_in_thread_cmd() functions) were not found ($nr)"
		bad=1
	}
	echo "$reach" | grep -qx rtw_regd_flags_work && echo "$reach" | grep -qx rtw_wdev_unregister || {
		echo "the call graph lost the known RTNL takers: it reads nothing"
		bad=1
	}
	hit=$(printf '%s\n%s\n' "$roots" "$reach" | sort | uniq -d)
	[ -z "$hit" ] || {
		echo "a function the command thread runs reaches RTNL or the wiphy mutex, which a caller waiting for it may hold:" $hit
		bad=1
	}

	# 7. the frame of a management TX is the caller's
	body "$cmd" '^inline u8 rtw_mgnt_tx_cmd\(_adapter \*adapter, u8 tx_ch, u8 no_cck, const u8 \*buf, size_t len, int wait_ack, u8 flags, u8 \*outcome\)$' | code | awk '
		/^\tif \(!\(flags & \(RTW_CMDF_DIRECTLY \| RTW_CMDF_WAIT_ACK\)\)\) \{$/ { g = NR }
		g && NR == g + 1 && /^\t\trtw_warn_on\(1\);$/ { w = NR }
		w && NR == w + 1 && /^\t\treturn _FAIL;$/ { r = NR }
		/rtw_zmalloc\(/ && !z { z = NR }
		END { exit !(r && z > r) }' || {
		echo "rtw_cmd.c: rtw_mgnt_tx_cmd() must refuse, before anything else, to queue the caller's frame without waiting for it"
		bad=1
	}
	calls=$(sources "$root" | xargs cat | code | grep -E '[^A-Za-z0-9_]rtw_mgnt_tx_cmd\(' | grep -vE '^(inline )?u8 rtw_mgnt_tx_cmd\(')
	[ -n "$calls" ] && ! echo "$calls" | grep -vqE ', RTW_CMDF_(WAIT_ACK|DIRECTLY), (&outcome|NULL)\);$' || {
		echo "every caller of rtw_mgnt_tx_cmd() must wait for it (RTW_CMDF_WAIT_ACK) or run it directly (RTW_CMDF_DIRECTLY)"
		bad=1
	}

	# 8. a callback frees the command it was handed, once, on every path
	cbs=$(awk '/^struct _cmd_callback\trtw_cmd_callback\[\] = \{$/ { p = 1; next } p && /^\};/ { exit } p' "$root/include/rtw_cmd.h" |
		sed -nE 's/.*, &?([A-Za-z_][A-Za-z0-9_]*)\},.*/\1/p' | grep -vx NULL | sort -u)
	[ "$(echo "$cbs" | grep -c .)" -ge 5 ] || {
		echo "the callbacks of rtw_cmd_callback[] (include/rtw_cmd.h) were not found"
		bad=1
	}
	for f in $cbs; do
		body "$cmd" "^void $f\\(_adapter[[:space:]]*\\*padapter[[:space:]]*,[[:space:]]*struct cmd_obj \\*pcmd\\)\$" | code | awk '
			/^\trtw_free_cmd_obj\(pcmd\);$/ || /^\trtw_mfree\(\(unsigned char \*\) pcmd, sizeof\(struct cmd_obj\)\);$/ { f = NR; n++ }
			/rtw_free_cmd_obj\(|pcmd, sizeof\(struct cmd_obj\)/ { all++ }
			/^[A-Za-z_][A-Za-z0-9_]*:$/ { l = NR }
			/(^|[^A-Za-z0-9_])return([^A-Za-z0-9_]|$)/ { r++ }
			END { exit !(n == 1 && all == 1 && l < f && !r) }' || {
			echo "rtw_cmd.c: $f() must free the command it is handed once, at its end, on every path"
			bad=1
		}
	done

	# 9. the TX status of a management frame is its verdict, reported once
	mt=$(body "$cfg" '^static int cfg80211_rtw_mgmt_tx\(struct wiphy \*wiphy,$' | code)
	echo "$mt" | awk '
		/^\twhile \(1\) \{$/ && !w { w = NR }
		/^cancel_ps_deny:$/ && !c { c = NR }
		/rtw_cfg80211_mgmt_tx_verdict\(/ { n++; if ($0 == "\trtw_cfg80211_mgmt_tx_verdict(wdev, *cookie, buf, len, tx_ret == _SUCCESS && outcome != RTW_MGNT_TX_UNKNOWN, GFP_KERNEL);") v = NR }
		END { exit !(n == 1 && w && c && v > w && v < c) }' || {
		echo "ioctl_cfg80211.c: cfg80211_rtw_mgmt_tx() must report the TX status once, after its tries, with their result (tx_ret == _SUCCESS, and not a write with no completion)"
		bad=1
	}
	echo "$mt" | awk '
		/^\tif \(rtw_action_frame_parse\(buf, len, &category, &action\) == _FALSE\) \{$/ { p = 1; next }
		p && /^\t\tret = -EINVAL;$/ { e = 1 }
		p && /^\t\tgoto exit;$/ { g = 1; exit }
		END { exit !(e && g) }' || {
		echo "ioctl_cfg80211.c: cfg80211_rtw_mgmt_tx() must refuse (-EINVAL) a frame it does not send, not return as if it went out"
		bad=1
	}
	echo "$mt" | grep -qxF '		retval = rtw_sae_preprocess(padapter, buf, len, _TRUE, *cookie);' || {
		echo "ioctl_cfg80211.c: cfg80211_rtw_mgmt_tx() must hand the frame's cookie to rtw_sae_preprocess(), which may hold it"
		bad=1
	}
	direct=$(sources "$root" | xargs awk '
		FNR == 1 { h = 0 }
		/^void rtw_cfg80211_mgmt_tx_verdict\(/ { h = 1; next }
		h && /^\}/ { h = 0; next }
		!h && /(^|[^A-Za-z0-9_])(rtw_cfg80211_mgmt_tx_status|cfg80211_mgmt_tx_status|cfg80211_action_tx_status)\(/ && !/^[[:space:]]*(\/\*|\*)/ { print FILENAME ": " $0 }')
	[ -z "$direct" ] || {
		echo "a management TX status is reported only by rtw_cfg80211_mgmt_tx_verdict():" "$direct"
		bad=1
	}
	ea=$(body "$cfg" '^void rtw_cfg80211_external_auth_status\(struct wiphy \*wiphy, struct net_device \*dev,$' | code)
	echo "$ea" | awk '
		/^\t\t\t\tcookie = psta->auth_cookie;$/ { k = NR }
		/^\t\t\t\ttx_ret = rtw_mgnt_tx_cmd\(padapter, pmlmeext->cur_channel, 1, buf, len, 0, RTW_CMDF_DIRECTLY, NULL\);$/ { s = NR }
		/rtw_cfg80211_mgmt_tx_verdict\(/ { n++; if ($0 == "\t\trtw_cfg80211_mgmt_tx_verdict(padapter->rtw_wdev, cookie, buf, len, tx_ret == _SUCCESS, GFP_KERNEL);") v = NR }
		/^\t\trtw_mfree\(buf, len\);$/ { f = NR }
		END { exit !(n == 1 && k && s > k && v > s && f > v) }' || {
		echo "ioctl_cfg80211.c: rtw_cfg80211_external_auth_status() must report the held confirm's TX status with the result of sending it"
		bad=1
	}
	body "$root/core/rtw_ap.c" '^u8 ap_free_sta_locked\(_adapter \*padapter, struct sta_info \*psta, bool active, u16 reason, bool enqueue, struct ap_sta_rx_end \*rx_end\)$' | code | awk '
		/^\t\theld_auth_cookie = psta->auth_cookie;$/ { k = NR }
		/^\t\trtw_cfg80211_mgmt_tx_verdict\(padapter->rtw_wdev, held_auth_cookie, held_auth, held_auth_len, false, GFP_ATOMIC\);$/ { v = NR }
		/^\t\trtw_mfree\(held_auth, held_auth_len\);$/ { f = NR }
		END { exit !(k && v > k && f > v) }' || {
		echo "rtw_ap.c: ap_free_sta_locked() must report a held confirm it drops as not sent"
		bad=1
	}
	body "$root/core/rtw_mlme_ext.c" '^int rtw_sae_preprocess\(_adapter \*adapter, const u8 \*buf, u32 len, u8 tx, u64 cookie\)$' | code | awk '
		/^\t\t\tpsta->auth_cookie = cookie;$/ { k = NR }
		/^\t\t\t\trtw_cfg80211_mgmt_tx_verdict\(adapter->rtw_wdev, replaced_cookie, replaced, replaced_len, false, GFP_KERNEL\);$/ { r = NR }
		/^\t\t\t\trtw_mfree\(replaced, replaced_len\);$/ { f = NR }
		/^\t\t\tif \(!held\)$/ { h = NR }
		h && NR == h + 1 && /^\t\t\t\trtw_cfg80211_mgmt_tx_verdict\(adapter->rtw_wdev, cookie, buf, len, false, GFP_KERNEL\);$/ { u = NR }
		END { exit !(k && r > k && f > r && u) }' || {
		echo "rtw_mlme_ext.c: rtw_sae_preprocess() must keep the held confirm's cookie and report one it replaces or cannot hold as not sent"
		bad=1
	}

	return $bad
}

# Negative tests: each plants one defect in a scratch tree; the audit must fail.
selftest() {
	tmp=$here/audit.tmp
	fail=0 total=0
	rm -rf "$tmp" && mkdir -p "$tmp" || exit 2
	(cd "$here/../.." && find core hal os_dep platform -name '*.c' && echo include/rtw_mlme_ext.h && echo include/rtw_cmd.h) | while read -r f; do
		mkdir -p "$tmp/$(dirname "$f")" && cp "$here/../../$f" "$tmp/$f" || exit 2
	done || exit 2

	neg() { # neg <name> <file> <perl substitution over the whole file>
		total=$((total + 1))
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
		cp "$here/../../$2" "$tmp/$2" || exit 2
	}

	audit "$tmp" >/dev/null 2>&1 || { echo "the audit fails on an unchanged scratch tree"; rm -rf "$tmp"; exit 2; }

	c=core/rtw_cmd.c
	# 1
	neg "a caller forgets a late command and leaves it queued" $c 's/(u8 rtw_flush_all_cam_cmd\(.*?)\t\tres = rtw_cmd_wait\(adapter, cmdobj, &sctx, NULL\) == RTW_CMD_MADE \? _SUCCESS : _FAIL;\n/$1\t{\n\t\trtw_sctx_wait(\&sctx, __func__);\n\t\t_enter_critical_mutex_lock(\&pcmdpriv->sctx_mutex, NULL);\n\t\tif (sctx.status == RTW_SCTX_SUBMITTED)\n\t\t\tcmdobj->sctx = NULL;\n\t\t_exit_critical_mutex(\&pcmdpriv->sctx_mutex, NULL);\n\t}\n/s'
	neg "a caller reports the queueing, not the verdict" $c 's/(u8 rtw_stop_ap_cmd\(.*?)\t\t\tres = (rtw_cmd_wait\(adapter, cmdobj, &sctx, NULL\)) == RTW_CMD_MADE \? _SUCCESS : _FAIL;\n/$1\t\t\t$2;\n/s'
	neg "a caller waits on another adapter's lock" $c 's/(u8 rtw_mp_cmd\(.*?)rtw_cmd_wait\(adapter, cmdobj, &sctx, NULL\)/$1rtw_cmd_wait(GET_PRIMARY_ADAPTER(adapter), cmdobj, \&sctx, NULL)/s'
	neg "a new caller waits by hand" core/rtw_mlme.c 's/\z/\nstatic void rtw_waits_by_hand(_adapter *adapter)\n{\n\tstruct cmd_obj *cmdobj = NULL;\n\tstruct submit_ctx sctx;\n\n\tcmdobj->sctx = \&sctx;\n\trtw_sctx_wait(\&sctx, __func__);\n}\n/'
	neg "a command's context is set to another's" core/rtw_mlme.c 's/\z/\nstatic void rtw_borrows(struct cmd_obj *a, struct cmd_obj *b)\n{\n\ta->sctx = b->sctx;\n}\n/'
	# 2
	neg "the wait does not wait" $c 's/\t\trtw_sctx_wait\(sctx, __func__\);\n//'
	neg "the wait waits on the command thread" $c 's/\tif \(on_thread\) \{\n.*?\n\t\}\n\n//s'
	neg "a command waited for on the command thread is dropped" $c 's/\t\treturn rtw_cmd_run_here\(obj\) == H2C_SUCCESS \? RTW_CMD_MADE : RTW_CMD_NOT_MADE;/\t\trtw_cmd_not_run(obj);\n\t\trtw_free_cmd_obj(obj);\n\t\treturn RTW_CMD_NOT_RUN;/'
	neg "a command run here skips the filter" $c 's/\t\} else if \(_FAIL == rtw_cmd_filter\(pcmdpriv, pcmd\)\) \{/\t} else if (0) {/'
	neg "a command run here overwrites the thread's command buffer" $c 's/res = cmd_hdl\(pcmd->padapter, pcmd->parmbuf\);/res = cmd_hdl(pcmd->padapter, pcmdpriv->cmd_buf);/'
	neg "a command run here is never let go" $c 's/(\tif \(pcmd_callback\)\n\t\tpcmd_callback\(pcmd->padapter, pcmd\);\n)\telse\n\t\trtw_free_cmd_obj\(pcmd\);\n/$1/'
	neg "a command run here keeps its waiter's context" $c 's/(\t\/\* its waiter is here: nobody waits on its context \*\/\n)\tpcmd->sctx = NULL;\n/$1/'
	neg "the late command is looked for outside the submit lock" $c 's/(\t\tend = rtw_cmd_wait_end\(sctx->status\);\n)(\t\tunqueued = [^\n]*\n)(\t\t_exit_critical_mutex\(&pcmdpriv->sctx_mutex, NULL\);\n)/$1$3$2/'
	neg "a late command is forgotten while it stays in the queue" $c 's/\t\tunqueued = end == RTW_CMD_WAIT_LATE && rtw_cmd_unqueue\(adapter, obj\);\n/\t\tif (end == RTW_CMD_WAIT_LATE)\n\t\t\tobj->sctx = NULL;\n\t\tunqueued = false;\n/'
	neg "the wait gives up on a command the thread has in hand" $c 's/\t\} while \(next == RTW_CMD_WAIT_MORE\);\n/\t} while (0);\n/'
	neg "a taken back command is freed without letting go of what it holds" $c 's/\t\trtw_cmd_not_run\(obj\);\n//'
	neg "the wait reads the end under the primary adapter's lock" $c 's/(\tstruct cmd_priv \*pcmdpriv = )&adapter->cmdpriv;(\n\tbool on_thread)/$1\&GET_PRIMARY_ADAPTER(adapter)->cmdpriv;$2/'
	# 3
	neg "the wait reads a dropped command as refused" $c 's/(\tcase RTW_SCTX_DONE_CMD_DROP:\n)\t\treturn RTW_CMD_WAIT_DROPPED;/$1\t\treturn RTW_CMD_WAIT_REFUSED;/'
	neg "the wait reads a late command as refused" $c 's/(\tcase RTW_SCTX_SUBMITTED:\n)\t\treturn RTW_CMD_WAIT_LATE;/$1\t\treturn RTW_CMD_WAIT_REFUSED;/'
	neg "the late command is looked for in its own adapter's queue" $c 's/&GET_PRIMARY_ADAPTER\(adapter\)->cmdpriv\.cmd_queue;/&adapter->cmdpriv.cmd_queue;/'
	neg "the queue is walked without its lock" $c 's/(\tbool found = false;\n\n)\t_enter_critical\(&queue->lock, &irqL\);\n/$1/'
	# 4
	neg "a channel switch that is not made stays set" $c 's/(\tif \(pcmd->cmdcode == GEN_CMD_CODE\(_SetChannelSwitch\)\) \{\n)\t\trtw_csa_ch_clear\(adapter\);\n/$1/'
	neg "a driver-extra buffer is freed and kept" $c 's/\t\t\textra_parm->pbuf = NULL;\n//'
	neg "the drain lets go of a buffer by itself" $c 's/(\t\trtw_cmd_not_run\(pcmd\);\n\n\t\t_enter_critical_mutex_lock)/\t\tif (pcmd->cmdcode == GEN_CMD_CODE(_Set_Drv_Extra))\n\t\t\trtw_mfree(((struct drvextra_cmd_parm *)pcmd->parmbuf)->pbuf, 1);\n$1/'
	neg "the filter drops a command without letting go of it" $c 's/(\t\t\tpcmd->res = H2C_DROPPED;\n)\t\t\trtw_cmd_not_run\(pcmd\);\n/$1/'
	# 5
	neg "the thread ends a context under its own lock" $c 's/(post_process:\n\n\t\t_enter_critical_mutex_lock\(&\()pcmd->padapter->cmdpriv/$1padapter->cmdpriv/'
	neg "a command is marked with the primary adapter" $c 's/\tcmd_obj->padapter = padapter;\n(.*?pcmdpriv = &\(GET_PRIMARY_ADAPTER\(padapter\)->cmdpriv\);\n)/$1\tcmd_obj->padapter = GET_PRIMARY_ADAPTER(padapter);\n/s'
	# 6
	neg "a handler takes RTNL" core/rtw_mlme_ext.c 's/(\nu8 disconnect_hdl\(_adapter \*padapter, unsigned char \*pbuf\)\n\{\n)/$1\trtnl_lock();\n\trtnl_unlock();\n/'
	neg "a driver-extra job unregisters a wiphy" $c 's/(\nu8 rtw_drvextra_cmd_hdl\(_adapter \*padapter, unsigned char \*pbuf\)\n\{\n)/$1\twiphy_unregister(NULL);\n/'
	neg "a function run in the thread stops the flags work" core/rtw_mlme_ext.c 's/(\nstatic void rtw_join_widen_hdl\(void \*ctx\)\n\{\n)/$1\trtw_regd_flags_stop(NULL);\n/'
	neg "an event callback takes the wiphy mutex" core/rtw_mlme.c 's/(\nvoid rtw_surveydone_event_callback\(_adapter\s*\*adapter, u8 \*pbuf\)\n\{\n)/$1\twiphy_lock(NULL);\n/'
	neg "the handler table is not read" include/rtw_mlme_ext.h 's/^struct cmd_hdl wlancmds\[\] = \{$/struct cmd_hdl wlancmds_[] = {/m'
	# 7
	neg "a management TX may be queued without a wait" $c 's/\tif \(!\(flags & \(RTW_CMDF_DIRECTLY \| RTW_CMDF_WAIT_ACK\)\)\) \{\n\t\trtw_warn_on\(1\);\n\t\treturn _FAIL;\n\t\}\n//'
	neg "a caller queues a management TX without a wait" os_dep/linux/ioctl_cfg80211.c 's/(tx_ret = rtw_mgnt_tx_cmd\(padapter, tx_ch, no_cck, dump_buf, dump_len, wait_ack, )RTW_CMDF_WAIT_ACK, &outcome\);/${1}0, &outcome);/'

	# 8
	neg "a failed disconnect's callback keeps the command" $c 's/(\nvoid rtw_disassoc_cmd_callback\(_adapter\s*\*padapter,\s*struct cmd_obj \*pcmd\)\n\{\n)/$1\tif (pcmd->res != H2C_SUCCESS)\n\t\treturn;\n/'
	neg "a callback frees the command twice" $c 's/(\nvoid rtw_survey_cmd_callback\(_adapter\s*\*padapter\s*,\s*struct cmd_obj \*pcmd\)\n\{\n)/$1\tif (!pcmd->res)\n\t\trtw_free_cmd_obj(pcmd);\n/'
	neg "the callback table is not read" include/rtw_cmd.h 's/^struct _cmd_callback\trtw_cmd_callback\[\] = \{$/struct _cmd_callback\trtw_cmd_callback_[] = {/m'

	# 9
	g=os_dep/linux/ioctl_cfg80211.c
	neg "the TX status is reported before the frame is issued" $g 's/(\n)(\tframe_styp = le16_to_cpu\(\(\(struct rtw_ieee80211_hdr_3addr \*\)buf\)->frame_ctl\) & IEEE80211_FCTL_STYPE;\n)/$1\trtw_cfg80211_mgmt_tx_verdict(wdev, *cookie, buf, len, true, GFP_KERNEL);\n$2/'
	neg "the TX status reports success whatever the tries did" $g 's/(\trtw_cfg80211_mgmt_tx_verdict\(wdev, \*cookie, buf, len, )tx_ret == _SUCCESS && outcome != RTW_MGNT_TX_UNKNOWN(, GFP_KERNEL\);)/${1}_TRUE$2/'
	neg "a sent frame gets no TX status" $g 's/\trtw_cfg80211_mgmt_tx_verdict\(wdev, \*cookie, buf, len, tx_ret == _SUCCESS && outcome != RTW_MGNT_TX_UNKNOWN, GFP_KERNEL\);\n//'
	neg "a frame that is not sent returns as if it went out" $g 's/(\t\t\/\* not a frame this path sends: refused, not reported as sent \*\/\n)\t\tret = -EINVAL;\n/$1/'
	neg "a held confirm loses its cookie" $g 's/(retval = rtw_sae_preprocess\(padapter, buf, len, _TRUE, )\*cookie\)/${1}0)/'
	neg "a TX status is reported past the verdict" core/rtw_mlme.c 's/\z/\nstatic void rtw_says_sent(struct wireless_dev *wdev, const u8 *buf, size_t len)\n{\n\trtw_cfg80211_mgmt_tx_status(wdev, 0, buf, len, true, GFP_KERNEL);\n}\n/'
	neg "the held confirm that is sent gets no TX status" $g 's/\t\trtw_cfg80211_mgmt_tx_verdict\(padapter->rtw_wdev, cookie, buf, len, tx_ret == _SUCCESS, GFP_KERNEL\);\n//'
	neg "the held confirm is reported sent whatever sending it did" $g 's/(rtw_cfg80211_mgmt_tx_verdict\(padapter->rtw_wdev, cookie, buf, len, )tx_ret == _SUCCESS(, GFP_KERNEL\);)/${1}true$2/'
	neg "a station freed with a held confirm drops it silently" core/rtw_ap.c 's/\t\trtw_cfg80211_mgmt_tx_verdict\(padapter->rtw_wdev, held_auth_cookie, held_auth, held_auth_len, false, GFP_ATOMIC\);\n//'
	neg "a replaced held confirm is dropped silently" core/rtw_mlme_ext.c 's/\t\t\t\trtw_cfg80211_mgmt_tx_verdict\(adapter->rtw_wdev, replaced_cookie, replaced, replaced_len, false, GFP_KERNEL\);\n//'
	neg "a confirm that cannot be held is dropped silently" core/rtw_mlme_ext.c 's/\t\t\tif \(!held\)\n\t\t\t\trtw_cfg80211_mgmt_tx_verdict\(adapter->rtw_wdev, cookie, buf, len, false, GFP_KERNEL\);\n//'
	neg "a held confirm's cookie is not kept" core/rtw_mlme_ext.c 's/\t\t\tpsta->auth_cookie = cookie;\n//'

	rm -rf "$tmp"
	echo "cmd-wait-test audit: $((total - fail)) of $total negative tests caught"
	[ "$fail" -eq 0 ]
}

if [ "${1:-}" = "--selftest" ]; then
	selftest
	exit $?
fi

ROOT=$(cd "${ROOT:-$here/../..}" && pwd) || exit 2
if audit "$ROOT"; then
	echo "cmd-wait-test audit: the 15 waiters wait by rtw_cmd_wait(), a late command is taken back and let go once, nothing the command thread runs takes RTNL or the wiphy mutex, every callback frees its command once, and a management TX status is the verdict"
else
	echo "cmd-wait-test audit: FAILED"
	exit 1
fi
