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
file=rtw_join_width.h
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


mutant "the option off still waits narrow" \
	's/return option && ess_sta && alone && bw != RTW_JOIN_BW_20;/return ess_sta \&\& alone \&\& bw != RTW_JOIN_BW_20;/'
mutant "an ad hoc join waits narrow" \
	's/return option && ess_sta && alone && bw != RTW_JOIN_BW_20;/return option \&\& alone \&\& bw != RTW_JOIN_BW_20;/'
mutant "a join beside another interface waits narrow" \
	's/return option && ess_sta && alone && bw != RTW_JOIN_BW_20;/return option \&\& ess_sta \&\& bw != RTW_JOIN_BW_20;/'
mutant "a join to a 20 MHz AP waits for a widening" \
	's/return option && ess_sta && alone && bw != RTW_JOIN_BW_20;/return option \&\& ess_sta \&\& alone;/'
mutant "only an 80 MHz AP is waited for narrow" \
	's/bw != RTW_JOIN_BW_20;/bw > 1;/'
mutant "no join ever waits narrow" \
	's/return narrow \? RTW_JOIN_NARROW : RTW_JOIN_WIDE;/return RTW_JOIN_WIDE;/'
mutant "every join waits narrow" \
	's/return narrow \? RTW_JOIN_NARROW : RTW_JOIN_WIDE;/return RTW_JOIN_NARROW;/'
mutant "the beacon of a narrow join starts the authentication at once" \
	's/\tcase RTW_JOIN_NARROW:\n\t\t\*state = RTW_JOIN_WIDENING;\n\t\treturn RTW_JOIN_BCN_WIDEN;\n//'
mutant "the first beacon does not note that the widening is queued" \
	's/\t\t\*state = RTW_JOIN_WIDENING;\n\t\treturn RTW_JOIN_BCN_WIDEN;/\t\treturn RTW_JOIN_BCN_WIDEN;/'
mutant "every beacon queues another widening" \
	's/\tcase RTW_JOIN_WIDENING:\n\t\treturn RTW_JOIN_BCN_NONE;/\tcase RTW_JOIN_WIDENING:\n\t\treturn RTW_JOIN_BCN_WIDEN;/'
mutant "a beacon during the widening starts the authentication" \
	's/\tcase RTW_JOIN_WIDENING:\n\t\treturn RTW_JOIN_BCN_NONE;\n//'
mutant "a widening that was not queued is still waited for" \
	's/\tif \(\*state == RTW_JOIN_WIDENING\)\n\t\t\*state = RTW_JOIN_NARROW;/\t;/'
mutant "a failed queue sends any join back to waiting narrow" \
	's/\tif \(\*state == RTW_JOIN_WIDENING\)\n\t\t\*state = RTW_JOIN_NARROW;/\t*state = RTW_JOIN_NARROW;/'
mutant "a stale step widens a join that has no beacon yet" \
	's/return state == RTW_JOIN_WIDENING && waiting;/return state != RTW_JOIN_WIDE \&\& waiting;/'
mutant "a step widens a join that is over" \
	's/return state == RTW_JOIN_WIDENING && waiting;/return state == RTW_JOIN_WIDENING;/'
mutant "a step tunes a join that is wide already" \
	's/return state == RTW_JOIN_WIDENING && waiting;/return waiting;/'
mutant "the queued step never widens" \
	's/return state == RTW_JOIN_WIDENING && waiting;/return 0;/'
mutant "the widening leaves the join marked as widening" \
	's/\t\*state = RTW_JOIN_WIDE;\n\treturn still_waiting;/\treturn still_waiting;/'
mutant "the authentication starts for a join that ended during the widening" \
	's/\t\*state = RTW_JOIN_WIDE;\n\treturn still_waiting;/\t*state = RTW_JOIN_WIDE;\n\treturn 1;/'
mutant "the authentication never starts after a widening" \
	's/\t\*state = RTW_JOIN_WIDE;\n\treturn still_waiting;/\t*state = RTW_JOIN_WIDE;\n\treturn 0;/'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
