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
file=rtw_rx_reorder.h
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

mutant "a stale frame is judged by the window like any other" \
	's/\tif \(stale\)\n\t\treturn RTW_RX_WIN_STALE;\n\tif \(ahead == 0\)/\tif (ahead == 0)/'
mutant "a stale frame gives a window without a start its start" \
	's/\t\tif \(stale\)\n\t\t\treturn RTW_RX_WIN_STALE;\n\t\t\*start = seq;/\t\t*start = seq;/'
mutant "a stale frame behind the window is called stale, not old" \
	's/(\tahead = \(u16\)\(seq - \*start\) & 0xfff;\n)(\tif \(ahead >= 0x800\)\n\t\treturn RTW_RX_WIN_OLD;\n)(\tif \(stale\)\n\t\treturn RTW_RX_WIN_STALE;\n)/$1$3$2/'
mutant "a frame behind the window is queued" \
	's/\tif \(ahead >= 0x800\)\n\t\treturn RTW_RX_WIN_OLD;\n//'
mutant "behind reaches one number less far" \
	's/if \(ahead >= 0x800\)/if (ahead > 0x800)/'
mutant "the frame at the start does not move it" \
	's/\t\t\*start = \(u16\)\(\*start \+ 1\) & 0xfff;\n//'
mutant "the start moves on past 4095" \
	's/\*start = \(u16\)\(\*start \+ 1\) & 0xfff;/*start = (u16)(*start + 1);/'
mutant "the last number of the window moves it" \
	's/if \(ahead >= size\)/if (ahead >= size - 1)/'
mutant "the first number beyond the window waits in it" \
	's/if \(ahead >= size\)/if (ahead > size)/'
mutant "a frame beyond the end leaves the window where it was" \
	's/\t\t\*start = \(u16\)\(seq \+ 1 - size\) & 0xfff;\n//'
mutant "a moved window ends one number before the frame" \
	's/\*start = \(u16\)\(seq \+ 1 - size\) & 0xfff;/*start = (u16)(seq - size) & 0xfff;/'
mutant "a moved window is not folded into 12 bits" \
	's/\*start = \(u16\)\(seq \+ 1 - size\) & 0xfff;/*start = (u16)(seq + 1 - size);/'
mutant "the first frame does not place the window" \
	's/\t\t\*start = seq;\n//'
mutant "the distance is not folded into 12 bits" \
	's/ahead = \(u16\)\(seq - \*start\) & 0xfff;/ahead = (u16)(seq - *start);/'

rm -rf "$tmp"
echo "mutants: $((total - fail)) of $total killed"
[ "$fail" = 0 ]
