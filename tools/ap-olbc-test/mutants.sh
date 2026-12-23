#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header, rebuild, and require the test run to fail. A mutant
# that survives means that rule is not tested; a pattern that no longer
# matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file | the file
# (the header when none is named, or rtw_ap.c).
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
core=${CORE:-../../core}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:137 prints
# "FAIL <file>:<line>: <check>"); the extraction's "found N times, not once"
# (Makefile:40) is a build that failed; the test is built with -fsanitize
# (Makefile:23), but no mutant here takes out a bound or a free, so a
# sanitizer report alone is no kill
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2 file=${3:-rtw_ap_olbc.h}
	orig=$inc/$file
	[ "$file" = rtw_ap.c ] && orig=$core/$file
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc"/rtw_ap_olbc.h "$core"/rtw_ap.c "$tmp"/ || exit 2
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$orig" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" CORE="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the unchanged scratch copy must pass, or every mutant would look killed
rm -rf "$tmp" && mkdir "$tmp" || exit 2
cp "$inc"/rtw_ap_olbc.h "$core"/rtw_ap.c "$tmp"/ || exit 2
if ! make -s OUT="$tmp/t" INC="$tmp" CORE="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 ||
	! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "the hold never runs out" \
	's/if \(h->seen && rtw_get_passing_time_ms/if (0 && h->seen && rtw_get_passing_time_ms/'
mutant "the hold runs one millisecond longer" \
	's/rtw_get_passing_time_ms\(h->newest\) >= RTW_AP_LEGACY_BSS_HOLD_MS/rtw_get_passing_time_ms(h->newest) > RTW_AP_LEGACY_BSS_HOLD_MS/'
mutant "a hold that ran out is not let go, only answered no once" \
	's/\t\th->seen = 0;\n\treturn h->seen;/\t\treturn 0;\n\treturn h->seen;/'
mutant "a rescan that sees the BSS again does not extend the hold" \
	's/if \(!h->seen \|\| rtw_time_after\(last_scanned, h->newest\)\)/if (!h->seen)/'
mutant "an older entry takes the newest sighting back" \
	's/if \(!h->seen \|\| rtw_time_after\(last_scanned, h->newest\)\)/if (1)/'
mutant "the older of two sightings is kept" \
	's/rtw_time_after\(last_scanned, h->newest\)/rtw_time_after(h->newest, last_scanned)/'
mutant "a sighting does not hold" \
	's/\th->seen = 1;\n//'
mutant "a start keeps the last run's sighting" \
	's/(rtw_legacy_bss_hold_clear\(struct rtw_legacy_bss_hold \*h\)\n\{\n)\th->seen = 0;\n/$1/'
mutant "the hold is the scan interval alone" \
	's/\(RTW_AP_OBSS_TRANS_DELAY_FACTOR \* RTW_AP_OBSS_TRIGGER_SCAN_INTERVAL_S \* 1000U\)/(RTW_AP_OBSS_TRIGGER_SCAN_INTERVAL_S * 1000U)/'
mutant "the factor is not 5" \
	's/#define RTW_AP_OBSS_TRANS_DELAY_FACTOR 5U/#define RTW_AP_OBSS_TRANS_DELAY_FACTOR 4U/'
mutant "the interval is not 300 s" \
	's/#define RTW_AP_OBSS_TRIGGER_SCAN_INTERVAL_S 300U/#define RTW_AP_OBSS_TRIGGER_SCAN_INTERVAL_S 299U/'

# what a check makes of the hold (rtw_ap_legacy_bss_update())
mutant "the flags are set by a sighting and never let go, as before" \
	's/\tATOMIC_SET\(&pmlmepriv->olbc, held \? _TRUE : _FALSE\);\n\tATOMIC_SET\(&pmlmepriv->olbc_ht, held \? _TRUE : _FALSE\);\n/\tif (held) {\n\t\tATOMIC_SET(\&pmlmepriv->olbc, _TRUE);\n\t\tATOMIC_SET(\&pmlmepriv->olbc_ht, _TRUE);\n\t}\n/' rtw_ap.c
mutant "olbc_ht is not let go" \
	's/\tATOMIC_SET\(&pmlmepriv->olbc_ht, held \? _TRUE : _FALSE\);\n//' rtw_ap.c
mutant "the operation mode keeps the legacy BSS when the flags let go" \
	's/\tif \(released\)\n\t\trtw_ht_operation_update\(padapter\);\n//' rtw_ap.c
mutant "the operation mode is worked out again at every check" \
	's/\tif \(released\)\n\t\trtw_ht_operation_update/\tif (1)\n\t\trtw_ht_operation_update/' rtw_ap.c
mutant "the operation mode is worked out before the flags let go" \
	's/(\tATOMIC_SET\(&pmlmepriv->olbc, held \? _TRUE : _FALSE\);\n\tATOMIC_SET\(&pmlmepriv->olbc_ht, held \? _TRUE : _FALSE\);\n)(#ifdef CONFIG_80211N_HT\n\tif \(released\)\n\t\trtw_ht_operation_update\(padapter\);\n#endif\n)/$2$1/' rtw_ap.c
mutant "with wifi_spec the hold clears the vendor's flags" \
	's/\tif \(padapter->registrypriv.wifi_spec\) \{\n\t\tif \(sighted\) \{/\tif (0) {\n\t\tif (sighted) {/' rtw_ap.c
mutant "with wifi_spec a sighting does not set the flags" \
	's/\t\tif \(sighted\) \{\n\t\t\tATOMIC_SET\(&pmlmepriv->olbc, _TRUE\);/\t\tif (0) {\n\t\t\tATOMIC_SET(\&pmlmepriv->olbc, _TRUE);/' rtw_ap.c
mutant "with wifi_spec a check without a sighting sets the flags" \
	's/\t\tif \(sighted\) \{\n\t\t\tATOMIC_SET\(&pmlmepriv->olbc, _TRUE\);/\t\tif (1) {\n\t\t\tATOMIC_SET(\&pmlmepriv->olbc, _TRUE);/' rtw_ap.c
# the BSS's count of associated stations without HT across a check (rtw_ap_check_scan())
mutant "a check sets the count of non-HT stations to zero, as before" \
	's/(\trtw_ap_legacy_bss_update\(padapter, legacy_bss\);\n)\}/$1\tpadapter->mlmepriv.num_sta_no_ht = 0;\n}/' rtw_ap.c
mutant "a check counts each legacy BSS it sees as a non-HT station" \
	's/(\t\t\t\t\tlegacy_bss = _TRUE;\n)/$1\t\t\t\t\tpmlmepriv->num_sta_no_ht++;\n/' rtw_ap.c

rm -rf "$tmp"
mv_summary
