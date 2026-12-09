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
file=rtw_pmksa.h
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

# The scratch copy must pass before any rule is removed: a harness that
# fails by itself would report every mutant killed.
rm -rf "$tmp" && mkdir "$tmp" || exit 2
cp "$inc/$file" "$tmp"/
if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || ! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "the scratch copy fails with no rule removed (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "an entry not in use is found for its BSSID" \
	's/if \(list\[i\]\.bUsed && !memcmp\(list\[i\]\.Bssid, bssid, sizeof\(list\[i\]\.Bssid\)\)\)/if (!memcmp(list[i].Bssid, bssid, sizeof(list[i].Bssid)))/'
mutant "a BSSID the cache has takes a new entry" \
	's/int i = rtw_pmksa_find\(list, bssid\);\n\n\tif \(i < 0\) \{/int i = -1;\n\n\tif (i < 0) {/'
mutant "half of the BSSID names the entry" \
	's/!memcmp\(list\[i\]\.Bssid, bssid, sizeof\(list\[i\]\.Bssid\)\)/!memcmp(list[i].Bssid, bssid, 3)/'
mutant "the last entry is not looked at" \
	's/(rtw_pmksa_find\(const[\s\S]*?)for \(i = 0; i < NUM_PMKID_CACHE; i\+\+\)/$1for (i = 0; i < NUM_PMKID_CACHE - 1; i++)/'
mutant "the search runs past the last entry" \
	's/(rtw_pmksa_find\(const[\s\S]*?)for \(i = 0; i < NUM_PMKID_CACHE; i\+\+\)/$1for (i = 0; i <= NUM_PMKID_CACHE; i++)/'
mutant "a free entry is not taken before one in use" \
	's/\t\tif \(!list\[i\]\.bUsed\)\n\t\t\treturn i;\n//'
mutant "the last entry is not offered" \
	's/(rtw_pmksa_slot\(const[\s\S]*?)for \(i = 0; i < NUM_PMKID_CACHE; i\+\+\)/$1for (i = 0; i < NUM_PMKID_CACHE - 1; i++)/'
mutant "the newest entry is given up" \
	's/if \(clock - list\[i\]\.stamp > clock - list\[oldest\]\.stamp\)/if (clock - list[i].stamp < clock - list[oldest].stamp)/'
mutant "the age is the stamp, not its distance from the clock (wrong across a wrap)" \
	's/if \(clock - list\[i\]\.stamp > clock - list\[oldest\]\.stamp\)/if (list[i].stamp < list[oldest].stamp)/'
mutant "the first entry is always given up" \
	's/\t\tif \(clock - list\[i\]\.stamp > clock - list\[oldest\]\.stamp\)\n\t\t\toldest = i;\n//'
mutant "a new entry does not get its BSSID" \
	's/\t\tmemcpy\(list\[i\]\.Bssid, bssid, sizeof\(list\[i\]\.Bssid\)\);\n//'
mutant "the PMKID is not written" \
	's/\tmemcpy\(list\[i\]\.PMKID, pmkid, sizeof\(list\[i\]\.PMKID\)\);\n//'
mutant "the entry is not marked in use" \
	's/\tlist\[i\]\.bUsed = 1;\n//'
mutant "the entry is not stamped" \
	's/\tlist\[i\]\.stamp = \+\+\*clock;\n//'
mutant "the clock does not move" \
	's/list\[i\]\.stamp = \+\+\*clock;/list[i].stamp = *clock;/'
mutant "a removal leaves the entry in use" \
	's/\tif \(i >= 0\)\n\t\tmemset\(&list\[i\], 0, sizeof\(list\[i\]\)\);\n//'
mutant "a removal answers no entry" \
	's/(memset\(&list\[i\], 0, sizeof\(list\[i\]\)\);\n)\treturn i;/$1\treturn -1;/'
mutant "a flush leaves the last entry" \
	's/memset\(list, 0, sizeof\(\*list\) \* NUM_PMKID_CACHE\);/memset(list, 0, sizeof(*list) * (NUM_PMKID_CACHE - 1));/'
mutant "a flush leaves the clock" \
	's/\t\*clock = 0;\n//'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
