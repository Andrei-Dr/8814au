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
file=rtw_wiphy_params.h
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


# the retry limits
mutant "a retry limit of 0 is taken" \
	's/p->retry_short < 1 \|\|/p->retry_short < 0 ||/'
mutant "a short retry limit past the field is taken" \
	's/p->retry_short > RTW_RETRY_LIMIT_MAX/p->retry_short > 0xff/'
mutant "a long retry limit of 0 is taken" \
	's/p->retry_long < 1 \|\|/p->retry_long < 0 ||/'
mutant "a long retry limit past the field is taken" \
	's/p->retry_long > RTW_RETRY_LIMIT_MAX/p->retry_long > 0xff/'
mutant "the field is a bit narrower" \
	's/#define RTW_RETRY_LIMIT_MAX\t0x3f/#define RTW_RETRY_LIMIT_MAX\t0x1f/'
mutant "a short retry limit not asked for is read" \
	's/if \(p->set_retry_short && /if (/'
mutant "a long retry limit not asked for is read" \
	's/if \(p->set_retry_long && /if (/'
mutant "the long limit is checked as the short one" \
	's/p->retry_long < 1 \|\| p->retry_long > /p->retry_short < 1 || p->retry_short > /'

# the RTS threshold
mutant "an RTS threshold past what the driver keeps is taken" \
	's/p->rts > RTW_RTS_THRESH_OFF\)/p->rts > 0xfffffffeU)/'
mutant "the RTS threshold the driver keeps for off is refused" \
	's/p->rts > RTW_RTS_THRESH_OFF\)/p->rts >= RTW_RTS_THRESH_OFF)/'
mutant "cfg80211's off is refused" \
	's/p->set_rts && p->rts != RTW_WIPHY_THRESH_OFF && /p->set_rts \&\& /'
mutant "an RTS threshold not asked for is read" \
	's/if \(p->set_rts && /if (/'
mutant "off becomes a threshold of 0: RTS before every frame" \
	's/RTW_WIPHY_THRESH_OFF \? RTW_RTS_THRESH_OFF : \(u16\)rts;/RTW_WIPHY_THRESH_OFF ? 0 : (u16)rts;/'
mutant "a threshold is not kept as asked" \
	's/RTW_RTS_THRESH_OFF : \(u16\)rts;/RTW_RTS_THRESH_OFF : (u16)(rts + 1);/'
mutant "the wiphy shows a threshold for off" \
	's/thresh > frame_max \? RTW_WIPHY_THRESH_OFF : thresh;/thresh;/'
mutant "the wiphy shows off for a threshold" \
	's/\? RTW_WIPHY_THRESH_OFF : thresh;/? RTW_WIPHY_THRESH_OFF : RTW_WIPHY_THRESH_OFF;/'
mutant "the wiphy shows a threshold above the longest frame (the default 2347)" \
	's/thresh > frame_max \?/thresh == RTW_RTS_THRESH_OFF ?/'
mutant "the wiphy shows off for the longest frame itself" \
	's/thresh > frame_max \?/thresh >= frame_max ?/'

# the fragmentation threshold
mutant "a fragmentation threshold below the maximum is taken" \
	's/\t\tif \(p->frag < frag_max\)\n\t\t\treturn -EOPNOTSUPP;\n//'
mutant "a fragmentation threshold below the maximum is refused as out of range" \
	's/if \(p->frag < frag_max\)\n\t\t\treturn -EOPNOTSUPP;/if (p->frag < frag_max)\n\t\t\treturn -EINVAL;/'
mutant "a fragmentation threshold above the maximum is taken" \
	's/\t\tif \(p->frag > frag_max\)\n\t\t\treturn -EINVAL;\n//'
mutant "the maximum itself is refused" \
	's/if \(p->frag < frag_max\)/if (p->frag <= frag_max)/'
mutant "fragmentation off is refused" \
	's/if \(p->set_frag && p->frag != RTW_WIPHY_THRESH_OFF\)/if (p->set_frag)/'
mutant "a fragmentation threshold not asked for is read" \
	's/if \(p->set_frag && p->frag != RTW_WIPHY_THRESH_OFF\)/if (p->frag != RTW_WIPHY_THRESH_OFF)/'

# the rest
mutant "a change the driver does not know is taken" \
	's/\tif \(p->other\)\n\t\treturn -EOPNOTSUPP;\n//'
mutant "a change the driver does not know is refused as out of range" \
	's/if \(p->other\)\n\t\treturn -EOPNOTSUPP;/if (p->other)\n\t\treturn -EINVAL;/'

# the limit in force
mutant "the user's limit does not win" \
	's/return user \? user : dflt;/return dflt;/'
mutant "the driver's own limit is lost" \
	's/return user \? user : dflt;/return user;/'

rm -rf "$tmp"
mv_summary
