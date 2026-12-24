#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: break the rule of rtw_mon_ampdu.h one way at
# a time in a scratch copy, rebuild, and require the test run to fail. A
# mutant that survives means that part of the rule is not tested; a pattern
# that no longer matches the header is an error too, so this list cannot
# silently rot.
#
# Each entry: name | perl substitution applied to the whole header.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
host=${HOST:-../rx-parser-test}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: main.c:46 ("FAIL
# <func>:<line>: "), or the type the header uses but does not declare when
# "make alone" (Makefile:32-33) compiles it with nothing ahead of it (the
# compiler's "unknown type name" placed in the header); any other error is a
# failed build
MV_FAIL='^FAIL [a-z_0-9]+:[0-9]+: |^([^ ]*/)?rtw_mon_ampdu\.h:[0-9]+:[0-9]+: error: unknown type name '
. ../lib/mutant-verdict.sh
mv_init

run() {
	make -s -C "$tmp" INC=. HOST=. WARN=-w alone mon_ampdu_test >"$tmp/build.log" 2>&1 &&
		sh -c '"$0" >"$1" 2>&1' "$tmp/mon_ampdu_test" "$tmp/run.log" 2>/dev/null
}

fresh() {
	rm -rf "$tmp" && mkdir -p "$tmp" && cp Makefile main.c "$inc"/rtw_mon_ampdu.h "$host"/rxparse_host.h "$tmp"/ || exit 2
}

mutant() {
	name=$1 subst=$2
	fresh
	perl -0pi -e "$subst" "$tmp/rtw_mon_ampdu.h"
	if cmp -s "$inc/rtw_mon_ampdu.h" "$tmp/rtw_mon_ampdu.h"; then
		mv_abort "$name" "STALE: the pattern does not match rtw_mon_ampdu.h"
		return
	fi
	run
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

# the scratch copy itself must pass, or every mutant would look killed
fresh
if ! run; then
	echo "the unchanged scratch copy fails (see $tmp/build.log, $tmp/run.log)"
	exit 2
fi

mutant "a follower of another transmitter matches" \
	's/ && rtw_mon_ampdu_ta_eq\(st->ta, f->ta\);/;/'
mutant "transmitters are compared by their first five bytes" \
	's/for \(i = 0; i < RTW_MON_AMPDU_ALEN; i\+\+\) \{\n\t\tif \(a\[i\] != b\[i\]\)/for (i = 0; i < RTW_MON_AMPDU_ALEN - 1; i++) {\n\t\tif (a[i] != b[i])/'
mutant "the header needs its user to include <stdbool.h> first" \
	's/#include <stdbool.h>\n//'
mutant "a follower delivered after a channel change is no match" \
	's/return f->ta && st->rate == f->rate &&/return f->ta \&\& st->ch == f->ch \&\& st->rate == f->rate \&\&/'
mutant "with reuse a match keeps the channel it was delivered on" \
	's/\t\t\tout->ch = st->ch;\n//'
mutant "without reuse a match gets the channel of its A-MPDU" \
	's/\t\t\tout->ch = st->ch;\n(\t\t\}\n)/$1\t\tout->ch = st->ch;\n/'
mutant "a frame is not given its own channel" \
	's/\tout->ch = f->ch;\n//'
mutant "a follower at another rate matches" \
	's/ && st->rate == f->rate//'
mutant "a follower with another scrambler seed matches" \
	's/\n\t       st->scrambler == f->scrambler &&/\n\t      /'
mutant "a follower matches an A-MPDU that has ended" \
	's/ && st->valid && rtw_mon_ampdu_key_eq\(st, f\)\) \{/ \&\& rtw_mon_ampdu_key_eq(st, f)) {/'
mutant "a frame that is not aggregated takes the fields of the A-MPDU before it" \
	's/\} else if \(!f->physt && f->paggr && st->valid/} else if (!f->physt \&\& st->valid/'
mutant "a frame that matched nothing leaves the A-MPDU before it open" \
	's/\t\tst->valid = 0;\n//'
mutant "a PHY status without a bandwidth is taken as the frame's own" \
	's/(\t\tif \(f->bw_known\) \{\n\t\t\tout->have_phy = 1;\n\t\t\tout->phy = f->phy;\n\t\t\})/\t\t{\n\t\t\tout->have_phy = 1;\n\t\t\tout->phy = f->phy;\n\t\t}/'
mutant "a frame that is not aggregated opens an A-MPDU" \
	's/st->valid = f->paggr && \(f->ta \|\| f->crc_err\);/st->valid = f->ta || f->crc_err;/'
mutant "a frame without a transmitter address opens an A-MPDU" \
	's/st->valid = f->paggr && \(f->ta \|\| f->crc_err\);/st->valid = f->paggr;/'
mutant "a new A-MPDU keeps the reference of the one before" \
	's/\t\t\tst->ref\+\+;\n//'
mutant "every frame with a PHY status gets a new reference" \
	's/(\t\tst->valid = f->paggr && \(f->ta \|\| f->crc_err\);\n)/$1\t\tst->ref++;\n/'
mutant "the first MPDU is not marked as part of its A-MPDU" \
	's/(\t\t\tst->ref\+\+;\n)\t\t\tout->in_ampdu = 1;\n/$1/'
mutant "a follower is not marked as part of its A-MPDU" \
	's/(\t\t\tout->have_phy = st->phy_known;\n)\t\t\tout->in_ampdu = 1;\n(\t\t\tout->phy = st->phy;)/$1$2/'
mutant "a follower gets no fields" \
	's/(\t\t\tout->in_ampdu = 1;\n)\t\t\tout->phy = st->phy;\n/$1/'
mutant "the first MPDU's values are not kept for its followers" \
	's/\t\tst->phy = out->phy;\n//'
mutant "the channel of the first MPDU is not kept" \
	's/\tst->ch = f->ch;\n//'
mutant "the rate of the first MPDU is not kept" \
	's/\tst->rate = f->rate;\n//'
mutant "the scrambler seed of the first MPDU is not kept" \
	's/\tst->scrambler = f->scrambler;\n//'
mutant "the transmitter of the first MPDU is not kept" \
	's/\t\t\tst->ta\[i\] = f->ta\[i\];\n/\t\t\t;\n/'
mutant "the key of the first MPDU is not kept" \
	's/(\t\tst->phy_known = out->have_phy;\n)\t\trtw_mon_ampdu_key_set\(st, f\);\n/$1/'
mutant "a frame without fields keeps the values of the frame before it" \
	's/\tout->have_phy = 0;\n\tout->in_ampdu = 0;\n/\tout->in_ampdu = 0;\n/'
mutant "the frame is given the reference before its own A-MPDU's" \
	's/(\tenum rtw_mon_ampdu_class c;\n\tunsigned int i;\n\n)/$1\tout->ref = st->ref;\n/; s/\tout->ref = st->ref;\n\treturn c;/\treturn c;/'
mutant "a first MPDU is reported as a frame that opens nothing" \
	's/\t\t\tc = f->bw_known \? RTW_MON_AMPDU_HEAD : RTW_MON_AMPDU_HEAD_NOBW;\n//'
mutant "a follower that matched is reported as one that got nothing" \
	's/c = f->crc_err \? RTW_MON_AMPDU_HIT_BAD : RTW_MON_AMPDU_HIT;/c = RTW_MON_AMPDU_NONE;/'
mutant "a first MPDU with an FCS error opens no A-MPDU" \
	's/st->valid = f->paggr && \(f->ta \|\| f->crc_err\);/st->valid = f->paggr \&\& f->ta \&\& !f->crc_err;/'

# frames with an FCS error: the descriptor names the PPDU, the bytes prove nothing
mutant "a first MPDU with an FCS error that names no transmitter opens nothing" \
	's/st->valid = f->paggr && \(f->ta \|\| f->crc_err\);/st->valid = f->paggr \&\& f->ta;/'
mutant "a first MPDU with an FCS error that names no transmitter keeps the address of the key before it" \
	's/\t\tif \(f->crc_err && !f->ta\) \{\n\t\t\tfor \(i = 0; i < RTW_MON_AMPDU_ALEN; i\+\+\)\n\t\t\t\tst->ta\[i\] = 0;\n\t\t\}\n//'
mutant "a first MPDU with an FCS error proves its own address" \
	's/\t\tst->unproven = f->crc_err;\n/\t\tst->unproven = 0;\n/'
mutant "a good first MPDU keeps the doubt of a bad one before it" \
	's/\t\tst->unproven = f->crc_err;\n/\t\tst->unproven |= f->crc_err;\n/'
mutant "a match does not prove the address of a first MPDU with an FCS error" \
	's/\t\tst->unproven = 0;\n\t\tif \(reuse\)/\t\tif (reuse)/'
mutant "a frame with an FCS error on the PPDU of the A-MPDU before it ends that A-MPDU" \
	's/ && \(f->crc_err \|\| st->unproven\)\) \{/ \&\& st->unproven) {/'
mutant "a good follower of a first MPDU whose address is not proven ends its A-MPDU" \
	's/ && \(f->crc_err \|\| st->unproven\)\) \{/ \&\& f->crc_err) {/'
mutant "a frame with an FCS error of another PPDU leaves the A-MPDU before it open" \
	's/ && rtw_mon_ampdu_ppdu_eq\(st, f\) && \(f->crc_err/ \&\& (f->crc_err/'
mutant "a frame with an FCS error delivered after a channel change names a new PPDU" \
	's/return f->rate == st->rate && f->scrambler == st->scrambler;/return f->ch == st->ch \&\& f->rate == st->rate \&\& f->scrambler == st->scrambler;/'
mutant "the PPDU is named without its rate" \
	's/return f->rate == st->rate && /return /'
mutant "the PPDU is named without its scrambler seed" \
	's/ && f->scrambler == st->scrambler;/;/'
mutant "a frame with an FCS error of another PPDU leaves a run of orphans open" \
	's/\t\t\tif \(!rtw_mon_ampdu_ppdu_eq\(st, f\)\)\n\t\t\t\tst->orphan = 0;\n//'
mutant "a good follower of a first MPDU whose address is not proven gets its fields" \
	's/(\t\tc = f->crc_err \? RTW_MON_AMPDU_NONE : RTW_MON_AMPDU_UNPROVEN;\n)/$1\t\tif (reuse) {\n\t\t\tout->have_phy = 1;\n\t\t\tout->in_ampdu = 1;\n\t\t\tout->phy = st->phy;\n\t\t}\n/'
mutant "a good follower of a first MPDU whose address is not proven is reported as a bad one" \
	's/c = f->crc_err \? RTW_MON_AMPDU_NONE : RTW_MON_AMPDU_UNPROVEN;/c = RTW_MON_AMPDU_NONE;/'
mutant "a good follower of a first MPDU whose address is not proven is counted as an orphan" \
	's/(\tcase RTW_MON_AMPDU_ORPHAN:\n)/\tcase RTW_MON_AMPDU_UNPROVEN:\n$1/'
mutant "a good follower of a first MPDU whose address is not proven is counted as a match" \
	's/(\tcase RTW_MON_AMPDU_HIT:\n)/\tcase RTW_MON_AMPDU_UNPROVEN:\n$1/'

# sessions
mutant "a new session keeps the A-MPDU of the one before" \
	's/(\t\tst->session = session;\n)\t\tst->valid = 0;\n/$1/'
mutant "a new session keeps the run of orphans of the one before" \
	's/(\t\tst->session = session;\n\t\tst->valid = 0;\n)\t\tst->orphan = 0;\n/$1/'
mutant "every frame begins a new session" \
	's/\tif \(st->session != session\) \{/\tif (1) {/'
mutant "the session number is never kept" \
	's/(\tif \(st->session != session\) \{\n)\t\tst->session = session;\n/$1/'
mutant "a new session restarts the A-MPDU reference" \
	's/(\t\tst->orphan = 0;\n)(\t\}\n\}\n\n\/\*\n \* rtw_mon_ampdu_step)/$1\t\tst->ref = 0;\n$2/'

# frames dropped after the step
mutant "a dropped first MPDU leaves its A-MPDU open" \
	's/(\tif \(c == RTW_MON_AMPDU_HEAD \|\| c == RTW_MON_AMPDU_HEAD_NOBW\)\n)\t\tst->valid = 0;\n/$1\t\t;\n/'
mutant "a dropped first orphan leaves its run open" \
	's/(\telse if \(c == RTW_MON_AMPDU_ORPHAN_NEW\)\n)\t\tst->orphan = 0;\n/$1\t\t;\n/'
mutant "a dropped match ends its A-MPDU" \
	's/\tif \(c == RTW_MON_AMPDU_HEAD \|\| c == RTW_MON_AMPDU_HEAD_NOBW\)\n/\tif (c == RTW_MON_AMPDU_HEAD || c == RTW_MON_AMPDU_HEAD_NOBW || c == RTW_MON_AMPDU_HIT)\n/'
mutant "a dropped further orphan ends its run" \
	's/\telse if \(c == RTW_MON_AMPDU_ORPHAN_NEW\)\n/\telse if (c == RTW_MON_AMPDU_ORPHAN_NEW || c == RTW_MON_AMPDU_ORPHAN)\n/'

# what became of a frame, and the counters
mutant "a match with an FCS error is a match like any other" \
	's/c = f->crc_err \? RTW_MON_AMPDU_HIT_BAD : RTW_MON_AMPDU_HIT;/c = RTW_MON_AMPDU_HIT;/'
mutant "a frame with an FCS error that matched nothing is an orphan" \
	's/\} else if \(f->crc_err\) \{\n(?:[^\n]*\n){3}\t\t\tc = RTW_MON_AMPDU_NONE;\n\t\t\} else \{/} else {/'
mutant "a frame with an FCS error ends a run of orphans" \
	's/(\t\t\tc = RTW_MON_AMPDU_NONE;\n)/\t\t\tst->orphan = 0;\n$1/'
mutant "a run of orphans goes on behind a frame with a PHY status" \
	's/(\t\tst->unproven = f->crc_err;\n)\t\tst->orphan = 0;\n/$1/'
mutant "a run of orphans goes on behind a frame with a PHY status" \
	's/(\t\tst->unproven = f->crc_err;\n)\t\tst->orphan = 0;\n/$1/'
mutant "a run of orphans goes on behind a frame that is not aggregated" \
	's/(\t\tif \(!f->paggr\) \{\n)\t\t\tst->orphan = 0;\n/$1/'
mutant "an orphan without a transmitter address opens a run others join" \
	's/st->orphan = f->ta != NULL;/st->orphan = 1;/'
mutant "no orphan opens a run" \
	's/st->orphan = f->ta != NULL;/st->orphan = 0;/'
mutant "every orphan is the first of a run" \
	's/c = \(st->orphan && rtw_mon_ampdu_key_eq\(st, f\)\) \? RTW_MON_AMPDU_ORPHAN : RTW_MON_AMPDU_ORPHAN_NEW;/c = RTW_MON_AMPDU_ORPHAN_NEW;/'
mutant "an orphan joins a run that has ended" \
	's/c = \(st->orphan && rtw_mon_ampdu_key_eq\(st, f\)\) \?/c = rtw_mon_ampdu_key_eq(st, f) ?/'
mutant "the key of an orphan is not kept for its run" \
	's/(\t\t\t\/\* an orphan without a transmitter address is a run of its own \*\/\n)\t\t\trtw_mon_ampdu_key_set\(st, f\);\n/$1/'
mutant "a PHY status without a bandwidth is reported as a frame that is not aggregated" \
	's/c = f->bw_known \? RTW_MON_AMPDU_OWN : RTW_MON_AMPDU_NOBW;/c = f->bw_known ? RTW_MON_AMPDU_OWN : RTW_MON_AMPDU_SINGLE;/'
mutant "a frame without a bandwidth that opens nothing is counted as one with its own fields" \
	's/c = f->bw_known \? RTW_MON_AMPDU_OWN : RTW_MON_AMPDU_NOBW;/c = RTW_MON_AMPDU_OWN;/'
mutant "a first MPDU without a bandwidth opens nothing" \
	's/\tif \(f->physt\) \{/\tif (f->physt \&\& f->bw_known) {/'
mutant "a first MPDU without a bandwidth is counted as one with" \
	's/c = f->bw_known \? RTW_MON_AMPDU_HEAD : RTW_MON_AMPDU_HEAD_NOBW;/c = RTW_MON_AMPDU_HEAD;/'
mutant "a match of a first MPDU without a bandwidth gets fields" \
	's/\t\t\tout->have_phy = st->phy_known;/\t\t\tout->have_phy = 1;/'
mutant "a first MPDU's bandwidth is taken as known whatever it said" \
	's/\t\tst->phy_known = out->have_phy;/\t\tst->phy_known = 1;/'
mutant "a dropped first MPDU without a bandwidth leaves its A-MPDU open" \
	's/if \(c == RTW_MON_AMPDU_HEAD \|\| c == RTW_MON_AMPDU_HEAD_NOBW\)/if (c == RTW_MON_AMPDU_HEAD)/'
mutant "a first MPDU without a bandwidth is no first MPDU in ethtool -S" \
	's/(\tcase RTW_MON_AMPDU_HEAD_NOBW:\n\t\treturn )\(1u << RTW_MON_AMPDU_CNT_HEAD\) \| /$1/'
mutant "a first MPDU without a bandwidth is not counted as one" \
	's/(\tcase RTW_MON_AMPDU_HEAD_NOBW:\n\t\treturn \(1u << RTW_MON_AMPDU_CNT_HEAD\)) \| \(1u << RTW_MON_AMPDU_CNT_PHYST_NOBW\);/$1;/'
mutant "a counter of the debug build is taken for one of every build" \
	's/(#define RTW_MON_AMPDU_CNT_DEBUG\t\(\(1u << RTW_MON_AMPDU_CNT_PHYST_NOBW\)) \| \(1u << RTW_MON_AMPDU_CNT_NOPHYST_SINGLE\)\)/$1)/'
mutant "a first MPDU is not counted" \
	's/\tcase RTW_MON_AMPDU_HEAD:\n\t\treturn 1u << RTW_MON_AMPDU_CNT_HEAD;\n//'
mutant "a match is counted as a first MPDU" \
	's/(\tcase RTW_MON_AMPDU_HIT:\n\t\treturn 1u << RTW_MON_AMPDU_CNT_)HIT;/$1HEAD;/'
mutant "a match with an FCS error is counted" \
	's/(\tcase RTW_MON_AMPDU_HIT:\n)/\tcase RTW_MON_AMPDU_HIT_BAD:\n$1/'
mutant "the first orphan of a run is not counted as a run" \
	's/return \(1u << RTW_MON_AMPDU_CNT_ORPHAN\) \| \(1u << RTW_MON_AMPDU_CNT_ORPHAN_BURST\);/return 1u << RTW_MON_AMPDU_CNT_ORPHAN;/'
mutant "the first orphan of a run is counted as a run and not as an orphan" \
	's/return \(1u << RTW_MON_AMPDU_CNT_ORPHAN\) \| \(1u << RTW_MON_AMPDU_CNT_ORPHAN_BURST\);/return 1u << RTW_MON_AMPDU_CNT_ORPHAN_BURST;/'
mutant "every orphan is counted as a run" \
	's/(\tcase RTW_MON_AMPDU_ORPHAN:\n\t\treturn )1u << RTW_MON_AMPDU_CNT_ORPHAN;/$1(1u << RTW_MON_AMPDU_CNT_ORPHAN) | (1u << RTW_MON_AMPDU_CNT_ORPHAN_BURST);/'
mutant "a frame with an FCS error that matched nothing is counted as an orphan" \
	's/(\tcase RTW_MON_AMPDU_ORPHAN:\n)/\tcase RTW_MON_AMPDU_NONE:\n$1/'
mutant "the two counters of the debug build are each other's" \
	's/(\tcase RTW_MON_AMPDU_NOBW:\n\t\treturn 1u << RTW_MON_AMPDU_CNT_)PHYST_NOBW;/$1NOPHYST_SINGLE;/; s/(\tcase RTW_MON_AMPDU_SINGLE:\n\t\treturn 1u << RTW_MON_AMPDU_CNT_)NOPHYST_SINGLE;/$1PHYST_NOBW;/'
mutant "the counters are not in the order of their rows" \
	's/(\tRTW_MON_AMPDU_CNT_HEAD,[^\n]*\n)(\tRTW_MON_AMPDU_CNT_HIT,[^\n]*\n)/$2$1/'

# the default: a match gets nothing unless the user asked
mutant "a match gets the first MPDU's fields whatever the parameter says" \
	's/\t\tif \(reuse\) \{\n(\t\t\tout->have_phy = st->phy_known;)/\t\t{\n$1/'
mutant "a match gets the first MPDU's fields only when the parameter is off" \
	's/\t\tif \(reuse\) \{\n(\t\t\tout->have_phy = st->phy_known;)/\t\tif (!reuse) {\n$1/'
mutant "without the parameter a match is still marked as part of the A-MPDU" \
	's/(\t\tif \(reuse\) \{\n\t\t\tout->have_phy = st->phy_known;\n)(\t\t\tout->in_ampdu = 1;\n)(\t\t\tout->phy = st->phy;\n\t\t\tout->ch = st->ch;\n\t\t\})/$1$3\n$2/; s/\t\t\}\n\t\t\tout->in_ampdu = 1;\n/\t\t}\n\t\tout->in_ampdu = 1;\n/'
mutant "without the parameter the first MPDU is not marked as part of its A-MPDU" \
	's/(\t\t\tst->ref\+\+;\n)\t\t\tout->in_ampdu = 1;\n/$1\t\t\tout->in_ampdu = reuse;\n/'
mutant "without the parameter the first MPDU gets no fields of its own" \
	's/(\t\tif \(f->bw_known\) \{\n)\t\t\tout->have_phy = 1;\n/$1\t\t\tout->have_phy = reuse;\n/'
mutant "without the parameter a match is counted as an orphan" \
	's/c = f->crc_err \? RTW_MON_AMPDU_HIT_BAD : RTW_MON_AMPDU_HIT;/c = !reuse ? RTW_MON_AMPDU_ORPHAN : f->crc_err ? RTW_MON_AMPDU_HIT_BAD : RTW_MON_AMPDU_HIT;/'
mutant "without the parameter a match ends the A-MPDU it matched" \
	's/(\t\t\tout->ch = st->ch;\n\t\t\})\n/$1 else {\n\t\t\tst->valid = 0;\n\t\t}\n/'

rm -rf "$tmp"
mutant "a frame is described with the channel of its delivery" \
	's/return xfer_ch \? xfer_ch : now_ch;/return now_ch;/'
mutant "a transfer without a channel describes its frames with channel 0" \
	's/return xfer_ch \? xfer_ch : now_ch;/return xfer_ch;/'
mutant "a transfer with a channel describes its frames with the channel of the delivery" \
	's/return xfer_ch \? xfer_ch : now_ch;/return xfer_ch ? now_ch : xfer_ch;/'
mutant "no frame is counted as one whose channel was changed" \
	's/return xfer_ch && xfer_ch != now_ch;/return false;/'
mutant "a frame of a transfer without a channel is counted as one whose channel was changed" \
	's/return xfer_ch && xfer_ch != now_ch;/return xfer_ch != now_ch;/'
mutant "every frame of a transfer with a channel is counted as one whose channel was changed" \
	's/return xfer_ch && xfer_ch != now_ch;/return xfer_ch != 0;/'
mutant "a frame delivered on the channel of its transfer is the one counted" \
	's/return xfer_ch && xfer_ch != now_ch;/return xfer_ch \&\& xfer_ch == now_ch;/'

mv_summary
