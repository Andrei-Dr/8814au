#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one rule at a time out of a scratch
# copy of the driver's source, and require "make check" on that copy to fail.
# A mutant that survives means the rule is not held by anything; a pattern
# that no longer matches the source is an error too.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
drv=${DRV:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
only=${MUTANT_ONLY:-}
# a kill counts only with a failure line of the two tests "make check" runs:
# main.c:463 and :506 print "FAIL <case>" with the trace wanted and got,
# main.c:525-632 "FAIL sta: ...", "FAIL ibss: ...", "FAIL ap: ...";
# assoc_end.c:239 prints "FAIL <case>", assoc_end.c:294-341 "FAIL direct
# disconnect: ..." and "FAIL queued disconnect: ..."; the passing lines
# start "ok   " or "all cases passed", and the lock model's abort() (main.c:185,
# :352, assoc_end.c:198) prints nothing, so it is not a kill
MV_FAIL='^FAIL '
. ../lib/mutant-verdict.sh
mv_init

scratch() {
	case "$tmp" in "$PWD"/mutant.*) ;; *) exit 2 ;; esac
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" "$tmp/src/include" || exit 2
	cp Makefile main.c assoc_end.c "$tmp/t/" || exit 2
	cp "$drv"/core/rtw_mlme.c "$drv"/core/rtw_cmd.c "$drv"/core/rtw_mlme_ext.c "$drv"/core/rtw_wlan_util.c "$tmp/src/core/" || exit 2
	cp "$drv"/include/rtw_event.h "$drv"/include/rtw_sta_session.h "$tmp/src/include/" || exit 2
}
passes() {
	make -s -C "$tmp/t" INC=../src/include CORE=../src/core check >"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/src/$file"
	if cmp -s "$drv/$file" "$tmp/src/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# one "make check" builds and runs: a compile error has no failure line
	passes
	mv_judge "$name" "$?" "$tmp/run.log"
}

C=core/rtw_mlme.c
STA='\tif \(check_fwstate\(pmlmepriv, WIFI_STATION_STATE\)\n\t    && \(!_rtw_memcmp\(pstadel->macaddr, get_my_bssid\(&pmlmeinfo->network\), ETH_ALEN\)\n\t\t\|\| !check_fwstate\(pmlmepriv, _FW_LINKED\) \|\| psta == NULL\)\) \{\n'
IBSS='\tif \(\(check_fwstate\(pmlmepriv, WIFI_ADHOC_MASTER_STATE\) \|\| check_fwstate\(pmlmepriv, WIFI_ADHOC_STATE\)\)\n\t    && psta == NULL\) \{\n'
LINK='\tif \(check_fwstate\(pmlmepriv, WIFI_STATION_STATE\)\n\t    && check_fwstate\(pmlmepriv, _FW_LINKED\)\n\t    && _rtw_memcmp\(pstadel->macaddr, tgt_network->network\.MacAddress, ETH_ALEN\)\) \{\n'

mutant "sta: an event for another AP than mlmeext's is run" $C \
	"s/${STA}/\tif (0) {\n/"
mutant "sta: the event's AP is taken from the link's network, not mlmeext's BSS" $C \
	's/(\t    && \(!_rtw_memcmp\(pstadel->macaddr, )get_my_bssid\(&pmlmeinfo->network\)/$1tgt_network->network.MacAddress/'
mutant "sta: an event while no link is up is run" $C \
	's/(get_my_bssid\(&pmlmeinfo->network\), ETH_ALEN\)\n\t\t)\|\| !check_fwstate\(pmlmepriv, _FW_LINKED\) (\|\| psta == NULL\)\) \{)/$1$2/'
mutant "sta: an event without the AP's station is run" $C \
	's/(\t\t\|\| !check_fwstate\(pmlmepriv, _FW_LINKED\)) \|\| psta == NULL(\)\) \{)/$1$2/'
mutant "sta: a dropped event still goes on" $C \
	's/(is not the AP of a link that is up, dropped\\n"\n\t\t\t, FUNC_ADPT_ARG\(adapter\), MAC_ARG\(pstadel->macaddr\)\);\n)\t\tgoto exit;\n/$1/'
mutant "sta: a dropped event reports its mac_id first" $C \
	's/(\t\/\*\n\t \* The event runs when its turn in the command queue comes.*?\n)(\trtw_sta_mstatus_disc_rpt\(adapter, pstadel->mac_id\);\n)/$2$1/s'
mutant "ibss: an event for a deleted peer is run" $C \
	"s/${IBSS}/\tif (0) {\n/"
mutant "ibss: an event for a deleted peer of the IBSS's master is run" $C \
	's/\tif \(\(check_fwstate\(pmlmepriv, WIFI_ADHOC_MASTER_STATE\) \|\| (check_fwstate\(pmlmepriv, WIFI_ADHOC_STATE\))\)\n(\t    && psta == NULL\) \{)/\tif ($1\n$2/'
mutant "ibss: an event for a deleted peer of a joined IBSS is run" $C \
	's/\tif \(\((check_fwstate\(pmlmepriv, WIFI_ADHOC_MASTER_STATE\)) \|\| check_fwstate\(pmlmepriv, WIFI_ADHOC_STATE\)\)\n(\t    && psta == NULL\) \{)/\tif ($1\n$2/'
mutant "sta: a link that went down while the event waited for the lock is torn down again" $C \
	's/\n\t    && check_fwstate\(pmlmepriv, _FW_LINKED\)(\n\t    && _rtw_memcmp\(pstadel->macaddr, tgt_network)/$1/'
mutant "sta: the link is torn down for another AP than its network's" $C \
	's/(\t    && check_fwstate\(pmlmepriv, _FW_LINKED\))\n\t    && _rtw_memcmp\(pstadel->macaddr, tgt_network->network\.MacAddress, ETH_ALEN\)\) \{/$1) {/'
mutant "sta: the link's teardown is never run" $C \
	"s/${LINK}/\tif (0) {\n/"

# the end of a link the driver asks for itself (assoc_end.c)
K=core/rtw_cmd.c
X=core/rtw_mlme_ext.c
mutant "the deauthentication of a link the driver ends goes out with the radio away" $X \
	's/\t\t&& rtw_radio_on_oper_ch\(padapter\) == _TRUE\n(\t\) \{\n\t\t#ifdef CONFIG_PLATFORM_ROCKCHIPS)/$1/'
STEP='\tif \(is_client_associated_to_ap\(padapter\)\) \{\n\t\tstruct disconnect_parm parm = \{ \.deauth_timeout_ms = 100 \};\n\n\t\tdisconnect_hdl\(padapter, \(u8 \*\)&parm\);\n\t\}\n'
mutant "release: a station still associated is not disconnected first" $K \
	"s/${STEP}//"
mutant "release: the disconnect runs after the AP's entry is freed" $K \
	"s/(${STEP})(\trtw_free_assoc_resources\(padapter, lock_scanned_queue\);\n)/\$2\$1/"
mutant "release: the disconnect runs whatever the state says" $K \
	's/\tif \(is_client_associated_to_ap\(padapter\)\) (\{\n\t\tstruct disconnect_parm parm)/\t$1/'
mutant "release: the frame is retried while a caller waits" $K \
	's/(struct disconnect_parm parm = \{ \.deauth_timeout_ms = )100/${1}500/'
mutant "direct disconnect: its parameter is allocated again" $K \
	's/\t\tstruct disconnect_parm direct = \{ \.deauth_timeout_ms = deauth_timeout_ms \};\n\n\t\tif \(disconnect_hdl\(padapter, \(u8 \*\)&direct\) != H2C_SUCCESS\)\n\t\t\tres = _FAIL;\n/\t\tstruct disconnect_parm *direct = (struct disconnect_parm *)rtw_zmalloc(sizeof(*direct));\n\n\t\tif (direct == NULL)\n\t\t\treturn _FAIL;\n\t\tdirect->deauth_timeout_ms = deauth_timeout_ms;\n\t\tdisconnect_hdl(padapter, (u8 *)direct);\n\t\trtw_mfree((u8 *)direct, sizeof(*direct));\n/'
mutant "direct disconnect: the caller's timeout is dropped" $K \
	's/(struct disconnect_parm direct = \{ \.deauth_timeout_ms = )deauth_timeout_ms/${1}0/'
mutant "disconnect: the association outlives the step" $X \
	's/(#endif\n\n)\trtw_mlmeext_disconnect\(padapter\);\n(\n\trtw_free_uc_swdec_pending_queue\(padapter\);\n\n\trtw_sta_mstatus_report)/$1$2/'
mutant "disconnect: the frame is sent with a channel switch pending" $X \
	's/(#ifdef CONFIG_DFS\n\t\t&& !IS_RADAR_DETECTED\(rfctl\)) && !rfctl->csa_ch/$1/'
mutant "disconnect: the frame is sent with radar detected" $X \
	's/(#ifdef CONFIG_DFS\n\t\t&& )!IS_RADAR_DETECTED\(rfctl\) && (!rfctl->csa_ch)/$1$2/'
mutant "release: an AP's state counts as a station's link" core/rtw_wlan_util.c \
	's/(int is_client_associated_to_ap\(.*?if \(\(pmlmeinfo->state & WIFI_FW_ASSOC_SUCCESS\)) && \(\(pmlmeinfo->state & 0x03\) == WIFI_FW_STATION_STATE\)\)/$1)/s'
mutant "release: a station that is not associated counts as linked" core/rtw_wlan_util.c \
	's/(int is_client_associated_to_ap\(.*?if \()\(pmlmeinfo->state & WIFI_FW_ASSOC_SUCCESS\) && (\(\(pmlmeinfo->state & 0x03\) == WIFI_FW_STATION_STATE\)\))/$1$2/s'
mutant "queued disconnect: a command taken back is answered as run" $K \
	's/(res = rtw_cmd_wait\(padapter, cmdobj, &sctx, NULL\) == RTW_CMD_MADE \? _SUCCESS : )_FAIL;/${1}_SUCCESS;/'

# the timeout event of an SA Query (rtw_sta_timeout_event_callback())
mutant "ap timeout: the event ends whatever association its address holds" $C \
	's/(\t\tif \(rtw_is_list_empty\(&psta->asoc_list\) == _FALSE)\n\t\t    && rtw_sta_session_same\(READ_ONCE\(psta->session\), pstadel->session\)\) \{\n/$1) {\n/'
mutant "ap timeout: the event ends a client that is off the association list" $C \
	's/(\t\tif \()rtw_is_list_empty\(&psta->asoc_list\) == _FALSE\n\t\t    && (rtw_sta_session_same\(READ_ONCE\(psta->session\), pstadel->session\)\) \{\n)/$1$2/'
mutant "ap timeout: the association ends with the list lock let go" $C \
	's/(\t\t_enter_critical_bh\(&pstapriv->asoc_list_lock, &irqL\);\n)(\t\tif \(rtw_is_list_empty\(&psta->asoc_list\) == _FALSE\n\t\t    && rtw_sta_session_same.*?\n\t\t\}\n)(\t\t_exit_critical_bh\(&pstapriv->asoc_list_lock, &irqL\);\n)/$1$3$2/s'

# an AP's delete event ends the association it was queued for (rtw_stadel_event_callback())
mutant "ap: the event frees by the pointer of its lookup" $C \
	's/(\t\t \*\/\n)\t\trtw_free_stainfo_session\(adapter, psta, pstadel->session\);\n(\n\t\tgoto exit;\n\t\}\n\n\tmlmeext_sta_del_event_callback)/$1\t\trtw_free_stainfo(adapter, psta);\n$2/'
mutant "ap: the event of an association that ended is run" $C \
	's/\tif \(\(MLME_IS_AP\(adapter\) \|\| MLME_IS_MESH\(adapter\)\)\n\t    && psta && !rtw_sta_session_same\(session, pstadel->session\)\) \{\n[^\n]*\n[^\n]*\n\t\tgoto exit;\n\t\}\n//'
mutant "ap: the event of an association that ended reports its id disconnected" $C \
	's/(\tif \(\(MLME_IS_AP\(adapter\) \|\| MLME_IS_MESH\(adapter\)\)\n\t    && psta && !rtw_sta_session_same\(session, pstadel->session\)\) \{\n[^\n]*\n[^\n]*\n\t\tgoto exit;\n\t\}\n\n)(\trtw_sta_mstatus_disc_rpt\(adapter, pstadel->mac_id\);\n)/$2$1/'

rm -rf "$tmp"
mv_summary
