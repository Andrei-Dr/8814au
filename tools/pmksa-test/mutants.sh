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

mutant "the index after the last entry is one past the cache" \
	's/return index % NUM_PMKID_CACHE;/return index;/'
mutant "the index goes around one entry early" \
	's/return index % NUM_PMKID_CACHE;/return index % (NUM_PMKID_CACHE - 1);/'
mutant "an index that names no entry is followed" \
	's/i = rtw_pmksa_entry\(\*next\);/i = *next;/'
mutant "a rewritten last entry leaves the index one past the cache" \
	's/\*next = rtw_pmksa_entry\(i \+ 1\);/*next = i + 1;/'
mutant "the index does not move" \
	's/\t\*next = rtw_pmksa_entry\(i \+ 1\);\n//'
mutant "the index stays on the entry written" \
	's/\*next = rtw_pmksa_entry\(i \+ 1\);/*next = rtw_pmksa_entry(i);/'
mutant "a BSSID the cache has takes a new entry" \
	's/if \(!memcmp\(list\[i\]\.Bssid, bssid, sizeof\(list\[i\]\.Bssid\)\)\)\n\t\t\tbreak;/if (0)\n\t\t\tbreak;/'
mutant "the last entry is not looked at" \
	's/for \(i = 0; i < NUM_PMKID_CACHE; i\+\+\)/for (i = 0; i < NUM_PMKID_CACHE - 1; i++)/'
mutant "the search runs past the last entry" \
	's/for \(i = 0; i < NUM_PMKID_CACHE; i\+\+\)/for (i = 0; i <= NUM_PMKID_CACHE; i++)/'
mutant "a new entry does not get its BSSID" \
	's/\t\tmemcpy\(list\[i\]\.Bssid, bssid, sizeof\(list\[i\]\.Bssid\)\);\n//'
mutant "the PMKID is not written" \
	's/\tmemcpy\(list\[i\]\.PMKID, pmkid, sizeof\(list\[i\]\.PMKID\)\);\n//'
mutant "the entry is not marked in use" \
	's/\tlist\[i\]\.bUsed = 1;\n//'
mutant "half of the BSSID names the entry" \
	's/if \(!memcmp\(list\[i\]\.Bssid, bssid, sizeof\(list\[i\]\.Bssid\)\)\)/if (!memcmp(list[i].Bssid, bssid, 3))/'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
