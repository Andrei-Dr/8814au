#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: change one rule at a time in a scratch copy
# of the header, rebuild, and require the test run to fail (a failed check or
# a sanitizer report). A mutant that survives means that rule is not tested;
# a pattern that no longer matches the header is an error too, so this list
# cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
tmp=mutant.tmp
iters=${MUTANT_ITERS:-20000}
H=rtw_mgnt_agg.h
fail=0 total=0

mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" && cp "$inc/$H" "$tmp"/ || exit 2
	perl -0pi -e "$subst" "$tmp/$H"
	if cmp -s "$inc/$H" "$tmp/$H"; then
		echo "STALE    $name: the pattern does not match $H"
		fail=$((fail + 1))
		return
	fi
	# a changed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if sh -c '"$0" "$1" >"$2" 2>&1' "$tmp/t" "$iters" "$tmp/run.log" 2>/dev/null; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

mutant "offsets not rounded to 8 bytes" \
	's/return \(v \+ 7\) & ~\(u32\)7;/return v;/'
mutant "second frame counted without its descriptor" \
	's/rtw_mgnt_agg_rnd8\(first_off \+ len\) \+ desc \+ len\) <= size/rtw_mgnt_agg_rnd8(first_off + len) + len) <= size/'
mutant "first packet end taken from the unrounded tail" \
	's/l->bulk_end = \(rtw_mgnt_agg_rnd8\(l->tail\) \/ bulk \+ 1\) \* bulk;/l->bulk_end = (l->tail \/ bulk + 1) * bulk;/'
mutant "first descriptor counted in its packet" \
	's/l->tail = first_off \+ len;\n\tl->desc_cnt = 0;/l->tail = first_off + len;\n\tl->desc_cnt = 1;/'
mutant "first packet ends where it starts" \
	's/l->bulk_end = \(rtw_mgnt_agg_rnd8\(l->tail\) \/ bulk \+ 1\) \* bulk;/l->bulk_end = (rtw_mgnt_agg_rnd8(l->tail) \/ bulk) * bulk;/'
mutant "further frame fits without its descriptor" \
	's/rtw_mgnt_agg_layout_next\(l\) \+ desc \+ len\) <= size/rtw_mgnt_agg_layout_next(l) + len) <= size/'
mutant "frame added without its descriptor" \
	's/l->tail = rtw_mgnt_agg_layout_next\(l\) \+ desc \+ len;/l->tail = rtw_mgnt_agg_layout_next(l) + len;/'
mutant "one frame more than the transfer may carry" \
	's/if \(frames >= max_frames\)/if (frames > max_frames)/'
mutant "descriptor at the packet end counted in the packet before" \
	's/if \(next < l->bulk_end\) \{/if (next <= l->bulk_end) {/'
mutant "one descriptor more than a packet may start" \
	's/if \(\+\+l->desc_cnt == desc_per_pkt\)/if (++l->desc_cnt > desc_per_pkt)/'
mutant "descriptor count kept across packets" \
	's/\} else \{\n\t\tl->desc_cnt = 0;/} else {/'
mutant "later packet ends where it starts" \
	's/l->bulk_end = \(next \/ bulk \+ 1\) \* bulk;/l->bulk_end = (next \/ bulk) * bulk;/'
mutant "transfer within one frame's room counted as backlog" \
	's/return tail > one \? tail - one : 0;/return tail - one;/'
mutant "shared transfers add nothing to the backlog" \
	's/return tail > one \? tail - one : 0;/return 0;/'
mutant "backlog one byte past its bound" \
	's/return over >= free \* one;/return over > free * one;/'
mutant "queue wakes one buffer early" \
	's/return free >= wake && over <= \(free - wake\) \* one;/return free + 1 >= wake \&\& over <= (free - wake) * one;/'
mutant "queue wakes at the bound" \
	's/over <= \(free - wake\) \* one;/over <= free * one;/'
mutant "queue wakes one byte late" \
	's/over <= \(free - wake\) \* one;/over < (free - wake) * one;/'

echo "mutants: $total run, $fail not killed"
[ "$fail" -eq 0 ]
