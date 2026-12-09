#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header, rebuild, and require the test run to fail. A mutant
# that survives means that rule is not tested; a pattern that no longer
# matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_txpwr_user.h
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
	# a removed rule may leave a variable unused: warnings are not the point here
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


mutant "dBm to steps rounds toward zero below zero" \
	's/return v >= 0 \? v \/ 100 : -\(\(-v \+ 99\) \/ 100\);/return v \/ 100;/'
mutant "dBm to steps ignores the steps per dB" \
	's/s32 v = mbm \* pdbm;/s32 v = mbm;/'
mutant "steps to mBm ignores the steps per dB" \
	's/return steps \* 100 \/ pdbm;/return steps * 100;/'
mutant "the table's power ignores the regulatory limit" \
	's/s32 table = \(by_rate < limit \? by_rate : limit\)/s32 table = (by_rate)/'
mutant "the table's power is the regulatory limit" \
	's/s32 table = \(by_rate < limit \? by_rate : limit\)/s32 table = (limit)/'
mutant "an automatic power loses the default's steps" \
	's/ \+ RTW_TXPWR_AUTO_BOOST;/;/'
mutant "a request in dBm is mapped without a base power" \
	's/if \(u->type == RTW_TXPWR_AUTO \|\| !has_base\)/if (u->type == RTW_TXPWR_AUTO)/'
mutant "an automatic request is mapped as a fixed one" \
	's/if \(u->type == RTW_TXPWR_AUTO \|\| !has_base\)/if (!has_base)/'
mutant "the power asked for is not taken relative to the base" \
	's/cap = rtw_txpwr_mbm_to_steps\(u->mbm, pdbm\) - base;/cap = rtw_txpwr_mbm_to_steps(u->mbm, pdbm);/'
mutant "a limit request raises a rate to the limit asked for" \
	's/off = cap < table \? cap : table;/off = cap;/'
mutant "a limit request is ignored" \
	's/off = cap < table \? cap : table;/off = table;/'
mutant "a fixed request ignores the regulatory limit" \
	's/off = cap < limit \? cap : limit;/off = cap;/'
mutant "a fixed request keeps the table's power" \
	's/off = cap < limit \? cap : limit;/off = cap < table ? cap : table;/'
mutant "a limit request is a fixed one" \
	's/if \(u->type == RTW_TXPWR_LIMITED\)/if (0)/'
mutant "an offset is not bounded above" \
	's/\tif \(off > RTW_TXPWR_OFFSET_MAX\)\n\t\toff = RTW_TXPWR_OFFSET_MAX;\n//'
mutant "an offset is not bounded below" \
	's/\tif \(off < -RTW_TXPWR_OFFSET_MAX\)\n\t\toff = -RTW_TXPWR_OFFSET_MAX;\n//'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
