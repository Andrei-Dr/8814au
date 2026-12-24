#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the sleep-queue code of core/rtw_xmit.c
# one way at a time in a scratch copy, rebuild, and require the test run to
# fail. A mutant that survives means the rule it breaks is not tested; one
# that does not build proves nothing and counts as a failure, and so does a
# pattern that no longer matches the source, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole scratch copy of
# core/rtw_xmit.c. MUTANT_ONLY=<text> runs the entries whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
only=${MUTANT_ONLY:-}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:34 prints
# "FAIL <function>:<line>: <what>"); its silent exit(2) on a full pool is not one
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/core" "$tmp/include" &&
		cp Makefile main.c shim.h "$tmp"/ &&
		cp "$core"/rtw_xmit.c "$core"/rtw_recv.c "$tmp/core"/ &&
		cp "$inc"/xmit_osdep.h "$inc"/sta_info.h "$inc"/drv_conf.h "$tmp/include"/ || exit 2
}

mutant() {
	name=$1
	subst=$2
	file=${3:-rtw_xmit.c}
	case $name in *"$only"*) ;; *) return ;; esac
	fresh
	perl -0pi -e "$subst" "$tmp/core/$file" || exit 2
	if cmp -s "$core/$file" "$tmp/core/$file"; then
		mv_abort "$name" "STALE: the pattern does not match core/$file"
	elif ! make -s -C "$tmp" INC=include CORE=core ap_sleepq_test >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
	else
		"$tmp/ap_sleepq_test" >"$tmp/run.log" 2>&1
		mv_judge "$name" "$?" "$tmp/run.log"
	fi
}

# the unbroken copy must pass, or a kill below proves nothing
fresh
if ! make -s -C "$tmp" INC=include CORE=core ap_sleepq_test >"$tmp/build.log" 2>&1 || ! "$tmp/ap_sleepq_test" >"$tmp/run.log" 2>&1; then
	echo "the test fails on the unbroken source"
	exit 1
fi

mutant "the bound of one station's queue is gone" \
	's/psta->sleepq_len < RTW_SLEEPQ_STA_MAX && //'
mutant "one station's queue takes one frame more than its bound" \
	's/psta->sleepq_len < RTW_SLEEPQ_STA_MAX/psta->sleepq_len <= RTW_SLEEPQ_STA_MAX/'
mutant "the oldest parked frame is unlinked and not given back" \
	's/\trtw_free_xmitframe\(pxmitpriv, poldest\);\n//'
mutant "the count of parked frames is not stepped back at a drop" \
	's/(rtw_list_delete\(&poldest->list\);\n)\tpsta->sleepq_len--;\n/$1/'
mutant "the count of parked delivery-enabled frames is not stepped back at a drop" \
	's/\tif \(rtw_sleepq_wmmps_ac\(psta, poldest->attrib\.priority\) && psta->sleepq_ac_len > 0\)\n\t\tpsta->sleepq_ac_len--;\n//'
mutant "the test of all queues against the reserve is gone" \
	's/ && !rtw_sleepq_all_full\(padapter\)//'
mutant "all queues together take one frame of the reserve" \
	's/return parked >= RTW_SLEEPQ_ALL_MAX;/return parked > RTW_SLEEPQ_ALL_MAX;/'
mutant "the reserve is halved" \
	's/#define RTW_SLEEPQ_RESERVE\t\(NR_XMITFRAME \/ 4\)/#define RTW_SLEEPQ_RESERVE\t(NR_XMITFRAME \/ 8)/'
mutant "the bound of one station is a quarter of the pool" \
	's/#define RTW_SLEEPQ_STA_MAX\t\(NR_XMITFRAME \/ 2\)/#define RTW_SLEEPQ_STA_MAX\t(NR_XMITFRAME \/ 4)/'
mutant "parked frames are not counted: a low pool drops for every sleeper" \
	's/\treturn parked >= RTW_SLEEPQ_ALL_MAX;/\treturn _TRUE;/'
mutant "the group's queue is counted with the stations' queues" \
	's/\t\tif \(psta != pstapriv->bcmc_entry\)\n\t\t\tparked \+= /\t\tparked += /'
mutant "the newest parked frame gives way instead of the oldest" \
	's/_list \*plist = get_next\(phead\);(\n\tstruct xmit_frame \*poldest;)/_list *plist = phead->prev;$1/'
mutant "room is made ahead of the test that the station is asleep" \
	's/(\tif \(psta->state & WIFI_SLEEP_STATE\) \{\n\t\tu8 wmmps_ac = 0;\n\n\t\tif \(rtw_tim_map_is_set\(padapter, pstapriv->sta_dz_bitmap, psta->cmn\.aid\)\) \{\n)((?:\t\t\t\/\*.*?\*\/\n)?\t\t\tif \(!rtw_sleepq_make_room\(padapter, psta\)\) \{\n.*?\n\t\t\t\}\n\n)/$2$1/s'
mutant "a frame that finds no room is taken and not given back" \
	's/\t\t\t\trtw_free_xmitframe\(&padapter->xmitpriv, pxmitframe\);\n//'
mutant "a frame that finds no room is given back and not taken" \
	's/(padapter->xmitpriv\.tx_drop\+\+;\n)\t\t\t\tret = _TRUE;\n/$1/'
mutant "a frame is counted as parked once more" \
	's/(\t\t\tif \(!rtw_sleepq_make_room\(padapter, psta\)\) \{\n)/\t\t\tpsta->sleepq_len++;\n$1/'
mutant "a dropped frame is not counted as dropped" \
	's/\trtw_free_xmitframe\(pxmitpriv, poldest\);\n\tpxmitpriv->tx_drop\+\+;\n/\trtw_free_xmitframe(pxmitpriv, poldest);\n/'
mutant "the voice category is never taken as delivery-enabled" \
	's/return psta->uapsd_vo & BIT\(0\);/return 0;/'
mutant "the best-effort category is always taken as delivery-enabled" \
	's/return psta->uapsd_be & BIT\(0\);/return 1;/'
mutant "a pending frame's category is read after the frame may be back in the pool" \
	's/rtw_get_sta_pending\(padapter, psta, priority, \(u8 \*\)\(&ac_index\)\)/rtw_get_sta_pending(padapter, psta, pattrib->priority, (u8 *)(&ac_index))/'
mutant "the count of delivery-enabled frames is stepped back below zero" \
	's/ && psta->sleepq_ac_len > 0\)\n\t\tpsta->sleepq_ac_len--;/)\n\t\tpsta->sleepq_ac_len--;/'
mutant "a frame is parked on a retired entry" \
	's/\tif \(psta->xmit_retired\)\n\t\treturn _FALSE;\n//'

# the release of an owed SA Query request in core/rtw_recv.c
mutant "the wake sends no owed request" \
	's/\t\t\twakeup_sta_to_xmit\(padapter, psta\);\n(\t\t\t[^\n]*\n)\t\t\trtw_sa_query_release\(padapter, psta\);\n/\t\t\twakeup_sta_to_xmit(padapter, psta);\n$1/' rtw_recv.c
mutant "the owed request goes out before the wake" \
	's/(\t\t\twakeup_sta_to_xmit\(padapter, psta\);\n)(\t\t\t[^\n]*\n\t\t\trtw_sa_query_release\(padapter, psta\);\n)/$2$1/' rtw_recv.c
mutant "a trigger sends no owed request" \
	's/(\t\tif \(wmmps_ac\) \{\n\t\t\t[^\n]*\n)\t\t\trtw_sa_query_release\(padapter, psta\);\n/$1/' rtw_recv.c
mutant "a trigger sends the owed request behind its answer" \
	's/(\t\tif \(wmmps_ac\) \{\n\t\t\t[^\n]*\n)\t\t\trtw_sa_query_release\(padapter, psta\);\n((?:.*\n)*?\t\t\t\}\n)/$1$2\t\t\trtw_sa_query_release(padapter, psta);\n/' rtw_recv.c
mutant "every frame of a dozing station is taken for a trigger" \
	's/\t\tif \(wmmps_ac\) \{\n/\t\trtw_sa_query_release(padapter, psta);\n\t\tif (wmmps_ac) {\n/' rtw_recv.c
mutant "a PS-Poll with nothing parked sends no owed request" \
	's/\t{6}rtw_sa_query_release\(padapter, psta\);\n//' rtw_recv.c
mutant "a PS-Poll with a frame parked sends the owed request" \
	's/(\t+if \(\(rtw_end_of_queue_search\(xmitframe_phead, xmitframe_plist\)\) == _FALSE\) \{\n)/$1rtw_sa_query_release(padapter, psta);\n/' rtw_recv.c

# the TIM bit of an owed request (rtw_sa_query_owes())
mutant "the last frame a PS-Poll takes says nothing more with a request owed" \
	's/if \(psta->sleepq_len > 0 \|\| owed\)/if (psta->sleepq_len > 0)/' rtw_recv.c
mutant "the PS-Poll that takes the last frame clears the bit of a request owed" \
	's/if \(psta->sleepq_len == 0 && !owed\) \{/if (psta->sleepq_len == 0) {/' rtw_recv.c
mutant "a PS-Poll whose request could not go out clears the bit" \
	's/\t+if \(!rtw_sa_query_owes\(psta\)\) \{\n/\t\t\t\t\tif (1) {\n/' rtw_recv.c
mutant "a trigger whose request could not go out clears the bit" \
	's/\t+if \(!rtw_sa_query_owes\(psta\)\) \{\n/\t\t\tif (1) {\n/'
mutant "the bit of a request owed is never cleared at a trigger" \
	's/\t+if \(!rtw_sa_query_owes\(psta\)\) \{\n/\t\t\tif (0) {\n/'
mutant "the bit of a request owed is never cleared at a PS-Poll with nothing parked" \
	's/\t+if \(!rtw_sa_query_owes\(psta\)\) \{\n/\t\t\t\t\tif (0) {\n/' rtw_recv.c
mutant "a trigger answered with a QoS null leaves a bit nothing holds" \
	's/cleared = psta->sleepq_len == 0 && /cleared = 0 \&\& psta->sleepq_len == 0 \&\& /' rtw_recv.c
mutant "a trigger answered with a QoS null clears the bit of a request still owed" \
	's/\n\t+&& !rtw_sa_query_owes\(psta\);/;/' rtw_recv.c
mutant "a trigger answered with a QoS null clears the bit of a frame parked" \
	's/cleared = psta->sleepq_len == 0 && /cleared = /' rtw_recv.c

mv_summary
