#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the tests can fail: remove one rule at a time from a scratch
# copy of the header, rebuild, and require the test run to fail. A mutant
# that survives means that rule is not tested; a pattern that no longer
# matches the source is an error too, so this list cannot silently rot.
#
# Each entry: name | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
inc=${INC:-../../include}
file=rtw_rx_reorder.h
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
fail=0 total=0

mutant() {
	name=$1 subst=$2
	total=$((total + 1))
	rm -rf "$tmp" && mkdir "$tmp" || exit 2
	cp "$inc/$file" "$tmp"/
	perl -0pi -e "$subst" "$tmp/$file"
	if cmp -s "$inc/$file" "$tmp/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
		return
	fi
	# a removed rule may leave a variable unused: warnings are not the point here
	if ! make -s OUT="$tmp/t" INC="$tmp" WARN=-w "$tmp/t" >"$tmp/build.log" 2>&1; then
		echo "NOBUILD  $name (see $tmp/build.log)"
		fail=$((fail + 1))
		return
	fi
	if "$tmp/t" >"$tmp/run.log" 2>&1; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
}

mutant "a stale frame is judged by the window like any other" \
	's/\tif \(pnv == RTW_RX_PN_BAD\)\n\t\treturn RTW_RX_WIN_STALE;\n\t\*started = 1;/\t*started = 1;/'
mutant "a stale frame gives a window without a start its start" \
	's/\t\tif \(pnv == RTW_RX_PN_BAD\)\n\t\t\treturn RTW_RX_WIN_STALE;\n\t\t\*start = seq;/\t\t*start = seq;/'
mutant "a stale frame behind the window is called stale, not old" \
	's/(\tahead = \(u16\)\(seq - \*start\) & 0xfff;\n)(\tif \(ahead >= 0x800\) \{\n.*?\n\t\}\n)(\tif \(pnv == RTW_RX_PN_BAD\)\n\t\treturn RTW_RX_WIN_STALE;\n)/$1$3$2/s'
mutant "a frame behind the window is queued" \
	's/\tif \(ahead >= 0x800\) \{\n.*?\n\t\}\n//s'
mutant "behind reaches one number less far" \
	's/if \(ahead >= 0x800\)/if (ahead > 0x800)/'
mutant "the frame at the start does not move it" \
	's/\t\t\*start = \(u16\)\(\*start \+ 1\) & 0xfff;\n//'
mutant "the start moves on past 4095" \
	's/\*start = \(u16\)\(\*start \+ 1\) & 0xfff;/*start = (u16)(*start + 1);/'
mutant "the last number of the window moves it" \
	's/if \(ahead >= size\)/if (ahead >= size - 1)/'
mutant "the first number beyond the window waits in it" \
	's/if \(ahead >= size\)/if (ahead > size)/'
mutant "a frame beyond the end leaves the window where it was" \
	's/\t\t\*start = \(u16\)\(seq \+ 1 - size\) & 0xfff;\n//'
mutant "a moved window ends one number before the frame" \
	's/\*start = \(u16\)\(seq \+ 1 - size\) & 0xfff;/*start = (u16)(seq - size) & 0xfff;/'
mutant "a moved window is not folded into 12 bits" \
	's/\*start = \(u16\)\(seq \+ 1 - size\) & 0xfff;/*start = (u16)(seq + 1 - size);/'
mutant "the first frame does not place the window" \
	's/\t\t\*start = seq;\n//'
mutant "the distance is not folded into 12 bits" \
	's/ahead = \(u16\)\(seq - \*start\) & 0xfff;/ahead = (u16)(seq - *start);/'
mutant "a session begins one number late" \
	's/\*start = ssn & 0xfff;/*start = (ssn + 1) \& 0xfff;/'
mutant "a session begins at more than 12 bits of the number" \
	's/\*start = ssn & 0xfff;/*start = ssn;/'
mutant "a later session counts the frames of the one before as its own" \
	's/(\*start = ssn & 0xfff;\n)\t\*started = 0;\n/$1/'
mutant "a session begins with a frame through its window" \
	's/(\*start = ssn & 0xfff;\n)\t\*started = 0;/$1\t*started = 1;/'
mutant "a frame sent before the session is old" \
	's/\t\tif \(!\*started\)\n\t\t\treturn RTW_RX_WIN_BEFORE;\n//'
mutant "a frame behind the window always goes up" \
	's/return \(pnv == RTW_RX_PN_FIRST \|\| pnv == RTW_RX_PN_NEXT\) \? RTW_RX_WIN_LATE : RTW_RX_WIN_OLD;/return RTW_RX_WIN_BEFORE;/'
mutant "no frame is ever the session's first" \
	's/(\t\treturn RTW_RX_WIN_STALE;\n)\t\*started = 1;\n/$1/'
mutant "a stale frame is the session's first" \
	's/(\tif \(pnv == RTW_RX_PN_BAD\)\n\t\treturn RTW_RX_WIN_STALE;\n)(\t\*started = 1;\n)/$2$1/'
mutant "a hole is given up whenever the timer asks" \
	's/\tif \(waited > timeout\)\n\t\treturn 0;\n\treturn timeout \+ 1 - waited;/\treturn 0;/'
mutant "a hole is given up one tick early" \
	's/if \(waited > timeout\)/if (waited >= timeout)/'
mutant "a hole is never given up" \
	's/\tif \(waited > timeout\)\n\t\treturn 0;\n//'
mutant "the timer is asked again one tick early" \
	's/return timeout \+ 1 - waited;/return timeout - waited;/'
mutant "the timer is asked again one tick late" \
	's/return timeout \+ 1 - waited;/return timeout + 2 - waited;/'
mutant "the wait is counted from a clock that does not wrap" \
	's/unsigned long waited = now - oldest;/unsigned long waited = now > oldest ? now - oldest : 0;/'
mutant "the timer is asked again after the whole time, whatever has passed" \
	's/return timeout \+ 1 - waited;/return timeout + 1;/'
mutant "the order of sequence numbers is turned round" \
	's/return \(\(a - b\) & 0x800\) != 0;/return ((a - b) \& 0x800) == 0;/'
mutant "packet numbers overlap only when the first ones are equal" \
	's/return a <= b_end && b <= a_end;/return a == b;/'
mutant "packet numbers overlap by one end only" \
	's/return a <= b_end && b <= a_end;/return a <= b_end;/'
mutant "packet numbers overlap by the other end only" \
	's/return a <= b_end && b <= a_end;/return b <= a_end;/'
mutant "every frame fits" \
	's/(u64 above_pn, u64 pn, u64 pn_end\)\n\{\n)/$1\treturn 1;\n/'
mutant "the frame before is not compared" \
	's/\tif \(has_below && pn <= below_end\)\n\t\treturn 0;\n//'
mutant "the frame after is not compared" \
	's/\tif \(has_above && pn_end >= above_pn\)\n\t\treturn 0;\n//'
mutant "the frame before may end at the frame's first number" \
	's/has_below && pn <= below_end/has_below \&\& pn < below_end/'
mutant "the frame after may begin at the frame's last number" \
	's/has_above && pn_end >= above_pn/has_above \&\& pn_end > above_pn/'
mutant "the frame's span is left out after it" \
	's/has_above && pn_end >= above_pn/has_above \&\& pn >= above_pn/'
mutant "a frame is its own neighbor" \
	's/\tif \(qseq == seq\)\n\t\treturn;\n\tif \(rtw_rx_sn_before\(qseq, seq\)\)/\tif (rtw_rx_sn_before(qseq, seq))/'
mutant "the farthest frame before is the neighbor" \
	's/!nb->has_below \|\| rtw_rx_sn_before\(nb->below_seq, qseq\)/!nb->has_below || rtw_rx_sn_before(qseq, nb->below_seq)/'
mutant "the farthest frame after is the neighbor" \
	's/!nb->has_above \|\| rtw_rx_sn_before\(qseq, nb->above_seq\)/!nb->has_above || rtw_rx_sn_before(nb->above_seq, qseq)/'
mutant "the frame before ends at its first number" \
	's/nb->below_end = qend;/nb->below_end = qpn;/'
mutant "the frame after begins at its last number" \
	's/nb->above_pn = qpn;/nb->above_pn = qend;/'
mutant "the arrival's number is not masked" \
	's/w->seq = seq & 0xfff;/w->seq = seq;/'
mutant "a frame of another key is compared" \
	's/\tif \(!same_key\)\n\t\treturn 0;\n\tif \(qseq == w->seq/\tif (qseq == w->seq/'
mutant "the same frame again with its own number is a twin" \
	's/if \(qseq == w->seq \|\| !rtw_rx_pn_overlap/if (!rtw_rx_pn_overlap/'
mutant "a frame is a twin when it shares no number" \
	's/\|\| !rtw_rx_pn_overlap\(w->pn, w->pn_end, qpn, qend\)\)/|| rtw_rx_pn_overlap(w->pn, w->pn_end, qpn, qend))/'
mutant "two twins count as one" \
	's/\tif \(w->twins < 2\)\n\t\tw->twins\+\+;/\tw->twins = 1;/'
mutant "a frame of another key is a neighbor" \
	's/\tif \(!same_key \|\| qseq == w->twin_seq\)\n\t\treturn;/\tif (qseq == w->twin_seq)\n\t\treturn;/'
mutant "the twin is its own neighbor" \
	's/\tif \(!same_key \|\| qseq == w->twin_seq\)\n\t\treturn;/\tif (!same_key)\n\t\treturn;/'
mutant "the twin's neighbors are the frame's" \
	's/rtw_rx_nb_add\(&w->around, w->twin_seq, /rtw_rx_nb_add(\&w->around, w->seq, /'
mutant "no frame is a copy" \
	's/\tif \(!w->twins\)\n\t\treturn RTW_RX_COPY_NONE;/\treturn RTW_RX_COPY_NONE;/'
mutant "no twin is evicted" \
	's/\t\treturn RTW_RX_COPY_EVICT;\n/\t\treturn RTW_RX_COPY_REFUSE;\n/'
mutant "a twin is evicted when both fit" \
	's/\n\t    && !rtw_rx_nb_fits\(&w->around, w->twin_pn, w->twin_end\)\)/)/'
mutant "a twin is evicted when the frame does not fit either" \
	's/if \(w->twins == 1 && rtw_rx_nb_fits\(&w->at, w->pn, w->pn_end\)\n/if (w->twins == 1\n/'
mutant "a twin is evicted when there are two" \
	's/if \(w->twins == 1 && rtw_rx_nb_fits/if (rtw_rx_nb_fits/'

mutant "a late frame is old" \
	's/return \(pnv == RTW_RX_PN_FIRST \|\| pnv == RTW_RX_PN_NEXT\) \? RTW_RX_WIN_LATE : RTW_RX_WIN_OLD;/return RTW_RX_WIN_OLD;/'
mutant "every fresh frame behind the window is late" \
	's/return \(pnv == RTW_RX_PN_FIRST \|\| pnv == RTW_RX_PN_NEXT\) \? RTW_RX_WIN_LATE/return pnv != RTW_RX_PN_BAD ? RTW_RX_WIN_LATE/'
mutant "a frame without a key behind the window is late" \
	's/return \(pnv == RTW_RX_PN_FIRST \|\| pnv == RTW_RX_PN_NEXT\) \? RTW_RX_WIN_LATE/return (pnv == RTW_RX_PN_FIRST || pnv == RTW_RX_PN_NEXT || pnv == RTW_RX_PN_NONE) ? RTW_RX_WIN_LATE/'
mutant "a copy is not bad" \
	's/\tif \(copy == RTW_RX_COPY_REFUSE\)\n\t\treturn RTW_RX_PN_BAD;\n//'
mutant "the lowest number that waits is not compared" \
	's/if \(w->has_low && w->low <= w->pn_end\)/if (w->has_low)/'
mutant "a frame is first when the lowest that waits begins at its last number" \
	's/w->low <= w->pn_end\)/w->low < w->pn_end)/'
mutant "the frame's span is left out against the lowest" \
	's/w->low <= w->pn_end\)/w->low <= w->pn)/'
mutant "no frame is first" \
	's/(\t\treturn RTW_RX_PN_OK;\n)\treturn RTW_RX_PN_FIRST;/$1\treturn RTW_RX_PN_OK;/'
mutant "the lowest number is not kept" \
	's/\t\tif \(!w->has_low \|\| qpn < w->low\) \{\n\t\t\tw->has_low = 1;\n\t\t\tw->low = qpn;\n\t\t\}\n//'
mutant "the highest number is kept" \
	's/qpn < w->low\)/qpn > w->low)/'
mutant "a twin counts for the lowest" \
	's/(\t\treturn 0;\n\t\}\n)(\tif \(w->twins < 2\))/$1\tif (!w->has_low || qpn < w->low) {\n\t\tw->has_low = 1;\n\t\tw->low = qpn;\n\t}\n$2/'
mutant "the key's next number waits for the hole in front of it" \
	's/\tif \(pnv == RTW_RX_PN_NEXT && ahead < size\) \{\n\t\t\*start = seq;\n\t\tahead = 0;\n\t\}\n//'
mutant "the key's next number beyond the window takes the start" \
	's/if \(pnv == RTW_RX_PN_NEXT && ahead < size\) \{/if (pnv == RTW_RX_PN_NEXT) {/'
mutant "the key's next number behind the window is old" \
	's/return \(pnv == RTW_RX_PN_FIRST \|\| pnv == RTW_RX_PN_NEXT\) \?/return pnv == RTW_RX_PN_FIRST ?/'
mutant "no frame is the key's next" \
	's/\tif \(w->pn == next && !w->taken\)\n\t\treturn RTW_RX_PN_NEXT;\n//'
mutant "a taken place does not stop the next number" \
	's/if \(w->pn == next && !w->taken\)/if (w->pn == next)/'
mutant "the key's next is the frame's last number" \
	's/if \(w->pn == next && !w->taken\)/if (w->pn_end == next \&\& !w->taken)/'
mutant "a copy can be the key's next" \
	's/(\tif \(copy == RTW_RX_COPY_REFUSE\)\n\t\treturn RTW_RX_PN_BAD;\n)(\tif \(w->pn == next && !w->taken\)\n\t\treturn RTW_RX_PN_NEXT;\n)/$2$1/'
mutant "only a frame of the key takes the place" \
	's/\tif \(qseq == w->seq\)\n\t\tw->taken = 1;\n(\tif \(!same_key\)\n\t\treturn 0;\n)/$1\tif (qseq == w->seq)\n\t\tw->taken = 1;\n/'
mutant "no place is ever taken" \
	's/\t\tw->taken = 1;\n/\t\tw->taken = 0;\n/'
mutant "a session always begins at the request's number" \
	's/\treturn ahead < 0x800 \? trusted : ssn;/\treturn ssn;/'
mutant "a session begins at any note" \
	's/\treturn ahead < 0x800 \? trusted : ssn;/\treturn trusted;/'
mutant "no note is any number" \
	's/\tif \(trusted > 0xfff\)\n\t\treturn ssn;\n//'
mutant "a note half the space ahead places the window" \
	's/\treturn ahead < 0x800 \? trusted : ssn;/\treturn ahead <= 0x800 ? trusted : ssn;/'
mutant "a note just short of half the space ahead does not" \
	's/\treturn ahead < 0x800 \? trusted : ssn;/\treturn ahead < 0x7ff ? trusted : ssn;/'
mutant "the distance to the note is not folded into 12 bits" \
	's/\tahead = \(u16\)\(trusted - ssn\) & 0xfff;/\tahead = (u16)(trusted - ssn);/'
mutant "the request's number keeps the bits above 12" \
	's/(rtw_rx_win_place\(u16 ssn, u16 trusted\)\n\{\n\tu16 ahead;\n\n)\tssn &= 0xfff;\n/$1/'
mutant "the note is measured the wrong way round" \
	's/\tahead = \(u16\)\(trusted - ssn\) & 0xfff;/\tahead = (u16)(ssn - trusted) & 0xfff;/'

rm -rf "$tmp"
echo "mutants: $((total - fail)) of $total killed"
[ "$fail" = 0 ]
