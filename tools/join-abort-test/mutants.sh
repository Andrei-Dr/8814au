#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: change one rule at a time in a scratch copy
# of the header, rebuild, and require the test run to fail; change one rule
# at a time in a scratch copy of the driver source and require `make wiring`
# to fail on it. A mutant that survives means that rule is not tested; a
# pattern that no longer matches the source is an error too, so this list
# cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file (a source
# entry names the file between them).
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_join_abort.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line: the test's (main.c:23 prints
# "FAIL main.c:<line>: <check>"), the wiring check's (Makefile:57 to :194 print
# "wiring: ..."), or a sanitizer report, which names the fault (the test is
# built with -fsanitize, Makefile:20 and :22)
MV_FAIL='^FAIL main\.c:[0-9]+: |^wiring: '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# a changed rule may leave a parameter unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
}

# The tree the wiring checks read, copied once per source mutant.
src_tree() {
	rm -rf "$tmp" && mkdir -p "$tmp/root" || exit 2
	(cd ../.. && tar -cf - core os_dep include) | (cd "$tmp/root" && tar -xf -) || exit 2
}

src_wiring() {
	make -s wiring CORE="$tmp/root/core" OSDEP="$tmp/root/os_dep/linux" INC="$tmp/root/include" \
		>"$tmp/run.log" 2>&1
}

smutant() {
	name=$1 src=$2 subst=$3
	src_tree
	perl -0pi -e "$subst" "$tmp/root/$src"
	if cmp -s "../../$src" "$tmp/root/$src"; then
		mv_abort "$name" "STALE: the pattern does not match $src"
		return
	fi
	src_wiring
	mv_judge "$name" "$?" "$tmp/run.log"
}

# The scratch copy must pass before any rule is changed: a harness that
# fails by itself would report every mutant killed.
rm -rf "$tmp" && mkdir "$tmp" || exit 2
cp "$inc/$file" "$tmp"/
if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || ! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "the unchanged header fails its tests (see $tmp/)"
	exit 2
fi

mutant "a join issued keeps an earlier abort" \
	's/\t\*mark = RTW_JOIN_ABORT_NONE;\n//'
mutant "an abort is not marked" \
	's/(rtw_join_abort_begin\(u8 \*mark\)\n\{\n)\tif \(\*mark == RTW_JOIN_ABORT_NONE\)\n\t\t\*mark = RTW_JOIN_ABORT_DUE;\n/$1/'
mutant "a second abort reports a reported end again" \
	's/\tif \(\*mark == RTW_JOIN_ABORT_NONE\)\n\t\t\*mark = RTW_JOIN_ABORT_DUE;/\t*mark = RTW_JOIN_ABORT_DUE;/'
mutant "a reported end reads as no abort" \
	's/return mark != RTW_JOIN_ABORT_NONE;/return mark == RTW_JOIN_ABORT_DUE;/'
mutant "nothing reads as aborted" \
	's/return mark != RTW_JOIN_ABORT_NONE;/return 0;/'
mutant "every end is reported" \
	's/\tif \(\*mark != RTW_JOIN_ABORT_DUE\)\n\t\treturn 0;\n//'
mutant "no end is reported" \
	's/\t\*mark = RTW_JOIN_ABORT_DONE;\n\treturn 1;/\t*mark = RTW_JOIN_ABORT_DONE;\n\treturn 0;/'
mutant "a reported end is not remembered" \
	's/\t\*mark = RTW_JOIN_ABORT_DONE;\n\treturn 1;/\treturn 1;/'
mutant "an arm of the timer owes no answer" \
	's/(rtw_join_answer_armed\(u8 \*owed\)\n\{\n)\t\*owed = 1;\n/$1/'
mutant "the timer's run leaves the answer owed" \
	's/(rtw_join_answer_given\(u8 \*owed\)\n\{\n)\t\*owed = 0;\n/$1/'
mutant "the wait does not wait for the answer" \
	's/return !linking && !owed;/return !linking;/'
mutant "the wait does not wait for the join" \
	's/return !linking && !owed;/return !owed;/'

# The driver source.
src_tree
if ! src_wiring; then
	echo "the wiring checks fail on an unchanged copy of the tree (see $tmp/run.log)"
	exit 2
fi

smutant "an arm of the link timer puts its own timeout over the abort's" include/rtw_mlme_ext.h \
	's/(#define set_link_timer\(mlmeext, ms\)[\s\S]*?)\t\tif \(rtw_join_aborted\(\(mlmeext\)->join_abort\)\) \\\n\t\t\t_set_timer\(&\(mlmeext\)->link_timer, 1\); \\\n/$1/'
smutant "the abort arms its timer before it marks the join" core/rtw_mlme.c \
	's/(\t\trtw_join_abort_begin\(&pmlmeext->join_abort\);\n)(\t\tset_link_timer\(pmlmeext, 1\);\n)/$2$1/'
smutant "the abort's wait clears the mark at its end" core/rtw_mlme.c \
	's/(\tpass_ms = rtw_get_passing_time_ms\(start\);\n)/\tpmlmeext->join_abort = 0;\n$1/'
smutant "a join is queued with an earlier join's abort in place" core/rtw_cmd.c \
	's/\trtw_join_abort_issued\(&pmlmeext->join_abort\);\n//'
smutant "a join clears the abort after its command is queued" core/rtw_cmd.c \
	's/\trtw_join_abort_issued\(&pmlmeext->join_abort\);\n([\s\S]*?\tres = rtw_enqueue_cmd\(pcmdpriv, pcmd\);\n)/$1\trtw_join_abort_issued(\&pmlmeext->join_abort);\n/'
smutant "the timer ends a linked station on an abort" core/rtw_mlme_ext.c \
	's/\t\tif \(\(pmlmeinfo->state & WIFI_FW_LINKING_STATE\) && !\(pmlmeinfo->state & WIFI_FW_ASSOC_SUCCESS\)\) \{/\t\tif (pmlmeinfo->state != WIFI_FW_NULL_STATE) {/'
smutant "the timer reports every end of an aborted join" core/rtw_mlme_ext.c \
	's/\t\t\tif \(rtw_join_abort_report\(&pmlmeext->join_abort\)\)\n\t\t\t\treport_join_res\(padapter, -4,/\t\t\treport_join_res(padapter, -4,/'
smutant "the timer retries an aborted join it does not end" core/rtw_mlme_ext.c \
	's/(\t\t\t\treport_join_res\(padapter, -4, WLAN_STATUS_UNSPECIFIED_FAILURE\);\n\t\t\}\n)\t\tgoto exit;\n/$1/'
smutant "the timer takes the old abort branch" core/rtw_mlme_ext.c \
	's/\tif \(rtw_join_aborted\(pmlmeext->join_abort\)\) \{\n/\tif (pmlmeext->join_abort && pmlmeinfo->state != WIFI_FW_NULL_STATE) {\n/'
smutant "the start of a join does not look at the abort" core/rtw_mlme_ext.c \
	's/(void start_clnt_join\([\s\S]*?)\t\tif \(rtw_join_aborted\(pmlmeext->join_abort\)\)\n\t\t\tset_link_timer\(pmlmeext, 1\);\n/$1/'
smutant "the authentication sends after an abort" core/rtw_mlme_ext.c \
	's/(void start_clnt_auth\([\s\S]*?)\tif \(rtw_join_aborted\(pmlmeext->join_abort\)\) \{\n\t\tset_link_timer\(pmlmeext, 1\);\n\t\treturn;\n\t\}\n/$1/'
smutant "the association sends after an abort" core/rtw_mlme_ext.c \
	's/(void start_clnt_assoc\([\s\S]*?)\tif \(rtw_join_aborted\(pmlmeext->join_abort\)\) \{\n\t\tset_link_timer\(pmlmeext, 1\);\n\t\treturn;\n\t\}\n/$1/'
smutant "the association response keeps the join after an abort in its window" core/rtw_mlme_ext.c \
	's/(unsigned int OnAssocRsp\([\s\S]*?)\tif \(rtw_join_aborted\(pmlmeext->join_abort\)\) \{\n\t\tset_link_timer\(pmlmeext, 1\);\n\t\treturn _SUCCESS;\n\t\}\n/$1/'
smutant "the association looks at the abort before it moves the state" core/rtw_mlme_ext.c \
	's/(void start_clnt_assoc\([\s\S]*?)(\tpmlmeinfo->state &= \(~\(WIFI_FW_AUTH_NULL \| WIFI_FW_AUTH_STATE\)\);\n\tpmlmeinfo->state \|= \(WIFI_FW_AUTH_SUCCESS \| WIFI_FW_ASSOC_STATE\);\n)(\n?\t\/\*[^\n]*\n(?:\t \*[^\n]*\n)*)?(\tif \(rtw_join_aborted\(pmlmeext->join_abort\)\) \{\n\t\tset_link_timer\(pmlmeext, 1\);\n\t\treturn;\n\t\}\n)/$1$4$2/'
smutant "an SAE success moves an aborted join" os_dep/linux/ioctl_cfg80211.c \
	's/(static void rtw_cfg80211_sae_start_assoc\([\s\S]*?)\tif \(rtw_join_aborted\(padapter->mlmeextpriv\.join_abort\)\n\t\t\|\| /$1\tif (/'
smutant "an SAE failure ends an aborted join" os_dep/linux/ioctl_cfg80211.c \
	's/(static void rtw_cfg80211_sae_end_join\([\s\S]*?)\tif \(rtw_join_aborted\(padapter->mlmeextpriv\.join_abort\)\n\t\t\|\| /$1\tif (/'
smutant "an arm owes no answer" core/rtw_mlme.c \
	's/(void rtw_join_timer_set\([\s\S]*?)\trtw_join_answer_armed\(&pmlmepriv->join_answer_owed\);\n/$1/'
smutant "an arm is not counted" core/rtw_mlme.c \
	's/\tpmlmepriv->assoc_timer_seq\+\+;\n//'
smutant "an arm does not keep its delay" core/rtw_mlme.c \
	's/\tpmlmepriv->assoc_timer_ms = ms;\n//'
smutant "an arm from a context without the lock does not take it" core/rtw_mlme.c \
	's/(void rtw_join_timer_set_locking\([\s\S]*?)\t_enter_critical_bh\(&pmlmepriv->lock, &irqL\);\n/$1/'
smutant "the arms are counted without the lock" core/rtw_mlme.c \
	's/(u32 rtw_join_timer_seq\([\s\S]*?)\t_enter_critical_bh\(&pmlmepriv->lock, &irqL\);\n/$1/'
smutant "a cancel clears the answer of an arm made since" core/rtw_mlme.c \
	's/\tif \(pmlmepriv->assoc_timer_seq == seq\)\n\t\trtw_join_answer_given\(&pmlmepriv->join_answer_owed\);\n\telse\n\t\t_set_timer\(&pmlmepriv->assoc_timer, pmlmepriv->assoc_timer_ms\);\n/\trtw_join_answer_given(\&pmlmepriv->join_answer_owed);\n/'
smutant "a cancel loses an arm made since" core/rtw_mlme.c \
	's/(\t\trtw_join_answer_given\(&pmlmepriv->join_answer_owed\);\n)\telse\n\t\t_set_timer\(&pmlmepriv->assoc_timer, pmlmepriv->assoc_timer_ms\);\n/$1/'
smutant "a cancel waits for the timer's run under the lock that run takes" core/rtw_mlme.c \
	's/(void rtw_join_timer_cancel\([\s\S]*?)\t_cancel_timer_ex\(&pmlmepriv->assoc_timer\);\n\n(\t_enter_critical_bh\(&pmlmepriv->lock, &irqL\);\n)/$1$2\t_cancel_timer_ex(\&pmlmepriv->assoc_timer);\n/'
smutant "a cancel leaves a success's cancel going" core/rtw_mlme.c \
	's/(void rtw_join_timer_cancel\([\s\S]*?)\tpmlmepriv->assoc_timer_canceling = _FALSE;\n/$1/'
smutant "a stop leaves the answer owed" core/rtw_mlme.c \
	's/(void rtw_join_timer_stop\([\s\S]*?)\trtw_join_answer_given\(&pmlmepriv->join_answer_owed\);\n/$1/'
smutant "a join's command failure arms the timer itself" core/rtw_cmd.c \
	's/\t\trtw_join_timer_set_locking\(padapter, 1\);\n/\t\t_set_timer(\&pmlmepriv->assoc_timer, 1);\n/'
smutant "a stop of the adapter cancels the timer itself" os_dep/linux/os_intfs.c \
	's/\trtw_join_timer_stop\(padapter\);\n/\t_cancel_timer_ex(\&padapter->mlmepriv.assoc_timer);\n/'
smutant "the start of a join arms the timer itself" core/rtw_mlme_ext.c \
	's/\t\trtw_join_timer_set_locking\(padapter,\n/\t\t_set_timer(\&padapter->mlmepriv.assoc_timer,\n/'
smutant "the timer's run leaves the answer owed" core/rtw_mlme.c \
	's/(void rtw_join_timeout_handler\([\s\S]*?)\trtw_join_answer_given\(&pmlmepriv->join_answer_owed\);\n/$1/'
smutant "a run of the timer with the driver stopped leaves the answer owed" core/rtw_mlme.c \
	's/(void rtw_join_timeout_handler\([\s\S]*?)(\t_enter_critical_bh\(&pmlmepriv->lock, &irqL\);\n)/$1\tif (RTW_CANNOT_RUN(adapter))\n\t\treturn;\n\n$2/'
smutant "a stale run of the timer clears the answer" core/rtw_mlme.c \
	's/(void rtw_join_timeout_handler\([\s\S]*?)(\tif \(pmlmepriv->assoc_timer_canceling\) \{\n)([\s\S]*?)(\t\/\*[^\n]*\n)?\trtw_join_answer_given\(&pmlmepriv->join_answer_owed\);\n/$1\trtw_join_answer_given(\&pmlmepriv->join_answer_owed);\n$2$3/'
smutant "a successful join does not record the arms it cancels" core/rtw_mlme.c \
	's/\t\t\tcancel_seq = pmlmepriv->assoc_timer_seq;\n//'
smutant "a successful join cancels the arms made after it" core/rtw_mlme.c \
	's/\t\trtw_join_timer_cancel\(adapter, cancel_seq\);/\t\trtw_join_timer_cancel(adapter, rtw_join_timer_seq(adapter));/'
smutant "the wait ignores the owed answer" core/rtw_mlme.c \
	's/\t\tpmlmepriv->join_answer_owed\);/\t\t0);/'
smutant "the wait reads the owed answer without the lock" core/rtw_mlme.c \
	's/(static bool rtw_join_pending\([\s\S]*?)\t_enter_critical_bh\(&pmlmepriv->lock, &irqL\);\n/$1/'
smutant "the wait loops on the join alone" core/rtw_mlme.c \
	's/\t\t&& rtw_join_pending\(adapter\)\n/\t\t&& check_fwstate(\&adapter->mlmepriv, _FW_UNDER_LINKING)\n/'
smutant "the wait's last look ignores the owed answer" core/rtw_mlme.c \
	's/\t\tif \(rtw_join_pending\(adapter\)\) \{/\t\tif (check_fwstate(\&adapter->mlmepriv, _FW_UNDER_LINKING)) {/'
smutant "the owed answer is written outside the header" core/rtw_mlme.c \
	's/(\tpmlmepriv->to_join = _FALSE;\n\tif \(end_roam\))/\tpmlmepriv->join_answer_owed = 0;\n$1/'

rm -rf "$tmp"
mv_summary
