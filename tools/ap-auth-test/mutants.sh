#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the source, rebuild, and require the run to fail (a failed check
# or a sanitizer report). A mutant that survives means that rule is not
# tested; a pattern that no longer matches the source is an error too, so
# this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=$(cd "${INC:-../../include}" && pwd) || exit 2
core=${CORE:-../../core}
osdep=${OSDEP:-../../os_dep/linux}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:39 prints
# "FAIL main.c:<line>: <check>: ..."), or a sanitizer report, which names the
# fault (the test is built with -fsanitize, Makefile:45), or the
# clock of the expiry (main.c:3948) or of a removal, which names its case
# (main.c:4671 prints "ap-auth-test: no end within the clock: <case>")
MV_FAIL='^FAIL main\.c:[0-9]+: |^ap-auth-test: no end within the clock: .'
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/core" "$tmp/os_dep" "$tmp/inc" || exit 2
	cp main.c shim.h Makefile "$tmp"/ && cp "$core"/rtw_mlme_ext.c "$core"/rtw_mlme.c "$core"/rtw_sta_mgt.c "$core"/rtw_ap.c "$core"/rtw_recv.c "$core"/rtw_xmit.c "$core"/rtw_wlan_util.c "$core"/rtw_cmd.c "$tmp/core"/ || exit 2
	cp "$inc"/sta_info.h "$inc"/rtw_security.h "$inc"/rtw_ht.h "$inc"/rtw_recv.h "$inc"/rtw_sta_evict.h "$tmp/inc"/ || exit 2
	cp "$osdep"/ioctl_cfg80211.c "$tmp/os_dep"/ || exit 2
}
# a removed rule may leave a variable unused: warnings are not the point here
passes() {
	# the header of the rule which entry gives way, beside shim.h: found there before the tree's own
	cp "$tmp/inc/rtw_sta_evict.h" "$tmp"/ || return 2
	make -s -C "$tmp" CORE=core OSDEP=os_dep INC="$inc" STAH=inc/sta_info.h SECH=inc/rtw_security.h HTH=inc/rtw_ht.h RECVH=inc/rtw_recv.h WARN=-w ap_auth_test >"$tmp/build.log" 2>&1 || return 2
	"$tmp/ap_auth_test" >"$tmp/run.log" 2>&1 || return 1
	return 0
}

# The scratch copy must pass before any rule is removed: a harness that
# fails by itself would report every mutant killed.
scratch
if ! passes; then
	echo "the scratch copy fails with no rule removed (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	scratch
	rel=$file
	case $file in */*) ;; *) rel=core/$file ;; esac
	orig=$core/$file
	case $file in os_dep/*) orig=$osdep/${file#os_dep/} ;; inc/*) orig=$inc/${file#inc/} ;; esac
	perl -0pi -e "$subst" "$tmp/$rel"
	if cmp -s "$orig" "$tmp/$rel"; then
		mv_abort "$name" "STALE: the pattern does not match $rel"
		return
	fi
	passes
	rc=$?
	case $rc in
	0|1) mv_judge "$name" "$rc" "$tmp/run.log" ;;
	*) mv_abort "$name" "the build failed" "$tmp/build.log" ;;
	esac
}

M=rtw_mlme_ext.c
S=rtw_sta_mgt.c
mutant "a keyed PMF station is not kept" $M \
	's/if \(\(pstat->flags & WLAN_STA_MFP\) && pstat->bpairwise_key_installed == _TRUE\) \{\n\t\tkeep = _TRUE;/if (0) {\n\t\tkeep = _TRUE;/'
mutant "a PMF station is kept before its key is in place" $M \
	's/if \(\(pstat->flags & WLAN_STA_MFP\) && pstat->bpairwise_key_installed == _TRUE\) \{\n\t\tkeep/if (pstat->flags & WLAN_STA_MFP) {\n\t\tkeep/'
mutant "a kept station is not asked (no SA Query)" $M \
	's/\t\tkeep = _TRUE;\n\t\trtw_sa_query_start\(padapter, pstat\);\n/\t\tkeep = _TRUE;\n/'
mutant "sequence checked only after the list moves" $M \
	's/\tif \(!sae_up && seq != 1 && \(pstat->auth_seq \+ 1\) != seq\) \{\n.*?\t\tgoto auth_fail;\n\t\}\n//s'
mutant "SAE sequence checked by the driver" $M \
	's/if \(!sae_up && seq != 1 && /if (seq != 1 \&\& /'
mutant "a first frame does not start an exchange over" $M \
	's/if \(!sae_up && seq != 1 && /if (!sae_up \&\& /'
mutant "an Authentication frame taken while the radio is away from the operating channel" $M \
	's/\tif \(!sae_up && rtw_radio_on_oper_ch\(padapter\) != _TRUE\)\n\t\treturn _FAIL;\n//'
mutant "an SAE frame away from the operating channel not handed to user space" $M \
	's/if \(!sae_up && rtw_radio_on_oper_ch\(padapter\) != _TRUE\)/if (rtw_radio_on_oper_ch(padapter) != _TRUE)/'
mutant "the refusal of an SAE frame sent while the radio is away" $M \
	's/(\/\* the refusal of an SAE frame taken away[^\n]*\n)\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\)\n\t\treturn _FAIL;\n/$1/'
mutant "an association request taken while the radio is away from the operating channel" $M \
	's/(\t \* operating channel\.\n\t \*\/\n)\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\)\n\t\treturn _FAIL;\n/$1/'
mutant "the refusal of a station that has not authenticated sent around the limit" $M \
	's/rtw_rx_answer_deauth\(padapter, get_addr2_ptr\(pframe\), status\);/issue_deauth(padapter, (void *)get_addr2_ptr(pframe), status);/'
mutant "an ADDBA answer sent while the radio is away from the operating channel" $M \
	's/\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\) \{\n\t\t_exit_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);\n\t\tgoto exit;\n\t\}\n//'
mutant "away from the operating channel the ADDBA answer is left waiting" $M \
	's/(\tif \(!rtw_addba_answer_take\(&preorder_ctrl->addba_rsp, &ans\)\) \{\n\t\t_exit_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);\n\t\tgoto exit;\n\t\}\n)(\t\/\*\n(?:\t \*[^\n]*\n)*?\t \*\/\n\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\) \{\n\t\t_exit_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);\n\t\tgoto exit;\n\t\}\n)/$2$1/'
mutant "our own ADDBA request sent while the radio is away from the operating channel" $M \
	's/\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\) \{\n\t\tpsta->htpriv.candidate_tid_bitmap &= ~BIT\(pparm->tid\);\n\t\treturn H2C_SUCCESS;\n\t\}\n//'
mutant "away from the operating channel our own ADDBA request leaves its class waiting" $M \
	's/(\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\) \{\n)\t\tpsta->htpriv.candidate_tid_bitmap &= ~BIT\(pparm->tid\);\n(\t\treturn H2C_SUCCESS;\n)/$1$2/'
mutant "an associated station without PMF not kept" $M \
	's/\tkeep = associated;\n/\tkeep = _FALSE;\n/'
mutant "the end of an exchange read from the state" $M \
	's/\tif \(algorithm == 0 \|\| seq == 3\)\n\t\tpstat->auth_seq = 0;/\tif ((pstat->state \& WIFI_FW_AUTH_SUCCESS) || (pstat->state \& WIFI_FW_ASSOC_SUCCESS))\n\t\tpstat->auth_seq = 0;/'
mutant "the sequence not reset when an exchange ends" $M \
	's/\tif \(algorithm == 0 \|\| seq == 3\)\n\t\tpstat->auth_seq = 0;\n//'
mutant "a kept station moved off the association list" $M \
	's/\tif \(!keep\) \{\n\t\t_enter_critical_bh\(&pstapriv->asoc_list_lock/\tif (1) {\n\t\t_enter_critical_bh(&pstapriv->asoc_list_lock/'
mutant "SAE algorithm written to a kept station" $M \
	's/\t\tif \(!keep\)\n\t\t\tpstat->authalg = algorithm;/\t\tpstat->authalg = algorithm;/'
mutant "open sequence 1 changes a kept station" $M \
	's/\t\t\tif \(!keep\) \{\n(\t\t\t\tpstat->state &= ~WIFI_FW_AUTH_NULL;\n\t\t\t\tpstat->state \|= WIFI_FW_AUTH_SUCCESS;)/\t\t\tif (1) {\n$1/'
mutant "a kept station answered from its entry" $M \
	's/\tif \(keep\) \{\n\t\tstruct sta_info \*ans = &stat;/\tif (0) {\n\t\tstruct sta_info *ans = \&stat;/'
mutant "a kept station's answer names the association's algorithm" $M \
	's/\t\tans->authalg = algorithm;/\t\tans->authalg = pstat->authalg;/'
mutant "a kept station's answer has no sequence" $M \
	's/\t\tans->auth_seq = pstat->auth_seq;\n//'
mutant "a kept station's challenge answer not in the challenge state" $M \
	's/\t\t\tans->state = WIFI_FW_AUTH_STATE;\n//'
mutant "a kept station's challenge not the entry's" $M \
	's/\t\t\t_rtw_memcpy\(ans->chg_txt, pstat->chg_txt, sizeof\(ans->chg_txt\)\);\n//'
mutant "a refusal frees an associated entry" $M \
	's/\tif \(pstat && !associated\)\n\t\trtw_free_stainfo_session/\tif (pstat)\n\t\trtw_free_stainfo_session/'
mutant "associated read from the state, not the list" $M \
	's/associated = !rtw_is_list_empty\(&pstat->asoc_list\);/associated = !!(pstat->state & WIFI_FW_ASSOC_SUCCESS);/'
mutant "free leaves the entry on the association list" $S \
	's/\t_enter_critical_bh\(&pstapriv->asoc_list_lock, &irqL0\);\n\tif \(!rtw_is_list_empty\(&arg->psta->asoc_list\)\) \{\n\t\trtw_list_delete\(&arg->psta->asoc_list\);\n\t\tpstapriv->asoc_list_cnt--;\n\t\}\n\t_exit_critical_bh\(&pstapriv->asoc_list_lock, &irqL0\);\n//'
mutant "free does not count the entry out" $S \
	's/(\t\trtw_list_delete\(&arg->psta->asoc_list\);\n)\t\tpstapriv->asoc_list_cnt--;\n/$1/'
mutant "free leaves the held SAE frame" $S \
	's/\tif \(psta->pauth_frame\) \{\n\t\theld_auth = psta->pauth_frame;\n/\tif (0) {\n\t\theld_auth = psta->pauth_frame;\n/'
mutant "free drops the held SAE frame without its TX status" $S \
	's/\t\trtw_cfg80211_mgmt_tx_verdict\(arg->padapter->rtw_wdev, held_auth_cookie, [^\n]*\n//'
mutant "free reports the held SAE frame as sent" $S \
	's/(rtw_cfg80211_mgmt_tx_verdict\(arg->padapter->rtw_wdev, held_auth_cookie, held_auth, held_auth_len, )false/$1true/'
mutant "a Confirm stored whatever became of the station's session" $M \
	's/\t\t\tif \(!rtw_sta_session_same\(READ_ONCE\(psta->session\), session\)\) \{\n(\t\t\t\t_exit_critical_bh\(&psta->lock, &irqL\);\n\t\t\t\tif \(held\))/\t\t\tif (0) {\n$1/'
mutant "the Confirm's session read at the store, not at the lookup" $M \
	's/(\t\t\t_enter_critical_bh\(&psta->lock, &irqL\);\n)(\t\t\tif \(!rtw_sta_session_same\(READ_ONCE\(psta->session\), session\)\) \{\n\t\t\t\t_exit_critical_bh\(&psta->lock, &irqL\);\n\t\t\t\tif \(held\))/$1\t\t\tsession = psta->session;\n$2/'
mutant "a Confirm for a station that left gets no TX status" $M \
	's/(\t\t\t\t\trtw_mfree\(held, len\);\n)\t\t\t\trtw_cfg80211_mgmt_tx_verdict\(adapter->rtw_wdev, cookie, buf, len, false, GFP_KERNEL\);\n/$1/'
mutant "a Confirm for a station that left reported as sent" $M \
	's/(\t\t\t\t\trtw_mfree\(held, len\);\n\t\t\t\trtw_cfg80211_mgmt_tx_verdict\(adapter->rtw_wdev, cookie, buf, len, )false/$1true/'
mutant "the copy of a Confirm for a station that left not freed" $M \
	's/(\t\t\t\t_exit_critical_bh\(&psta->lock, &irqL\);\n)\t\t\t\tif \(held\)\n\t\t\t\t\trtw_mfree\(held, len\);\n/$1/'
mutant "free leaves the kept association request" $S \
	's/\tif \(psta->passoc_req\) \{\n\t\trtw_mfree\(psta->passoc_req, psta->assoc_req_len\);\n/\tif (0) {\n\t\trtw_mfree(psta->passoc_req, psta->assoc_req_len);\n/'

# The free and an AP's two power-save maps (rtw_free_stainfo()): a station's bits for an association id of its
# own that the id table gives it, the group's with the group's own entry in AP state, in the hold of the
# transmit lock; the second half gives the slot back by the slot alone, whatever the mode.
mutant "free clears the map bits of an entry without an association id, the group's" $S \
	's/if \(psta->cmn\.aid > 0 && (psta->cmn\.aid <= pstapriv->max_aid)\n\t    && pstapriv->sta_aid\[psta->cmn\.aid - 1\] == psta\) \{/if ($1) {/'
mutant "free clears map bits by an id past the table" $S \
	's/(if \(psta->cmn\.aid > 0) && psta->cmn\.aid <= pstapriv->max_aid\n\t    && pstapriv->sta_aid\[psta->cmn\.aid - 1\] == psta(\) \{)/$1$2/'
mutant "free leaves the map bits of the table's last id" $S \
	's/(if \(psta->cmn\.aid > 0 && psta->cmn\.aid )<=( pstapriv->max_aid\n\t    && pstapriv->sta_aid)/$1<$2/'
mutant "free clears the bits of an id the table gives another entry" $S \
	's/(psta->cmn\.aid <= pstapriv->max_aid)\n\t    && pstapriv->sta_aid\[psta->cmn\.aid - 1\] == psta(\) \{\n\t\trtw_tim_map_clear)/$1$2/'
mutant "free reads and writes the id table by an id past it" $S \
	's/(if \(psta->cmn\.aid > 0) && psta->cmn\.aid <= pstapriv->max_aid( && pstapriv->sta_aid\[)/$1$2/'
mutant "free leaves the slot of the table's last id" $S \
	's/(if \(psta->cmn\.aid > 0 && psta->cmn\.aid )<=( pstapriv->max_aid && pstapriv->sta_aid\[)/$1<$2/'
mutant "second half gives the slot back in AP state only" $S \
	's/(\tif \(psta->cmn\.aid > 0 && psta->cmn\.aid <= pstapriv->max_aid && pstapriv->sta_aid\[)/\tif (pmlmeinfo->state == _HW_STATE_AP_)\n$1/'
mutant "free writes the maps behind the hold of the transmit lock" $S \
	's/(\tif \(pmlmeinfo->state == _HW_STATE_AP_ && psta == pstapriv->bcmc_entry\) \{\n.*?\n\t\}\n\tif \(psta->cmn\.aid > 0.*?\n\t\}\n)(#endif\n.*?\t_exit_critical_bh\(&pxmitpriv->lock, &irqL0\);\n)/$2$1/s'
mutant "free clears the group's bits with every entry without an association id" $S \
	's/if \(pmlmeinfo->state == _HW_STATE_AP_ && psta == pstapriv->bcmc_entry\) \{/if (pmlmeinfo->state == _HW_STATE_AP_ \&\& psta->cmn.aid == 0) {/'
mutant "free leaves the group's bits behind the group's own entry" $S \
	's/\tif \(pmlmeinfo->state == _HW_STATE_AP_ && psta == pstapriv->bcmc_entry\) \{\n[^\n]*\n[^\n]*\n\t\}\n//'
mutant "free of the group's entry leaves its bit in the map of sleeping stations" $S \
	's/\t\trtw_tim_map_clear\(padapter, pstapriv->sta_dz_bitmap, 0\);\n//'
mutant "free of the group's entry leaves its bit in the TIM map" $S \
	's/\t\trtw_tim_map_clear\(padapter, pstapriv->tim_bitmap, 0\);\n//'
mutant "free of a sleeping station leaves its bit in the map of sleeping stations" $S \
	's/\t\trtw_tim_map_clear\(padapter, pstapriv->sta_dz_bitmap, psta->cmn\.aid\);\n//'
mutant "free of a sleeping station leaves its bit in the TIM map" $S \
	's/\t\trtw_tim_map_clear\(padapter, pstapriv->tim_bitmap, psta->cmn\.aid\);\n//'
mutant "free clears the group's bits in every state" $S \
	's/if \(pmlmeinfo->state == _HW_STATE_AP_ && (psta == pstapriv->bcmc_entry\) \{)/if ($1/'


# The status of an external authentication: the branch is the mode, the held Confirm is the token,
# a failure releases it, and the private command reads the same fields.
X=os_dep/ioctl_cfg80211.c
mutant "the branch of an external auth status followed the table, not the mode" $X \
	's/if \(MLME_IS_AP\(padapter\)\) \{\n\t\tstruct mlme_ext_priv \*pmlmeext/if (rtw_get_stainfo(pstapriv, params->bssid) \&\& params->status == WLAN_STATUS_SUCCESS) {\n\t\tstruct mlme_ext_priv *pmlmeext/'
mutant "a status moved the entry without the Confirm of its exchange" $X \
	's/if \(buf && \(params->status == WLAN_STATUS_SUCCESS\)\) \{/if (params->status == WLAN_STATUS_SUCCESS) {/'
mutant "the session at the Confirm's release not checked against the lookup's" $X \
	's/rtw_sta_session_same\(READ_ONCE\(psta->session\), session\)/1/'
mutant "a failure held the Confirm until the entry ended" $X \
	's/if \(!buf\) \{\n\t\t\tRTW_INFO\("SAE: status %u for "MAC_FMT", no Confirm/if (!buf || params->status != WLAN_STATUS_SUCCESS) {\n\t\t\tRTW_INFO("SAE: status %u for "MAC_FMT", no Confirm/'
mutant "the release of a held Confirm always said sent" $X \
	's/padapter->rtw_wdev, cookie, buf, len, tx_ret == _SUCCESS, GFP_KERNEL/padapter->rtw_wdev, cookie, buf, len, true, GFP_KERNEL/'
mutant "the PMKID of a status stored without the token" $X \
	's/if \(\(params->status == WLAN_STATUS_SUCCESS\) && params->has_pmkid\)/if (params->has_pmkid)/'
mutant "the private command read the status from the wrong field" $M \
	's/params\.status = RTW_GET_BE16\(\(u8 \*\)data \+ 62\);/params.status = RTW_GET_BE16((u8 *)data + 60);/'

mutant "an SA Query request answered whoever sent it" $M \
	's/if \(psta && \(psta->flags & WLAN_STA_MFP\) && psta->bpairwise_key_installed == _TRUE\)\n\t\t\tissue_action_SA_Query/if (1)\n\t\t\tissue_action_SA_Query/'
mutant "an SA Query request answered without an entry" $M \
	's/if \(psta && \(psta->flags & WLAN_STA_MFP\) && psta->bpairwise_key_installed == _TRUE\)\n\t\t\tissue_action_SA_Query/if (!psta || ((psta->flags \& WLAN_STA_MFP) \&\& psta->bpairwise_key_installed == _TRUE))\n\t\t\tissue_action_SA_Query/'
mutant "an SA Query request answered without PMF" $M \
	's/if \(psta && \(psta->flags & WLAN_STA_MFP\) && psta->bpairwise_key_installed == _TRUE\)\n\t\t\tissue_action_SA_Query/if (psta \&\& psta->bpairwise_key_installed == _TRUE)\n\t\t\tissue_action_SA_Query/'
mutant "an SA Query request answered without the pairwise key" $M \
	's/if \(psta && \(psta->flags & WLAN_STA_MFP\) && psta->bpairwise_key_installed == _TRUE\)\n\t\t\tissue_action_SA_Query/if (psta \&\& (psta->flags \& WLAN_STA_MFP))\n\t\t\tissue_action_SA_Query/'
mutant "an SA Query request answered while the radio is away from the operating channel" $M \
	's/\t\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\)\n\t\t\tbreak;\n//'

# OnAssocReq: a protected association is refused at the top, before the entry changes.
mutant "a request for a protected association taken" $M \
	's/\tif \(\(pstat->flags & WLAN_STA_MFP\) && pstat->bpairwise_key_installed == _TRUE\) \{\n\t\trtw_sa_query_start\(padapter, pstat\);\n#ifdef CONFIG_NATIVEAP_MLME\n.*?\t\treturn _FAIL;\n\t\}\n//s'
mutant "a PMF station refused before its key is in place" $M \
	's/if \(\(pstat->flags & WLAN_STA_MFP\) && pstat->bpairwise_key_installed == _TRUE\) \{\n(\t\trtw_sa_query_start\(padapter, pstat\);\n#ifdef CONFIG_NATIVEAP_MLME\n)/if (pstat->flags \& WLAN_STA_MFP) {\n$1/'
mutant "a keyed station without PMF refused" $M \
	's/if \(\(pstat->flags & WLAN_STA_MFP\) && pstat->bpairwise_key_installed == _TRUE\) \{\n(\t\trtw_sa_query_start\(padapter, pstat\);\n#ifdef CONFIG_NATIVEAP_MLME\n)/if (pstat->bpairwise_key_installed == _TRUE) {\n$1/'
mutant "a refused protected association not asked (no SA Query)" $M \
	's/\t\trtw_sa_query_start\(padapter, pstat\);\n(#ifdef CONFIG_NATIVEAP_MLME\n\t\tissue_asocrsp\(padapter, _STATS_REFUSED_TEMPORARILY_)/$1/'
mutant "a protected association answered with success, not status 30" $M \
	's/issue_asocrsp\(padapter, _STATS_REFUSED_TEMPORARILY_, pstat\n/issue_asocrsp(padapter, _STATS_SUCCESSFUL_, pstat\n/'
mutant "the state changed before the 802.11w check" $M \
	's/(#ifdef CONFIG_IEEE80211W\n\t\/\*\n\t \* 802\.11w: a \(re\)association request)/\tpstat->state &= ~WIFI_FW_ASSOC_SUCCESS;\n\tpstat->state |= WIFI_FW_ASSOC_STATE;\n$1/'
mutant "the 802.11w decision made late, on the parsed request" $M \
	's/\tif \(\(pstat->flags & WLAN_STA_MFP\) && pstat->bpairwise_key_installed == _TRUE\) \{\n\t\trtw_sa_query_start\(padapter, pstat\);\n#ifdef CONFIG_NATIVEAP_MLME\n.*?\t\treturn _FAIL;\n\t\}\n//s; s/(\t\t\/\* \.2 issue assoc rsp)/\t\tif ((pstat->flags \& WLAN_STA_MFP) \&\& pstat->bpairwise_key_installed == _TRUE) {\n\t\t\tstatus = _STATS_REFUSED_TEMPORARILY_;\n\t\t\trtw_sa_query_start(padapter, pstat);\n\t\t}\n$1/'
mutant "the late status 30 and SA Query kept besides the early check" $M \
	's/(\t\t\/\* \.2 issue assoc rsp)/\t\tif ((pstat->flags \& WLAN_STA_MFP) \&\& pstat->bpairwise_key_installed == _TRUE) {\n\t\t\tstatus = _STATS_REFUSED_TEMPORARILY_;\n\t\t\trtw_sa_query_start(padapter, pstat);\n\t\t}\n$1/'
mutant "an accepted request leaves AUTH_SUCCESS set" $M \
	's/\tpstat->state &= ~WIFI_FW_AUTH_SUCCESS;\n(\tpstat->state \|= WIFI_FW_ASSOC_SUCCESS;)/$1/'
mutant "the class 2 check moves the station to ASSOC_STATE" $M \
	's/\tif \(!\(pstat->state & \(WIFI_FW_AUTH_SUCCESS \| WIFI_FW_ASSOC_SUCCESS\)\)\) \{\n\t\tstatus = _RSON_CLS2_;\n\t\tgoto asoc_class2_error;\n\t\}\n/\tif (!(pstat->state \& WIFI_FW_AUTH_SUCCESS)) {\n\t\tif (!(pstat->state \& WIFI_FW_ASSOC_SUCCESS)) {\n\t\t\tstatus = _RSON_CLS2_;\n\t\t\tgoto asoc_class2_error;\n\t\t}\n\t\tpstat->state \&= ~WIFI_FW_ASSOC_SUCCESS;\n\t\tpstat->state |= WIFI_FW_ASSOC_STATE;\n\t} else {\n\t\tpstat->state \&= ~WIFI_FW_AUTH_SUCCESS;\n\t\tpstat->state |= WIFI_FW_ASSOC_STATE;\n\t}\n/'
mutant "a refusal zeroes the AID" $M \
	's/(OnAssocReqFail:\n.*?)(\tif \(frame_type == WIFI_ASSOCREQ\)\n\t\tissue_asocrsp\(padapter, status, req \? req : pstat, WIFI_ASSOCRSP\);)/$1\tpstat->cmn.aid = 0;\n$2/s'
mutant "an entry that authenticates keeps an open port in a BSS with key management" $M \
	's/\t\tif \(rtw_ap_bss_keyed\(padapter\)\)\n\t\t\tpstat->ieee8021x_blocked = _TRUE;\n//'
mutant "the port is closed only for the entry the frame made" $M \
	's/(\t\tpstat->state = WIFI_FW_AUTH_NULL;\n\t\tpstat->auth_seq = 0;\n)(.*?)\t\tif \(rtw_ap_bss_keyed\(padapter\)\)\n\t\t\tpstat->ieee8021x_blocked = _TRUE;\n/$1\t\tif (rtw_ap_bss_keyed(padapter))\n\t\t\tpstat->ieee8021x_blocked = _TRUE;\n$2/s'
mutant "an authentication frame closes the port of an associated station" $M \
	's/(\t\tif \(pstat->auth_seq == 0\)\n\t\t\tpstat->expire_to = pstapriv->auth_to;\n)(.*?)\t\tif \(rtw_ap_bss_keyed\(padapter\)\)\n\t\t\tpstat->ieee8021x_blocked = _TRUE;\n\t\}\n/$1\t}\n\tif (rtw_ap_bss_keyed(padapter))\n\t\tpstat->ieee8021x_blocked = _TRUE;\n/s'
mutant "the port is closed at the authentication without key management too" $M \
	's/\t\tif \(rtw_ap_bss_keyed\(padapter\)\)\n\t\t\tpstat->ieee8021x_blocked = _TRUE;\n/\t\tif (MLME_IS_AP(padapter))\n\t\t\tpstat->ieee8021x_blocked = _TRUE;\n/'

# data frames by the sender's association (sta2ap_data_frame(), sta2sta_data_frame(), rtw_ap_sta_associated())
R=rtw_recv.c
mutant "to the DS: only a sender without an entry is answered, an entry that never associated sends data" $R \
	's/if \(\*psta == NULL \|\| !rtw_ap_sta_associated\(\*psta\)\) \{/if (*psta == NULL) {/'
mutant "to the DS: an entry that is not associated is dropped without the class 3 answer" $R \
	's/(if \(\*psta == NULL \|\| !rtw_ap_sta_associated\(\*psta\)\) \{\n#ifndef CONFIG_CUSTOMER_ALIBABA_GENERAL\n\t\t\t)(recv_answer_class3\(adapter, pattrib->src\);)/$1if (*psta == NULL)\n\t\t\t\t$2/'
mutant "to the DS: the association asked behind the power-save processing" $R \
	's/if \(\*psta == NULL \|\| !rtw_ap_sta_associated\(\*psta\)\) \{/if (*psta == NULL || (process_pwrbit_data(adapter, precv_frame, *psta), !rtw_ap_sta_associated(*psta))) {/'
mutant "without DS bits: an entry that is not associated sends data to the AP" $R \
	's/\tif \(check_fwstate\(pmlmepriv, WIFI_AP_STATE\) == _TRUE && !rtw_ap_sta_associated\(\*psta\)\) \{\n\t\tret = _FAIL;\n\t\tgoto exit;\n\t\}\n//'
mutant "without DS bits: an AP's association asked in every state" $R \
	's/if \(check_fwstate\(pmlmepriv, WIFI_AP_STATE\) == _TRUE && !rtw_ap_sta_associated\(\*psta\)\) \{/if (!rtw_ap_sta_associated(*psta)) {/'
mutant "without DS bits: the association asked behind the count of a null frame" $R \
	's/(\tif \(check_fwstate\(pmlmepriv, WIFI_AP_STATE\) == _TRUE && !rtw_ap_sta_associated\(\*psta\)\) \{\n\t\tret = _FAIL;\n\t\tgoto exit;\n\t\}\n\n)(.*?\t\tret = RTW_RX_HANDLED;\n\t\}\n\n)(exit:)/$2$1$3/s'
mutant "associated: one of the two marks is enough" inc/sta_info.h \
	's/(#define rtw_ap_sta_associated\(psta\) .*?) == \(WIFI_FW_ASSOC_SUCCESS \| _FW_LINKED\)\)/$1 != 0)/'
mutant "associated: the accepted request alone, an ended association included" inc/sta_info.h \
	's/(#define rtw_ap_sta_associated\(psta\) )\(.*/$1(((psta)->state \& WIFI_FW_ASSOC_SUCCESS) != 0)/'
mutant "associated: the second mark alone, the group address included" inc/sta_info.h \
	's/(#define rtw_ap_sta_associated\(psta\) )\(.*/$1(((psta)->state \& _FW_LINKED) != 0)/'

# block ack actions by the sender's association (OnAction_back())
mutant "block ack: an entry that is not associated is a block ack peer" $M \
	's/\tif \(MLME_IS_AP\(padapter\) && !rtw_ap_sta_associated\(psta\)\)\n\t\treturn _SUCCESS;\n\n(\tframe_body = )/$1/'
mutant "block ack: the association of an AP asked in every role" $M \
	's/if \(MLME_IS_AP\(padapter\) && !rtw_ap_sta_associated\(psta\)\)\n\t\treturn _SUCCESS;/if (!rtw_ap_sta_associated(psta))\n\t\treturn _SUCCESS;/'
# an ADDBA response is the answer to a request that waits, or changes nothing (OnAction_back(), rtw_ht.h)
H=inc/rtw_ht.h
mutant "block ack: a response is the answer for a class that does not wait" $H \
	's/return tid < RTW_ADDBA_TIDS && \(waiting & \(1 << tid\)\) && /return tid < RTW_ADDBA_TIDS \&\& /'
mutant "block ack: a response with any dialog token is the answer" $H \
	's/ && tokens\[tid\] != 0 && tokens\[tid\] == token;/ \&\& tokens[tid] != 0;/'
mutant "block ack: the answer to a request that waits is refused, every other response taken" $M \
	's/if \(!rtw_addba_rsp_awaited\(/if (rtw_addba_rsp_awaited(/'
mutant "block ack: a refusing response clears aggregation ahead of the test" $M \
	's/(\t\t\ttid = \(frame_body\[5\] >> 2\) & 0xf;\n)/$1\t\t\tif (status != 0)\n\t\t\t\tpsta->htpriv.agg_enable_bitmap \&= ~BIT(tid \& 0x7);\n/'
mutant "block ack: an answered request stays open for a second response" $M \
	's/\t\t\t\/\* answered: [^\n]*\n\t\t\tpsta->htpriv\.addba_req_token\[tid\] = 0;\n//'
mutant "block ack: the class of a response read with three of its four bits" $M \
	's/tid = \(frame_body\[5\] >> 2\) & 0xf;/tid = (frame_body[5] >> 2) \& 0x7;/'
mutant "block ack: an answered request has an answer with token 0" $H \
	's/ && tokens\[tid\] != 0 && / \&\& /'
mutant "block ack: a request sent leaves its class unmarked" $H \
	's/(\ttokens\[tid\] = token;\n)\t\*waiting \|= \(u8\)\(1 << tid\);\n/$1/'
mutant "block ack: a request sent stores no token" $H \
	's/\ttokens\[tid\] = token;\n(\t\*waiting \|= )/$1/'
mutant "block ack: the life check credited ahead of the test" $M \
	's/(\t\t\ttid = \(frame_body\[5\] >> 2\) & 0xf;\n)/$1\t\t\tif (psta->state \& WIFI_STA_ALIVE_CHK_STATE) {\n\t\t\t\tpsta->expire_to = pstapriv->expire_to;\n\t\t\t\tpsta->state ^= WIFI_STA_ALIVE_CHK_STATE;\n\t\t\t}\n/'
mutant "block ack: the token of a response read from another byte" $M \
	's/psta->htpriv\.addba_req_token, tid, frame_body\[2\]\)\)/psta->htpriv.addba_req_token, tid, frame_body[3]))/'
mutant "block ack: a request for a class above 7 stores a token behind the eight" $H \
	's/\tif \(tid >= RTW_ADDBA_TIDS\)\n\t\treturn;\n(\ttokens\[tid\] = token;)/$1/'
# the 20/40 coexistence report (rtw_process_public_act_bsscoex()): an associated station's only, kept as its marks until it leaves
mutant "coexistence report: taken from every sender with an entry" rtw_ap.c \
	's/\tif \(rtw_ap_sta_associated\(psta\)\)\n\t\tbeacon_updated = rtw_ap_coex_report_take/\tif (1)\n\t\tbeacon_updated = rtw_ap_coex_report_take/'
mutant "coexistence report: the length taken off a frame shorter than its header" rtw_ap.c \
	's/\tif \(frame_len < sizeof\(struct rtw_ieee80211_hdr_3addr\)\)\n\t\treturn;\n//'
mutant "coexistence report: the element read behind any length" rtw_ap.c \
	's/if \(frame_body_len >= 5\) \{/if (frame_body_len > 0) {/'
mutant "coexistence report: the element read one byte short" rtw_ap.c \
	's/if \(frame_body_len >= 5\) \{/if (frame_body_len >= 4) {/'
mutant "coexistence report: a whole element refused" rtw_ap.c \
	's/if \(frame_body_len >= 5\) \{/if (frame_body_len >= 6) {/'
mutant "coexistence report: the channel report read one byte short" rtw_ap.c \
	's/if \(frame_body_len > 8\) \{/if (frame_body_len > 7) {/'
mutant "coexistence report: a station counted with every report" rtw_ap.c \
	's/if \(psta->ht_40mhz_intolerant == 0\) \{\n(\t\t\t\t\tpsta->ht_40mhz_intolerant = 1;)/{\n$1/'
mutant "coexistence report: a 20 MHz request counted with every report" rtw_ap.c \
	's/if \(psta->ht_20mhz_width_req == 0\) \{/{/'
mutant "coexistence report: an intolerant channel report counted with every report" rtw_ap.c \
	's/if \(psta->ht_intolerant_ch_report == 0\) \{/{/'
mutant "coexistence report: the leave keeps the 20 MHz request" rtw_ap.c \
	's/\t\t\tpmlmepriv->num_sta_20mhz_width_req--;/\t\t\t;/'
mutant "coexistence report: the leave keeps the intolerant channel report" rtw_ap.c \
	's/\t\t\tpmlmepriv->num_sta_intolerant_ch_report--;/\t\t\t;/'
mutant "coexistence report: the leave keeps the 40 MHz intolerant mark" rtw_ap.c \
	's/\t\t\tpmlmepriv->num_sta_40mhz_intolerant--;/\t\t\t;/'
mutant "coexistence report: the leave gives the 20 MHz request back with every leave" rtw_ap.c \
	's/\t\tpsta->ht_20mhz_width_req = 0;\n//'
mutant "coexistence report: the leave refreshes the HT operation element only for a changed mode" rtw_ap.c \
	's/if \(op_mode_changed \|\| coex_given_back\)/if (op_mode_changed)/'
mutant "coexistence report: the leave does not send the beacon it changed" rtw_ap.c \
	's/\tif \(coex_given_back\)\n\t\tbeacon_updated = _TRUE;\n//'
mutant "coexistence report: a leave sends the beacon for a changed operation mode alone" rtw_ap.c \
	's/\tif \(coex_given_back\)\n\t\tbeacon_updated = _TRUE;/\tif (coex_given_back || op_mode_changed)\n\t\tbeacon_updated = _TRUE;/'
mutant "coexistence report: a leave refreshes no HT capabilities element for a changed operation mode" rtw_ap.c \
	's/\tif \(op_mode_changed\)\n\t\tupdate_beacon\(padapter, _HT_CAPABILITY_IE_, NULL, _FALSE, 0\);\n//'
mutant "coexistence report: 40 MHz not blocked by a 20 MHz request" rtw_ap.c \
	's/ \|\| pmlmepriv->num_sta_20mhz_width_req > 0//'
mutant "coexistence report: 40 MHz not blocked by an intolerant channel report" rtw_ap.c \
	's/ \|\| pmlmepriv->num_sta_intolerant_ch_report > 0//'
mutant "coexistence report: 40 MHz not blocked by an overlapping legacy BSS" rtw_ap.c \
	's/ \|\| ATOMIC_READ\(&pmlmepriv->olbc\) == _TRUE;/;/'

# the handshake before the key (rtw_rx_frame_key_expected(), which rtw_rx_frame_trust() and rtw_rx_gate() both
# ask, and rtw_ap_bss_keyed())
mutant "key expected: a BSS with key management expects no key of an entry without a cipher" rtw_recv.c \
	's/(return rtw_rx_key_expected\(cipher != _NO_PRIVACY_ \|\| tdls_direct, )rtw_ap_bss_keyed\(adapter\)(\);)/${1}0$2/'
mutant "key expected: a key expected of every frame, an open network's too" rtw_recv.c \
	's/(return rtw_rx_key_expected\()cipher != _NO_PRIVACY_ \|\| tdls_direct(, rtw_ap_bss_keyed\(adapter\)\);)/${1}1$2/'
mutant "trust: a frame without protection trusted without the question whether a key is expected" rtw_recv.c \
	's/return rtw_rx_trust\(0, rtw_rx_frame_key_expected\(adapter, prframe\), 0\);/return rtw_rx_trust(0, 0, 0);/'
mutant "gate: a frame without protection passes without the question whether a key is expected" rtw_recv.c \
	's/key_set = rtw_rx_frame_key_expected\(adapter, rframe\);/key_set = 0;/'
mutant "gate: the 802.1X port of every station open" rtw_recv.c \
	's/port_open = !\(RTW_STA_AUTH_ALGO\(psecuritypriv, psta\) == dot11AuthAlgrthm_8021X && psta->ieee8021x_blocked\);/port_open = 1;/'
mutant "gate: the port closed for every station that is still blocked, without key management too" rtw_recv.c \
	's/port_open = !\(RTW_STA_AUTH_ALGO\(psecuritypriv, psta\) == dot11AuthAlgrthm_8021X && (psta->ieee8021x_blocked)\);/port_open = !$1;/'
mutant "gate: what passes is not delivered" rtw_recv.c \
	's/(\tcase RTW_RX_GATE_PASS:\n\t\treturn )_SUCCESS;/${1}_FAIL;/'
mutant "gate: a frame refused for its port is delivered" rtw_recv.c \
	's/(\tcase RTW_RX_GATE_PORT:\n\t\trtw_rx_drop\(&adapter->recvpriv, RTW_RX_DROP_PORT\);\n\t\t)break;/${1}return _SUCCESS;/'
mutant "gate: an unprotected frame on a link with a key is delivered" rtw_recv.c \
	's/(\tcase RTW_RX_GATE_PLAIN:\n\t\trtw_rx_drop\(&adapter->recvpriv, RTW_RX_DROP_PLAINTEXT\);\n\t\t)break;/${1}return _SUCCESS;/'
mutant "key management: no BSS has it" inc/rtw_security.h \
	's/(#define rtw_ap_bss_keyed\(adapter\) )\(.*/$1(0)/'
mutant "key management: every AP has it, an open one too" inc/rtw_security.h \
	's/(#define rtw_ap_bss_keyed\(adapter\) )\(.*/$1(MLME_IS_AP(adapter))/'

# what an AP takes without DS bits (sta2sta_data_frame(), AP branch). The refusal of a group receiver address
# alone is implied by the two address tests behind it (a group address is never the AP's BSSID), so removing
# only that one changes no frame's fate: the source rules hold it (station-id.rules), and here it goes
# together with the BSSID test, as the code was.
mutant "without DS bits: an AP takes a group-addressed frame whose third address is a group address" $R \
	's/\t\tif \(bmcast\) \{\n\t\t\tret = _FAIL;\n\t\t\tgoto exit;\n\t\t\}\n(.*?)if \(!_rtw_memcmp\(pattrib->bssid, pattrib->dst, ETH_ALEN\) \|\| !_rtw_memcmp\(pattrib->bssid, mybssid, ETH_ALEN\)\) \{/$1if (bmcast ? !IS_MCAST(pattrib->bssid) : !_rtw_memcmp(pattrib->bssid, pattrib->dst, ETH_ALEN)) {/s'
mutant "without DS bits: an AP does not compare the third address with its BSSID" $R \
	's/if \(!_rtw_memcmp\(pattrib->bssid, pattrib->dst, ETH_ALEN\) \|\| !_rtw_memcmp\(pattrib->bssid, mybssid, ETH_ALEN\)\) \{/if (!_rtw_memcmp(pattrib->bssid, pattrib->dst, ETH_ALEN)) {/'
mutant "without DS bits: an AP does not compare the third address with the destination" $R \
	's/if \(!_rtw_memcmp\(pattrib->bssid, pattrib->dst, ETH_ALEN\) \|\| !_rtw_memcmp\(pattrib->bssid, mybssid, ETH_ALEN\)\) \{/if (!_rtw_memcmp(pattrib->bssid, mybssid, ETH_ALEN)) {/'
mutant "without DS bits: a group receiver address refused in every state, a station side's and an IBSS's broadcast too" $R \
	's/(\t\tif \(bmcast\) \{\n\t\t\tret = _FAIL;\n\t\t\tgoto exit;\n\t\t\}\n)(.*?\n)(\t\/\*\n\t \* An AP takes data only from a station that is associated)/$2\tif (bmcast) {\n\t\tret = _FAIL;\n\t\tgoto exit;\n\t}\n$3/s'
mutant "without DS bits: an AP refuses the frame to its own address in its own BSS as well" $R \
	's/(\t\tif \(!_rtw_memcmp\(pattrib->bssid, pattrib->dst, ETH_ALEN\) \|\| !_rtw_memcmp\(pattrib->bssid, mybssid, ETH_ALEN\)\)) \{/\t\tif (1) {/'

# an AP that stops (rtw_ap_close_all_ports(), rtw_ap_stopping() and its three readers)
mutant "AP stop: the first step sets no mark" rtw_ap.c \
	's/\tpadapter->mlmeextpriv\.ap_stopping = _TRUE;\n\n//'
mutant "AP stop: the gate does not read the mark" rtw_recv.c \
	's/\tif \(rtw_ap_stopping\(adapter\)\)\n\t\tport_open = 0;\n//'
mutant "AP stop: the gate closes the port only while the settings still say key management" rtw_recv.c \
	's/\tif \(rtw_ap_stopping\(adapter\)\)\n(\t\tport_open = 0;\n)/\tif (rtw_ap_stopping(adapter) && rtw_ap_bss_keyed(adapter))\n$1/'
mutant "AP stop: the gate refuses the EAPOL frame to the AP as well" rtw_recv.c \
	's/(\tif \(rtw_ap_stopping\(adapter\)\)\n)\t\tport_open = 0;\n/$1\t\treturn _FAIL;\n/'
mutant "AP stop: the mark holds back a station link after the stop" inc/rtw_security.h \
	's/(#define rtw_ap_stopping\(adapter\) )\(.*/$1((adapter)->mlmeextpriv.ap_stopping)/'
mutant "AP stop: an authentication is taken" rtw_mlme_ext.c \
	's/(\t\/\* an AP that stops takes no station any more \*\/\n)\tif \(rtw_ap_stopping\(padapter\)\)\n\t\treturn _FAIL;\n/$1/'
mutant "AP stop: an association request is taken" rtw_mlme_ext.c \
	's/(\t \* port of its entry again, on settings the stop has cleared\.\n\t \*\/\n)\tif \(rtw_ap_stopping\(padapter\)\)\n\t\treturn _FAIL;\n/$1/'

# an AP that stops: the port an association stores for its entry (rtw_ap_assoc_port_set())
mutant "AP stop: an association stores the port without reading the mark" rtw_ap.c \
	's/\tif \(rtw_ap_stopping\(padapter\)\)\n\t\tblocked = _TRUE;\n//'
mutant "AP stop: an association closes the port only while the settings still say key management" rtw_ap.c \
	's/\tif \(rtw_ap_stopping\(padapter\)\)\n(\t\tblocked = _TRUE;\n)/\tif (rtw_ap_stopping(padapter) && rtw_ap_bss_keyed(padapter))\n$1/'
mutant "AP stop: an association stores the port ahead of its look at the mark" rtw_ap.c \
	's/(\tif \(rtw_ap_stopping\(padapter\)\)\n\t\tblocked = _TRUE;\n)(\tpsta->ieee8021x_blocked = blocked;\n)/$2$1/'
mutant "AP stop: an association leaves every port of a running AP closed" rtw_ap.c \
	's/\tif \(rtw_ap_stopping\(padapter\)\)\n(\t\tblocked = _TRUE;\n)/\tif (MLME_IS_AP(padapter))\n$1/'
mutant "AP stop: an association keeps the entry's transmit key lock" rtw_ap.c \
	's/(\tpsta->ieee8021x_blocked = blocked;\n)\tspin_unlock_bh\(&psta->sta_xmitpriv\.tx_key_lock\);\n/$1/'

# an AP that stops: the port a key install opens (rtw_ap_group_port_open(), rtw_tx_key_handover_end())
mutant "AP stop: a group key install opens the group entry's port without reading the mark" rtw_ap.c \
	's/psta->ieee8021x_blocked = rtw_ap_stopping\(padapter\) \? _TRUE : _FALSE;/psta->ieee8021x_blocked = _FALSE;/'
mutant "AP stop: the group entry's port stays closed only while the settings still say key management" rtw_ap.c \
	's/psta->ieee8021x_blocked = rtw_ap_stopping\(padapter\) \? _TRUE : _FALSE;/psta->ieee8021x_blocked = (rtw_ap_stopping(padapter) \&\& rtw_ap_bss_keyed(padapter)) ? _TRUE : _FALSE;/'
mutant "AP stop: a group key leaves the group entry's port of a running AP closed" rtw_ap.c \
	's/psta->ieee8021x_blocked = rtw_ap_stopping\(padapter\) \? _TRUE : _FALSE;/psta->ieee8021x_blocked = MLME_IS_AP(padapter) ? _TRUE : _FALSE;/'
mutant "AP stop: the open of the group entry's port keeps the entry's transmit key lock" rtw_ap.c \
	's/(\tpsta->ieee8021x_blocked = rtw_ap_stopping\(padapter\) \? _TRUE : _FALSE;\n)\tspin_unlock_bh\(&psta->sta_xmitpriv\.tx_key_lock\);\n/$1/'
mutant "AP stop: the end of a key hand-over leaves the port as its caller stored it" rtw_xmit.c \
	's/\tif \(rtw_ap_stopping\(adapter\)\)\n\t\tsta->ieee8021x_blocked = _TRUE;\n//'
mutant "AP stop: the end of a key hand-over closes the port only while the settings still say key management" rtw_xmit.c \
	's/\tif \(rtw_ap_stopping\(adapter\)\)\n(\t\tsta->ieee8021x_blocked = _TRUE;\n)/\tif (rtw_ap_stopping(adapter) \&\& rtw_ap_bss_keyed(adapter))\n$1/'
mutant "AP stop: the end of a key hand-over closes every port of a running AP" rtw_xmit.c \
	's/\tif \(rtw_ap_stopping\(adapter\)\)\n(\t\tsta->ieee8021x_blocked = _TRUE;\n)/\tif (MLME_IS_AP(adapter))\n$1/'

# an association request and the end of the association before (rtw_sta_session_restart())
mutant "an AP's association moves the session of an entry that is on no list" $S \
	's/\t\tif \(!rtw_is_list_empty\(&psta->asoc_list\)\)\n(\t\t\trtw_sta_session_move\(pstapriv, psta\);\n)/$1/'
mutant "an AP's association never moves the session" $S \
	's/\t\tif \(!rtw_is_list_empty\(&psta->asoc_list\)\)\n\t\t\trtw_sta_session_move\(pstapriv, psta\);\n//'

# an entry is given back once, by the holder whose association it still is (rtw_sta_entry_free() and its three holders)
mutant "the free takes an entry whatever its holder means" $S \
	's/\tif \(psta == pstapriv->bcmc_entry\n[^\n]*\n[^\n]*\n\t\t_exit_critical_bh\(&\(pstapriv->sta_hash_lock\), &irqL0\);\n\t\treturn false;\n\t\}\n//'
mutant "a free by session takes the entry as a free by pointer does" $S \
	's/\t    \|\| \(session \? !rtw_sta_session_same\(psta->session, \*session\)\n/\t    || (0 ? 0\n/'
mutant "a free by pointer is refused for every entry whose session ended" $S \
	's/\(!rtw_sta_session_live\(psta->session\) && rtw_is_list_empty\(&psta->hash_list\)\)\)\) \{/(!rtw_sta_session_live(psta->session)))) {/'
mutant "a free by pointer is refused for every entry that is unhashed" $S \
	's/\(!rtw_sta_session_live\(psta->session\) && rtw_is_list_empty\(&psta->hash_list\)\)\)\) \{/(rtw_is_list_empty(\&psta->hash_list)))) {/'
mutant "a refused Authentication frame frees by the pointer of its lookup" $M \
	's/rtw_free_stainfo_session\(padapter, pstat, session\);/rtw_free_stainfo(padapter, pstat);/'
mutant "the expiry of the authentication list frees by pointer" rtw_ap.c \
	's/rtw_free_stainfo_session\(padapter, psta, session\);/rtw_free_stainfo(padapter, psta);/'
# the BSS's count of associated stations without HT: a leave gives the station's mark back once, never below zero
mutant "non-HT count: the leave keeps the station's mark in the count" rtw_ap.c \
	's/(\t\tpsta->no_ht_set = 0;\n\t\tif \(pmlmepriv->num_sta_no_ht > 0\)\n)\t\t\tpmlmepriv->num_sta_no_ht--;/$1\t\t\t;/'
mutant "non-HT count: the leave takes the count below zero" rtw_ap.c \
	's/(\t\tpsta->no_ht_set = 0;\n)\t\tif \(pmlmepriv->num_sta_no_ht > 0\)\n(\t\t\tpmlmepriv->num_sta_no_ht--;)/$1\t\tif (1)\n$2/'
mutant "non-HT count: the leave gives the count back with every leave" rtw_ap.c \
	's/(\t)if \(psta->no_ht_set\) \{\n\t\tpsta->no_ht_set = 0;\n\t\tif \(pmlmepriv->num_sta_no_ht > 0\)/$1if (1) {\n\t\tpsta->no_ht_set = 0;\n\t\tif (pmlmepriv->num_sta_no_ht > 0)/'

# the expiry of the authentication list reads the list in one hold of its lock, and frees each entry it recorded
mutant "the expiry lets the list's lock go around each free and walks on from the node it saved" rtw_ap.c \
	's/\t\t\t\texpired_sta\[expired_num\] = psta;\n\t\t\t\texpired_session\[expired_num\] = session;\n\t\t\t\texpired_num\+\+;\n/\t\t\t\t_exit_critical_bh(\&pstapriv->auth_list_lock, \&irqL);\n\t\t\t\trtw_free_stainfo_session(padapter, psta, session);\n\t\t\t\t_enter_critical_bh(\&pstapriv->auth_list_lock, \&irqL);\n/'
mutant "the expiry frees only the first entry that expired" rtw_ap.c \
	's/for \(i = 0; i < expired_num; i\+\+\) \{\n(\t\tpsta = expired_sta\[i\];)/for (i = 0; i < expired_num \&\& i < 1; i++) {\n$1/'
mutant "the expiry frees every entry by the session of the last one it recorded" rtw_ap.c \
	's/\t\tsession = expired_session\[i\];\n//'
# a class marked again before its request is built (rtw_addba_req_queued()): no token yet
mutant "the mark of a request not built yet keeps the token of the request before" inc/rtw_ht.h \
	's/\ttokens\[tid\] = 0;\n(\t\*waiting \|= \(u8\)\(1 << tid\);\n\}\n)/$1/'
mutant "the data path marks its class again with the token of a request given up" rtw_mlme.c \
	's/rtw_addba_req_queued\(&psta->htpriv\.candidate_tid_bitmap, psta->htpriv\.addba_req_token, \(u8\)priority\);/psta->htpriv.candidate_tid_bitmap |= BIT((u8)priority);/'
mutant "a request that could not be queued keeps its class marked" rtw_mlme.c \
	's/(\t\t\tif \(rtw_addbareq_cmd[^\n]*\n)\t\t\t\tpsta->htpriv\.candidate_tid_bitmap &= ~BIT\(\(u8\)priority\);/$1\t\t\t\t;/'

# a peer's ADDBA request: one answer waits per peer and class, one command sends it (process_addba_req(), add_ba_rsp_hdl())
W=rtw_wlan_util.c
mutant "ADDBA request: one for a class whose answer waits queues a command of its own" $W \
	's/if \(queue && rtw_addbarsp_cmd\(padapter, addr, tid\) != _SUCCESS\) \{/if (rtw_addbarsp_cmd(padapter, addr, tid) != _SUCCESS) {/'
mutant "ADDBA request: the answer that waits keeps the first request's parameters" inc/rtw_recv.h \
	's/(\tint queue = !a->pending;\n\n)(\ta->status = status;\n.*?\ta->timeout = timeout;\n)/$1\tif (queue) {\n$2\t}\n/s'
mutant "ADDBA request: the handler leaves the answer pending" inc/rtw_recv.h \
	's/(\t\*out = \*a;\n)\ta->pending = 0;\n/$1/'
mutant "ADDBA request: a command with nothing pending sends the last answer again" inc/rtw_recv.h \
	's/\tif \(!a->pending\)\n\t\treturn 0;\n//'
mutant "ADDBA request: the end of the association leaves the answer pending" rtw_recv.c \
	's/\trtw_addba_answer_forget\(&preorder_ctrl->addba_rsp\);\n//'
mutant "ADDBA request: a command that cannot be queued leaves its answer pending" $W \
	's/(\tif \(queue && rtw_addbarsp_cmd\([^\n]*\n[^\n]*\n)\t\trtw_addba_answer_forget\(&preorder_ctrl->addba_rsp\);\n/$1/'
mutant "ADDBA request: the answer is taken before the class's lock" $M \
	's/(\t_enter_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);\n\tif \(!rtw_sta_session_same\(READ_ONCE\(psta->session\), session\)\) \{\n[^\n]*\n\t\tgoto exit;\n\t\}\n)\tif \(!rtw_addba_answer_take\(&preorder_ctrl->addba_rsp, &ans\)\) \{\n[^\n]*\n\t\tgoto exit;\n\t\}\n/\tif (!rtw_addba_answer_take(&preorder_ctrl->addba_rsp, &ans))\n\t\tgoto exit;\n$1/'
mutant "ADDBA request: the answer is stored behind the end of its association" $W \
	's/\tqueue = rtw_sta_session_same\(READ_ONCE\(psta->session\), session\)\n\t\t&& rtw_addba_answer_store\(/\tqueue = rtw_addba_answer_store(/'
mutant "ADDBA request: the command thread waits for an ACK the module's build cannot learn of" $M \
	's/#ifdef CONFIG_XMIT_ACK\n(\tissue_addba_rsp_wait_ack\(padapter, pparm->addr, pparm->tid, &ans, 3, 50\);\n)/#ifndef CONFIG_XMIT_ACK\n$1/'
mutant "ADDBA request: an accepted one does not arm its window" $M \
	's/\t\tif \(preorder_ctrl->enable == _FALSE\)\n\t\t\trtw_rx_reorder_begin\(preorder_ctrl, ans\.start_seq\);\n//'
mutant "ADDBA request: the window of an accepted one is armed behind its answer" $M \
	's/(\tif \(ans\.status == 0\) \{\n.*?\n\t\}\n)(\tgen = preorder_ctrl->ba_gen;\n\t_exit_critical_bh\(&ppending_recvframe_queue->lock, &irqL\);\n)(.*?#endif\n)/$2$3\t_enter_critical_bh(&ppending_recvframe_queue->lock, &irqL);\n$1\t_exit_critical_bh(&ppending_recvframe_queue->lock, &irqL);\n/s'
mutant "ADDBA request: a refusal does not end the session that runs" $M \
	's/\tif \(ans\.status == 37\)\n\t\trtw_rx_reorder_stop_ba\(padapter, psta, pparm->tid, session, gen, 0\);\n//'
mutant "ADDBA request: a refusal ends the session ahead of its answer" $M \
	's/(#ifdef CONFIG_XMIT_ACK\n\tissue_addba_rsp_wait_ack\([^\n]*\n#else\n\tissue_addba_rsp\([^\n]*\n#endif\n)(.*?)(\tif \(ans\.status == 37\)\n\t\trtw_rx_reorder_stop_ba\(padapter, psta, pparm->tid, session, gen, 0\);\n)/$3$1$2/s'
mutant "ADDBA request: a command dropped unrun leaves its answer pending" rtw_cmd.c \
	's/\trtw_addba_answer_forget\(&sta->recvreorder_ctrl\[parm->tid\]\.addba_rsp\);\n//'
mutant "ADDBA request: a command dropped unrun forgets the answer of another class" rtw_cmd.c \
	's/rtw_addba_answer_forget\(&sta->recvreorder_ctrl\[parm->tid\]\.addba_rsp\);/rtw_addba_answer_forget(\&sta->recvreorder_ctrl[0].addba_rsp);/'
mutant "a request of ours whose command is dropped unrun keeps its class marked" rtw_cmd.c \
	's/\t\tsta->htpriv\.candidate_tid_bitmap &= ~BIT\(parm->tid\);/\t\t;/'

# a full table makes room for a station that comes new: which entry gives way (include/rtw_sta_evict.h)
EV=inc/rtw_sta_evict.h
mutant "full table: the AP's own entry may give way" $EV \
	's/if \(f->own \|\| f->group\)/if (f->group)/'
mutant "full table: the group's entry may give way" $EV \
	's/if \(f->own \|\| f->group\)/if (f->own)/'
mutant "full table: an entry with its pairwise key may give way" $EV \
	's/\tif \(f->key_installed\)\n\t\treturn RTW_STA_EVICT_NEVER;\n//'
mutant "full table: an association of a BSS without key management may give way" $EV \
	's/return f->bss_keyed \? RTW_STA_EVICT_NOKEY : RTW_STA_EVICT_NEVER;/return RTW_STA_EVICT_NOKEY;/'
mutant "full table: an association that is on the authentication list too is read as not associated" $EV \
	's/(\tif \(f->on_asoc_list\)\n\t\treturn f->bss_keyed \? RTW_STA_EVICT_NOKEY : RTW_STA_EVICT_NEVER;\n)(\tif \(f->on_auth_list\)\n\t\treturn RTW_STA_EVICT_AUTH;\n)/$2$1/'
mutant "full table: an entry that never gives way is chosen by its age" $EV \
	's/\tif \(tier == RTW_STA_EVICT_NEVER\)\n\t\treturn false;\n//'
mutant "full table: an association goes before a station that only authenticated" $EV \
	's/return tier > best;/return tier < best;/'
mutant "full table: the youngest entry gives way" $EV \
	's/return age > best_age;/return age < best_age;/'
mutant "full table: of two entries of one age the later met is chosen" $EV \
	's/return age > best_age;/return age >= best_age;/'
mutant "full table: the age compares two readings of a clock that wraps" $EV \
	's/return now - seen;/return now > seen ? now - seen : 0;/'

# ... how it is found and how it leaves (rtw_ap_sta_alloc(), rtw_ap_sta_evict(); OnAuth())
mutant "full table: an entry gives way while another is free" rtw_ap.c \
	's/(\t\*coming = false;\n)(\n\tpsta = rtw_alloc_stainfo\(pstapriv, addr\);\n)/$1\trtw_ap_sta_evict(padapter, addr);\n$2/'
mutant "full table: the frame that made room for a station that only authenticated is refused" rtw_ap.c \
	's/(\t\trtw_free_stainfo_session\(padapter, victim, victim_session\);\n)\t\treturn RTW_AP_EVICT_QUEUED;\n/$1\t\treturn RTW_AP_EVICT_NONE;\n/'
mutant "full table: an entry another holder freed first leaves the station that made room refused" rtw_ap.c \
	's/\t\trtw_free_stainfo_session\(padapter, victim, victim_session\);\n/\t\tif (!rtw_free_stainfo_session(padapter, victim, victim_session))\n\t\t\treturn RTW_AP_EVICT_NONE;\n/'

# ... the slot that gave way, kept for the station that made room (rtw_sta_owe(), rtw_sta_owed_pending(), rtw_sta_entry_get())
mutant "full table: one sender's frames make room again while its slot is on its way back" rtw_ap.c \
	's/if \(rtw_sta_owed_pending\(pstapriv, addr\) \|\| /if (/'
mutant "full table: the station that only authenticated gives way kept for no one" rtw_ap.c \
	's/\t\tif \(!rtw_sta_owe\(pstapriv, victim, victim_session, addr, RTW_AP_EVICT_OWED_MS\(pstapriv\)\)\)\n\t\t\treturn RTW_AP_EVICT_NONE;\n//'
mutant "full table: the association that gives way is kept for no one" rtw_ap.c \
	's/\trtw_sta_owe\(pstapriv, victim, victim_session, addr, RTW_AP_EVICT_OWED_MS\(pstapriv\)\);\n\tap_free_sta_rx_end/\tap_free_sta_rx_end/'
mutant "full table: a slot is kept half the time an authentication may take" rtw_ap.c \
	's/\(\(stapriv\)->auth_to \* RTW_DYNAMIC_CHECK_MS\)/((stapriv)->auth_to * RTW_DYNAMIC_CHECK_MS \/ 2)/'
mutant "full table: an entry handed out again since the look is kept for the station that made room" $S \
	's/if \(rtw_sta_session_same\(now_session, session\) \|\| !rtw_sta_session_live\(now_session\)\) \{/{/'
mutant "full table: the pool hands another station the slot kept for the one that made room" $S \
	's/\t\tif \(!free_one && !rtw_sta_owed_to\(psta, NULL, now\)\)\n/\t\tif (!free_one)\n/'
mutant "full table: the station that made room is not handed the slot kept for it" $S \
	's/\t\tif \(rtw_sta_owed_to\(psta, hwaddr, now\)\) \{\n\t\t\tfree_one = psta;\n\t\t\tbreak;\n\t\t\}\n//'
mutant "full table: a kept slot stays kept past its time" $S \
	's/if \(!psta->owed \|\| !rtw_time_after\(psta->owed_until, now\)\)/if (!psta->owed)/'
mutant "full table: a slot is kept for any station" $S \
	's/return !addr \|\| _rtw_memcmp\(psta->owed_to, addr, ETH_ALEN\);/return true;/'
mutant "full table: a slot on its way back, not yet ripe, is not seen" $S \
	's/(\t\telse if \(i == NUM_STA\)\n\t\t\tphead = &pstapriv->)sta_retired;/${1}sta_ripe;/'
mutant "full table: an association still in the table until its delete event is not seen" $S \
	's/for \(i = 0; i <= NUM_STA \+ 2; i\+\+\)/for (i = NUM_STA; i <= NUM_STA + 2; i++)/'
mutant "full table: the caller is not told that an association is ending" rtw_ap.c \
	's/\t\t\*coming = true;\n/\t\t*coming = false;\n/'
mutant "full table: the frame is refused while an entry is on its way back" $M \
	's/\t\t\tif \(coming\)\n\t\t\t\treturn _FAIL;\n//'
mutant "full table: OnAuth takes its entry from the pool alone" $M \
	's/if \(rtw_ap_sta_alloc\(padapter, sa, &coming\)\)/if (rtw_alloc_stainfo(pstapriv, sa))/'
mutant "full table: no station that only authenticated gives way" rtw_ap.c \
	's/tier = rtw_ap_sta_evict_tier\(padapter, psta, true\);/tier = RTW_STA_EVICT_NEVER;/'
mutant "full table: no association gives way" rtw_ap.c \
	's/tier = rtw_ap_sta_evict_tier\(padapter, psta, false\);/tier = RTW_STA_EVICT_NEVER;/'
mutant "full table: a station that only authenticated stays while an association is there" rtw_ap.c \
	's/(\tif \(victim\) \{\n\t\trtw_list_delete\(&victim->auth_list\);)/\tif (victim \&\& !rtw_is_list_empty(\&pstapriv->asoc_list))\n\t\tvictim = NULL;\n$1/'
mutant "full table: the first entry on the list gives way, whatever its age" rtw_ap.c \
	's/age = rtw_sta_evict_age\(now, psta->(?:first|asoc)_seen\);/age = auth_floor + nokey_floor;/g'
mutant "full table: a station entry that is being freed is chosen" rtw_ap.c \
	's/\t\tif \(!rtw_sta_session_live\(session\)\)\n\t\t\tcontinue;\n//'
mutant "full table: an association that is being freed is chosen" rtw_ap.c \
	's/\t\tif \(!rtw_sta_session_live\(session\)\)\n\t\t\tcontinue;\n(\t\ttier = rtw_ap_sta_evict_tier\(padapter, psta, false\);\n)/$1/'
# (No mutant frees the entry that gives way by pointer: the slot is owed to the station
# that made room from rtw_sta_owe() on, so it cannot be handed out again before the free,
# and a free by pointer of an entry given back already does nothing; the two are the same.)
mutant "full table: the association that gives way is not counted off its list" rtw_ap.c \
	's/(\t\trtw_list_delete\(&victim->asoc_list\);\n)\t\tpstapriv->asoc_list_cnt--;\n/$1/'
mutant "full table: the association that gives way is torn down on its list" rtw_ap.c \
	's/\t\trtw_list_delete\(&victim->asoc_list\);\n\t\tpstapriv->asoc_list_cnt--;\n(\t\t\/\* the end of its receive reordering)/$1/'
mutant "full table: the association that gives way gets no deauthentication" rtw_ap.c \
	's/ap_free_sta_locked\(padapter, victim, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _TRUE, &rx_end\)/ap_free_sta_locked(padapter, victim, _FALSE, WLAN_REASON_DEAUTH_LEAVING, _TRUE, \&rx_end)/'
mutant "full table: the association that gives way is torn down at once, in the receive path" rtw_ap.c \
	's/ap_free_sta_locked\(padapter, victim, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _TRUE, &rx_end\)/ap_free_sta_locked(padapter, victim, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _FALSE, \&rx_end)/'
mutant "full table: the teardown of the association is given no record of its receive reordering" rtw_ap.c \
	's/(ap_free_sta_locked\(padapter, victim, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _TRUE,) &rx_end\)/$1 NULL)/'
mutant "full table: the receive reordering of the association that gave way is not ended" rtw_ap.c \
	's/\tap_free_sta_rx_end\(padapter, &rx_end\);\n(\tassociated_clients_update\(padapter, updated, STA_INFO_UPDATE_ALL\);\n\treturn RTW_AP_EVICT_QUEUED;)/$1/'
mutant "full table: the stations left are not updated after an association gave way" rtw_ap.c \
	's/\tassociated_clients_update\(padapter, updated, STA_INFO_UPDATE_ALL\);\n(\treturn RTW_AP_EVICT_QUEUED;)/$1/'
mutant "full table: the AP's own entry is not told from a station's" rtw_ap.c \
	's/facts\.own = _rtw_memcmp\(psta->cmn\.mac_addr, adapter_mac_addr\(padapter\), ETH_ALEN\) \? true : false;/facts.own = false;/'
mutant "full table: the group's entry is not told from a station's" rtw_ap.c \
	's/facts\.group = IS_MCAST\(psta->cmn\.mac_addr\) \? true : false;/facts.group = false;/'
mutant "full table: the pairwise key of an entry is not read" rtw_ap.c \
	's/facts\.key_installed = psta->bpairwise_key_installed == _TRUE;/facts.key_installed = false;/'
mutant "full table: every BSS is read as one with key management" rtw_ap.c \
	's/facts\.bss_keyed = rtw_ap_bss_keyed\(padapter\) \? true : false;/facts.bss_keyed = true;/'
mutant "full table: key management is read from what the station's request named" rtw_ap.c \
	's/facts\.bss_keyed = rtw_ap_bss_keyed\(padapter\) \? true : false;/facts.bss_keyed = psta->dot8021xalg == 1;/'

# ... and the time an entry was handed out, which nothing writes again
mutant "full table: an Authentication frame a station repeats makes its entry younger" $M \
	's/(\t\tif \(pstat->auth_seq == 0\)\n\t\t\tpstat->expire_to = pstapriv->auth_to;\n)/$1\t\tpstat->first_seen = rtw_get_current_time();\n/'
mutant "full table: an association request a station repeats makes its entry younger" $S \
	's/(\tif \(rtw_sta_session_live\(psta->session\)\)\n\t\tWRITE_ONCE\(psta->session, rtw_sta_session_issue\(&pstapriv->session_last\)\);\n)/$1\tpsta->first_seen = rtw_get_current_time();\n/'
mutant "full table: the time an entry is handed out is not kept" $S \
	's/\t\tpsta->first_seen = rtw_get_current_time\(\);\n//'

# ... and the floor of its turn, which no entry gives way before
mutant "full table: an entry gives way before its floor has elapsed" $EV \
	's/\tif \(age < \(tier == RTW_STA_EVICT_AUTH \? auth_floor : nokey_floor\)\)\n\t\treturn false;\n//'
mutant "full table: an entry stays at the tick its floor has elapsed" $EV \
	's/if \(age < \(tier == RTW_STA_EVICT_AUTH \? auth_floor : nokey_floor\)\)/if (age <= (tier == RTW_STA_EVICT_AUTH ? auth_floor : nokey_floor))/'
mutant "full table: each turn takes the floor of the other" $EV \
	's/tier == RTW_STA_EVICT_AUTH \? auth_floor : nokey_floor/tier == RTW_STA_EVICT_AUTH ? nokey_floor : auth_floor/'
mutant "full table: an association takes the floor of a station that only authenticated" $EV \
	's/tier == RTW_STA_EVICT_AUTH \? auth_floor : nokey_floor/tier == RTW_STA_EVICT_AUTH ? auth_floor : auth_floor/'
mutant "full table: a station that only authenticated takes the floor of an association" $EV \
	's/tier == RTW_STA_EVICT_AUTH \? auth_floor : nokey_floor/tier == RTW_STA_EVICT_AUTH ? nokey_floor : nokey_floor/'
mutant "full table: the floor is asked behind the turn" $EV \
	's/(\tif \(age < \(tier == RTW_STA_EVICT_AUTH \? auth_floor : nokey_floor\)\)\n\t\treturn false;\n)(\tif \(tier != best\)\n\t\treturn tier > best;\n)/$2$1/'
mutant "full table: the floor of a station that only authenticated is not a time on the clock" rtw_ap.c \
	's/systime auth_floor = rtw_ms_to_systime\(RTW_AP_EVICT_AUTH_FLOOR_MS\);/systime auth_floor = RTW_AP_EVICT_AUTH_FLOOR_MS;/'
mutant "full table: the floor of an association is not a time on the clock" rtw_ap.c \
	's/systime nokey_floor = rtw_ms_to_systime\(RTW_AP_EVICT_NOKEY_FLOOR_MS\(pstapriv\)\);/systime nokey_floor = RTW_AP_EVICT_NOKEY_FLOOR_MS(pstapriv);/'
mutant "full table: a station that only authenticated has no floor" rtw_ap.c \
	's/#define RTW_AP_EVICT_AUTH_PASSES 1\n/#define RTW_AP_EVICT_AUTH_PASSES 0\n/'
mutant "full table: the floor of a station that only authenticated is two periods of the expiry" rtw_ap.c \
	's/#define RTW_AP_EVICT_AUTH_PASSES 1\n/#define RTW_AP_EVICT_AUTH_PASSES 2\n/'
mutant "full table: the floor of an association is the time of an authentication alone" rtw_ap.c \
	's/\(\(\(stapriv\)->auth_to \+ \(stapriv\)->assoc_to\) \* RTW_DYNAMIC_CHECK_MS\)/(((stapriv)->auth_to) * RTW_DYNAMIC_CHECK_MS)/'
mutant "full table: the floor of an association is the time of an association request alone" rtw_ap.c \
	's/\(\(\(stapriv\)->auth_to \+ \(stapriv\)->assoc_to\) \* RTW_DYNAMIC_CHECK_MS\)/(((stapriv)->assoc_to) * RTW_DYNAMIC_CHECK_MS)/'
mutant "full table: the floor of an association is a count of periods, not their time" rtw_ap.c \
	's/\(\(\(stapriv\)->auth_to \+ \(stapriv\)->assoc_to\) \* RTW_DYNAMIC_CHECK_MS\)/((stapriv)->auth_to + (stapriv)->assoc_to)/'

# ... and the time an association was last accepted, from which its turn counts
mutant "full table: an association counts its turn from when its entry was handed out" rtw_ap.c \
	's/age = rtw_sta_evict_age\(now, psta->asoc_seen\);/age = rtw_sta_evict_age(now, psta->first_seen);/'
mutant "full table: an association accepted again counts its turn from the one before" $S \
	's/\t\t\/\* an association accepted now:[^\n]*\n\t\tpsta->asoc_seen = rtw_get_current_time\(\);\n//'
mutant "full table: the time of an association is not started with the entry" $S \
	's/\t\t\/\* no association yet:[^\n]*\n\t\tpsta->asoc_seen = psta->first_seen;\n//'

# The daemon's removal of a station (cfg80211_rtw_del_station()): the address
# alone decides, and the association ends by the teardown every removal takes,
# in the hold of the list's lock that takes the entry off the list.
mutant "removal: a station of a network with key management is left alone while it has no pairwise key" $X \
	's/(\t\t\trtw_list_delete\(&psta->asoc_list\);\n\t\t\tpstapriv->asoc_list_cnt--;\n\t\t\tSTA_SET_MESH_PLINK\(psta, NULL\);\n)/\t\t\tif (psta->dot8021xalg == 1 \&\& psta->bpairwise_key_installed == _FALSE)\n\t\t\t\tbreak;\n$1/'
mutant "removal: a station without its pairwise key is passed over" $X \
	's/(\t\t\trtw_list_delete\(&psta->asoc_list\);\n\t\t\tpstapriv->asoc_list_cnt--;\n\t\t\tSTA_SET_MESH_PLINK\(psta, NULL\);\n)/\t\t\tif (psta->bpairwise_key_installed == _FALSE)\n\t\t\t\tcontinue;\n$1/'
mutant "removal: the entry stays on the association list at its teardown" $X \
	's/\t\t\trtw_list_delete\(&psta->asoc_list\);\n(\t\t\tpstapriv->asoc_list_cnt--;\n\t\t\tSTA_SET_MESH_PLINK\(psta, NULL\);\n)/$1/'
mutant "removal: the association is not counted off the list" $X \
	's/(\t\t\trtw_list_delete\(&psta->asoc_list\);\n)\t\t\tpstapriv->asoc_list_cnt--;\n(\t\t\tSTA_SET_MESH_PLINK\(psta, NULL\);\n)/$1$2/'
mutant "removal: the station is sent no deauthentication" $X \
	's/ap_free_sta_locked\(padapter, psta, _TRUE, WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end\)/ap_free_sta_locked(padapter, psta, _FALSE, WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, \&rx_end)/'
mutant "removal: the deauthentication of an AP carries the reason of a station that leaves" $X \
	's/ap_free_sta_locked\(padapter, psta, _TRUE, WLAN_REASON_PREV_AUTH_NOT_VALID, _TRUE, &rx_end\)/ap_free_sta_locked(padapter, psta, _TRUE, WLAN_REASON_DEAUTH_LEAVING, _TRUE, \&rx_end)/'
mutant "removal: the first association of the list ends, not the one named" $X \
	's/if \(_rtw_memcmp\(\(u8 \*\)target_mac, psta->cmn.mac_addr, ETH_ALEN\)\) \{\n(\t\t\t\/\*\n\t\t\t \* The address alone decides)/if (1) {\n$1/'
mutant "removal: a station whose port is closed is left alone" $X \
	's/(\t\t\trtw_list_delete\(&psta->asoc_list\);\n\t\t\tpstapriv->asoc_list_cnt--;\n\t\t\tSTA_SET_MESH_PLINK\(psta, NULL\);\n)/\t\t\tif (psta->ieee8021x_blocked)\n\t\t\t\tbreak;\n$1/'
mutant "removal: an entry whose session is over is ended a second time" $X \
	's/\t\tif \(!rtw_sta_session_live\(READ_ONCE\(psta->session\)\)\)\n\t\t\tcontinue;\n\n(\t\tif \(_rtw_memcmp\(\(u8 \*\)target_mac)/$1/'
mutant "removal: the walk stops at an entry whose session is over" $X \
	's/(\t\tif \(!rtw_sta_session_live\(READ_ONCE\(psta->session\)\)\)\n\t\t\t)continue;(\n\n\t\tif \(_rtw_memcmp\(\(u8 \*\)target_mac)/${1}break;${2}/'
mutant "removal: an entry whose session is over is passed over before the walk has stepped on" $X \
	's/(\t\tplist = get_next\(plist\);\n\n)((?:\t\t\/\*\n)(?:\t\t \*[^\n]*\n)+)(\t\tif \(!rtw_sta_session_live\(READ_ONCE\(psta->session\)\)\)\n\t\t\tcontinue;\n\n)(\t\tif \(_rtw_memcmp\(\(u8 \*\)target_mac)/$2$3$1$4/'

# The operation is an AP's and a mesh's: the role decides, not the link.
mutant "removal: a linked interface that is no AP passes the state test" $X \
	's/if \(check_fwstate\(pmlmepriv, \(WIFI_AP_STATE \| WIFI_MESH_STATE\)\) != _TRUE\) \{\n(\t\tRTW_INFO\("%s, fw_state is neither)/if (check_fwstate(pmlmepriv, (_FW_LINKED | WIFI_AP_STATE | WIFI_MESH_STATE)) != _TRUE) {\n$1/'
mutant "removal: the state test is gone" $X \
	's/if \(check_fwstate\(pmlmepriv, \(WIFI_AP_STATE \| WIFI_MESH_STATE\)\) != _TRUE\) \{\n(\t\tRTW_INFO\("%s, fw_state is neither)/if (0) {\n$1/'
mutant "removal: an AP whose BSS does not run yet is refused" $X \
	's/if \(check_fwstate\(pmlmepriv, \(WIFI_AP_STATE \| WIFI_MESH_STATE\)\) != _TRUE\) \{\n(\t\tRTW_INFO\("%s, fw_state is neither)/if (check_fwstate(pmlmepriv, _FW_LINKED) != _TRUE || check_fwstate(pmlmepriv, (WIFI_AP_STATE | WIFI_MESH_STATE)) != _TRUE) {\n$1/'
mutant "removal: a mesh is refused" $X \
	's/if \(check_fwstate\(pmlmepriv, \(WIFI_AP_STATE \| WIFI_MESH_STATE\)\) != _TRUE\) \{\n(\t\tRTW_INFO\("%s, fw_state is neither)/if (check_fwstate(pmlmepriv, WIFI_AP_STATE) != _TRUE) {\n$1/'

# the removal of a station that only authenticated, and what the daemon is told
mutant "removal, authenticated only: the authentication list is never asked" $X \
	's/(\tif )\(!removed\)(\n\t\tremoved = rtw_cfg80211_del_authed_sta\(padapter, target_mac\);)/$1(0)$2/'
mutant "removal, authenticated only: the entry is not counted off the authentication list" $X \
	's/(\t\t\trtw_list_delete\(&psta->auth_list\);\n)\t\t\tpstapriv->auth_list_cnt--;\n(\t\t\tauthed = psta;\n)/$1$2/'
mutant "removal, authenticated only: the entry is counted off the authentication list and left on it" $X \
	's/\t\t\trtw_list_delete\(&psta->auth_list\);\n(\t\t\tpstapriv->auth_list_cnt--;\n\t\t\tauthed = psta;\n)/$1/'
mutant "removal, authenticated only: the free runs in the hold of the list's lock" $X \
	's/(\t_exit_critical_bh\(&pstapriv->auth_list_lock, &irqL\);\n)(\n\tif \(!authed\)\n\t\treturn false;\n\n\tRTW_INFO\([^\n]*\n)(\trtw_free_stainfo_session\(padapter, authed, session\);\n)/$3$1$2/'
mutant "removal, authenticated only: an entry whose session is over is taken off the list" $X \
	's/(\t\tsession = READ_ONCE\(psta->session\);\n)\t\tif \(!rtw_sta_session_live\(session\)\)\n\t\t\tcontinue;\n(\n\t\tif \(_rtw_memcmp\(\(u8 \*\)mac)/$1$2/'
mutant "removal, authenticated only: the walk stops at an entry whose session is over" $X \
	's/(\t\tif \(!rtw_sta_session_live\(session\)\)\n\t\t\t)continue;/${1}break;/'
mutant "removal, authenticated only: an entry whose session is over is passed over before the walk has stepped on" $X \
	's/(\t\tplist = get_next\(plist\);\n\n)(\t\tsession = READ_ONCE\(psta->session\);\n\t\tif \(!rtw_sta_session_live\(session\)\)\n\t\t\tcontinue;\n\n)(\t\tif \(_rtw_memcmp\(\(u8 \*\)mac)/$2$1$3/'
mutant "removal, authenticated only: the first entry of the list goes, not the one named" $X \
	's/if \(_rtw_memcmp\(\(u8 \*\)mac, psta->cmn.mac_addr, ETH_ALEN\)\) \{/if (1) {/'
mutant "removal: an address the table does not hold is reported as removed" $X \
	's/(&& !rtw_get_stainfo\(pstapriv, target_mac\)\)\n)\t\tret = -ENOENT;/${1}\t\tret = 0;/'
mutant "removal: -ENOENT for a station whose teardown is under way" $X \
	's/if \(!removed && MLME_IS_AP\(padapter\) && !rtw_get_stainfo\(pstapriv, target_mac\)\)/if (!removed \&\& MLME_IS_AP(padapter))/'
mutant "removal: a mesh answers -ENOENT" $X \
	's/if \(!removed && MLME_IS_AP\(padapter\) && !rtw_get_stainfo\(pstapriv, target_mac\)\)/if (!removed \&\& !rtw_get_stainfo(pstapriv, target_mac))/'
mutant "removal: -ENOENT for the station that was removed from the authentication list" $X \
	's/if \(!removed && MLME_IS_AP\(padapter\) && !rtw_get_stainfo\(pstapriv, target_mac\)\)/if (MLME_IS_AP(padapter) \&\& !rtw_get_stainfo(pstapriv, target_mac))/'
rm -rf "$tmp"
mv_summary
