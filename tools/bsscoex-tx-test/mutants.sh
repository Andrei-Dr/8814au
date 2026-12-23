#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: break the sender's rule one way at a time
# in a scratch copy of core/rtw_mlme_ext.c, rebuild, and require the test
# run to fail. A mutant that survives means that part of the rule is not
# tested; a pattern that no longer matches the source is an error too, so
# this list cannot silently rot.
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
# a kill counts only with the test's failure line (main.c:182 prints
# "FAIL <file>:<line>: <what>"); the extraction's "found N times, not once"
# (Makefile:40) is a build that failed; the test is built with -fsanitize
# (Makefile:22), but its one frame buffer is static and counted (main.c:124
# and :133) and no mutant here takes out a bound or a free, so a sanitizer
# report alone is no kill
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

mutant() {
	name=$1 subst=$2 file=rtw_mlme_ext.c
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$core"/rtw_mlme_ext.c "$core"/rtw_ieee80211.c "$tmp"/ || exit 2
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$core/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$inc" CORE="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	"$tmp/t" >"$tmp/run.log" 2>&1
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the unchanged scratch copy must pass, or every mutant would look killed
rm -rf "$tmp" && mkdir "$tmp" || exit 2
cp "$core"/rtw_mlme_ext.c "$core"/rtw_ieee80211.c "$tmp"/ || exit 2
if ! make -s OUT="$tmp/t" INC="$inc" CORE="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 ||
	! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "every interface sends the report, as before" \
	's/\tif \(!MLME_IS_STA\(padapter\) \|\| !MLME_IS_ASOC\(padapter\)\)\n\t\treturn;\n//'
mutant "the role is not asked: a linked AP or ad hoc interface sends it" \
	's/\tif \(!MLME_IS_STA\(padapter\) \|\| !MLME_IS_ASOC\(padapter\)\)\n/\tif (!MLME_IS_ASOC(padapter))\n/'
mutant "the link is not asked: a station with no link sends it" \
	's/\tif \(!MLME_IS_STA\(padapter\) \|\| !MLME_IS_ASOC\(padapter\)\)\n/\tif (!MLME_IS_STA(padapter))\n/'
mutant "an interface needs only one of the two" \
	's/\tif \(!MLME_IS_STA\(padapter\) \|\| !MLME_IS_ASOC\(padapter\)\)\n/\tif (!MLME_IS_STA(padapter) \&\& !MLME_IS_ASOC(padapter))\n/'
mutant "only an AP is left out" \
	's/\tif \(!MLME_IS_STA\(padapter\) \|\| !MLME_IS_ASOC\(padapter\)\)\n/\tif (MLME_IS_AP(padapter))\n/'
mutant "the linked station sends nothing" \
	's/\tif \(!MLME_IS_STA\(padapter\) \|\| !MLME_IS_ASOC\(padapter\)\)\n/\tif (1)\n/'
mutant "the role is asked after the frame buffer is taken" \
	's/\tif \(!MLME_IS_STA\(padapter\) \|\| !MLME_IS_ASOC\(padapter\)\)\n\t\treturn;\n\n(.*?\tpmgntframe = alloc_mgtxmitframe\(pxmitpriv\);\n\tif \(pmgntframe == NULL\)\n\t\treturn;\n)/$1\tif (!MLME_IS_STA(padapter) || !MLME_IS_ASOC(padapter))\n\t\treturn;\n/s'

rm -rf "$tmp"
mv_summary
