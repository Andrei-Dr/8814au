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
fail=0 total=0

# the files the Makefile reads, in a scratch tree of the driver's layout; the source check reads every .c
# file of core, hal and os_dep, of which the scratch tree holds the ones that name the counter
FILES="include/rtw_seq.h include/rtw_xmit.h core/rtw_xmit.c core/rtw_mlme_ext.c"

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
	total=$((total + 1))
	scratch
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$root/$file" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	if ! mk seq-sites >"$tmp/sites.log" 2>&1; then
		echo "killed   $name (source check)"
		return
	fi
	if ! mk WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if sh -c '"$0" >"$1" 2>&1' "$tmp/t" "$tmp/run.log" 2>/dev/null; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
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
	's/(\t\t\t\t)pattrib->seqnum = rtw_seq_next\(&psta->sta_xmitpriv\.txseq_tid\[pattrib->priority\]\);/$1psta->sta_xmitpriv.txseq_tid[pattrib->priority].counter++;\n$1pattrib->seqnum = psta->sta_xmitpriv.txseq_tid[pattrib->priority].counter \& 0xFFF;/'
mutant "data frame not numbered" $X \
	's/\t\t\t\tpattrib->seqnum = rtw_seq_next\(&psta->sta_xmitpriv\.txseq_tid\[pattrib->priority\]\);\n//'
mutant "TDLS frame to the peer not numbered from the peer's counter" $X \
	's/pattrib->seqnum = rtw_seq_next\(&ptdls_sta->sta_xmitpriv\.txseq_tid\[pattrib->priority\]\);/pattrib->seqnum = 0;/'
mutant "TDLS frame through the AP numbered by a look" $X \
	's/(\t\} else if \(psta\) \{\n\t\tpattrib->seqnum = )rtw_seq_next\(/$1rtw_seq_last(/'
mutant "data frame numbered from another TID's counter" $X \
	's/(\t\t\t\tpattrib->seqnum = rtw_seq_next\(&psta->sta_xmitpriv\.txseq_tid\[)pattrib->priority\]/${1}0]/'
mutant "a peek takes a number" $H \
	's/return \(u16\)\(\(\(unsigned int\)ATOMIC_READ\(ctr\) \+ 1u\) & RTW_SEQ_MASK\);/return rtw_seq_next(ctr);/'
mutant "a peek past 4095 not cut to its bits" $H \
	's/return \(u16\)\(\(\(unsigned int\)ATOMIC_READ\(ctr\) \+ 1u\) & RTW_SEQ_MASK\);/return (u16)(rtw_seq_last(ctr) + 1);/'
mutant "block-ack request reads the counter as a plain number" $M \
	's/start_seq = rtw_seq_peek\(&psta->sta_xmitpriv\.txseq_tid\[tid & 0x07\]\);/start_seq = (psta->sta_xmitpriv.txseq_tid[tid \& 0x07].counter \& 0xfff) + 1;/'
mutant "block-ack request starts at the last number plus one, uncut" $M \
	's/start_seq = rtw_seq_peek\(&psta->sta_xmitpriv\.txseq_tid\[tid & 0x07\]\);/start_seq = rtw_seq_last(\&psta->sta_xmitpriv.txseq_tid[tid \& 0x07]) + 1;/'
mutant "counter of a type the draw is not atomic on" $S \
	's/\tATOMIC_T txseq_tid\[16\];/\tu16 txseq_tid[16];/'

echo "mutants: $total run, $fail not killed"
[ "$fail" -eq 0 ]
