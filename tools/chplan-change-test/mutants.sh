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
tmp=mutant.tmp
hdr=rtw_chplan_rules.h
fail=0 total=0

run() {
	make -s -C "$tmp" INC=. WARN=-w chplan_change_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/chplan_change_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp Makefile main.c "$inc/$hdr" "$tmp"/ || exit 2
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

rm -rf "$tmp"
echo "$((total - fail)) of $total mutants killed"
[ "$fail" -eq 0 ]
