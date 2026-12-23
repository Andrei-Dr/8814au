#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that rules.sh can fail: put each bug back in a scratch copy of the
# tree (core os_dep include hal platform), or break the rule's reading of the
# source, one at a time, and require rules.sh to fail on it. A pattern that no
# longer matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
# MUTANT_WHY=1 prints, under each mutant, what rules.sh said of it
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: rules.sh:40 no()
# "asoc_list_lock: <reason>"; pass line rules.sh:90 "asoc_list_lock: ok"
# excluded
MV_FAIL='^asoc_list_lock: ([^o]|o[^k]|ok.)'
. ../lib/mutant-verdict.sh
mv_init

smutant() {
	name=$1 src=$2 subst=$3
	rm -rf "$tmp" && mkdir -p "$tmp/root" || exit 2
	(cd ../.. && tar -cf - core os_dep include hal platform) | (cd "$tmp/root" && tar -xf -) || exit 2
	perl -0pi -e "$subst" "$tmp/root/$src"
	if cmp -s "../../$src" "$tmp/root/$src"; then
		mv_abort "$name" "STALE: the pattern does not match $src"
		return
	fi
	sh ./rules.sh "$tmp/root" >"$tmp/run.log" 2>&1
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
	[ "$rc" = 0 ] || [ -z "${MUTANT_WHY:-}" ] || sed 's/^/           /' "$tmp/run.log"
}

cfg=os_dep/linux/ioctl_cfg80211.c
wext=os_dep/linux/ioctl_linux.c
mlme=core/rtw_mlme.c
ext=core/rtw_mlme_ext.c
ap=core/rtw_ap.c

# the bug back: a deletion under the lock ends the reordering there
smutant "cfg80211 del_station (AP) back to ap_free_sta() under the lock" $cfg \
	's/ap_free_sta_locked\(padapter, psta, _TRUE, WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end\);/ap_free_sta(padapter, psta, _TRUE, WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE);/'
smutant "cfg80211 del_station (other modes) back to ap_free_sta() under the lock" $cfg \
	's/ap_free_sta_locked\(padapter, psta, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _TRUE, &rx_end\);/ap_free_sta(padapter, psta, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _TRUE);/'
smutant "the wext station deletion back to ap_free_sta() under the lock" $wext \
	's/ap_free_sta_locked\(padapter, psta, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _TRUE, &rx_end\);/ap_free_sta(padapter, psta, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _TRUE);/'
smutant "the SA Query timeout back to ap_free_sta() under the lock" $mlme \
	's/ap_free_sta_locked\(adapter, psta, rtw_radio_on_oper_ch\(adapter\), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end\);/ap_free_sta(adapter, psta, rtw_radio_on_oper_ch(adapter), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE);/'
smutant "a received deauthentication back to ap_free_sta() under the lock" $ext \
	's/ap_free_sta_locked\(padapter, psta, _FALSE, reason, _TRUE, NULL\);/ap_free_sta(padapter, psta, _FALSE, reason, _TRUE);/'
smutant "the end of the reordering back inside ap_free_sta_locked()" $ap \
	's/(\t+rx_end->tids = send_delba_rx_frames\(padapter, psta\);\n)/$1\t\t\tsend_delba_rx_end(padapter, psta, rx_end->session, rx_end->tids);\n/'
smutant "the receive side's DELBA and its end both under the lock again" $ap \
	's/rx_end->tids = send_delba_rx_frames\(padapter, psta\);/send_delba_rx(padapter, psta->cmn.mac_addr);/'
smutant "the end called before the lock is let go" $mlme \
	's/(\t\t_exit_critical_bh\(&pstapriv->asoc_list_lock, &irqL\);\n)(\t\tap_free_sta_rx_end\(adapter, &rx_end\);\n)/$2$1/'
smutant "the agreement taken under the lock (a reorder queue lock inside it)" $ext \
	's/(\t\tissue_del_ba\(adapter, sta->cmn.mac_addr, tid, 37, 0\);\n)/\t\t{ u32 s, g; rtw_rx_reorder_ba_of(sta, tid, &s, &g); }\n$1/'

# the session guard
smutant "the end not checked against the session the DELBA went to" $ext \
	's/(\t\trtw_rx_reorder_ba_of\(sta, tid, &s, &gen\);\n\t\trtw_rx_reorder_stop_ba\(adapter, sta, tid, )session, gen, 1\);/$1s, gen, 1);/'
smutant "the session not taken under the lock" $ap \
	's/\t+rx_end->session = READ_ONCE\(psta->session\);\n//'
smutant "the session taken after the DELBA" $ap \
	's/(\t+rx_end->session = READ_ONCE\(psta->session\);\n)(\t+rx_end->tids = send_delba_rx_frames\(padapter, psta\);\n)/$2$1/'
smutant "a deletion under the lock that never ends the reordering" $wext \
	's/\t+ap_free_sta_rx_end\(padapter, &rx_end\);\n//'

# the cut calls and their gates
smutant "a deletion under the lock that runs the delete event there (enqueue false)" $mlme \
	's/ap_free_sta_locked\(adapter, psta, rtw_radio_on_oper_ch\(adapter\), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end\);/ap_free_sta_locked(adapter, psta, rtw_radio_on_oper_ch(adapter), WLAN_REASON_PREV_AUTH_NOT_VALID, _FALSE, &rx_end);/'
smutant "a gated call that does not end on its line" $mlme \
	's/ap_free_sta_locked\(adapter, psta, rtw_radio_on_oper_ch\(adapter\), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end\);/ap_free_sta_locked(adapter, psta, rtw_radio_on_oper_ch(adapter), WLAN_REASON_PREV_AUTH_NOT_VALID,\n\t\t\t\t_TRUE, &rx_end);/'
smutant "a beacon update that waits for its command, under the lock" $ap \
	's/(\t+update_beacon\(padapter, _TIM_IE_, NULL, _TRUE, )0\);/$1RTW_CMDF_WAIT_ACK);/'
smutant "a beacon update that waits, in a function a section calls" core/rtw_xmit.c \
	's/_update_beacon\(padapter, _TIM_IE_, NULL, _TRUE, 0, "clear BMC"\);/_update_beacon(padapter, _TIM_IE_, NULL, _TRUE, RTW_CMDF_WAIT_ACK, "clear BMC");/'

# what the rule reads
smutant "the bad call under #if 1" $mlme \
	's/(\t+)updated = ap_free_sta_locked\(adapter, psta, rtw_radio_on_oper_ch\(adapter\), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end\);/#if 1\n$1updated = ap_free_sta(adapter, psta, rtw_radio_on_oper_ch(adapter), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE);\n#endif/'
smutant "the bad call under an #ifdef" $mlme \
	's/(\t+)updated = ap_free_sta_locked\(adapter, psta, rtw_radio_on_oper_ch\(adapter\), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end\);/#ifdef CONFIG_MUTANT\n$1updated = ap_free_sta(adapter, psta, rtw_radio_on_oper_ch(adapter), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE);\n#endif/'
smutant "the bad call in the #else of an #if 0" $mlme \
	's/(\t+)updated = ap_free_sta_locked\(adapter, psta, rtw_radio_on_oper_ch\(adapter\), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end\);/#if 0\n#if 1\n#endif\n#else\n$1updated = ap_free_sta(adapter, psta, rtw_radio_on_oper_ch(adapter), WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE);\n#endif/'
smutant "the lock taken a second time inside its section" $mlme \
	's/(\t\t_enter_critical_bh\(&pstapriv->asoc_list_lock, &irqL\);\n)/$1$1/'
smutant "a section of the lock left open where its function ends" $mlme \
	's/\t\t_exit_critical_bh\(&pstapriv->asoc_list_lock, &irqL\);\n//'
smutant "a call through a pointer inside a section of the lock" $mlme \
	's/(\t\t\trtw_list_delete\(&psta->asoc_list\);\n)/$1\t\t\tadapter->hal_func.hal_dm_watchdog(adapter);\n/'
smutant "the lock taken in a way the rule does not read" $mlme \
	's/_enter_critical_bh\(&pstapriv->asoc_list_lock, &irqL\);/spin_lock_bh(\&pstapriv->asoc_list_lock);/'
smutant "fewer takers of the lock than the floor" $ap \
	's/^\t*_(enter|exit)_critical_bh\(&pstapriv->asoc_list_lock, &irqL\);\n//mg'
smutant "fewer takers of a reorder queue lock than the floor" core/rtw_recv.c \
	's/^\t*_(enter|exit)_critical_bh\(&ppending_recvframe_queue->lock, &irql\);\n//mg'

mv_summary
