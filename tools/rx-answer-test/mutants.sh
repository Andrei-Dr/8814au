#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Each mutant takes one test out of a scratch copy of the three source files
# (or moves it, or turns it around). The copy must still compile, and the
# tests must fail on it: a mutant that only breaks the build proves nothing.
# MUTANT_ONLY=<text> runs the mutants whose description contains the text.
set -u
cd "$(dirname "$0")" || exit 1
# The scratch directory holds the copied sources, the generated extract.h and
# the test binary, so two runs in one tree never judge each other's build.
# the headers, by a path that holds from the scratch directory the build runs in
inc=$(cd ../../include && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps it for a look after the run.
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
RECV=rtw_recv.c
XMIT=rtw_xmit.c
MLME=rtw_mlme_ext.c
# a kill counts only with the test's failure line (main.c:46 prints
# "FAIL <function>:<line> <what>: <check>", no colon after the line)
MV_FAIL='^FAIL [^ :]+:[0-9]+ '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	desc="$1"; file="$2"; expr="$3"
	case "$desc" in *"${MUTANT_ONLY:-}"*) ;; *) return ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/core" || exit 2
	cp Makefile main.c shim.h "$tmp/" || exit 2
	cp ../../core/$RECV ../../core/$XMIT ../../core/$MLME "$tmp/core/" || exit 2
	perl -0pi -e "$expr" "$tmp/core/$file"
	if cmp -s "$tmp/core/$file" "../../core/$file"; then
		mv_abort "$desc" "STALE: the pattern does not match $file"
		return
	fi
	if ! make -s -C "$tmp" CORE=core INC="$inc" rx_answer_test > "$tmp/build.log" 2>&1; then
		mv_abort "$desc" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/rx_answer_test" > "$tmp/run.log" 2>&1
	mv_judge "$desc" "$?" "$tmp/run.log"
}

MAY='\tif \(rtw_rx_may_answer\(adapter\) != _TRUE\)\n\t\treturn;\n'
mutant "the answer is sent without the test of where the radio is" $RECV "s/$MAY\n//"
mutant "the test of where the radio is, turned around" $RECV 's/rtw_rx_may_answer\(adapter\) != _TRUE/rtw_rx_may_answer(adapter) == _TRUE/'
mutant "the test of where the radio is, behind the send" $RECV "s/($MAY)\n(.*?)(\tissue_deauth\(adapter, da, [A-Za-z0-9_]+\);\n)/\$2\$3\$1/s"
mutant "a frame refused for where the radio is takes the interval" $RECV "s/($MAY)\n(.*?\t\treturn;\n)(\n\tRTW_INFO)/\$2\$1\$3/s"
mutant "the stamp of the last answer is never written" $RECV 's/cmpxchg\(&precvpriv->class3_answer_time, last, now\) != last/READ_ONCE(precvpriv->class3_answer_time) != last/'
mutant "the limited answer sends the class 3 reason whatever it is given" $RECV 's/issue_deauth\(adapter, da, reason\);/issue_deauth(adapter, da, WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA);/'
mutant "the limited answer takes a stamp of its own for the class 2 answer" $RECV 's/(\tlast = READ_ONCE\(precvpriv->class3_answer_time\);\n)/\tif (reason != WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA) { issue_deauth(adapter, da, reason); return; }\n$1/'
mutant "the stamp of the last answer is shared by every interface" $RECV 's/struct recv_priv \*precvpriv = &adapter->recvpriv;\n(\tu32 interval_ms)/static struct recv_priv shared;\n\tstruct recv_priv *precvpriv = &shared;\n$1/'
mutant "no interval between two answers" $RECV 's/if \(last != 0 && rtw_get_passing_time_ms\(last\) <= interval_ms\)/if (last != 0 \&\& rtw_get_passing_time_ms(last) > interval_ms)/'
mutant "an AP keeps the interval of a station" $RECV 's/MLME_IS_AP\(adapter\) \? 100 : 10000/MLME_IS_AP(adapter) ? 10000 : 10000/'
mutant "a station keeps the interval of an AP" $RECV 's/MLME_IS_AP\(adapter\) \? 100 : 10000/MLME_IS_AP(adapter) ? 100 : 100/'
for k in 1 2 3 4; do
	mutant "place $k of the four sends its answer directly again" $RECV "my \$n = 0; s/recv_answer_class3\(adapter, pattrib->(bssid|src)\);/++\$n == $k ? \"issue_deauth(adapter, pattrib->\$1, WLAN_REASON_CLASS3_FRAME_FROM_NONASSOC_STA);\" : \$&/ge"
done
mutant "an interface without a link may answer" $XMIT 's/\tif \(!MLME_IS_ASOC\(adapter\)\)\n\t\treturn _FALSE;\n\n//'
mutant "an answer does not ask whether the radio is held" $XMIT 's/return rtw_xmit_radio_held\(adapter\) == _TRUE \? _FALSE : _TRUE;/return _TRUE;/'
mutant "the off-channel state is not read" $XMIT 's/rfctl->offch_state != OFFCHS_NONE\n/0\n/'
mutant "a detected radar is not read" $XMIT 's/\|\| IS_RADAR_DETECTED\(rfctl\) \|\| rfctl->csa_ch\n\t\t#endif\n\t\)\n\t\treturn _TRUE;/|| rfctl->csa_ch\n\t\t#endif\n\t)\n\t\treturn _TRUE;/'
mutant "a pending channel switch is not read" $XMIT 's/\|\| IS_RADAR_DETECTED\(rfctl\) \|\| rfctl->csa_ch\n\t\t#endif\n\t\)\n\t\treturn _TRUE;/|| IS_RADAR_DETECTED(rfctl)\n\t\t#endif\n\t)\n\t\treturn _TRUE;/'
mutant "a scan away from the channel is not read" $XMIT 's/\t\tif \(mlmeext_scan_state\(mlmeext\) != SCAN_DISABLE\n\t\t\t&& mlmeext_scan_state\(mlmeext\) != SCAN_BACK_OP\n\t\t\)\n\t\t\treturn _TRUE;\n\n//'
mutant "a scan back on the channel with transmission not handed back is not read" $XMIT 's/\t\tif \(mlmeext_scan_state\(mlmeext\) == SCAN_BACK_OP\n\t\t\t&& !mlmeext_chk_scan_backop_flags\(mlmeext, SS_BACKOP_TX_RESUME\)\n\t\t\)\n\t\t\treturn _TRUE;\n//'
mutant "only the first interface's scan is read" $XMIT 's/(static bool rtw_xmit_radio_held.*?)i < dvobj->iface_nums/$1i < 1/s'
mutant "the data hold does not ask whether the radio is held" $XMIT 's/atomic_read\(&rfctl->tx_key_drain\) \|\| rtw_xmit_radio_held\(adapter\) == _TRUE/atomic_read(&rfctl->tx_key_drain)/'
mutant "the data hold does not wait for a key change" $XMIT 's/if \(atomic_read\(&rfctl->tx_key_drain\) \|\| rtw_xmit_radio_held/if ((atomic_read(\&rfctl->tx_key_drain) \& 0) || rtw_xmit_radio_held/'

HELD='\tif \(rtw_xmit_radio_held\(adapter\) != _TRUE\)\n\t\treturn _TRUE;\n\n'
mutant "a frame of the link's own goes out wherever the radio is" $XMIT "s/$HELD\treturn MLME_IS_ASOC\(adapter\) && rtw_get_oper_ch\(adapter\) == adapter->mlmeextpriv.cur_channel;/\treturn _TRUE;/"
mutant "a frame of the link's own does not ask whether the radio is held" $XMIT "s/$HELD(\treturn MLME_IS_ASOC)/\$1/"
mutant "a frame of the link's own does not compare the radio's channel" $XMIT 's/return MLME_IS_ASOC\(adapter\) && rtw_get_oper_ch\(adapter\) == adapter->mlmeextpriv.cur_channel;/return MLME_IS_ASOC(adapter);/'
mutant "an interface without a link sends a link's frame on the radio's channel" $XMIT 's/return MLME_IS_ASOC\(adapter\) && (rtw_get_oper_ch)/return $1/'
HANDED='\tif \(rtw_rx_may_answer\(padapter\) == _TRUE\) \{'
mutant "the SA Query never waits" $MLME 's/(\tif \(!open\)\n\t\treturn _FALSE;\n)/$1\treturn _FALSE;\n/'
mutant "the SA Query waits without asking whether transmission is handed back" $MLME "s/$HANDED/\tif (_TRUE) {/"
mutant "the SA Query timer goes on in the operating channel's own turn in a scan" $MLME "s/$HANDED/\tif (rtw_radio_on_oper_ch(padapter) == _TRUE) {/"
mutant "the SA Query waits away without a bound" $MLME 's/\t\tif \(ms < 0 \|\| ms >= RTW_SA_QUERY_DEFER_MAX_MS\) \{/\t\tif (0) {/'
mutant "the SA Query held past its bound goes on as on the channel" $MLME 's/\t\t\t\trtw_sa_query_settled\(&psta->sa_query\);\n\t\t\t_exit_critical_bh\(&psta->lock, &irqL\);\n\t\t\treturn _TRUE;/\t\t\t\t;\n\t\t\t_exit_critical_bh(\&psta->lock, \&irqL);\n\t\t\treturn _FALSE;/'
mutant "the SA Query abandoned away stays open" $MLME 's/\t\t\tif \(psta->sa_query_since == since && rtw_sta_timer_due\(psta, session\)\)\n\t\t\t\trtw_sa_query_settled\(&psta->sa_query\);\n//'
mutant "the SA Query waits with no procedure open" $MLME 's/open = psta->sa_query.sent != 0 && rtw_sta_timer_due\(psta, session\);/open = 1;/'
mutant "the wait spends a try" $MLME 's/(\t\tms = wait;\n)/\t\trtw_sa_query_missed(\&psta->sa_query);\n$1/'
mutant "the wait does not ask again" $MLME 's/\trtw_sta_rearm_timer\(padapter, psta, addr, &psta->dot11w_expire_timer, session, ms\);\n//'
mutant "the try spent after a resend is written for whoever has the entry now" $MLME 's/missed = rtw_sta_timer_due\(psta, session\) && /missed = /'
mutant "the timer does not ask whether the procedure waits" $MLME 's/\tif \(rtw_sa_query_waits\(padapter, psta, addr\)\)\n/\tif (0 \&\& rtw_sa_query_waits(padapter, psta, addr))\n/'
mutant "the time away is charged to the request out" $MLME 's/\t\tif \(ms < 0 \|\| ms >= wait\)\n/\t\tif (1)\n/'
mutant "back on the channel, a whole interval more instead of the rest of one" $MLME 's/ms = wait - ms;/ms = wait;/'
mutant "the timer waits the retry interval for a request owed to a dozing station" $MLME 's/(\tsince = psta->sa_query_since;\n)\twait = rtw_sa_query_wait_ms\(padapter, psta\);\n/$1\twait = RTW_SA_QUERY_RETRY_MS + 0 * rtw_sa_query_wait_ms(padapter, psta);\n/'
mutant "the entry's wait read for an awake station as owed" $MLME 's/return rtw_sa_query_wait\(psta->sa_query\.owed, /return rtw_sa_query_wait(1, /'
mutant "the entry's wait read without its listen interval" $MLME 's/rtw_sa_query_wait\(psta->sa_query\.owed, psta->listen_interval,/rtw_sa_query_wait(psta->sa_query.owed, 1,/'
mutant "an awake station's request is owed" $MLME 's/\tdozing = \(psta->state & WIFI_SLEEP_STATE\) != 0;/\tdozing = 1;/'
mutant "a dozing station's request goes out at once" $MLME 's/\tdozing = \(psta->state & WIFI_SLEEP_STATE\) != 0;/\tdozing = 0;/'
mutant "the dozing station is not told in the TIM" $MLME 's/(\ttold = [^\n]*\n)\trtw_tim_map_set\(padapter, pstapriv->tim_bitmap, psta->cmn\.aid\);\n/$1/'
mutant "the beacon is not updated for the TIM bit" $MLME 's/\tif \(!told\)\n(\t\tupdate_beacon\(padapter, _TIM_IE_, NULL, _TRUE, 0\);\n)/\tif (!told && 0)\n$1/'
mutant "an owed request arms the retry interval" $MLME 's/(rtw_sa_query_arm_ms\(padapter, psta, )wait\)\);\n\treturn 1;/$1RTW_SA_QUERY_RETRY_MS + 0 * wait));\n\treturn 1;/'
mutant "the release goes out away from the channel" $MLME 's/\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\)\n\t\treturn 0;\n\n(\t_enter_critical_bh\(&psta->lock, &irqL\);\n\tsession = )/$1/'
mutant "a release with no frame drops the request" $MLME 's/\t\t\trtw_sa_query_owe_again\(&psta->sa_query\);\n/\t\t\t;\n/'
mutant "the release arms the station's wait again" $MLME 's/(rtw_sa_query_arm_ms\(padapter, psta, )RTW_SA_QUERY_RETRY_MS\)\);\n\treturn 1;/${1}1000));\n\treturn 1;/'
mutant "the wake does not fire the timer at once" $MLME 's/_set_timer\(&psta->dot11w_expire_timer, 0\);/_set_timer(\&psta->dot11w_expire_timer, RTW_SA_QUERY_RETRY_MS);/'
mutant "the wake fires a timer armed for an earlier association" $MLME 's/if \(rtw_sta_timer_due\(psta, psta->sa_query_session\)\)\n(\t+_set_timer)/if (1)\n$1/'
mutant "the wake skips the first interface" $MLME 's/for \(i = 0; (i < dvobj->iface_nums; i\+\+\) \{\n\t\tpstapriv = &dvobj->padapters\[i\]->stapriv;)/for (i = 1; $1/'
mutant "a procedure starts wherever the radio is" $MLME 's/\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\)\n\t\treturn;\n\n//'
mutant "a procedure starts only away from the channel" $MLME 's/\tif \(rtw_radio_on_oper_ch\(padapter\) != _TRUE\)\n\t\treturn;\n/\tif (rtw_radio_on_oper_ch(padapter) == _TRUE)\n\t\treturn;\n/'
mutant "an owed request's wait is not cut to the deadline" $MLME 's/rtw_sa_query_arm_ms\(padapter, psta, wait\)\);/rtw_sa_query_arm_ms(padapter, psta, wait) * 0 + wait);/'
mutant "the release's retry interval is not cut to the deadline" $MLME 's/rtw_sa_query_arm_ms\(padapter, psta, RTW_SA_QUERY_RETRY_MS\)\);\n\treturn 1;/rtw_sa_query_arm_ms(padapter, psta, RTW_SA_QUERY_RETRY_MS) * 0 + RTW_SA_QUERY_RETRY_MS);\n\treturn 1;/'
mutant "the deadline counted from now, not from the procedure's first request" $MLME 's/\tsince = psta->sa_query_since;\n(\t_exit_critical_bh\(&psta->lock, &irqL\);\n\treturn rtw_sa_query_cap)/\tsince = rtw_get_current_time();\n$1/'
mutant "the retry timer's re-arm for a try not sent is not cut to the deadline" $MLME 's/(&psta->dot11w_expire_timer, session,\n\t\t\t\t)rtw_sa_query_arm_ms\(padapter, psta, RTW_SA_QUERY_RETRY_MS\)\);/${1}rtw_sa_query_arm_ms(padapter, psta, RTW_SA_QUERY_RETRY_MS) * 0 + RTW_SA_QUERY_RETRY_MS);/'
mutant "the deadline counted from the first request only, the time away charged" $MLME 's/rtw_get_passing_time_ms\(adapter_to_rfctl\(padapter\)->opch_back_time\)\)\);\n\}/-1));\n}/'

mv_summary
