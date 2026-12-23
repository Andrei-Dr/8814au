#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: change one rule at a time in a scratch copy
# of the header, rebuild, and require the test run to fail; change the plan
# enum in a scratch copy of rtw_rf.h and require `make wiring` to fail on it.
# A mutant that survives means that rule is not tested; a pattern that no
# longer matches the file is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_edcca_mode.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line: the test's (main.c:38 prints
# "FAIL main.c:<line>: <check>"), the wiring check's (Makefile:45, :47 and :49
# print "wiring: ..."), or a sanitizer report, which names the fault (the test
# is built with -fsanitize, Makefile:27 and :29)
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

# The enum the header's fixed value must follow: wiring reads it from a file.
regd_mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/rtw_rf.h" "$tmp"/
	perl -0pi -e "$subst" "$tmp/rtw_rf.h"
	if cmp -s "$inc/rtw_rf.h" "$tmp/rtw_rf.h"; then
		mv_abort "$name" "STALE: the pattern does not match rtw_rf.h"
		return
	fi
	make -s wiring REGD="$tmp/rtw_rf.h" >"$tmp/run.log" 2>&1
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
if ! make -s wiring >"$tmp/run.log" 2>&1; then
	echo "the wiring check fails without a mutation (see $tmp/run.log)"
	exit 2
fi

mutant "auto follows ETSI energy on every plan" \
	's/return plan_regd == RTW_EDCCA_REGD_ETSI \? RTW_EDCCA_MODE_ETSI : RTW_EDCCA_MODE_NORMAL;/return RTW_EDCCA_MODE_ETSI;/'
mutant "auto follows ETSI energy on every plan but an ETSI one" \
	's/plan_regd == RTW_EDCCA_REGD_ETSI/plan_regd != RTW_EDCCA_REGD_ETSI/'
mutant "auto is not read: it falls to the value no setting names" \
	's/\tif \(user == RTW_EDCCA_MODE_AUTO\)\n\t\treturn plan_regd == RTW_EDCCA_REGD_ETSI \? RTW_EDCCA_MODE_ETSI : RTW_EDCCA_MODE_NORMAL;\n//'
mutant "normal and the values outside the setting read as ETSI" \
	's/\n\treturn RTW_EDCCA_MODE_NORMAL;/\n\treturn RTW_EDCCA_MODE_ETSI;/'
mutant "the ETSI setting reads as normal" \
	's/\tif \(user == RTW_EDCCA_MODE_ETSI\)\n\t\treturn RTW_EDCCA_MODE_ETSI;/\tif (user == RTW_EDCCA_MODE_ETSI)\n\t\treturn RTW_EDCCA_MODE_NORMAL;/'

# The plan value the header fixes against the enum the driver builds from.
regd_mutant "the plan enum moved under the header" \
	's/TXPWR_LMT_ETSI = 3,/TXPWR_LMT_ETSI = 4,/'

# The BB table row the header's restore value comes from: a scratch copy of
# the table with that row changed must fail `make wiring`.
bbtab_mutant() {
	name=$1 subst=$2
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "${BBTAB:-../../hal/phydm/rtl8814a/halhwimg8814a_bb.c}" "$tmp"/
	perl -0pi -e "$subst" "$tmp/halhwimg8814a_bb.c"
	if cmp -s "${BBTAB:-../../hal/phydm/rtl8814a/halhwimg8814a_bb.c}" "$tmp/halhwimg8814a_bb.c"; then
		mv_abort "$name" "STALE: the pattern does not match the BB table"
		return
	fi
	make -s wiring BBTAB="$tmp/halhwimg8814a_bb.c" >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
}

# The transitions: entering read as leaving, leaving read as entering,
# leaving dropped, a stay read as a crossing, a crossing not looked at, and
# the power-on value the way out restores moved under the table's row.
mutant "the way into ETSI adaptivity reads as the way out" \
	's/return RTW_EDCCA_ADAPT_ENTER;/return RTW_EDCCA_ADAPT_LEAVE;/'
mutant "the way out of ETSI adaptivity reads as the way in" \
	's/return RTW_EDCCA_ADAPT_LEAVE;/return RTW_EDCCA_ADAPT_ENTER;/'
mutant "leaving ETSI adaptivity applies nothing" \
	's/\tif \(old_eff == RTW_EDCCA_MODE_ETSI\)\n\t\treturn RTW_EDCCA_ADAPT_LEAVE;\n//'
mutant "staying in ETSI adaptivity reads as entering it" \
	's/\t\t\treturn RTW_EDCCA_ADAPT_NONE;\n\t\treturn RTW_EDCCA_ADAPT_ENTER;/\t\t\treturn RTW_EDCCA_ADAPT_ENTER;\n\t\treturn RTW_EDCCA_ADAPT_ENTER;/'
mutant "a change that never touches ETSI adaptivity reads as leaving it" \
	's/\n\treturn RTW_EDCCA_ADAPT_NONE;\n\}/\n\treturn RTW_EDCCA_ADAPT_LEAVE;\n}/'
mutant "entering ETSI adaptivity does not look at where the mode came from" \
	's/\tif \(new_eff == RTW_EDCCA_MODE_ETSI\) \{\n\t\tif \(old_eff == RTW_EDCCA_MODE_ETSI\)\n\t\t\treturn RTW_EDCCA_ADAPT_NONE;\n\t\treturn RTW_EDCCA_ADAPT_ENTER;\n\t\}/\tif (new_eff == RTW_EDCCA_MODE_ETSI)\n\t\treturn RTW_EDCCA_ADAPT_ENTER;/'
mutant "the way out leaves one forgetting-factor bit wrong against the table's row" \
	's/#define RTW_EDCCA_8A0_FORGET_POWER_ON\t0x3/#define RTW_EDCCA_8A0_FORGET_POWER_ON\t0x2/'

# The setting the tick takes from the parameter: the bound moved, a value
# outside it taken (whole, or narrowed to the setting it aliases), a value
# inside it ignored, and the value a bad load is stored as.
mutant "the tick takes 3 as a setting" \
	's/return live <= RTW_EDCCA_MODE_AUTO;/return live <= RTW_EDCCA_MODE_AUTO + 1;/'
mutant "the tick ignores auto written at runtime" \
	's/return live <= RTW_EDCCA_MODE_AUTO;/return live < RTW_EDCCA_MODE_AUTO;/'
mutant "the tick takes a value outside the setting instead of keeping the last one" \
	's/return rtw_edcca_user_valid\(live\) \? \(u8\)live : kept;/return (u8)live;/'
mutant "the tick narrows the parameter before it checks it: 257 reads as 1" \
	's/return rtw_edcca_user_valid\(live\) \? \(u8\)live : kept;/return rtw_edcca_user_valid((u8)live) ? (u8)live : kept;/'
mutant "the tick never takes the parameter: the setting stays as loaded" \
	's/return rtw_edcca_user_valid\(live\) \? \(u8\)live : kept;/return kept;/'
mutant "a value outside the setting is loaded narrowed: 257 boots as ETSI" \
	's/return rtw_edcca_user_valid\(param\) \? \(u8\)param : RTW_EDCCA_MODE_INVALID;/return (u8)param;/'
mutant "a value outside the setting is loaded as auto" \
	's/#define RTW_EDCCA_MODE_INVALID\t0xff/#define RTW_EDCCA_MODE_INVALID\t2/'

bbtab_mutant "the BB table no longer brings the forgetting-factor bits up set" \
	's/0x8A0, 0x00000013,/0x8A0, 0x00000011,/'

rm -rf "$tmp"
mv_summary
