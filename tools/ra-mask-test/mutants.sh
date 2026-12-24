#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: change one rule at a time in a scratch copy
# of the header, rebuild, and require the test run to fail. A mutant that
# survives means that rule is not tested; a pattern that no longer matches the
# file is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_ra_mask.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the failure line of main.c's CHECK, or a
# sanitizer's report (the test is built with -fsanitize)
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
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
	# a changed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# The scratch copy must pass before any rule is changed: a harness that
# fails by itself would report every mutant killed.
rm -rf "$tmp" && mkdir "$tmp" || exit 2
cp "$inc/$file" "$tmp"/
if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 || ! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "the unchanged header fails its tests (see $tmp/)"
	exit 2
fi

# the layout
mutant "the legacy rates of 2.4 GHz start at 6 Mb/s" \
	's/\{ 10, 20, 55, 110, 60,/{ 60, 20, 55, 110, 10,/'
mutant "a legacy rate is found by the bit's index, not the band's rate" \
	's/bit = rtw_ra_mask_legacy_bit\(rates\[i\]\);/bit = i;/'
mutant "a LEGACY bit the band has no rate for is read" \
	's/for \(i = 0; i < n_rates && i < 32; i\+\+\)/for (i = 0; i < 32; i++)/'
mutant "a legacy rate the layout has no bit for gets bit 0" \
	's/\t\tif \(bit >= 0\)\n\t\t\tleg \|= \(u64\)1 << bit;/\t\tleg |= (u64)1 << (bit < 0 ? 0 : bit);/'
mutant "the HT MCS start at bit 0" \
	's/ht \|= \(u64\)ht_mcs\[i\] << \(RTW_RA_MASK_MCS_SHIFT \+ 8 \* i\);/ht |= (u64)ht_mcs[i] << (8 * i);/'
mutant "HT MCS 32 and up are read" \
	's/i < n_ht && i < RTW_RA_MASK_HT_BYTES/i < n_ht \&\& i < RTW_RA_MASK_HT_BYTES + 1/'
mutant "a VHT stream is eight bits wide" \
	's/<< \(RTW_RA_MASK_MCS_SHIFT \+ 10 \* i\)/<< (RTW_RA_MASK_MCS_SHIFT + 8 * i)/'
mutant "the bits above MCS 9 of a VHT stream are read" \
	's/\(vht_mcs\[i\] & 0x3ff\)/vht_mcs[i]/'
mutant "a fifth VHT stream is read" \
	's/i < n_vht && i < RTW_RA_MASK_VHT_NSS/i < n_vht \&\& i <= RTW_RA_MASK_VHT_NSS/'
mutant "the VHT half of a band has no legacy rate" \
	's/b->vht = leg \| vht;/b->vht = vht;/'
mutant "the HT half of a band has no legacy rate" \
	's/b->ht = leg \| ht;/b->ht = ht;/'
mutant "the HT half of a band takes the VHT rates" \
	's/b->ht = leg \| ht;/b->ht = leg | vht;/'
mutant "the guard interval asked for is not kept" \
	's/b->lgi = lgi \? 1 : 0;/b->lgi = 0;/'
mutant "the guard interval is kept as given" \
	's/b->lgi = lgi \? 1 : 0;/b->lgi = lgi;/'

# the refusals
mutant "a request with no rate at all is taken" \
	's/\tif \(!\(leg \| ht \| vht\)\)\n\t\treturn -1;\n//'
mutant "a request of one family on a band with VHT is refused" \
	's/if \(!\(leg \| ht \| vht\)\)/if (!(leg | ht) || (vht_band \&\& !(leg | vht)))/'
mutant "a request without an HT MCS or a legacy rate is refused" \
	's/if \(!\(leg \| ht \| vht\)\)/if (!(leg | ht))/'
mutant "a request without a VHT rate or a legacy rate is refused" \
	's/if \(!\(leg \| ht \| vht\)\)/if (!(leg | vht))/'
mutant "a band without VHT reads the request's VHT words" \
	's/\tif \(!vht_band\)\n\t\tvht = rtw_ra_mask_ht_to_vht\(ht\);\n/\tif (!vht_band)\n\t\tvht |= rtw_ra_mask_ht_to_vht(ht);\n/'
mutant "a VHT peer on a band without VHT gets the legacy rates alone" \
	's/\tif \(!vht_band\)\n\t\tvht = rtw_ra_mask_ht_to_vht\(ht\);\n//'
mutant "a band with VHT maps the HT request too" \
	's/\tif \(!vht_band\)\n\t\tvht = rtw_ra_mask_ht_to_vht\(ht\);/\tif (1)\n\t\tvht = rtw_ra_mask_ht_to_vht(ht);/'
mutant "VHT MCS 8 and 9 do not follow MCS 7" \
	's/\t\tif \(mcs & 0x80\)\n\t\t\tmcs \|= 0x300;\n//'
mutant "VHT MCS 8 and 9 follow MCS 0" \
	's/if \(mcs & 0x80\)/if (mcs \& 0x01)/'
mutant "VHT MCS 8 and 9 follow MCS 7 always" \
	's/if \(mcs & 0x80\)\n\t\t\tmcs \|= 0x300;/mcs |= 0x300;/'
mutant "an HT stream lands on the VHT stream after it" \
	's/vht \|= mcs << \(RTW_RA_MASK_MCS_SHIFT \+ 10 \* s\);/vht |= mcs << (RTW_RA_MASK_MCS_SHIFT + 10 * s + 10);/'
mutant "an HT stream is read eight bits off" \
	's/mcs = \(ht >> \(RTW_RA_MASK_MCS_SHIFT \+ 8 \* s\)\) & 0xff;/mcs = (ht >> (RTW_RA_MASK_MCS_SHIFT + 8 * s + 8)) \& 0xff;/'
mutant "the fourth HT stream is not mapped" \
	's/for \(s = 0; s < RTW_RA_MASK_HT_BYTES; s\+\+\)/for (s = 0; s < RTW_RA_MASK_HT_BYTES - 1; s++)/'
mutant "a refused request still writes the band" \
	's/(\tif \(!\(leg \| ht \| vht\)\)\n\t\treturn -1;\n)(\tb->ht = leg \| ht;\n)/$2$1/'

# what takes a rate away
mutant "a guard interval asked for cuts nothing" \
	's/if \(gi \|\| \(legacy & all\) != all\)/if ((legacy \& all) != all)/'
mutant "a legacy rate fewer cuts nothing" \
	's/if \(gi \|\| \(legacy & all\) != all\)/if (gi)/'
mutant "the legacy rates are counted from 1" \
	's/\(\(u32\)1 << n_rates\) - 1;/((u32)1 << (n_rates - 1)) - 1;/'
mutant "32 legacy rates shift past the word" \
	's/n_rates >= 32 \? 0xffffffff :/n_rates > 32 ? 0xffffffff :/'
mutant "an HT MCS fewer cuts nothing" \
	's/if \(\(ht_mcs\[i\] & ht_rx\[i\]\) != ht_rx\[i\]\)/if (0)/'
mutant "the HT MCS beyond the receive mask are asked for" \
	's/if \(\(ht_mcs\[i\] & ht_rx\[i\]\) != ht_rx\[i\]\)/if (ht_mcs[i] != 0xff)/'
mutant "a VHT rate fewer cuts nothing" \
	's/if \(\(vht_mcs\[i\] & want\) != want\)/if (0)/'
mutant "a band without VHT reads the VHT words" \
	's/for \(i = 0; vht_band && i < n_vht/for (i = 0; i < n_vht/'
mutant "the map's MCS 0-8 is read as MCS 0-9" \
	's/\{ 0x0ff, 0x1ff, 0x3ff, 0 \}/{ 0x0ff, 0x3ff, 0x3ff, 0 }/'
mutant "the map's MCS 0-7 is read as MCS 0-8" \
	's/\{ 0x0ff, 0x1ff, 0x3ff, 0 \}/{ 0x1ff, 0x1ff, 0x3ff, 0 }/'
mutant "a stream the map gives no rate asks for every rate" \
	's/\{ 0x0ff, 0x1ff, 0x3ff, 0 \}/{ 0x0ff, 0x1ff, 0x3ff, 0x3ff }/'
mutant "the map is read a stream too far" \
	's/vht_rates\[\(vht_tx_map >> \(2 \* i\)\) & 3\]/vht_rates[(vht_tx_map >> (2 * i + 2)) \& 3]/'

# the mask applied to a peer

mutant "a mask not in force is applied" \
	's/if \(!m->set \|\| band < 0 \|\| band >= RTW_RA_MASK_BANDS\)\n\t\treturn peer;/if (band < 0 || band >= RTW_RA_MASK_BANDS)\n\t\treturn peer;/'
mutant "a band past the last is read" \
	's/band >= RTW_RA_MASK_BANDS\)\n\t\treturn peer;/band > RTW_RA_MASK_BANDS)\n\t\treturn peer;/'
mutant "a negative band is read" \
	's/if \(!m->set \|\| band < 0 \|\| band >= RTW_RA_MASK_BANDS\)\n\t\treturn peer;/if (!m->set || band >= RTW_RA_MASK_BANDS)\n\t\treturn peer;/'
mutant "a VHT peer gets the HT half" \
	's/r = peer & \(vht \? m->band\[band\].vht : m->band\[band\].ht\);/r = peer \& m->band[band].ht;/'
mutant "a peer without VHT gets the VHT half" \
	's/r = peer & \(vht \? m->band\[band\].vht : m->band\[band\].ht\);/r = peer \& m->band[band].vht;/'
mutant "the user's mask replaces the peer's" \
	's/r = peer & \(vht \?/r = 0 | (vht ?/'
mutant "a peer left with no rate gets the empty mask" \
	's/return r \? r : peer;/return r;/'
mutant "a peer left with no rate gets every rate the user asked for" \
	's/return r \? r : peer;/return r ? r : (vht ? m->band[band].vht : m->band[band].ht);/'

# the guard interval
mutant "the long guard interval is not applied" \
	's/return peer_sgi && !m->band\[band\].lgi;/return peer_sgi;/'
mutant "the short guard interval goes to a peer without it" \
	's/return peer_sgi && !m->band\[band\].lgi;/return !m->band[band].lgi;/'
mutant "the guard interval of a mask not in force is applied" \
	's/if \(!m->set \|\| band < 0 \|\| band >= RTW_RA_MASK_BANDS\)\n\t\treturn peer_sgi;/if (band < 0 || band >= RTW_RA_MASK_BANDS)\n\t\treturn peer_sgi;/'
mutant "the guard interval of a band out of range is read" \
	's/band < 0 \|\| band >= RTW_RA_MASK_BANDS\)\n\t\treturn peer_sgi;/band < 0 || band > RTW_RA_MASK_BANDS)\n\t\treturn peer_sgi;/'

# the guard on the cut by signal level
mutant "the cut by level may empty a user's mask" \
	's/if \(user_cut && !after\)\n\t\treturn before;/if (0)\n\t\treturn before;/'
mutant "the cut by level is dropped without a user's cut" \
	's/if \(user_cut && !after\)/if (!after)/'
mutant "the cut by level is dropped whenever the user has cut" \
	's/if \(user_cut && !after\)/if (user_cut)/'

rm -rf "$tmp"
mv_summary
