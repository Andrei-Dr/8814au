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
tmp=mutant.tmp
fail=0 total=0

mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	# a changed rule may leave a parameter unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if "$tmp/t" >"$tmp/run.log" 2>&1; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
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
	total=$((total + 1))
	src_tree
	perl -0pi -e "$subst" "$tmp/root/$src"
	if cmp -s "../../$src" "$tmp/root/$src"; then
		echo "STALE    $name: the pattern does not match $src"
		fail=$((fail + 1))
		return
	fi
	if src_wiring; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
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
smutant "the association looks at the abort before it moves the state" core/rtw_mlme_ext.c \
	's/(void start_clnt_assoc\([\s\S]*?)(\tpmlmeinfo->state &= \(~\(WIFI_FW_AUTH_NULL \| WIFI_FW_AUTH_STATE\)\);\n\tpmlmeinfo->state \|= \(WIFI_FW_AUTH_SUCCESS \| WIFI_FW_ASSOC_STATE\);\n)(\n?\t\/\*[^\n]*\n(?:\t \*[^\n]*\n)*)?(\tif \(rtw_join_aborted\(pmlmeext->join_abort\)\) \{\n\t\tset_link_timer\(pmlmeext, 1\);\n\t\treturn;\n\t\}\n)/$1$4$2/'
smutant "an SAE success moves an aborted join" os_dep/linux/ioctl_cfg80211.c \
	's/(static void rtw_cfg80211_sae_start_assoc\([\s\S]*?)\tif \(rtw_join_aborted\(padapter->mlmeextpriv\.join_abort\)\n\t\t\|\| /$1\tif (/'
smutant "an SAE failure ends an aborted join" os_dep/linux/ioctl_cfg80211.c \
	's/(static void rtw_cfg80211_sae_end_join\([\s\S]*?)\tif \(rtw_join_aborted\(padapter->mlmeextpriv\.join_abort\)\n\t\t\|\| /$1\tif (/'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
