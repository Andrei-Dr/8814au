#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the rule of rtw_rx_physt.h one way at
# a time in a scratch copy, rebuild, and require the test run to fail. A
# mutant that survives means that rule is not tested; a pattern that no
# longer matches the header is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
host=$(cd "${HOST:-../rx-parser-test}" && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with the test's failure line (main.c:33 prints
# "FAIL <function>:<line>: <what>")
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. HOST="$host" WARN=-w rx_physt_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/rx_physt_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" &&
		cp Makefile main.c "$inc"/rtw_rx_physt.h "$inc"/rtw_mon_sniff.h "$inc"/rtw_rx_frame.h "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/rtw_rx_physt.h"
	if cmp -s "$inc/rtw_rx_physt.h" "$tmp/rtw_rx_physt.h"; then
		mv_abort "$name" "STALE: the pattern does not match rtw_rx_physt.h"
		return
	fi
	# a build that fails has no failure line and comes out aborted
	run
	mv_judge "$name" "$?" "$tmp/build.log" "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "a vif open beside a station leaves its frames to the window" \
	's/\tif \(sniff == RTW_MON_SNIFF_RX_COPY\)\n\t\treturn true;\n//'
mutant "a vif that is draining keeps every PHY status" \
	's/if \(sniff == RTW_MON_SNIFF_RX_COPY\)/if (sniff != RTW_MON_SNIFF_RX_OFF)/'
mutant "only a vif that is draining keeps every PHY status" \
	's/if \(sniff == RTW_MON_SNIFF_RX_COPY\)/if (sniff == RTW_MON_SNIFF_RX_DRAIN)/'
mutant "the frames kept for the vif count toward the window" \
	's/\tif \(sniff == RTW_MON_SNIFF_RX_COPY\)\n\t\treturn true;\n(.*?)\twin->cnt\+\+;\n/$1\twin->cnt++;\n\tif (sniff == RTW_MON_SNIFF_RX_COPY)\n\t\treturn true;\n/s'
mutant "frames that are not data frames go through the window" \
	's/if \(!data \|\| !sta \|\| monitor \|\| mp\)/if (!sta || monitor || mp)/'
mutant "an AP goes through the window" \
	's/if \(!data \|\| !sta \|\| monitor \|\| mp\)/if (!data || monitor || mp)/'
mutant "monitor mode goes through the window" \
	's/if \(!data \|\| !sta \|\| monitor \|\| mp\)/if (!data || !sta || mp)/'
mutant "MP mode goes through the window" \
	's/if \(!data \|\| !sta \|\| monitor \|\| mp\)/if (!data || !sta || monitor)/'
mutant "the window never starts over" \
	's/\tif \(now - win->start >= span\) \{\n\t\twin->start = now;\n\t\twin->cnt = 0;\n\t\}\n//'
mutant "the window ends one tick late" \
	's/if \(now - win->start >= span\)/if (now - win->start > span)/'
mutant "the window is compared by value, wrong across a wrap" \
	's/if \(now - win->start >= span\)/if (now >= win->start + span)/'
mutant "a new window keeps its start" \
	's/\t\twin->start = now;\n//'
mutant "a new window keeps the count of the one before" \
	's/\t\twin->cnt = 0;\n//'
mutant "the window counts nothing" \
	's/\twin->cnt\+\+;\n//'
mutant "the window keeps two PPDUs fewer at its start (one fewer is the same rule: 16 is a multiple of four)" \
	's/return win->cnt <= RTW_RX_PHYST_KEEP \|\|/return win->cnt < RTW_RX_PHYST_KEEP - 1 ||/'
mutant "the window keeps one PPDU more at its start" \
	's/#define RTW_RX_PHYST_KEEP\t16/#define RTW_RX_PHYST_KEEP\t17/'
mutant "a busy window keeps one in two" \
	's/\(win->cnt & 3\) == 0/(win->cnt \& 1) == 0/'
mutant "a busy window keeps none" \
	's/ \|\| \(win->cnt & 3\) == 0;/;/'
mutant "a busy window keeps every PPDU" \
	's/return win->cnt <= RTW_RX_PHYST_KEEP \|\| \(win->cnt & 3\) == 0;/return true;/'

mv_summary
