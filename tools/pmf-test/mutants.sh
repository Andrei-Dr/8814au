#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header or of the source file, rebuild, and require the run
# (the tests and "make wiring") to fail. A mutant that survives means that
# rule is not tested; a pattern that no longer matches the source is an error
# too, so this list cannot silently rot.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
osdep=${OSDEP:-../../os_dep/linux}
hal=${HAL:-../../hal}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:25;
# ft_sites.awk:27,148; Makefile:57-77 (ft-sites:), 132-269 (wiring:)
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^FAIL [^ :]+:[0-9]+: |^FAIL ft-sites: |^(ft-sites|wiring): '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

scratch() {
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc"/rtw_pmf.h "$inc"/ieee80211.h "$core"/rtw_recv.c "$core"/rtw_mlme_ext.c "$core"/rtw_mlme.c "$core"/rtw_sta_mgt.c "$core"/rtw_xmit.c "$osdep"/ioctl_cfg80211.c "$osdep"/ioctl_linux.c "$hal"/hal_intf.c "$tmp"/ || exit 2
}
# a removed rule may leave a variable unused: warnings are not the point here
passes() {
	make -s OUT="$tmp/t" INC="$tmp" CORE="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || return 2
	make -s INC="$tmp" CORE="$tmp" OSDEP="$tmp" HAL="$tmp" wiring ft-sites >"$tmp/run.log" 2>&1 || return 1
	"$tmp/t" >>"$tmp/run.log" 2>&1 || return 1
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
	# MUTANT_ONLY=<text>: only the entries whose name holds it
	case $name in *"${MUTANT_ONLY:-}"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/$file"
	orig=$inc/$file
	case $file in hal_intf.c) orig=$hal/$file ;; ioctl_cfg80211.c | ioctl_linux.c) orig=$osdep/$file ;; *.c) orig=$core/$file ;; esac
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	passes; rc=$?
	if [ "$rc" = 2 ]; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
	else
		mv_judge "$name" "$rc" "$tmp/run.log"
	fi
}

H=rtw_pmf.h
R=rtw_recv.c
mutant "gate: only from the BIP key on" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return bip_key;/'
mutant "gate: every frame of a protecting peer, keyed or not" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return bip_key || mfp_peer;/'
mutant "gate: every peer with a pairwise key, protecting or not" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return bip_key || peer_keyed;/'
mutant "gate: not from the BIP key" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return mfp_peer \&\& peer_keyed;/'
mutant "gate: always" $H \
	's/return bip_key \|\| \(mfp_peer && peer_keyed\);/return 1;/'
mutant "BIP: verified without a key" $H \
	's/return bip_key != 0;/return 1;/'
mutant "BIP: never verified" $H \
	's/return bip_key != 0;/return 0;/'
mutant "site: the gate asks for the BIP key alone" $R \
	's/\tif \(!rtw_pmf_rx_checked\(SEC_IS_BIP_KEY_INSTALLED\(sec\) != _FALSE,\n[^\n]*\n[^\n]*\n/\tif (SEC_IS_BIP_KEY_INSTALLED(sec) == _FALSE)\n/'
mutant "site: the gate does not look at the peer's pairwise key" $R \
	's/\t\t\tpsta && psta->bpairwise_key_installed == _TRUE\)\)\n\t\treturn _SUCCESS;/\t\t\t1))\n\t\treturn _SUCCESS;/'
mutant "site: a group-addressed robust frame verified with the empty key slot" $R \
	's/\t\t\tif \(!rtw_pmf_bip_verifiable\(SEC_IS_BIP_KEY_INSTALLED\(sec\) != _FALSE\)\)\n\t\t\t\tgoto fail;\n//'

M=rtw_mlme_ext.c
mutant "SA Query: any response answers while a request is out" $H \
	's/\t\tif \(q->tid\[i\] == tid\) \{/\t\tif (1) {/'
mutant "SA Query: the identifier compared in its low byte" $H \
	's/\t\tif \(q->tid\[i\] == tid\) \{/\t\tif ((u8)q->tid[i] == (u8)tid) {/'
mutant "SA Query: only the first request can be answered" $H \
	's/\tfor \(i = 0; i < q->sent; i\+\+\) \{\n\t\tif \(q->tid\[i\] == tid\)/\tfor (i = 0; i < q->sent \&\& i < 1; i++) {\n\t\tif (q->tid[i] == tid)/'
mutant "SA Query: the last request cannot be answered" $H \
	's/\tfor \(i = 0; i < q->sent; i\+\+\) \{\n\t\tif \(q->tid\[i\] == tid\)/\tfor (i = 0; i + 1 < q->sent; i++) {\n\t\tif (q->tid[i] == tid)/'
mutant "SA Query: an answer leaves the requests out" $H \
	's/(\t\tif \(q->tid\[i\] == tid\) \{\n)\t\t\trtw_sa_query_end\(q\);\n/$1/'
mutant "SA Query: a request of an earlier association is answered" $H \
	's/(rtw_sa_query_answer\(struct rtw_sa_query \*q, int live, u16 tid\)\n\{\n\tu8 i;\n\n)\tif \(!live\)\n\t\trtw_sa_query_end\(q\);\n/$1/'
mutant "SA Query: the requests of an earlier association kept with a new one" $H \
	's/(rtw_sa_query_sent\(struct rtw_sa_query \*q, int live, u16 tid\)\n\{\n\tu8 i;\n\n)\tif \(!live\)\n\t\trtw_sa_query_end\(q\);\n/$1/'
mutant "SA Query: a request is not kept" $H \
	's/\tq->tid\[q->sent\+\+\] = tid;/\tq->sent++;/'
mutant "SA Query: a full table forgets the newest request" $H \
	's/\t\tfor \(i = 1; i < RTW_SA_QUERY_TRIES; i\+\+\)\n\t\t\tq->tid\[i - 1\] = q->tid\[i\];\n//'
mutant "SA Query on a leave: any vif asks, an AP included" $H \
	's/\tif \(!sta \|\| !linked \|\| !from_ap\)\n/\tif (!linked || !from_ap)\n/'
mutant "SA Query on a leave: a station without a link asks" $H \
	's/\tif \(!sta \|\| !linked \|\| !from_ap\)\n/\tif (!sta || !from_ap)\n/'
mutant "SA Query on a leave: a station asks whoever sent the frame" $H \
	's/\tif \(!sta \|\| !linked \|\| !from_ap\)\n/\tif (!sta || !linked)\n/'
mutant "SA Query on a leave: one more reason asks" $H \
	's/\treturn reason == 6 \|\| reason == 7;\n/\treturn reason >= 6 \&\& reason <= 8;\n/'
mutant "SA Query on a leave: a reason before the two asks" $H \
	's/\treturn reason == 6 \|\| reason == 7;\n/\treturn reason >= 5 \&\& reason <= 7;\n/'
mutant "SA Query on a leave: reason 6 does not ask" $H \
	's/\treturn reason == 6 \|\| reason == 7;\n/\treturn reason == 7;\n/'
mutant "SA Query on a leave: reason 7 does not ask" $H \
	's/\treturn reason == 6 \|\| reason == 7;\n/\treturn reason == 6;\n/'
mutant "SA Query on a leave: a station never asks its AP" $H \
	's/(rtw_sa_query_on_unprot_leave\(int sta, int linked, int from_ap, u16 reason\)\n\{\n)/$1\treturn 0;\n/'
mutant "stranger: never refused" $H \
	's/\treturn sta && unicast && unprotected && robust_action && !from_ap && !tdls_peer && link_checked;\n/\treturn 0;\n/'
mutant "stranger: the AP of the link refused too" $H \
	's/robust_action && !from_ap && !tdls_peer/robust_action \&\& !tdls_peer/'
mutant "stranger: a link without protection refuses" $H \
	's/!tdls_peer && link_checked;\n/!tdls_peer;\n/'
mutant "stranger: a category anyone may send refused" $H \
	's/unprotected && robust_action && !from_ap/unprotected \&\& !from_ap/'
mutant "stranger: a protected frame refused" $H \
	's/unicast && unprotected && robust_action/unicast \&\& robust_action/'
mutant "stranger: a group-addressed frame refused" $H \
	's/return sta && unicast && unprotected/return sta \&\& unprotected/'
mutant "stranger: a vif that is no station refuses" $H \
	's/return sta && unicast && unprotected/return unicast \&\& unprotected/'
mutant "stranger: a TDLS peer refused" $H \
	's/!from_ap && !tdls_peer && link_checked/!from_ap \&\& link_checked/'
mutant "site: any SA Query response stops the timeout" $M \
	's/\t\t\tif \(answered\) \{\n(\t\t\t\t_cancel_timer_ex\(&psta->dot11w_expire_timer\);)/\t\t\t{\n$1/'
mutant "answer: a request sent while the answer was taken stays on record" $H \
	's/(rtw_sa_query_settled\(struct rtw_sa_query \*q\)\n\{\n)\trtw_sa_query_end\(q\);\n/$1/'
mutant "site: a request sent while the answer was taken stays on record" $M \
	's/\t\t\t\trtw_sa_query_settled\(&psta->sa_query\);\n//'
mutant "site: a cause of an SA Query handled by the retry timer, outside the receive path" $M \
	's/(\tif \(due == RTW_SA_QUERY_IDLE\)\n\t\treturn;\n)/$1\trtw_sa_query_start(padapter, psta);\n/'
mutant "site: an SA Query answer taken by a second caller" $M \
	's/(\nvoid sa_query_timer_hdl\(void \*ctx\)\n\{\n)/$1\tOnAction_sa_query(NULL, NULL);\n/'
mutant "site: the cause of the AP side moved out of the association request" $M \
	's/\t\t\trtw_sa_query_start\(padapter, pstat\);\n//; s/(\nvoid clnt_sa_query_timeout\(_adapter \*padapter\)\n\{\n)/$1\trtw_sa_query_start(padapter, NULL);\n/'
mutant "site: the cause of the AP side moved out of the authentication frame" $M \
	's/\t\tkeep = _TRUE;\n\t\trtw_sa_query_start\(padapter, pstat\);\n/\t\tkeep = _TRUE;\n/; s/(\nvoid clnt_sa_query_timeout\(_adapter \*padapter\)\n\{\n)/$1\trtw_sa_query_start(padapter, NULL);\n/'
mutant "site: the retry timer acts for whoever has the entry now" $M \
	's/live = rtw_sta_timer_due\(psta, psta->sa_query_session\);/live = 1;/'
mutant "site: the identifier of a request is not kept" $M \
	's/\t\t\t\trtw_sa_query_sent\(&psta->sa_query\n[^\n]*\n//'
# issue_action_SA_Query()'s line, by the identifier line before it: issue_sa_query_req() has the same one
mutant "site: the request carries another identifier than the one kept" $M \
	's/(\t\treq_tid = pmlmeext->sa_query_seq\+\+;\n\t\tpframe = rtw_set_fixed_ie\(pframe, 2, \(unsigned char \*\))&req_tid(, &pattrib->pktlen\);)/$1\&pmlmeext->sa_query_seq$2/'
mutant "site: a request owed to a station that dozes goes out with another identifier than the one kept" $M \
	's/(\n\tpframe = rtw_set_fixed_ie\(pframe, 2, \(unsigned char \*\))&req_tid(, &pattrib->pktlen\);)/$1\&pmlmeext->sa_query_seq$2/'
mutant "site: an owed request goes out with another identifier than the one handed over" $M \
	's/issue_sa_query_req\(padapter, psta->cmn\.mac_addr, tid\)/issue_sa_query_req(padapter, psta->cmn.mac_addr, (u16)(tid + 1))/'

mutant "retry: a cause starts a second procedure" $H \
	's/\tif \(live && q->sent\)\n\t\treturn 0;\n//'
mutant "retry: a procedure of an earlier association holds a new one off" $H \
	's/\tif \(live && q->sent\)\n\t\treturn 0;/\tif (q->sent)\n\t\treturn 0;/'
mutant "retry: a new procedure keeps the requests of the last" $H \
	's/(\t\treturn 0;\n)\trtw_sa_query_end\(q\);\n(\treturn 1;)/$1$2/'
mutant "retry: no cause ever starts a procedure" $H \
	's/(\t\treturn 0;\n\trtw_sa_query_end\(q\);\n)\treturn 1;/$1\treturn 0;/'
mutant "retry: one request, then the timeout" $H \
	's/\tif \(q->sent < RTW_SA_QUERY_TRIES\)\n\t\treturn RTW_SA_QUERY_RESEND;\n//'
mutant "retry: requests without end" $H \
	's/\tif \(q->sent < RTW_SA_QUERY_TRIES\)\n\t\treturn RTW_SA_QUERY_RESEND;/\tif (q->sent)\n\t\treturn RTW_SA_QUERY_RESEND;/'
mutant "retry: the timer acts with no procedure" $H \
	's/\tif \(!q->sent\)\n\t\treturn RTW_SA_QUERY_IDLE;\n//'
mutant "retry: the timer acts for an earlier association" $H \
	's/(rtw_sa_query_expired\(struct rtw_sa_query \*q, int live\)\n\{\n)\tif \(!live\)\n\t\trtw_sa_query_end\(q\);\n/$1/'
mutant "retry: the procedure goes on behind its timeout" $H \
	's/\trtw_sa_query_end\(q\);\n(\treturn RTW_SA_QUERY_TIMEOUT;)/$1/'
mutant "retry: a missed try is not counted" $H \
	's/\t\tq->tid\[q->sent\] = q->tid\[q->sent - 1\];\n\t\tq->sent\+\+;/\t\tq->tid[q->sent] = q->tid[q->sent - 1];/'
mutant "retry: a missed try starts a procedure" $H \
	's/\tif \(q->sent && q->sent < RTW_SA_QUERY_TRIES\) \{/\tif (q->sent < RTW_SA_QUERY_TRIES) {/'
mutant "doze: a parked request is not owed" $H \
	's/(\trtw_sa_query_sent\(q, live, tid\);\n)\tq->owed = 1;\n/$1/'
mutant "doze: an end of the procedure leaves the mark" $H \
	's/(rtw_sa_query_end\(struct rtw_sa_query \*q\)\n\{\n\tq->sent = 0;\n)\tq->owed = 0;\n/$1/'
mutant "doze: the oldest identifier handed over" $H \
	's/\*tid = q->tid\[q->sent - 1\];/*tid = q->tid[0];/'
mutant "doze: a request handed over stays owed" $H \
	's/\tq->owed = 0;\n(\t\*tid = q->tid)/$1/'
mutant "doze: a request owed to an earlier association handed over" $H \
	's/(rtw_sa_query_take\(struct rtw_sa_query \*q, int live, u16 \*tid\)\n\{\n)\tif \(!live\)\n\t\trtw_sa_query_end\(q\);\n/$1/'
mutant "doze: owed again with nothing out" $H \
	's/\tq->owed = q->sent != 0;/\tq->owed = 1;/'
mutant "doze: the look finds a request of an earlier association owed" $H \
	's/return live && q->owed && q->sent;/return q->owed \&\& q->sent;/'
mutant "doze: the look finds a mark with nothing on record owed" $H \
	's/return live && q->owed && q->sent;/return live \&\& q->owed;/'
mutant "doze: the look finds a request handed over owed" $H \
	's/return live && q->owed && q->sent;/return live \&\& q->sent;/'
mutant "doze: the look takes the request it finds" $H \
	's/(rtw_sa_query_is_owed\()const (struct rtw_sa_query \*q, int live\)\n\{\n)\treturn live && q->owed && q->sent;/$1$2\tint o = live \&\& q->owed \&\& q->sent;\n\n\t((struct rtw_sa_query *)q)->owed = 0;\n\treturn o;/'
mutant "clock: an awake station waits on its listen interval" $H \
	's/\tif \(!owed\)\n\t\treturn RTW_SA_QUERY_RETRY_MS;\n\ttu = li \* bi;/\ttu = li * bi;/'
mutant "clock: a listen interval of 0 read as 0" $H \
	's/u32 li = listen_interval \? listen_interval : 1;/u32 li = listen_interval;/'
mutant "clock: a beacon interval of 0 read as 0" $H \
	's/u32 bi = beacon_interval \? beacon_interval : 1;/u32 bi = beacon_interval;/'
mutant "clock: no cap" $H \
	's/\tif \(tu > 2000\)\n\t\ttu = 2000;\n//'
mutant "clock: rounded down" $H \
	's/ms = \(tu \* 1024 \+ 4999\) \/ 5000;/ms = tu * 1024 \/ 5000;/'
mutant "clock: a TU taken for a millisecond" $H \
	's/ms = \(tu \* 1024 \+ 4999\) \/ 5000;/ms = (tu * 1000 + 4999) \/ 5000;/'
mutant "clock: shorter than the retry interval" $H \
	's/return ms > RTW_SA_QUERY_RETRY_MS \? ms : RTW_SA_QUERY_RETRY_MS;/return ms;/'
mutant "retry: four tries" $H \
	's/#define RTW_SA_QUERY_TRIES\t5/#define RTW_SA_QUERY_TRIES\t4/'
mutant "retry: a second between tries" $H \
	's/#define RTW_SA_QUERY_RETRY_MS\t201/#define RTW_SA_QUERY_RETRY_MS\t1000/'
mutant "deadline: a millisecond later" $H \
	's/#define RTW_SA_QUERY_DEADLINE_MS\t2500/#define RTW_SA_QUERY_DEADLINE_MS\t2501/'
mutant "deadline: an arm not cut" $H \
	's/\treturn ms < left \? ms : left;/\treturn ms + 0 * left;/'
mutant "deadline: an arm at or past it not ended" $H \
	's/\tif \(\(u32\)elapsed >= RTW_SA_QUERY_DEADLINE_MS\)\n\t\treturn 0;\n//'
mutant "deadline: an elapsed time not read ends the arm" $H \
	's/\tif \(elapsed < 0\)\n\t\treturn ms;/\tif (elapsed < 0)\n\t\treturn 0;/'
mutant "deadline: the earlier start counts" $H \
	's/back_ms < since_ms\)\)/back_ms > since_ms))/'
mutant "deadline: a return not read is taken" $H \
	's/if \(back_ms >= 0 && \(since_ms < 0 \|\| back_ms < since_ms\)\)/if (since_ms < 0 || back_ms < since_ms)/'
mutant "deadline: a first request not read is taken over a return" $H \
	's/if \(back_ms >= 0 && \(since_ms < 0 \|\| back_ms < since_ms\)\)/if (back_ms >= 0 \&\& back_ms < since_ms)/'
mutant "site: every cause sends a request of its own" $M \
	's/\tif \(start\)\n(\t\tissue_action_SA_Query\(padapter, psta->cmn\.mac_addr, 0, 0, IEEE80211W_RIGHT_KEY\);)/$1/'
mutant "site: the station's cause bypasses the procedure" $R \
	's/rtw_sa_query_start\(adapter, psta\);/issue_action_SA_Query(adapter, psta->cmn.mac_addr, 0, 0, IEEE80211W_RIGHT_KEY);/'
mutant "site: the retry timer sends nothing" $M \
	's/\t\tissue_action_SA_Query\(padapter, addr, 0, 0, IEEE80211W_RIGHT_KEY\);\n//'
mutant "site: the retry timer ends the association at its first tick" $M \
	's/\tif \(due == RTW_SA_QUERY_RESEND\) \{/\tif (0) {/'
mutant "site: the retry timer acts with no procedure" $M \
	's/\tif \(due == RTW_SA_QUERY_IDLE\)\n\t\treturn;\n//'
mutant "site: a second between the requests" $M \
	's/(rtw_sta_set_timer\(padapter, psta, pwlanhdr->addr1,\n[^\n]*\n[^\n]*)RTW_SA_QUERY_RETRY_MS\)\);/${1}1000));/'
mutant "site: a request sent at once arms its retry interval past the deadline" $M \
	's/(rtw_sta_set_timer\(padapter, psta, pwlanhdr->addr1,\n[^\n]*\n\t*)rtw_sa_query_arm_ms\(padapter, psta, RTW_SA_QUERY_RETRY_MS\)\);/${1}RTW_SA_QUERY_RETRY_MS);/'
mutant "site: a request that could not be sent ends the procedure without a timeout" $M \
	's/\t\tif \(missed\)\n\t\t\trtw_sta_rearm_timer\(padapter, psta, addr, [^\n]*\n[^\n]*\n//'
mutant "site: the try spent after a resend is written for whoever has the entry now" $M \
	's/missed = rtw_sta_timer_due\(psta, session\) && /missed = /'

mutant "site: the join forgets a pairwise key a fast transition installed" rtw_mlme.c \
	's/#ifdef CONFIG_RTW_80211R\n\t\tif \(!ft_key\)\n#endif\n(\t\t\{\n\t\t\tpsta->bpairwise_key_installed = _FALSE;)/$1/'
mutant "site: every pairwise key counts as a fast transition's" ioctl_cfg80211.c \
	's/psta->ft_pairwise_key_installed = rtw_ft_roam\(padapter\) \? _TRUE : _FALSE;/psta->ft_pairwise_key_installed = _TRUE;/'
mutant "site: the join keeps the fast transition flag for the next join" rtw_mlme.c \
	's/(\t\tft_key = psta->ft_pairwise_key_installed == _TRUE && rtw_ft_roam\(padapter\);\n)\t\tpsta->ft_pairwise_key_installed = _FALSE;\n/$1/'
mutant "site: the flag counts for a join that is no fast transition" rtw_mlme.c \
	's/ft_key = psta->ft_pairwise_key_installed == _TRUE && rtw_ft_roam\(padapter\);/ft_key = psta->ft_pairwise_key_installed == _TRUE;/'
mutant "site: the join's security reset goes by the entry's flag again" rtw_mlme.c \
	's/\t\t\t&& !ft_key\) \{\n/\t\t\t\&\& (psta->ft_pairwise_key_installed == _FALSE)) {\n/'
mutant "site: an association that is over leaves the flag in the entry" rtw_sta_mgt.c \
	's/(\tpsta->cmn\.ra_info\.curr_tx_rate_valid = 0;\n#ifdef CONFIG_RTW_80211R\n[^\n]*\n)\tpsta->ft_pairwise_key_installed = _FALSE;\n/$1/'

mutant "site: an SA Query frame is read without its length" $M \
	's/\tif \(precv_frame->u\.hdr\.len < WLAN_HDR_A3_LEN \+ 4\)\n\t\treturn _SUCCESS;\n//'
mutant "site: an SA Query frame one byte short of its identifier is read" $M \
	's/precv_frame->u\.hdr\.len < WLAN_HDR_A3_LEN \+ 4\)/precv_frame->u.hdr.len < WLAN_HDR_A3_LEN + 3)/'

mutant "ft: the MDID read from an element too short to hold it" $M \
	's/if \(ft_ie_len < 2 \|\| !_rtw_memcmp\(&pft_roam->mdid, pie\+2, 2\)\) \{/if (!_rtw_memcmp(\&pft_roam->mdid, pie+2, 2)) {/'
mutant "ft: the response's full length kept for the bytes that fit" $M \
	's/pft_roam->ft_action_len = rtw_min\(frame_len, RTW_FT_MAX_IE_SZ\);\n\t\t_rtw_memcpy\(pft_roam->ft_action, pframe, pft_roam->ft_action_len\);/pft_roam->ft_action_len = frame_len;\n\t\t_rtw_memcpy(pft_roam->ft_action, pframe, rtw_min(frame_len, RTW_FT_MAX_IE_SZ));/'
mutant "ft: the elements counted from the header, not from behind the fixed bytes" $M \
	's/\(pft_roam->ft_action_len - sizeof\(struct rtw_ieee80211_hdr_3addr\) - 16\);/(pft_roam->ft_action_len - sizeof(struct rtw_ieee80211_hdr_3addr));/'
mutant "ft: the element count taken off a kept length that does not reach the elements" $M \
	's/\t\tpft_roam->ft_event\.ies_len = 0;\n\t\tif \(pft_roam->ft_action_len > sizeof\(struct rtw_ieee80211_hdr_3addr\) \+ 16\)\n\t\t\tpft_roam->ft_event\.ies_len =\n\t\t\t\t/\t\tpft_roam->ft_event.ies_len =\n\t\t\t/'
mutant "ft: the event of an FT response frees a pointer nothing sets" $M \
	's/rtw_mfree\(\(u8 \*\)ft_evt_parms\.target_ap, ETH_ALEN\);/rtw_mfree((u8 *)pft_roam->ft_event.target_ap, ETH_ALEN);/'
mutant "ft: the event of an FT reassociation frees a pointer nothing sets" rtw_mlme.c \
	's/rtw_mfree\(\(u8 \*\)ft_evt_parms\.target_ap, ETH_ALEN\);/rtw_mfree((u8 *)pft_roam->ft_event.target_ap, ETH_ALEN);/'

# the FT rules of rtw_pmf.h (built with CONFIG_RTW_80211R) and their places (ft_sites.awk)
mutant "ft mfp: a station that does not take part protected" $H \
	's/\tif \(!sta_takes_part\)\n\t\treturn RTW_FT_MFP_OFF;\n//'
mutant "ft mfp: a response element that did not parse fails open" $H \
	's/\tif \(!rsne_parsed\)\n\t\treturn RTW_FT_MFP_ON;/\tif (!rsne_parsed)\n\t\treturn RTW_FT_MFP_OFF;/'
mutant "ft mfp: a response element that did not parse refuses" $H \
	's/\tif \(!rsne_parsed\)\n\t\treturn RTW_FT_MFP_ON;/\tif (!rsne_parsed)\n\t\treturn RTW_FT_MFP_REFUSE;/'
mutant "ft mfp: the AP's part not asked" $H \
	's/\tif \(ap_takes_part\)\n\t\treturn RTW_FT_MFP_ON;\n//'
mutant "ft mfp: a station that requires protection joins an AP without it" $H \
	's/\tif \(sta_requires\)\n\t\treturn RTW_FT_MFP_REFUSE;\n//'
mutant "ft mfp: a station that only offers protection refused" $H \
	's/if \(sta_requires\)/if (1)/'
mutant "ft mfp: an AP that does not take part protected" $H \
	's/\t\treturn RTW_FT_MFP_REFUSE;\n\treturn RTW_FT_MFP_OFF;/\t\treturn RTW_FT_MFP_REFUSE;\n\treturn RTW_FT_MFP_ON;/'
mutant "ft rsp: taken with no request out" $H \
	's/\tif \(!requesting\)\n\t\treturn RTW_FT_RSP_NOT_ASKED;\n//'
mutant "ft rsp: taken from a transmitter that is not the AP" $H \
	's/\tif \(!from_ap\)\n\t\treturn RTW_FT_RSP_NOT_AP;\n//'
mutant "ft rsp: taken unprotected on a protected link" $H \
	's/\tif \(ap_mfp && !protected_frame\)\n\t\treturn RTW_FT_RSP_CLEAR;\n//'
mutant "ft rsp: an unprotected one refused on a link without protection" $H \
	's/if \(ap_mfp && !protected_frame\)/if (!protected_frame)/'
mutant "ft rsp: taken for a target the request did not name" $H \
	's/\tif \(!target_asked\)\n\t\treturn RTW_FT_RSP_OTHER_TARGET;\n//'
mutant "ft rsp: a response longer than its copy taken" $H \
	's/\tif \(len > room\)\n\t\treturn RTW_FT_RSP_TOO_LONG;\n//'
mutant "ft rsp: a response that fills its copy refused" $H \
	's/if \(len > room\)/if (len >= room)/'
mutant "ft rsp: the verdict not asked before the response is acted on" $M \
	's/\t\t\tif \(verdict != RTW_FT_RSP_TAKE\) \{\n\t\t\t\tif \(rtw_ft_rx_log_ok\(\)\)\n\t\t\t\t\tRTW_ERR\("FT: FT Action response from "MAC_FMT" not taken \(%d\)\\n",\n\t\t\t\t\t\tMAC_ARG\(get_addr2_ptr\(pframe\)\), verdict\);\n\t\t\t\tgoto exit;\n\t\t\t\}\n//'
mutant "ft rsp: the state of the FT request not handed in" $M \
	's/rtw_ft_rsp_check\(rtw_ft_chk_status\(padapter, RTW_FT_REQUESTING_STA\),/rtw_ft_rsp_check(1,/'
mutant "ft rsp: the BSSID of the response not compared" $M \
	's/\n\t\t\t\t\t&& _rtw_memcmp\(GetAddr3Ptr\(pframe\), cur_bssid, ETH_ALEN\),/,/'
mutant "ft rsp: the link's protection not handed in" $M \
	's/\t\t\t\tap_sta && \(ap_sta->flags & WLAN_STA_MFP\),/\t\t\t\t0,/'
mutant "ft rsp: the target not compared with the one asked" $M \
	's/\t\t\t\ttarget_asked,\n/\t\t\t\t1,\n/'
mutant "ft rsp: the state changed before the verdict" $M \
	's/(\t\t\/\* only the answer to this station.s request)/\t\trtw_ft_set_status(padapter, RTW_FT_REQUESTED_STA);\n$1/'
mutant "ft rsp: the Protected bit alone taken for protection" $M \
	's/\t\t\t\tprecv_frame->u\.hdr\.attrib\.privacy && precv_frame->u\.hdr\.attrib\.bdecrypted\n\t\t\t\t\t&& precv_frame->u\.hdr\.attrib\.encrypt != _NO_PRIVACY_,\n/\t\t\t\tprecv_frame->u.hdr.attrib.privacy,\n/'
mutant "ft rsp: the descriptor's decrypted taken without a cipher" $M \
	's/precv_frame->u\.hdr\.attrib\.bdecrypted\n\t\t\t\t\t&& precv_frame->u\.hdr\.attrib\.encrypt != _NO_PRIVACY_,/precv_frame->u.hdr.attrib.bdecrypted,/'
mutant "ft rsp: a cipher taken for a frame not decrypted" $M \
	's/ && precv_frame->u\.hdr\.attrib\.bdecrypted\n/\n/'
mutant "ft rsp: every response taken as protected" $M \
	's/\t\t\t\tprecv_frame->u\.hdr\.attrib\.privacy && precv_frame->u\.hdr\.attrib\.bdecrypted\n\t\t\t\t\t&& precv_frame->u\.hdr\.attrib\.encrypt != _NO_PRIVACY_,\n/\t\t\t\t1,\n/'
mutant "ft rsp: the response's length not handed in" $M \
	's/\t\t\t\tframe_len, sizeof\(pft_roam->ft_action\)\);/\t\t\t\t0, sizeof(pft_roam->ft_action));/'
mutant "ft rsp: the room of the copy not handed in" $M \
	's/\t\t\t\tframe_len, sizeof\(pft_roam->ft_action\)\);/\t\t\t\tframe_len, RTW_FT_MAX_IE_SZ + frame_len);/'
mutant "ft rsp: the asked target read without its lock" $M \
	's/\t\t\t_enter_critical_bh\(&pmlmepriv->scanned_queue\.lock, &irqL\);\n(\t\t\ttarget_asked = )/$1/'
mutant "ft rsp: the asked target's lock released before the read" $M \
	's/(\t\t\t_enter_critical_bh\(&pmlmepriv->scanned_queue\.lock, &irqL\);\n)(\t\t\ttarget_asked = pmlmepriv->roam_network\n\t\t\t\t&& _rtw_memcmp\(&pframe_body\[8\], pmlmepriv->roam_network->network\.MacAddress, ETH_ALEN\);\n)/$1\t\t\t_exit_critical_bh(&pmlmepriv->scanned_queue.lock, &irqL);\n$2/'
mutant "ft rsp: a refusal printed without the limit" $M \
	's/\t\t\t\tif \(rtw_ft_rx_log_ok\(\)\)\n(\t\t\t\t\tRTW_ERR\("FT: FT Action response from )/$1/'
mutant "ft rsp: a bad status printed without the limit" $M \
	's/\t\t\tif \(rtw_ft_rx_log_ok\(\)\)\n(\t\t\t\tRTW_ERR\("FT: WLAN ACTION FT RESPONSE fail)/$1/'
mutant "ft mfp: a transition's entry left without the station's part" rtw_mlme.c \
	's/\t\tif \(padapter->securitypriv\.mfp_opt >= MFP_OPTIONAL\)\n\t\t\tpsta->flags \|= WLAN_STA_MFP;\n\t\telse\n\t\t\tpsta->flags &= ~WLAN_STA_MFP;\n//'
mutant "ft mfp: a flag an earlier association left kept" rtw_mlme.c \
	's/(\t\tif \(padapter->securitypriv\.mfp_opt >= MFP_OPTIONAL\)\n\t\t\tpsta->flags \|= WLAN_STA_MFP;\n)\t\telse\n\t\t\tpsta->flags &= ~WLAN_STA_MFP;\n/$1/'
mutant "ft mfp: the target's scanned entry read for the AP's part" rtw_mlme.c \
	's/(\t\tif \(padapter->securitypriv\.mfp_opt >= MFP_OPTIONAL\)\n)/\t\tif (!_rtw_find_network(&padapter->mlmepriv.scanned_queue, pnetwork->MacAddress))\n\t\t\tpsta->flags &= ~WLAN_STA_MFP;\n\t\telse $1/'
mutant "ft mfp: the response's RSN element not read" $M \
	's/\t\tcase WLAN_EID_RSN:\n\t\t\t\/\* one element: with a second one the AP.s part is not known \*\/\n\t\t\trsne_parsed = \+\+rsnes == 1\n\t\t\t\t&& rtw_parse_wpa2_ie\(\(u8 \*\)pIE, pIE->Length \+ 2, NULL, NULL, NULL, &rsne_mfp\) == _SUCCESS;\n\t\t\tbreak;\n//'
mutant "ft mfp: a second RSN element in the response not counted" $M \
	's/rsne_parsed = \+\+rsnes == 1\n\t\t\t\t&& rtw_parse/rsne_parsed = 1\n\t\t\t\t&& rtw_parse/'
mutant "ft mfp: the response's element taken without its parse" $M \
	's/rsne_parsed = \+\+rsnes == 1\n\t\t\t\t&& rtw_parse_wpa2_ie\(\(u8 \*\)pIE, pIE->Length \+ 2, NULL, NULL, NULL, &rsne_mfp\) == _SUCCESS;/rsne_parsed = ++rsnes == 1;/'
mutant "ft mfp: the response not asked for a fast transition" $M \
	's/\tif \(rtw_ft_roam\(padapter\)\n\t\t&& padapter->securitypriv\.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X\) \{\n\t\tstruct sta_info \*ap_sta/\tif (0\n\t\t&& padapter->securitypriv.dot11AuthAlgrthm == dot11AuthAlgrthm_8021X) {\n\t\tstruct sta_info *ap_sta/'
mutant "ft mfp: a transition with no entry for its target goes on" $M \
	's/enum rtw_ft_mfp_verdict mfp = RTW_FT_MFP_REFUSE;/enum rtw_ft_mfp_verdict mfp = RTW_FT_MFP_OFF;/'
mutant "ft mfp: the station's requirement not handed in" $M \
	's/\t\t\t\tpadapter->securitypriv\.mfp_opt >= MFP_REQUIRED, rsne_parsed, rsne_mfp >= MFP_OPTIONAL\);/\t\t\t\t0, rsne_parsed, rsne_mfp >= MFP_OPTIONAL);/'
mutant "ft mfp: the response's parse not handed in" $M \
	's/MFP_REQUIRED, rsne_parsed, rsne_mfp >= MFP_OPTIONAL\);/MFP_REQUIRED, 1, rsne_mfp >= MFP_OPTIONAL);/'
mutant "ft mfp: the AP's part not handed in" $M \
	's/MFP_REQUIRED, rsne_parsed, rsne_mfp >= MFP_OPTIONAL\);/MFP_REQUIRED, rsne_parsed, 1);/'
mutant "ft mfp: a refused reassociation goes on with the join" $M \
	's/(\t\t\tpmlmeinfo->state = WIFI_FW_NULL_STATE;\n\t\t\tres = -4;\n)\t\t\tgoto report_assoc_result;\n(\t\t\}\n\t\tif \(mfp == RTW_FT_MFP_ON\))/$1$2/'
mutant "ft mfp: a refused reassociation reported as a link" $M \
	's/(\t\t\tpmlmeinfo->state = WIFI_FW_NULL_STATE;\n)\t\t\tres = -4;\n(\t\t\tgoto report_assoc_result;\n\t\t\}\n\t\tif \(mfp == RTW_FT_MFP_ON\))/$1$2/'
mutant "ft mfp: the flag not set by the response" $M \
	's/\t\tif \(mfp == RTW_FT_MFP_ON\)\n\t\t\tap_sta->flags \|= WLAN_STA_MFP;\n\t\telse\n\t\t\tap_sta->flags &= ~WLAN_STA_MFP;\n//'
mutant "ft mfp: the flag not cleared by the response" $M \
	's/(\t\t\tap_sta->flags \|= WLAN_STA_MFP;\n)\t\telse\n\t\t\tap_sta->flags &= ~WLAN_STA_MFP;\n/$1/'
mutant "ft mfp: settled after the association is marked done" $M \
	's/(\n#ifdef CONFIG_RTW_80211R\n\t\/\*\n\t \* A fast transition.s link: the response settles.*?\n#endif\n)(.*?\tpmlmeinfo->state \|= WIFI_FW_ASSOC_SUCCESS;\n)/\n$2$1/s'

mutant "sta mark: an association keeps the mark of the one before" $H \
	's/\tif \(event == RTW_PMF_STA_ASSOC\)\n\t\treturn 0;\n//'
mutant "sta mark: an association begins marked" $H \
	's/(\tif \(event == RTW_PMF_STA_ASSOC\)\n\t\treturn) 0;/$1 1;/'
mutant "sta mark: a station that does not take part marks its AP" $H \
	's/if \(event == RTW_PMF_STA_IGTK && own_mfp && peer_keyed\)/if (event == RTW_PMF_STA_IGTK \&\& peer_keyed)/'
mutant "sta mark: a management group key ahead of the pairwise key marks" $H \
	's/if \(event == RTW_PMF_STA_IGTK && own_mfp && peer_keyed\)/if (event == RTW_PMF_STA_IGTK \&\& own_mfp)/'
mutant "sta mark: the management group key never marks" $H \
	's/(own_mfp && peer_keyed\)\n\t\treturn) 1;/$1 mark != 0;/'
mutant "sta mark: a management group key that does not mark clears" $H \
	's/\treturn mark != 0;\n\}/\treturn event == RTW_PMF_STA_IGTK ? 0 : mark != 0;\n}/'
mutant "sta mark: the mark answered as the bit it was given as" $H \
	's/\treturn mark != 0;\n\}/\treturn mark;\n}/'
mutant "sta mark: the pairwise key marks whatever the request said" $H \
	's/if \(event == RTW_PMF_STA_PTK && own_mfp && peer_keyed && required && negotiated\)/if (event == RTW_PMF_STA_PTK \&\& own_mfp \&\& peer_keyed \&\& negotiated)/'
mutant "sta mark: the pairwise key marks for a station that does not take part" $H \
	's/if \(event == RTW_PMF_STA_PTK && own_mfp && peer_keyed && required && negotiated\)/if (event == RTW_PMF_STA_PTK \&\& peer_keyed \&\& required \&\& negotiated)/'
mutant "sta mark: the pairwise key event marks with no pairwise key in" $H \
	's/if \(event == RTW_PMF_STA_PTK && own_mfp && peer_keyed && required && negotiated\)/if (event == RTW_PMF_STA_PTK \&\& own_mfp \&\& required \&\& negotiated)/'
mutant "sta mark: the pairwise key of a required association never marks" $H \
	's/(own_mfp && peer_keyed && required && negotiated\)\n\t\treturn) 1;/$1 mark != 0;/'
mutant "sta mark: the word of a request marks at the pairwise key by itself" $H \
	's/if \(event == RTW_PMF_STA_PTK && own_mfp && peer_keyed && required && negotiated\)/if (event == RTW_PMF_STA_PTK \&\& own_mfp \&\& peer_keyed \&\& required)/'
mutant "sta mark: what the element of a request named marks by itself" $H \
	's/\treturn mark != 0;\n\}/\treturn event == RTW_PMF_STA_CIPHER ? 1 : mark != 0;\n}/'
mutant "sta mark: what the request said marks by itself" $H \
	's/\treturn mark != 0;\n\}/\treturn event == RTW_PMF_STA_REQUIRED ? 1 : mark != 0;\n}/'
mutant "sta required: a join keeps what was said of the association before" $H \
	's/(\tcase RTW_PMF_STA_ASSOC:\n\t\treturn) 0;/$1 kept != 0;/'
mutant "sta required: the request is never taken at its word" $H \
	's/(\tcase RTW_PMF_STA_REQUIRED:\n\t\treturn) 1;/$1 kept != 0;/'
mutant "sta required: a key forgets what the request said" $H \
	's/(\tdefault:\n\t\treturn) kept != 0;/$1 0;/'
mutant "sta required: what the request said answered as the bit it was kept as" $H \
	's/(\tdefault:\n\t\treturn) kept != 0;/$1 kept;/'
mutant "sta negotiated: a join keeps what the association before showed" $H \
	's/\tcase RTW_PMF_STA_ASSOC:\n\t\treturn 0;\n(\tcase RTW_PMF_STA_CIPHER:\n)/$1/'
mutant "sta negotiated: the cipher of the request's element is not taken" $H \
	's/\tcase RTW_PMF_STA_CIPHER:\n(\tcase RTW_PMF_STA_IGTK:\n)/$1/'
mutant "sta negotiated: a management group key that was handed over is not taken" $H \
	's/(\tcase RTW_PMF_STA_CIPHER:\n)\tcase RTW_PMF_STA_IGTK:\n/$1/'
mutant "sta negotiated: the pairwise key shows it by itself" $H \
	's/(\tcase RTW_PMF_STA_CIPHER:\n)/$1\tcase RTW_PMF_STA_PTK:\n/'
mutant "sta negotiated: the word of a request shows it by itself" $H \
	's/(\tcase RTW_PMF_STA_CIPHER:\n)/$1\tcase RTW_PMF_STA_REQUIRED:\n/'
mutant "connect: the word of a request that does not wait" $H \
	's/return req_waits && req_required && bssid_same && !roaming;/return req_required \&\& bssid_same \&\& !roaming;/'
mutant "connect: every request that waits is one that required protection" $H \
	's/return req_waits && req_required && bssid_same && !roaming;/return req_waits \&\& bssid_same \&\& !roaming;/'
mutant "connect: the word taken for another BSS than the request names" $H \
	's/return req_waits && req_required && bssid_same && !roaming;/return req_waits \&\& req_required \&\& !roaming;/'
mutant "connect: the word taken on a roam of the driver" $H \
	's/return req_waits && req_required && bssid_same && !roaming;/return req_waits \&\& req_required \&\& bssid_same;/'

mutant "join: the mark of the association before kept" rtw_mlme.c \
	's/#ifdef CONFIG_RTW_80211R\n\t\tif \(!rtw_ft_roam\(padapter\)\)\n#endif\n\t\t\trtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_ASSOC, false\);\n//'
mutant "join: a fast transition's verdict cleared" rtw_mlme.c \
	's/#ifdef CONFIG_RTW_80211R\n\t\tif \(!rtw_ft_roam\(padapter\)\)\n#endif\n\t\t\t(rtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_ASSOC)/\t\t$1/'
mutant "join: the mark settled ahead of the line that marks the last pairwise key gone" rtw_mlme.c \
	's/(\t\t\tpsta->bpairwise_key_installed = _FALSE;\n)(.*?)(#ifdef CONFIG_RTW_80211R\n\t\tif \(!rtw_ft_roam\(padapter\)\)\n#endif\n\t\t\trtw_sta_mfp_event\([^\n]*\n)/$3$1$2/s'
mutant "join: the management group keys of the association before kept" rtw_mlme.c \
	's/\t\t\t\trtw_bip_keys_forget\(&padapter->securitypriv\);\n//'
mutant "join: the management group keys forgotten behind the start of the mark" rtw_mlme.c \
	's/(\t\t\t\trtw_bip_keys_forget\(&padapter->securitypriv\);\n)(.*?RTW_PMF_STA_ASSOC, false\);\n)/$2$1/s'
mutant "join: the AP's element read for the mark" rtw_mlme.c \
	's/(RTW_PMF_STA_ASSOC, false\);\n)/$1\t\tif (rtw_parse_wpa2_ie(NULL, 0, NULL, NULL, NULL, NULL) == _SUCCESS)\n\t\t\tpsta->flags |= WLAN_STA_MFP;\n/'
mutant "join: the mark set by the station's own part" rtw_mlme.c \
	's/(RTW_PMF_STA_ASSOC, false\);\n)/$1\t\tif (padapter->securitypriv.mfp_opt >= MFP_OPTIONAL)\n\t\t\tpsta->flags |= WLAN_STA_MFP;\n/'
mutant "join: the mark cleared for another session than the entry's" rtw_mlme.c \
	's/psta->session, RTW_PMF_STA_ASSOC/0, RTW_PMF_STA_ASSOC/'
mutant "join: the request's word taken by every join" rtw_mlme.c \
	's/\t\tif \(rtw_joinbss_mfp_by_connect\(padapter, pnetwork->network\.MacAddress\)\)\n\t(\t\trtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_REQUIRED)/$1/'
mutant "join: the request's word never taken" rtw_mlme.c \
	's/\t\tif \(rtw_joinbss_mfp_by_connect\(padapter, pnetwork->network\.MacAddress\)\)\n\t\t\trtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_REQUIRED, false\);\n//'
mutant "join: the request's word taken ahead of the start of the mark" rtw_mlme.c \
	's/(#ifdef CONFIG_RTW_80211R\n\t\tif \(!rtw_ft_roam\(padapter\)\)\n#endif\n\t\t\trtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_ASSOC, false\);\n)(.*?)(\t\tif \(rtw_joinbss_mfp_by_connect\([^\n]*\n[^\n]*RTW_PMF_STA_REQUIRED, false\);\n)/$3$1$2/s'
mutant "join: the request's word taken for another session than the entry's" rtw_mlme.c \
	's/psta->session, RTW_PMF_STA_REQUIRED/0, RTW_PMF_STA_REQUIRED/'
mutant "join: the request asked about another BSS than the one joined" rtw_mlme.c \
	's/rtw_joinbss_mfp_by_connect\(padapter, pnetwork->network\.MacAddress\)\)/rtw_joinbss_mfp_by_connect(padapter, padapter->mlmepriv.assoc_bssid))/'
mutant "join: the cipher of the request's element taken by every join" rtw_mlme.c \
	's/\t\tif \(rtw_joinbss_mfp_cipher_by_connect\(padapter, pnetwork->network\.MacAddress\)\)\n\t(\t\trtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_CIPHER)/$1/'
mutant "join: the cipher of the request's element never taken" rtw_mlme.c \
	's/\t\tif \(rtw_joinbss_mfp_cipher_by_connect\(padapter, pnetwork->network\.MacAddress\)\)\n\t\t\trtw_sta_mfp_event\(pstapriv, psta, psta->session, RTW_PMF_STA_CIPHER, false\);\n//'
mutant "join: the element the scan holds for the AP read for the cipher" rtw_mlme.c \
	's/if \(rtw_joinbss_mfp_cipher_by_connect\(padapter, pnetwork->network\.MacAddress\)\)/if (rtw_rsn_names_mgmt_group_cipher(pnetwork->network.IEs + _FIXED_IE_LENGTH_, pnetwork->network.IELength - _FIXED_IE_LENGTH_))/'
mutant "join: the cipher of the request's element taken for another session than the entry's" rtw_mlme.c \
	's/psta->session, RTW_PMF_STA_CIPHER/0, RTW_PMF_STA_CIPHER/'

mutant "mark: written without the lock a session ends under" rtw_sta_mgt.c \
	's/\t_enter_critical_bh\(&pstapriv->sta_hash_lock, &irqL\);\n(\tthere = rtw_get_stainfo_locked\(pstapriv, addr\) == psta\n\t\t&& rtw_sta_session_same\(psta->session, session\);\n\tif \(there\) \{\n\t\tif \(rtw_pmf_sta_mark)/$1/'
mutant "mark: written for an association that is over" rtw_sta_mgt.c \
	's/(\tthere = rtw_get_stainfo_locked\(pstapriv, addr\) == psta)\n\t\t&& rtw_sta_session_same\(psta->session, session\);(\n\tif \(there\) \{\n\t\tif \(rtw_pmf_sta_mark)/$1;$2/'
mutant "mark: written whatever entry the address has now" rtw_sta_mgt.c \
	's/\tthere = rtw_get_stainfo_locked\(pstapriv, addr\) == psta\n(\t\t&& rtw_sta_session_same\(psta->session, session\);\n\tif \(there\) \{\n\t\tif \(rtw_pmf_sta_mark)/\tthere = 1\n$1/'
mutant "mark: set without the pairwise key asked" rtw_sta_mgt.c \
	's/(rtw_pmf_sta_mark\(psta->flags & WLAN_STA_MFP, event, own_mfp,\n\t\t\t\t     )psta->bpairwise_key_installed == _TRUE, /${1}1, /'
mutant "mark: every association taken as one that was required to protect" rtw_sta_mgt.c \
	's/(psta->bpairwise_key_installed == _TRUE, )psta->mfp_by_connect,/${1}1,/'
mutant "mark: what the request said is never kept" rtw_sta_mgt.c \
	's/\t\tpsta->mfp_by_connect = rtw_pmf_sta_required\(psta->mfp_by_connect, event\);\n//'
mutant "mark: what the request said is kept ahead of the mark it decides" rtw_sta_mgt.c \
	's/(\t\tif \(rtw_pmf_sta_mark\(.*?\n\t\t\tpsta->flags &= ~WLAN_STA_MFP;\n)(\t\tpsta->mfp_by_connect = rtw_pmf_sta_required\([^\n]*\n)/$2$1/s'
mutant "mark: never cleared" rtw_sta_mgt.c \
	's/(\t\t\tpsta->flags \|= WLAN_STA_MFP;\n)\t\telse\n\t\t\tpsta->flags &= ~WLAN_STA_MFP;\n(\t\tpsta->mfp_by_connect = [^\n]*\n\t\tpsta->mfp_negotiated = [^\n]*\n\t\}\n\t_exit_critical_bh\(&pstapriv->sta_hash_lock)/$1$2/'
mutant "mark: not decided by the rule" rtw_sta_mgt.c \
	's/if \(rtw_pmf_sta_mark\(psta->flags & WLAN_STA_MFP, event, own_mfp,\n\t\t\t\t     psta->bpairwise_key_installed == _TRUE, psta->mfp_by_connect,\n\t\t\t\t     psta->mfp_negotiated\)\)/if (event == RTW_PMF_STA_IGTK)/'
mutant "mark: the lock let go ahead of the write" rtw_sta_mgt.c \
	's/(\tif \(there\) \{\n\t\tif \(rtw_pmf_sta_mark)/\t_exit_critical_bh(\&pstapriv->sta_hash_lock, \&irqL);\n$1/'
mutant "mark: the word of a request marks at the pairwise key by itself" rtw_sta_mgt.c \
	's/(psta->mfp_by_connect,\n\t\t\t\t     )psta->mfp_negotiated\)\)/${1}1))/'
mutant "mark: what user space showed of the association is never kept" rtw_sta_mgt.c \
	's/\t\tpsta->mfp_negotiated = rtw_pmf_sta_negotiated\(psta->mfp_negotiated, event\);\n//'

for F in ioctl_cfg80211.c ioctl_linux.c; do
	mutant "set-key ($F): a management group key does not mark the AP" $F \
		's/\t{6}rtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_IGTK[^\n]*\n//'
	mutant "set-key ($F): the AP marked inside the key lock" $F \
		's/(\t{6}_exit_critical_bh\(&padapter->security_key_mutex, &bip_irql\);\n)((?:(?!_exit_critical_bh).)*?)(\t{6}rtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_IGTK[^\n]*\n)/$3$1$2/s'
	mutant "set-key ($F): the AP marked only by a key that was stored" $F \
		's/(\t{6})(rtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_IGTK[^\n]*\n)/$1if (psecuritypriv->binstallBIPkey == _TRUE)\n$1\t$2/'
	mutant "set-key ($F): the station's own part not asked" $F \
		's/RTW_PMF_STA_IGTK, psecuritypriv->mfp_opt >= MFP_OPTIONAL\);/RTW_PMF_STA_IGTK, true);/'
	mutant "set-key ($F): the AP marked for whatever association its entry has now" $F \
		's/rtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_IGTK/rtw_sta_mfp_event(pstapriv, psta, psta->session, RTW_PMF_STA_IGTK/'
	mutant "set-key ($F): any group key marks the AP" $F \
		's/(\t{6}rtw_set_key\(padapter, &padapter->securitypriv, param->u\.crypt\.idx, 1, _TRUE\);\n)/$1\t\t\t\t\t\trtw_sta_mfp_event(pstapriv, psta, sta_session, RTW_PMF_STA_IGTK, true);\n/'
done

mutant "set-key: the pairwise key of a required association does not mark the AP" ioctl_cfg80211.c \
	's/\t{5}if \(sta_open\)\n\t{6}rtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_PTK[^\n]*\n//'
mutant "set-key: a pairwise key that is taken away marks the AP" ioctl_cfg80211.c \
	's/\t{5}if \(sta_open\)\n\t(\t{5}rtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_PTK)/$1/'
mutant "set-key: the AP marked by the pairwise key ahead of its hand-over" ioctl_cfg80211.c \
	's/(\t{5}rtw_tx_key_handover_end\(padapter, psta\);\n)(.*?)(\t{5}if \(sta_open\)\n\t{6}rtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_PTK[^\n]*\n)/$3$1$2/s'
mutant "set-key: the pairwise key marks for a station that does not take part" ioctl_cfg80211.c \
	's/RTW_PMF_STA_PTK, psecuritypriv->mfp_opt >= MFP_OPTIONAL\);/RTW_PMF_STA_PTK, true);/'
mutant "set-key: the AP marked by the pairwise key for whatever association its entry has now" ioctl_cfg80211.c \
	's/rtw_sta_mfp_event\(pstapriv, psta, sta_session, RTW_PMF_STA_PTK/rtw_sta_mfp_event(pstapriv, psta, psta->session, RTW_PMF_STA_PTK/'

mutant "tx: management frames protected only with the BIP key in" hal_intf.c \
	's/\t    \(!MLME_IS_MESH\(padapter\)\n/\t    ((!MLME_IS_MESH(padapter) && SEC_IS_BIP_KEY_INSTALLED(&padapter->securitypriv) == _TRUE)\n/'
mutant "tx: a unicast robust frame protected for a peer that does not protect" rtw_xmit.c \
	's/\t\tif \(!\(psta->flags & WLAN_STA_MFP\)\) \{\n\t\t\t\/\* peer is not MFP capable, no need to encrypt \*\/\n\t\t\treturn RTW_MGMT_UNPROTECTED;\n\t\t\}\n//'
mutant "tx: a group-addressed robust frame refused without the BIP key" rtw_xmit.c \
	's/(\t+)if \(SEC_IS_BIP_KEY_INSTALLED\(&padapter->securitypriv\) != _TRUE\) \{\n\t+res = RTW_MGMT_UNPROTECTED;\n\t+goto xmitframe_coalesce_exit;\n\t+\}\n//'
mutant "tx group: a robust frame protected without the BIP key" $H \
	's/return \(group_privacy && mesh\) \|\| bip_key;/return 1;/'
mutant "tx group: a group privacy frame goes by the BIP key on a mesh too" $H \
	's/return \(group_privacy && mesh\) \|\| bip_key;/return bip_key;/'
mutant "tx group: the group privacy frames of any vif protected without the BIP key" $H \
	's/return \(group_privacy && mesh\) \|\| bip_key;/return group_privacy || bip_key;/'
mutant "tx group: every frame of a mesh protected" $H \
	's/return \(group_privacy && mesh\) \|\| bip_key;/return mesh || bip_key;/'
mutant "tx group: the BIP key protects nothing" $H \
	's/return \(group_privacy && mesh\) \|\| bip_key;/return group_privacy \&\& mesh;/'
mutant "tx: a group-addressed frame without protection allocates and locks first" rtw_xmit.c \
	's/\tif \(bmcst && !rtw_pmf_tx_group_protected\(\n[^\n]*\n[^\n]*\n[^\n]*\n\t\treturn RTW_MGMT_UNPROTECTED;\n//'
mutant "tx: a group privacy frame taken for a BIP one before the allocation" rtw_xmit.c \
	's/\t\t\tsubtype == WIFI_ACTION && CATEGORY_IS_GROUP_PRIVACY\(category\),\n/\t\t\t0,\n/'
mutant "tx: every vif taken for a mesh" rtw_xmit.c \
	's/\t\t\tMLME_IS_MESH\(padapter\),\n/\t\t\t1,\n/'
mutant "tx: the group-addressed verdict asked after the allocation" rtw_xmit.c \
	's/(\tif \(bmcst && !rtw_pmf_tx_group_protected\(\n[^\n]*\n[^\n]*\n[^\n]*\n\t\treturn RTW_MGMT_UNPROTECTED;\n)(\n\tori_len = [^\n]*\n\ttmp_buf = BIP_AAD = rtw_zmalloc\(ori_len\);\n)/$2$1/'
mutant "categories: Robust AV Streaming taken for a group privacy one" ieee80211.h \
	's/\t\(cat == RTW_WLAN_CATEGORY_MESH \|\| cat == RTW_WLAN_CATEGORY_MULTIHOP\)\n/\t(cat == RTW_WLAN_CATEGORY_MESH || cat == RTW_WLAN_CATEGORY_MULTIHOP || cat == 19)\n/'
mutant "categories: Multihop not a group privacy one" ieee80211.h \
	's/\t\(cat == RTW_WLAN_CATEGORY_MESH \|\| cat == RTW_WLAN_CATEGORY_MULTIHOP\)\n/\t(cat == RTW_WLAN_CATEGORY_MESH)\n/'
mutant "categories: Mesh renumbered" ieee80211.h \
	's/\tRTW_WLAN_CATEGORY_MESH = 13,/\tRTW_WLAN_CATEGORY_MESH = 12,/'

rm -rf "$tmp"
mv_summary
