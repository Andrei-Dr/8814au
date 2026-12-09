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
fail=0 total=0

run() {
	make -s -C "$tmp" INC=. WARN=-w chplan_change_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/chplan_change_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp/core" && cp Makefile main.c scan_test.c scan_shim.h "$inc/$hdr" "$tmp"/ || exit 2
	cp "$core"/rtw_mlme_ext.c "$core"/rtw_cmd.c "$tmp/core"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	fresh
	perl -0pi -e "$subst" "$tmp/$hdr"
	if cmp -s "$inc/$hdr" "$tmp/$hdr"; then
		echo "STALE    $name: the pattern does not match $hdr"
		fail=$((fail + 1))
		return
	fi
	if run; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

# the scan test on the driver's own functions: the same scratch copy, with the
# functions' files mutated instead of the header
srun() {
	make -s -C "$tmp" INC=. CORE=core WARN=-w scan_test >"$tmp/build.log" 2>&1 || return 2
	sh -c '"$0" >"$1" 2>&1' "$tmp/scan_test" "$tmp/run.log" 2>/dev/null
}

dmutant() {
	name=$1 file=$2 subst=$3
	total=$((total + 1))
	fresh
	perl -0pi -e "$subst" "$tmp/core/$file"
	if cmp -s "$core/$file" "$tmp/core/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	srun
	case $? in
	0) echo "SURVIVED $name"; fail=$((fail + 1)) ;;
	2) echo "NOBUILD  $name (see $tmp/build.log)"; fail=$((fail + 1)) ;;
	*) echo "killed   $name" ;;
	esac
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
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
mutant "a dropped command is reported as not made" \
	's/(\tcase RTW_CHPLAN_WAIT_DROPPED:\n)\t\treturn RTW_CHPLAN_ASK_AGAIN;/$1\t\treturn RTW_CHPLAN_NOT_MADE;/'
mutant "a late command taken back is reported as not made" \
	's/\t\treturn unqueued \? RTW_CHPLAN_ASK_AGAIN : RTW_CHPLAN_WAIT_MORE;/\t\treturn unqueued ? RTW_CHPLAN_NOT_MADE : RTW_CHPLAN_WAIT_MORE;/'
mutant "a late command in the thread's hand is reported as not made" \
	's/\t\treturn unqueued \? RTW_CHPLAN_ASK_AGAIN : RTW_CHPLAN_WAIT_MORE;/\t\treturn unqueued ? RTW_CHPLAN_ASK_AGAIN : RTW_CHPLAN_NOT_MADE;/'
mutant "a late command is waited for even when it was taken back" \
	's/\t\treturn unqueued \? RTW_CHPLAN_ASK_AGAIN : RTW_CHPLAN_WAIT_MORE;/\t\treturn RTW_CHPLAN_WAIT_MORE;/'
mutant "a refused plan is reported as made" \
	's/(\tcase RTW_CHPLAN_WAIT_REFUSED:\n\tdefault:\n)\t\treturn RTW_CHPLAN_NOT_MADE;/$1\t\treturn RTW_CHPLAN_MADE;/'
mutant "a made change is reported as not made" \
	's/(\tcase RTW_CHPLAN_WAIT_DONE:\n)\t\treturn RTW_CHPLAN_MADE;/$1\t\treturn RTW_CHPLAN_NOT_MADE;/'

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
mutant "a monitor on a removed channel stops receiving" \
	's/\tcase RTW_CH_USER_MONITOR:\n\tdefault:\n\t\treturn RTW_CH_USER_TX_OFF;/\tcase RTW_CH_USER_MONITOR:\n\tdefault:\n\t\treturn RTW_CH_USER_LEAVES;/'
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
dmutant "a plan command not done in time counts as done" rtw_cmd.c \
	's/\t\t\tif \(sctx\.status != RTW_SCTX_DONE_SUCCESS\)\n\t\t\t\tres = _FAIL;\n//'
dmutant "a plan command that was queued is also run here" rtw_cmd.c \
	's/if \(!queued && \(flags & RTW_CMDF_WAIT_ACK\)\)/if (flags \& RTW_CMDF_WAIT_ACK)/'
dmutant "a scan step does not pass over a channel the set lost" $M \
	's/(\t+step = rtw_scan_step\(ch_set_idx >= 0,)/\tch_set_idx = 0;\n$1/'

rm -rf "$tmp"
echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
