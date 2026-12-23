#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the counts' conditions one way at a
# time in a scratch copy of core/rtw_mlme_ext.c, rebuild, and require the
# test run to fail. A mutant that survives means that part of the rule is
# not tested; a pattern that no longer matches the source is an error too,
# so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
fail=0 total=0

mutant() {
	name=$1 subst=$2 file=rtw_mlme_ext.c
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$core"/rtw_mlme_ext.c "$core"/rtw_ieee80211.c "$core"/rtw_mlme.c "$core"/rtw_wlan_util.c "$tmp"/ || exit 2
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$core/$file" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	# a removed condition may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$inc" CORE="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if "$tmp/t" >"$tmp/run.log" 2>&1; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name ($(grep -m1 '^FAIL' "$tmp/run.log"))"
	fi
}

mutant "an AP's scan counts a 40 MHz intolerant BSS, as before" \
	's/\(\(pHT_caps->u\.HT_cap_element\.HT_caps_info & BIT\(14\)\) && !MLME_IS_AP\(padapter\)\)/(pHT_caps->u.HT_cap_element.HT_caps_info \& BIT(14))/'
mutant "only an AP's scan counts a 40 MHz intolerant BSS" \
	's/(HT_caps_info & BIT\(14\)\)) && !MLME_IS_AP\(padapter\)/$1 \&\& MLME_IS_AP(padapter)/'
mutant "only a station's scan counts a 40 MHz intolerant BSS" \
	's/(HT_caps_info & BIT\(14\)\)) && !MLME_IS_AP\(padapter\)/$1 \&\& MLME_IS_STA(padapter)/'
mutant "a BSS is counted as intolerant without the bit" \
	's/\(\(pHT_caps->u\.HT_cap_element\.HT_caps_info & BIT\(14\)\) && /((1) \&\& /'
mutant "an AP's scan counts a BSS without HT, as before" \
	's/\tif \(!MLME_IS_AP\(padapter\)\)\n(\t+pmlmepriv->num_sta_no_ht\+\+;)/\tif (1)\n$1/'
mutant "an HT element too short for its capabilities counts as HT" \
	's/if \(p && len >= 2\) \{\n(\t+struct HT_caps_element\t*\*pHT_caps;)/if (p) {\n$1/'
mutant "the scan counts without wifi_spec" \
	's/if \(\(pregistrypriv->wifi_spec == 1\) && \(_FALSE == pmlmeinfo->bwmode_updated\)\)/if (_FALSE == pmlmeinfo->bwmode_updated)/'
mutant "the scan counts after the width is updated" \
	's/if \(\(pregistrypriv->wifi_spec == 1\) && \(_FALSE == pmlmeinfo->bwmode_updated\)\)/if (pregistrypriv->wifi_spec == 1)/'

echo "$((total - fail)) of $total mutants killed"
rm -rf "$tmp"
[ "$fail" -eq 0 ]
