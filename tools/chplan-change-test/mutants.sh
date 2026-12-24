#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break a rule of rtw_chplan_rules.h one way at
# a time in a scratch copy, rebuild, and require the test run to fail. A
# mutant that survives means that rule is not tested; a pattern that no
# longer matches the header is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
hdr=rtw_chplan_rules.h
# a kill counts only with a test's failure line (main.c:41 and scan_test.c:99
# print "FAIL <file>:<line>: ...", fallback_test.c:42 and :101 "FAIL <choice>:
# picked ..."), or a sanitizer report, which names the fault (the tests are
# built with -fsanitize, Makefile:21 and :23); a model that outgrows its table
# (main.c:685, :1053) prints no failure line and comes out ABORTED
MV_FAIL='^FAIL '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. WARN=-w chplan_change_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/chplan_change_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/core" && cp Makefile main.c scan_test.c scan_shim.h fallback_test.c fallback_shim.h appick_test.c appick_shim.h \
		"$inc/$hdr" "$inc/rtw_cmd_rules.h" "$inc/rtw_mlme_ext.h" "$tmp"/ || exit 2
	cp "$core"/rtw_mlme_ext.c "$core"/rtw_cmd.c "$core"/rtw_ap.c "$tmp/core"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/$hdr"
	if cmp -s "$inc/$hdr" "$tmp/$hdr"; then
		mv_abort "$name" "STALE: the pattern does not match $hdr"
		return
	fi
	run
	mv_judge "$name" "$?" "$tmp/build.log" "$tmp/run.log"
}

# the scan test on the driver's own functions: the same scratch copy, with the
# functions' files mutated instead of the header
srun() {
	make -s -C "$tmp" INC=. CORE=core WARN=-w scan_test >"$tmp/build.log" 2>&1 || return 2
	sh -c '"$0" >"$1" 2>&1' "$tmp/scan_test" "$tmp/run.log" 2>/dev/null || return 1	# 2 stays the failed build's
}

dmutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/core/$file"
	if cmp -s "$core/$file" "$tmp/core/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	srun
	rc=$?
	case $rc in
	2) mv_abort "$name" "the build failed" "$tmp/build.log" ;;
	*) mv_judge "$name" "$rc" "$tmp/run.log" ;;
	esac
}

# the fallback channel of a channel switch on the driver's own functions: the
# file given (core/<file>, or the flags' header) is mutated
frun() {
	make -s -C "$tmp" INC=. CORE=core WARN=-w fallback_test >"$tmp/build.log" 2>&1 || return 2
	sh -c '"$0" >"$1" 2>&1' "$tmp/fallback_test" "$tmp/run.log" 2>/dev/null || return 1	# 2 stays the failed build's
}

fmutant() {
	name=$1 file=$2 subst=$3
	fresh
	case $file in
	*.h) orig=$inc/$file f=$tmp/$file ;;
	*) orig=$core/$file f=$tmp/core/$file ;;
	esac
	perl -0pi -e "$subst" "$f"
	if cmp -s "$orig" "$f"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	frun
	rc=$?
	case $rc in
	2) mv_abort "$name" "the build failed" "$tmp/build.log" ;;
	*) mv_judge "$name" "$rc" "$tmp/run.log" ;;
	esac
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi
if ! frun; then
	echo "the unchanged scratch copy fails the fallback test (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "a channel outside the set is not disabled" \
	's/\tif \(!in_set\)\n\t\treturn RTW_REGD_CH_DISABLED;\n//'
mutant "every channel is disabled" \
	's/\tif \(!in_set\)\n\t\treturn RTW_REGD_CH_DISABLED;/\tif (in_set || !in_set)\n\t\treturn RTW_REGD_CH_DISABLED;/'
mutant "a channel outside the set keeps its other marks" \
	's/\tif \(!in_set\)\n\t\treturn RTW_REGD_CH_DISABLED;/\tif (!in_set)\n\t\treturn RTW_REGD_CH_DISABLED | RTW_REGD_CH_NO_IR;/'
mutant "a passive channel may be transmitted on first" \
	's/\(passive \|\| dfs \? RTW_REGD_CH_NO_IR : 0\)/(dfs ? RTW_REGD_CH_NO_IR : 0)/'
mutant "a DFS channel may be transmitted on first" \
	's/\(passive \|\| dfs \? RTW_REGD_CH_NO_IR : 0\)/(passive ? RTW_REGD_CH_NO_IR : 0)/'
mutant "a DFS channel needs no radar detection" \
	's/ \| \(dfs \? RTW_REGD_CH_RADAR : 0\);/;/'
mutant "a passive channel needs radar detection" \
	's/\(dfs \? RTW_REGD_CH_RADAR : 0\)/(passive || dfs ? RTW_REGD_CH_RADAR : 0)/'
mutant "no-IR and radar are one bit" \
	's/#define RTW_REGD_CH_RADAR\t0x4/#define RTW_REGD_CH_RADAR\t0x2/'
mutant "a 40 MHz bit shares a bit with DISABLED" \
	's/#define RTW_REGD_CH_NO_HT40MINUS\t0x8/#define RTW_REGD_CH_NO_HT40MINUS\t0x1/'
mutant "a rule narrower than 40 MHz allows 40 MHz" \
	's/\tif \(narrow\)\n\t\treturn RTW_REGD_CH_NO_HT40;\n//'
mutant "the rule's own NO_HT40MINUS is dropped" \
	's/\(no_minus \? RTW_REGD_CH_NO_HT40MINUS : 0\)/0/'
mutant "the rule's own NO_HT40PLUS is dropped" \
	's/\(no_plus \? RTW_REGD_CH_NO_HT40PLUS : 0\)/0/'
mutant "a disabled channel is half of a 40 MHz channel" \
	's/return !\(rule & RTW_REGD_CH_DISABLED\) && /return /'
mutant "a channel barred from both 40 MHz halves is half of one" \
	's/ && \(rule & RTW_REGD_CH_NO_HT40\) != RTW_REGD_CH_NO_HT40;/;/'
mutant "a channel that cannot be in a 40 MHz channel keeps its neighbors' bits only" \
	's/\tif \(!rtw_regd_ch_ht40_ok\(rule\)\)\n\t\treturn rule \| RTW_REGD_CH_NO_HT40;\n//'
mutant "a disabled channel below lets 40 MHz below" \
	's/\tif \(!rtw_regd_ch_ht40_ok\(below\)\)\n\t\trule \|= RTW_REGD_CH_NO_HT40MINUS;\n//'
mutant "a disabled channel above lets 40 MHz above" \
	's/\tif \(!rtw_regd_ch_ht40_ok\(above\)\)\n\t\trule \|= RTW_REGD_CH_NO_HT40PLUS;\n//'
mutant "the neighbors are swapped" \
	's/rtw_regd_ch_ht40_ok\(below\)\)/rtw_regd_ch_ht40_ok(above))/'
mutant "the set widens the kernel (the set alone)" \
	's/\treturn kernel_rule \| set_rule;/\treturn set_rule;/'
mutant "the kernel widens the set (the kernel alone)" \
	's/\treturn kernel_rule \| set_rule;/\treturn kernel_rule;/'
mutant "the two allow what either allows" \
	's/\treturn kernel_rule \| set_rule;/\treturn kernel_rule & set_rule;/'
mutant "a channel the domain has no rule for stays enabled" \
	's/\tif \(!found\)\n\t\treturn RTW_REGD_CH_DISABLED;\n(\treturn \(no_ir)/$1/'
mutant "a rule of the domain disables its channel" \
	's/(\treturn \(no_ir \? RTW_REGD_CH_NO_IR : 0\) \| \(dfs \? RTW_REGD_CH_RADAR : 0\);)/\treturn RTW_REGD_CH_DISABLED | (no_ir ? RTW_REGD_CH_NO_IR : 0) | (dfs ? RTW_REGD_CH_RADAR : 0);/'
mutant "the domain's NO_IR is dropped" \
	's/\treturn \(no_ir \? RTW_REGD_CH_NO_IR : 0\) \| \(dfs/\treturn (dfs/'
mutant "the domain's DFS channel needs no radar detection" \
	's/\(no_ir \? RTW_REGD_CH_NO_IR : 0\) \| \(dfs \? RTW_REGD_CH_RADAR : 0\);/(no_ir ? RTW_REGD_CH_NO_IR : 0);/'
mutant "the core's request is taken as the kernel's domain" \
	's/\tif \(!kernel\)\n\t\treturn RTW_REGD_KERNEL_NONE;\n//'
mutant "the user's request takes nothing of the kernel" \
	's/\tif \(!kernel\)\n\t\treturn RTW_REGD_KERNEL_NONE;/\treturn RTW_REGD_KERNEL_NONE;/'
mutant "a country IE without the band disables the band" \
	's/\tif \(!found && country_ie && no_band\)\n\t\treturn RTW_REGD_KERNEL_KEEP;\n//'
mutant "the user's request without a rule keeps the channel as it was" \
	's/\tif \(!found && country_ie && no_band\)/\tif (!found \&\& no_band)/'
mutant "a country IE keeps a channel its band has no rule for" \
	's/\tif \(!found && country_ie && no_band\)/\tif (!found \&\& country_ie)/'
mutant "the work writes to a wiphy that is going away" \
	's/\treturn !off && registered;/\treturn registered;/'
mutant "the work writes to a wiphy cfg80211 does not have" \
	's/\treturn !off && registered;/\treturn !off;/'
mutant "the work never writes the flags" \
	's/\treturn !off && registered;/\treturn false;/'
mutant "a scan steps on a channel the plan in force does not have" \
	's/\tif \(!in_set\)\n\t\treturn RTW_SCAN_STEP_SKIP;\n//'
mutant "a scan passes over every channel" \
	's/\tif \(!in_set\)\n\t\treturn RTW_SCAN_STEP_SKIP;/\treturn RTW_SCAN_STEP_SKIP;/'
mutant "a probe request on a channel the plan in force scans passively" \
	's/\treturn set_passive \|\| req_passive \? RTW_SCAN_STEP_PASSIVE : RTW_SCAN_STEP_ACTIVE;/\treturn req_passive ? RTW_SCAN_STEP_PASSIVE : RTW_SCAN_STEP_ACTIVE;/'
mutant "a probe request on a channel the scan was started on as passive" \
	's/\treturn set_passive \|\| req_passive \? RTW_SCAN_STEP_PASSIVE : RTW_SCAN_STEP_ACTIVE;/\treturn set_passive ? RTW_SCAN_STEP_PASSIVE : RTW_SCAN_STEP_ACTIVE;/'
mutant "no channel is scanned actively" \
	's/\treturn set_passive \|\| req_passive \? RTW_SCAN_STEP_PASSIVE : RTW_SCAN_STEP_ACTIVE;/\treturn RTW_SCAN_STEP_PASSIVE;/'

mutant "a copy between a publish and the naming of its plan gives ethtool a word" \
	's/\treturn plan != RTW_REGD_PLAN_UNNAMED;/\treturn true;/'
mutant "no word of a plan is ever given to ethtool" \
	's/\treturn plan != RTW_REGD_PLAN_UNNAMED;/\treturn false;/'
mutant "the unnamed word is one a plan can have" \
	's/#define RTW_REGD_PLAN_UNNAMED\t0xffffffffu/#define RTW_REGD_PLAN_UNNAMED\t0x00ffffffu/'

mutant "the caller makes the change while a command thread runs" \
	's/\tif \(!thread\)\n\t\treturn RTW_CHPLAN_HERE;/\treturn RTW_CHPLAN_HERE;/'
mutant "a request that took its command back queues it again" \
	's/\treturn taken_back \? RTW_CHPLAN_GIVE_UP : RTW_CHPLAN_QUEUE;/\treturn RTW_CHPLAN_QUEUE;/'
mutant "a request gives up before it ever queued" \
	's/\treturn taken_back \? RTW_CHPLAN_GIVE_UP : RTW_CHPLAN_QUEUE;/\treturn RTW_CHPLAN_GIVE_UP;/'

mutant "a change of the plan ends the users of a channel it keeps" \
	's/\tif \(in_set\)\n\t\treturn RTW_CH_USER_STAYS;\n//'
mutant "a station on a removed channel is not stopped" \
	's/(\tswitch \(user\) \{\n)\tcase RTW_CH_USER_STA:\n/$1/'
mutant "an IBSS stays on a removed channel" \
	's/\tcase RTW_CH_USER_IBSS:\n\tcase RTW_CH_USER_AP:\n\t\treturn RTW_CH_USER_LEAVES;/\tcase RTW_CH_USER_AP:\n\t\treturn RTW_CH_USER_LEAVES;\n\tcase RTW_CH_USER_IBSS:\n\t\treturn RTW_CH_USER_STAYS;/'
mutant "an AP stays on a removed channel" \
	's/\tcase RTW_CH_USER_AP:\n\t\treturn RTW_CH_USER_LEAVES;/\t\treturn RTW_CH_USER_LEAVES;\n\tcase RTW_CH_USER_AP:\n\t\treturn RTW_CH_USER_STAYS;/'
mutant "a listen stays on a removed channel" \
	's/\t\treturn RTW_CH_USER_ROC_ENDS;/\t\treturn RTW_CH_USER_STAYS;/'
mutant "a station joins as wide as the BSS whatever the set has" \
	's/\twhile \(bw > 0 && !whole\[bw\]\)\n\t\tbw--;\n//'
mutant "a station joins 20 MHz wide whenever the widest width is out of the set" \
	's/\twhile \(bw > 0 && !whole\[bw\]\)\n\t\tbw--;/\tif (bw > 0 \&\& !whole[bw])\n\t\tbw = 0;/'
mutant "a BSS wider than 80 MHz is asked about past the answers" \
	's/\tif \(bw > RTW_STA_BW_MAX\)\n\t\tbw = RTW_STA_BW_MAX;\n//'
mutant "a station stays on its primary channel whatever its width" \
	's/\treturn primary && bw <= RTW_STA_BW_MAX && rtw_sta_bw_in_plan\(bw, whole\) == bw;/\treturn primary;/'
mutant "a station stays where the set has its width without its primary channel" \
	's/\treturn primary && bw <= RTW_STA_BW_MAX && /\treturn bw <= RTW_STA_BW_MAX \&\& /'
mutant "a monitor on a removed channel stops receiving" \
	's/\tcase RTW_CH_USER_MONITOR:\n\tdefault:\n\t\treturn RTW_CH_USER_TX_OFF;/\tcase RTW_CH_USER_MONITOR:\n\tdefault:\n\t\treturn RTW_CH_USER_LEAVES;/'
mutant "an association response's side is taken whatever the channel set has" \
	's/\treturn offset != RTW_STA_OFFSET_NONE && bw >= 1 && whole\[1\] && rtw_sta_bw_in_plan\(bw, whole\) == bw;/\treturn true;/'
mutant "the side of an 80 MHz link is taken without its 40 MHz pair" \
	's/ && bw >= 1 && whole\[1\] && rtw_sta_bw_in_plan\(bw, whole\) == bw;/ \&\& bw >= 1 \&\& rtw_sta_bw_in_plan(bw, whole) == bw;/'
mutant "the side of a link is taken when the set has its pair but not its width" \
	's/ && bw >= 1 && whole\[1\] && rtw_sta_bw_in_plan\(bw, whole\) == bw;/ \&\& bw >= 1 \&\& whole[1];/'
mutant "a 20 MHz width has a side" \
	's/ && bw >= 1 && whole\[1\] && rtw_sta_bw_in_plan\(bw, whole\) == bw;/ \&\& whole[1] \&\& rtw_sta_bw_in_plan(bw, whole) == bw;/'
mutant "the channel set has no side whole where it has the upper one" \
	's/\treturn offset != RTW_STA_OFFSET_NONE && bw >= 1 && whole\[1\]/\treturn bw >= 1 \&\& whole[1]/'
mutant "a response that names no side takes the side of a wide link away" \
	's/\tif \(rsp_offset == RTW_STA_OFFSET_NONE\)\n\t\treturn RTW_ASSOC_OFFSET_KEEP;\n//'
mutant "a response that repeats the join's side asks the channel set" \
	's/\tif \(rsp_offset == join_offset\)\n\t\treturn RTW_ASSOC_OFFSET_SAME;\n//'
mutant "a response's side is never asked about" \
	's/\treturn RTW_ASSOC_OFFSET_ASK;/\treturn RTW_ASSOC_OFFSET_KEEP;/'
mutant "the offset field's two sides are swapped" \
	's/\tcase 1:\n\t\treturn RTW_STA_OFFSET_LOWER;/\tcase 1:\n\t\treturn RTW_STA_OFFSET_UPPER;/'
mutant "the offset field's reserved value names a side" \
	's/\tcase 3:\n(\t\treturn RTW_STA_OFFSET_UPPER;)/\tcase 3:\n\tcase 2:\n$1/'
mutant "the offset field is read with its neighbors" \
	's/\tswitch \(field & 0x3\) \{/\tswitch (field \& 0x7) {/'
mutant "a monitor on a removed channel keeps injecting" \
	's/\tcase RTW_CH_USER_MONITOR:\n\tdefault:\n\t\treturn RTW_CH_USER_TX_OFF;/\tcase RTW_CH_USER_MONITOR:\n\tdefault:\n\t\treturn RTW_CH_USER_STAYS;/'

M=rtw_mlme_ext.c
dmutant "site_survey() sends probe requests on a passive step" $M \
	's/\t\tif \(ScanType == SCAN_ACTIVE\) \{\n/\t\tif (ScanType == SCAN_ACTIVE || ScanType == SCAN_PASSIVE) {\n/'
dmutant "the scan type of a step is the request's again, behind rtw_scan_step()" $M \
	's/(\t+scan_type = step == RTW_SCAN_STEP_PASSIVE \? SCAN_PASSIVE : SCAN_ACTIVE;\n)/$1\t\t\tif (!(ch->flags & RTW_IEEE80211_CHAN_PASSIVE_SCAN))\n\t\t\t\tscan_type = SCAN_ACTIVE;\n/'
dmutant "the P2P scan loop has no break" $M \
	's/(\t+scan_type = p2p_step == RTW_SCAN_STEP_PASSIVE \? SCAN_PASSIVE : SCAN_ACTIVE;\n)\t+break;\n/$1/'
dmutant "the P2P scan step takes the first channel of the list" $M \
	's/\tscan_ch = p2p_ch\[ss->channel_idx\];/\tscan_ch = p2p_ch[0];/'
dmutant "a plan command that was not made counts as made" rtw_cmd.c \
	's/\t\tres = next == RTW_CMD_MADE \? _SUCCESS : _FAIL;/\t\tres = _SUCCESS;/'
dmutant "a command thread that runs is not given the plan command" rtw_cmd.c \
	's/who = rtw_chplan_who\(rtw_cmd_thread_runs\(adapter\), taken_back\);/who = rtw_chplan_who(false, taken_back);/'
dmutant "a plan command taken back late is queued again" rtw_cmd.c \
	's/who = rtw_chplan_who\(rtw_cmd_thread_runs\(adapter\), taken_back\);/who = rtw_chplan_who(rtw_cmd_thread_runs(adapter), false);/'
dmutant "a plan command nobody runs is not asked for again" rtw_cmd.c \
	's/\t\tif \(next == RTW_CMD_NOT_RUN\) \{/\t\tif (0) {/'
dmutant "a scan step does not pass over a channel the set lost" $M \
	's/(\t+step = rtw_scan_step\(ch_set_idx >= 0,)/\tch_set_idx = 0;\n$1/'

C=rtw_cmd.c
fmutant "the fallback of a channel switch takes a passive channel again" $C \
	's/ \| RTW_CHF_NO_IR \| \(has_2g/ | (has_2g/'
fmutant "the fallback of a channel switch takes a channel in its non-occupancy time" $C \
	's/u8 d_flags = RTW_CHF_DFS \| RTW_CHF_NON_OCP \| /u8 d_flags = RTW_CHF_DFS | /'
fmutant "the fallback of a channel switch takes 2.4 GHz on a 5 GHz-only device" $C \
	's/\(has_2g \? 0 : RTW_CHF_2G\)/0/'
fmutant "the fallback of a channel switch stops at its first pick" $C \
	's/\tif \(rtw_choose_shortest_waiting_ch\(rfctl, 0, CHANNEL_WIDTH_20,[^\n]*\n[^\n]*\n\t\treturn ch;\n//'
fmutant "the choice of a channel ignores RTW_CHF_NO_IR" $M \
	's/\t\t\tif \(\(d_flags & RTW_CHF_NO_IR\) && !rtw_chset_chbw_can_beacon\(dvobj, chset, ch, bw, offset\)\)\n\t\t\t\tcontinue;\n//'
fmutant "the rule of the set on a copy lets a passive channel through" $M \
	's/(\t\tif \(idx < 0 \|\| \(rtw_chset_ch_rule\(dvobj, op_chs\[i\], true, chset\[idx\]\.ScanType == SCAN_PASSIVE\)\n)\t\t\t& \(RTW_REGD_CH_DISABLED \| RTW_REGD_CH_NO_IR\)\)\)/$1\t\t\t\& RTW_REGD_CH_DISABLED))/'
fmutant "the rule of the set drops the passive mark of every channel once the DFS region is known" $M \
	's/\tif \(dfs && !rtw_odm_dfs_domain_unknown\(dvobj\)\)\n/\tif (!rtw_odm_dfs_domain_unknown(dvobj))\n/'
fmutant "the rule of the set lets the device transmit first on a radar channel with the DFS region unknown" $M \
	's/\tif \(dfs && !rtw_odm_dfs_domain_unknown\(dvobj\)\)\n/\tif (dfs)\n/'
fmutant "the rule of the set keeps a radar channel passive where the build does radar detection itself" $M \
	's/\t\tpassive = dfs = false;\n/\t\tdfs = false;\n/'
fmutant "the rule of the set still asks for radar detection where the build does it itself" $M \
	's/\t\tpassive = dfs = false;\n/\t\tpassive = false;\n/'
fmutant "RTW_CHF_NO_IR shares a bit with another flag" rtw_mlme_ext.h \
	's/RTW_CHF_NO_IR = BIT7,/RTW_CHF_NO_IR = BIT2,/'

# the channel an AP interface picks for itself (appick_test), on the driver's
# own functions: core/<file> is mutated
arun() {
	make -s -C "$tmp" INC=. CORE=core WARN=-w appick_test >"$tmp/build.log" 2>&1 || return 2
	sh -c '"$0" >"$1" 2>&1' "$tmp/appick_test" "$tmp/run.log" 2>/dev/null || return 1	# 2 stays the failed build's
}

amutant() {
	name=$1 file=$2 subst=$3
	fresh
	perl -0pi -e "$subst" "$tmp/core/$file"
	if cmp -s "$core/$file" "$tmp/core/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	arun
	rc=$?
	case $rc in
	2) mv_abort "$name" "the build failed" "$tmp/build.log" ;;
	*) mv_judge "$name" "$rc" "$tmp/run.log" ;;
	esac
}

fresh
if ! arun; then
	echo "the unchanged scratch copy fails the AP pick test (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

A=rtw_ap.c
amutant "the channel an AP picks for itself may be one the set only listens on" $A \
	's/\t\t\t\t\t, RTW_CHF_DFS \| RTW_CHF_NO_IR\n/\t\t\t\t\t, RTW_CHF_DFS\n/'
amutant "the channel an AP picks for itself: the choice ignores RTW_CHF_NO_IR" $M \
	's/\t\t\tif \(\(d_flags & RTW_CHF_NO_IR\) && !rtw_chset_chbw_can_beacon\(dvobj, chset, ch, bw, offset\)\)\n\t\t\t\tcontinue;\n//'
amutant "the channel an AP picks for itself: the width around a named channel may cover a channel the set only listens on" $A \
	's/\t\t\t\t\t, RTW_CHF_DFS \| RTW_CHF_NO_IR\n/\t\t\t\t\t, RTW_CHF_DFS | (sel_ch ? 0 : RTW_CHF_NO_IR)\n/'

# the decision that asks the pick (appick_test): whether its pick found no channel
amutant "the decision of an AP's channel does not say that its pick found none" $A \
	's/\t\t\t\*no_pick = _TRUE;\n//'
amutant "the decision of an AP's channel leaves its answer as the caller held it" $A \
	's/\n\t\*no_pick = _FALSE;\n//'
amutant "the decision of an AP's channel takes a named channel the set refuses for a pick that found none" $A \
	's/(\t\t\tif \(req_ch > 0\) \{\n[^\n]*\n)(\t\t\t\tgoto exit;\n)/$1\t\t\t\t*no_pick = _TRUE;\n$2/'
amutant "the decision of an AP's channel takes no channel handed back for a pick that found none" $A \
	's/(\tif \(set_u_ch == _TRUE\) \{\n\t\t\*ch = u_ch;\n\t\t\*bw = u_bw;\n\t\t\*offset = u_offset;\n\t\})\n/$1 else\n\t\t*no_pick = _TRUE;\n/'

rm -rf "$tmp"
mv_summary
