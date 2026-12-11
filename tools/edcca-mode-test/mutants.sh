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

# The enum the header's fixed value must follow: wiring reads it from a file.
regd_mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/rtw_rf.h" "$tmp"/
	perl -0pi -e "$subst" "$tmp/rtw_rf.h"
	if cmp -s "$inc/rtw_rf.h" "$tmp/rtw_rf.h"; then
		echo "STALE    $name: the pattern does not match rtw_rf.h"
		fail=$((fail + 1))
		return
	fi
	if make -s wiring REGD="$tmp/rtw_rf.h" >"$tmp/run.log" 2>&1; then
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
if ! make -s wiring >"$tmp/run.log" 2>&1; then
	echo "the wiring check fails without a mutation (see $tmp/run.log)"
	exit 2
fi

mutant "auto follows ETSI energy on every plan" \
	's/return plan_regd == TXPWR_LMT_ETSI \? RTW_EDCCA_MODE_ETSI : RTW_EDCCA_MODE_NORMAL;/return RTW_EDCCA_MODE_ETSI;/'
mutant "auto follows ETSI energy on every plan but an ETSI one" \
	's/plan_regd == TXPWR_LMT_ETSI/plan_regd != TXPWR_LMT_ETSI/'
mutant "auto is not read: it falls to the value no setting names" \
	's/\tif \(user == RTW_EDCCA_MODE_AUTO\)\n\t\treturn plan_regd == TXPWR_LMT_ETSI \? RTW_EDCCA_MODE_ETSI : RTW_EDCCA_MODE_NORMAL;\n//'
mutant "normal and the values outside the setting read as ETSI" \
	's/\n\treturn RTW_EDCCA_MODE_NORMAL;/\n\treturn RTW_EDCCA_MODE_ETSI;/'
mutant "the ETSI setting reads as normal" \
	's/\tif \(user == RTW_EDCCA_MODE_ETSI\)\n\t\treturn RTW_EDCCA_MODE_ETSI;/\tif (user == RTW_EDCCA_MODE_ETSI)\n\t\treturn RTW_EDCCA_MODE_NORMAL;/'

# The plan value the header fixes against the enum the driver builds from.
regd_mutant "the plan enum moved under the header" \
	's/TXPWR_LMT_ETSI = 3,/TXPWR_LMT_ETSI = 4,/'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
