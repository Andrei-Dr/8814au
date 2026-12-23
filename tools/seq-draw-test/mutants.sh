#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the test can fail: change one rule at a time in a scratch copy
# of the header or of the driver source, and require the source check (make
# seq-sites) or the test run to fail. A mutant that survives means that rule
# is not tested; one that only fails to build proves nothing and counts as
# not killed; a pattern that no longer matches its file is an error too, so
# this list cannot silently rot.
#
# Each entry: name | file, relative to the driver tree | perl substitution
# applied to the whole file.
# MUTANT_ONLY=<text>: run only the entries whose name holds it.
set -u
cd "$(dirname "$0")" || exit 2
root=${ROOT:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
only=${MUTANT_ONLY:-}
# a kill counts only with a failure line: the test's (main.c:59 prints
# "<file>:<line>: <check>") or the source check's (every rule of "make
# seq-sites", Makefile:44-71, prints "seq-sites: <what>")
MV_FAIL='^main\.c:[0-9]+: |^seq-sites: '
. ../lib/mutant-verdict.sh
mv_init

# the files the Makefile reads, in a scratch tree of the driver's layout; the source check reads every .c
# file of core, hal and os_dep, of which the scratch tree holds the ones that name the counter
FILES="include/rtw_seq.h include/rtw_xmit.h include/sta_info.h core/rtw_xmit.c core/rtw_mlme_ext.c"

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/include" "$tmp/core" "$tmp/hal" "$tmp/os_dep/linux" || exit 2
	for f in $FILES; do
		cp "$root/$f" "$tmp/$f" || exit 2
	done
}

mk() {
	make -s INC="$tmp/include" CORE="$tmp/core" HAL="$tmp/hal" OSDEP="$tmp/os_dep" OUT="$tmp/t" "$@"
}

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$root/$file" "$tmp/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	mk seq-sites >"$tmp/sites.log" 2>&1
	rc=$?
	if [ "$rc" != 0 ]; then
		mv_judge "$name" "$rc" "$tmp/sites.log"
		return
	fi
	if ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		mv_abort "$name" "the build failed" "$tmp/build.log"
		return
	fi
	sh -c '"$0" >"$1" 2>&1' "$tmp/t" "$tmp/run.log" 2>/dev/null
	mv_judge "$name" "$?" "$tmp/run.log"
}

# the baseline first: a scratch copy that fails without a mutation would "kill" every mutant
scratch
if ! mk seq-sites >"$tmp/sites.log" 2>&1 || ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1 ||
   ! "$tmp/t" >"$tmp/run.log" 2>&1; then
	echo "BASELINE the scratch copy fails without a mutation (see $tmp/sites.log, $tmp/build.log, $tmp/run.log)"
	exit 1
fi

H=include/rtw_seq.h
X=core/rtw_xmit.c
M=core/rtw_mlme_ext.c
S=include/rtw_xmit.h
I=include/sta_info.h

# the draw
mutant "draw in two steps, a read and a write" $H \
	's/return \(u16\)\(\(unsigned int\)ATOMIC_INC_RETURN\(ctr\) & RTW_SEQ_MASK\);/int v = (int)((unsigned int)ctr->counter + 1u);\n\n\tctr->counter = v;\n\treturn (u16)((unsigned int)v \& RTW_SEQ_MASK);/'
mutant "number used ahead of the increment" $H \
	's/return \(u16\)\(\(unsigned int\)ATOMIC_INC_RETURN\(ctr\) & RTW_SEQ_MASK\);/return (u16)((unsigned int)(ATOMIC_INC_RETURN(ctr) - 1) \& RTW_SEQ_MASK);/'
mutant "eleven bits" $H \
	's/#define RTW_SEQ_MASK\t0xFFF/#define RTW_SEQ_MASK\t0x7FF/'
mutant "thirteen bits" $H \
	's/#define RTW_SEQ_MASK\t0xFFF/#define RTW_SEQ_MASK\t0x1FFF/'
mutant "number not cut to its bits" $H \
	's/return \(u16\)\(\(unsigned int\)ATOMIC_INC_RETURN\(ctr\) & RTW_SEQ_MASK\);/return (u16)ATOMIC_INC_RETURN(ctr);/'
mutant "a look takes a number" $H \
	's/return \(u16\)\(\(unsigned int\)ATOMIC_READ\(ctr\) & RTW_SEQ_MASK\);/return rtw_seq_next(ctr);/'
mutant "a look sees the number to come" $H \
	's/return \(u16\)\(\(unsigned int\)ATOMIC_READ\(ctr\) & RTW_SEQ_MASK\);/return (u16)((unsigned int)(ATOMIC_READ(ctr) + 1) \& RTW_SEQ_MASK);/'

# the driver's draws
mutant "data frame numbered in three steps" $X \
	's/(\t\t\t\t)draw = rtw_seq_draw\(&psta->sta_xmitpriv\.txseq_tid\[pattrib->priority\]\);/$1psta->sta_xmitpriv.txseq_tid[pattrib->priority].counter++;\n$1draw = psta->sta_xmitpriv.txseq_tid[pattrib->priority].counter;/'
mutant "data frame not numbered" $X \
	's/\t\t\t\tdraw = rtw_seq_draw\(&psta->sta_xmitpriv\.txseq_tid\[pattrib->priority\]\);\n\t\t\t\tpattrib->seqnum = rtw_seq_of\(draw\);\n/\t\t\t\tdraw = 0;\n/'
mutant "data frame numbered by a second draw" $X \
	's/\t\t\t\tpattrib->seqnum = rtw_seq_of\(draw\);/\t\t\t\tpattrib->seqnum = rtw_seq_next(\&psta->sta_xmitpriv.txseq_tid[pattrib->priority]);/'
mutant "TDLS frame to the peer not numbered from the peer's counter" $X \
	's/pattrib->seqnum = rtw_seq_next\(&ptdls_sta->sta_xmitpriv\.txseq_tid\[pattrib->priority\]\);/pattrib->seqnum = 0;/'
mutant "TDLS frame through the AP numbered by a look" $X \
	's/(\t\} else if \(psta\) \{\n\t\tpattrib->seqnum = )rtw_seq_next\(/$1rtw_seq_last(/'
mutant "data frame numbered from another TID's counter" $X \
	's/(\t\t\t\tdraw = rtw_seq_draw\(&psta->sta_xmitpriv\.txseq_tid\[)pattrib->priority\]/${1}0]/'
mutant "a peek takes a number" $H \
	's/return \(u16\)\(\(\(unsigned int\)ATOMIC_READ\(ctr\) \+ 1u\) & RTW_SEQ_MASK\);/return rtw_seq_next(ctr);/'
mutant "a peek past 4095 not cut to its bits" $H \
	's/return \(u16\)\(\(\(unsigned int\)ATOMIC_READ\(ctr\) \+ 1u\) & RTW_SEQ_MASK\);/return (u16)(rtw_seq_last(ctr) + 1);/'
mutant "a draw is the counter before its increment" $H \
	's/\treturn \(unsigned int\)ATOMIC_INC_RETURN\(ctr\);/\treturn (unsigned int)ATOMIC_INC_RETURN(ctr) - 1u;/'
mutant "the number of a draw not cut to its bits" $H \
	's/\treturn \(u16\)\(draw & RTW_SEQ_MASK\);/\treturn (u16)draw;/'
mutant "a mark takes a draw" $H \
	's/\treturn \(unsigned int\)ATOMIC_READ\(ctr\) \+ 1u;/\treturn rtw_seq_draw(ctr);/'
mutant "a mark is the last draw" $H \
	's/\treturn \(unsigned int\)ATOMIC_READ\(ctr\) \+ 1u;/\treturn (unsigned int)ATOMIC_READ(ctr);/'
mutant "block-ack request reads the counter as a plain number" $M \
	's/ba_start = rtw_seq_mark\(&psta->sta_xmitpriv\.txseq_tid\[tid & 0x07\]\);/ba_start = psta->sta_xmitpriv.txseq_tid[tid \& 0x07].counter + 1;/'
mutant "block-ack request names its draw uncut" $M \
	's/start_seq = rtw_seq_of\(ba_start\);/start_seq = ba_start;/'
mutant "counter of a type the draw is not atomic on" $S \
	's/\tATOMIC_T txseq_tid\[16\];/\tu16 txseq_tid[16];/'

# the start of a TX block-ack session
mutant "the start moves to the draw after the frame" $H \
	's/\tunsigned int to = draw - RTW_BA_START_LAG;/\tunsigned int to = draw + 1u;/'
mutant "the start never moves" $H \
	's/\twhile \(\(int\)\(to - \(unsigned int\)cur\) > 0\) \{/\twhile (0) {/'
mutant "the start moves backward too" $H \
	's/\twhile \(\(int\)\(to - \(unsigned int\)cur\) > 0\) \{/\twhile (to != (unsigned int)cur) {/'
mutant "the start is stored, not swapped" $H \
	's/\t\tprev = ATOMIC_CMPXCHG\(start, cur, \(int\)to\);/\t\tATOMIC_SET(start, (int)to);\n\t\tprev = cur;/'
mutant "the frame at the start is refused" $H \
	's/\tif \(\(int\)\(draw - \(unsigned int\)cur\) < 0\)/\tif ((int)(draw - (unsigned int)cur) <= 0)/'
mutant "every frame is admitted" $H \
	's/\tif \(\(int\)\(draw - \(unsigned int\)cur\) < 0\)\n\t\treturn 0;\n//'
mutant "draws compared by 12 bits" $H \
	's/\tif \(\(int\)\(draw - \(unsigned int\)cur\) < 0\)/\tif (((draw - (unsigned int)cur) \& 0x800) != 0)/'
mutant "a lag of half the 12-bit numbers" $H \
	's/#define RTW_BA_START_LAG\t0x40000000u/#define RTW_BA_START_LAG\t2048u/'
mutant "the data path does not ask before it aggregates" $X \
	's/\t\t\t\tif \(pattrib->ampdu_en == _TRUE\n\t\t\t\t    && !rtw_ba_start_admit\(&psta->BA_starting_seqctrl\[pattrib->priority & 0x0f\], draw\)\)\n\t\t\t\t\tpattrib->ampdu_en = _FALSE;\n//'
mutant "the data path asks with the 12-bit number" $X \
	's/rtw_ba_start_admit\(&psta->BA_starting_seqctrl\[pattrib->priority & 0x0f\], draw\)/rtw_ba_start_admit(\&psta->BA_starting_seqctrl[pattrib->priority \& 0x0f], pattrib->seqnum)/'
mutant "the data path writes the start itself" $X \
	's/(\t\t\t\t\tpattrib->ampdu_en = _FALSE;\n)/$1\t\t\t\tATOMIC_SET(\&psta->BA_starting_seqctrl[pattrib->priority \& 0x0f], (int)draw);\n/'
mutant "the block-ack request leaves the start" $M \
	's/\t\t\tATOMIC_SET\(&psta->BA_starting_seqctrl\[tid & 0x07\], \(int\)ba_start\);\n//'
mutant "the start is a plain 16-bit number" $I \
	's/\tATOMIC_T BA_starting_seqctrl\[16\];/\tu16\tBA_starting_seqctrl[16];/'

mv_summary
