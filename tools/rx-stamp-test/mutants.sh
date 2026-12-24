#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the rule of rtw_rx_stamp.h one way at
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
# a kill counts only with the test's failure line (main.c prints
# "FAIL <function>:<line>: <what>")
MV_FAIL='^FAIL [^ :]+:[0-9]+: '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. HOST="$host" WARN=-w rx_stamp_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/rx_stamp_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" &&
		cp Makefile main.c "$inc"/rtw_rx_stamp.h "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/rtw_rx_stamp.h"
	if cmp -s "$inc/rtw_rx_stamp.h" "$tmp/rtw_rx_stamp.h"; then
		mv_abort "$name" "STALE: the pattern does not match rtw_rx_stamp.h"
		return
	fi
	# a build that fails has no failure line and comes out aborted
	run
	mv_judge "$name" "$?" "$tmp/build.log" --run "$tmp/run.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "every transfer is dated while an interface takes monitor frames, asked or not" \
	's/return on && \(monitor \|\| vif\);/return monitor || vif;/'
mutant "a station alone has its transfers dated once the user asked" \
	's/return on && \(monitor \|\| vif\);/return on;/'
mutant "a monitor vif beside a station gets no dated transfers" \
	's/return on && \(monitor \|\| vif\);/return on \&\& monitor;/'
mutant "monitor mode gets no dated transfers without a vif" \
	's/return on && \(monitor \|\| vif\);/return on \&\& vif;/'
mutant "only a vif beside monitor mode gets dated transfers" \
	's/return on && \(monitor \|\| vif\);/return on \&\& monitor \&\& vif;/'
mutant "a transfer without a stamp does not break the chain" \
	's/(rtw_rx_stamp_gap_break\(struct rtw_rx_stamp_gap \*g\)\n\{\n)\tg->last = 0;/$1\t(void)g;/'
mutant "a write of the control keeps the numbers before it" \
	's/\tif \(g->gen != gen\) \{\n\t\tg->gen = gen;\n\t\tg->last = 0;\n\t\tg->max = 0;\n\t\tg->sum = 0;\n\t\tg->n = 0;\n\t\}\n/\tg->gen = gen;\n/'
mutant "a write of the control keeps the stamp before it: the time across the write is a gap" \
	's/\t\tg->gen = gen;\n\t\tg->last = 0;\n/\t\tg->gen = gen;\n/'
mutant "a write of the control keeps the largest gap" \
	's/\t\tg->max = 0;\n//'
mutant "a write of the control keeps the sum" \
	's/\t\tg->sum = 0;\n//'
mutant "a write of the control keeps the count" \
	's/\t\tg->n = 0;\n\t\}/\t}/'
mutant "every stamp is taken for a write: no gap is ever counted" \
	's/if \(g->gen != gen\) \{/if (1) {/'
mutant "the first stamp counts the time since the epoch as a gap" \
	's/if \(g->last && now > g->last\) \{/if (now > g->last) {/'
mutant "a clock that stood still counts a gap of nothing" \
	's/if \(g->last && now > g->last\) \{/if (g->last \&\& now >= g->last) {/'
mutant "a clock set back counts a gap" \
	's/if \(g->last && now > g->last\) \{/if (g->last) {/'
mutant "the largest gap is the last one" \
	's/\t\tif \(gap > g->max\)\n\t\t\tg->max = gap;/\t\tg->max = gap;/'
mutant "the largest gap is the smallest" \
	's/if \(gap > g->max\)/if (gap < g->max || !g->max)/'
mutant "a full count wraps to nothing" \
	's/\t\tif \(g->n == 0xffffffffu\) \{\n\t\t\tg->sum >>= 1;\n\t\t\tg->n >>= 1;\n\t\t\}\n//'
mutant "a full count is halved without its sum" \
	's/\t\t\tg->sum >>= 1;\n//'
mutant "a full sum is halved without its count" \
	's/\t\t\tg->n >>= 1;\n//'
mutant "the count is halved one gap early" \
	's/if \(g->n == 0xffffffffu\)/if (g->n >= 0xfffffffeu)/'
mutant "the sum takes no gap" \
	's/\t\tg->sum \+= gap;\n//'
mutant "the count takes no gap" \
	's/\t\tg->n\+\+;\n//'
mutant "the stamp is kept only when it counted a gap" \
	's/(\t\tg->n\+\+;\n)\t\}\n\tg->last = now;/$1\t\tg->last = now;\n\t}\n\tif (!g->last)\n\t\tg->last = now;/'
mutant "the mean is the sum" \
	's/return g->n \? rtw_rx_stamp_div\(g->sum, g->n\) : 0;/return g->sum;/'
mutant "the mean is the largest gap" \
	's/return g->n \? rtw_rx_stamp_div\(g->sum, g->n\) : 0;/return g->max;/'
mutant "the mean divides by one gap more" \
	's/rtw_rx_stamp_div\(g->sum, g->n\)/rtw_rx_stamp_div(g->sum, g->n + 1)/'
mutant "the mean is worked out in 32 bits" \
	's/#define rtw_rx_stamp_div\(sum, n\)\t\(\(sum\) \/ \(n\)\)/#define rtw_rx_stamp_div(sum, n)\t((u32)(sum) \/ (n))/'

mv_summary
