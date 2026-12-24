#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
#
# Proof that the capture tests can fail: break a scratch copy of the SDK in one
# way at a time and require the tests to fail, in the test that is meant to
# catch it. The scratch tree must pass before any mutant runs, each mutated
# file is put back before the next mutant, and an edit that changes nothing is
# an error too (STALE), so this list cannot silently rot.
#
#   sh python/tests/capture/mutants.sh        PYTHON=... picks the interpreter,
#                                             MUTANT_TMP=... the scratch directory
#
# Each entry: name | file under python/src/rtl8814au | perl substitution
# applied to the whole file | the test that must fail.
set -u
cd "$(dirname "$0")" || exit 2
root=$(cd ../../.. && pwd) || exit 2
tmp=${MUTANT_TMP:-$(pwd)/mutant.tmp}
PYTHON=${PYTHON:-python3}
fail=0 total=0

rm -rf "$tmp" && mkdir -p "$tmp/tree/python" "$tmp/tree/include" "$tmp/tree/tools/rx-parser-test" || exit 2
cp -R "$root/api" "$tmp/tree/api" || exit 2
cp -R "$root/python/src" "$tmp/tree/python/src" || exit 2
mkdir -p "$tmp/tree/python/tests" && cp "$root"/python/tests/*.py "$root"/python/tests/*.txt "$tmp/tree/python/tests/" || exit 2
# the capture tests and their helpers, beside the others: one flat directory of test modules
cp "$root"/python/tests/capture/*.py "$tmp/tree/python/tests/" || exit 2
# the oracle of the radiotap tests: the driver's builder and the program that prints its headers
cp "$root/include/rtw_rx_radiotap.h" "$root/include/rtw_rx_quality.h" "$tmp/tree/include/" || exit 2
cp "$root/tools/rx-parser-test/Makefile" "$root/tools/rx-parser-test/rtap_vectors.c" \
	"$root/tools/rx-parser-test/rxparse_host.h" "$tmp/tree/tools/rx-parser-test/" || exit 2
find "$tmp/tree" -name __pycache__ -prune -exec rm -rf {} +
# a capture helper compiled in the checkout is not part of the scratch tree: the tests below are of the Python
# implementation, and mutants-helper.sh builds the helper it mutates
find "$tmp/tree" -name '_fast*.so' -delete

# A mutant may turn a loop into one that never ends. The tests are built to fail on that instead of hanging
# (the fake kernel gives up on an engine that waits or spins for good); the deadline here is for whatever
# they do not foresee: a run that is killed by it is not a clean kill and is reported as WRONG.
run_tests() {
	(cd "$tmp/tree/python/tests" && PYTHONDONTWRITEBYTECODE=1 PYTHONPATH="$tmp/tree/python/src" \
		RTL8814AU_FUZZ_N=20000 perl -e 'alarm 600; exec @ARGV' "$PYTHON" -m unittest "$@") >"$tmp/test.log" 2>&1
}

mutant() {
	name=$1 file=python/src/rtl8814au/$2 subst=$3 want=$4
	shift 4
	total=$((total + 1))
	cp "$tmp/tree/$file" "$tmp/orig" || exit 2
	perl -0pi -e "$subst" "$tmp/tree/$file"
	if cmp -s "$tmp/orig" "$tmp/tree/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
	elif run_tests "$@"; then
		echo "SURVIVED $name"
		fail=$((fail + 1))
	elif ! grep -qE "^(FAIL|ERROR): $want " "$tmp/test.log"; then
		echo "WRONG    $name: failed, but not in $want"
		grep -E '^(FAIL|ERROR): ' "$tmp/test.log" | head -5 | sed 's/^/    /'
		fail=$((fail + 1))
	else
		echo "killed   $name"
	fi
	cp "$tmp/orig" "$tmp/tree/$file" || exit 2
}

RTAP="test_radiotap_rx test_radiotap_memo test_radiotap_oracle test_radiotap_fuzz"
if ! run_tests $RTAP; then
	echo "BASELINE the unmutated scratch tree fails its tests:"
	tail -30 "$tmp/test.log"
	exit 1
fi
if grep -qE 'skipped' "$tmp/test.log"; then
	echo "BASELINE a test was skipped in the scratch tree (the oracle must run here):"
	tail -5 "$tmp/test.log"
	exit 1
fi

# ---- the C capture helper, and what chooses and checks it ----
. ./mutants-helper.sh

# ---- radiotap: the layout memo (which bytes name a layout, when a remembered layout may serve) ----
mutant "the memo is keyed without it_len" radiotap.py \
	's/\Qkey = _KEY(buf, off)[0]\E\n/key = _KEY(buf, off)[0] & ~0xffff0000\n/' \
	test_the_header_length_is_part_of_the_key $RTAP
mutant "the memo is keyed without the version byte" radiotap.py \
	's/\Qkey = _KEY(buf, off)[0]\E\n/key = _KEY(buf, off)[0] >> 8\n/' \
	test_the_version_byte_is_part_of_the_key $RTAP
mutant "the memo is keyed without the first presence word" radiotap.py \
	's/\Qkey = _KEY(buf, off)[0]\E\n/key = _KEY(buf, off)[0] & 0xffffffff\n/' \
	test_the_first_presence_word_is_part_of_the_key $RTAP
mutant "a remembered layout serves whatever presence words follow" radiotap.py \
	's/\Q(layout.tail is not None and buf[off + 8:off + layout.prefix] != layout.tail)\E/False/' \
	test_a_hit_is_not_used_when_the_later_presence_words_differ $RTAP
mutant "a remembered layout serves a buffer shorter than the header" radiotap.py \
	's/\Qelif layout.it_len > avail or \E/elif /' \
	test_a_hit_is_not_used_for_a_buffer_shorter_than_the_header $RTAP
mutant "the memo grows without a cap" radiotap.py \
	's/\Qif len(_MEMO) >= MEMO_CAP:\E/if False:/' \
	test_the_memo_never_exceeds_its_cap $RTAP
mutant "a full memo stops remembering instead of starting over" radiotap.py \
	's/\Q_MEMO.clear()\E[^\n]*\n\Q        _MEMO[key] = layout\E/return RadiotapRx(layout, buf, off)\n        _MEMO[key] = layout/' \
	test_a_full_memo_starts_over $RTAP

# ---- radiotap: the rule (bounds, alignment, the order of the presence words) ----
mutant "the version byte is not checked" radiotap.py \
	's/\Qif buf[off]:\E/if False:/' \
	test_version $RTAP
mutant "an it_len below the header is accepted" radiotap.py \
	's/\Qif it_len < 8:\E/if False:/' \
	test_length_below_a_header $RTAP
mutant "an it_len past the buffer is accepted" radiotap.py \
	's/\Qif it_len > avail:\E/if False:/' \
	test_truncated $RTAP
mutant "it_len is read big-endian" radiotap.py \
	's/\Qit_len = buf[off + 2] | buf[off + 3] << 8\E/it_len = buf[off + 3] | buf[off + 2] << 8/' \
	test_every_header_decodes_to_the_values_that_went_in $RTAP
mutant "a presence word may lie past it_len" radiotap.py \
	's/\Qif len(words) == _MAX_WORDS or at + 4 > it_len:\E/if len(words) == _MAX_WORDS:/' \
	test_presence_words_past_the_header $RTAP
mutant "any number of presence words" radiotap.py \
	's/\Qif len(words) == _MAX_WORDS or at + 4 > it_len:\E/if at + 4 > it_len:/' \
	test_a_seventeenth_presence_word $RTAP
mutant "an extended word without a namespace bit is accepted" radiotap.py \
	's/\Qelif not current:\E/elif False:/' \
	test_an_extended_word_without_a_namespace $RTAP

# ---- radiotap: vendor namespaces ----
mutant "the bits of a vendor's word are walked as radiotap fields" radiotap.py \
	's/\Q if not space[w] else 0\E//' \
	test_the_block_of_the_driver_is_decoded $RTAP
mutant "a vendor namespace header is not aligned" radiotap.py \
	's/\Qat = (at + 1) & -2\E/pass/' \
	test_a_strangers_block_is_reported_with_its_bytes $RTAP
mutant "a vendor namespace header may lie past it_len" radiotap.py \
	's/\Qif at + 6 > it_len:\E/if False:/' \
	test_a_truncated_vendor_header $RTAP
mutant "a skip length may run past it_len" radiotap.py \
	's/\Qif data + skip > it_len:\E/if False:/' \
	test_a_skip_length_past_the_header $RTAP
mutant "the radiotap namespace goes on at the vendor's data instead of behind it" radiotap.py \
	's/\Qat = data + skip\E/at = data/' \
	test_the_radiotap_namespace_resumes_behind_the_vendors_bytes $RTAP
mutant "a block of ours shorter than its layout is accepted" radiotap.py \
	's/\Qif mine and skip < ours.len:\E/if False:/' \
	test_our_block_shorter_than_its_layout $RTAP
mutant "both namespace bits in one word are accepted" radiotap.py \
	's/\Qif word & _NAMESPACE:\E(\n\s+raise RadiotapError\(\x27vendor_namespace\x27, \x27presence word %d opens a vendor)/if False:$1/' \
	test_both_namespace_bits_in_one_word $RTAP
mutant "a block is ours by its OUI alone" radiotap.py \
	's/\Q and sub_namespace == ours.sub_namespace\E//' \
	test_the_two_halves_of_our_name_make_a_stranger_of_each_other $RTAP
mutant "a block is ours without the vendor word saying it has the field" radiotap.py \
	's/\Qand first >> ours.field & 1)\E/and True)/' \
	test_our_name_without_the_blocks_field_is_not_decoded $RTAP
mutant "a value whose valid bit is clear is read" radiotap.py \
	's/\Q if valid >> (bits[group] + i) & 1 else None\E//' \
	test_a_value_whose_valid_bit_is_clear_reads_none $RTAP
mutant "a stranger's bytes are reported without a bound" radiotap.py \
	's/\Qmin(skip, _RAW_BYTES)\E/skip/' \
	test_a_long_block_is_cut_for_the_report_and_says_so $RTAP
mutant "the memo serves a layout to another vendor's header" radiotap.py \
	's/\Qelif layout.vendor_headers and not _same_vendor_headers(layout, buf, off):\E/elif False:/' \
	test_a_vendor_header_is_part_of_the_shape $RTAP
mutant "a field outside the table is not refused" radiotap.py \
	's/\Qif bit >= len(_FIELDS):\E/if bit >= 29:/' \
	test_a_field_outside_the_table $RTAP
mutant "fields are not aligned" radiotap.py \
	's/\Qat = (at + align - 1) & -align\E/pass/' \
	test_every_header_decodes_to_the_values_that_went_in $RTAP
mutant "a field may end past it_len" radiotap.py \
	's/\Qif at + size > it_len:\E/if False:/' \
	test_a_field_past_the_header $RTAP
mutant "bytes behind the last field are accepted" radiotap.py \
	's/\Qif at != it_len:\E/if False:/' \
	test_bytes_behind_the_last_field $RTAP
mutant "TSFT is not stepped over" radiotap.py \
	's/\Q_FIELDS = ((8, 8), \E/_FIELDS = ((0, 1), /' \
	test_a_field_this_driver_never_sends_in_front_moves_the_rest $RTAP

# ---- radiotap: where a value is read and what it means ----
mutant "the channel flags are read one byte off" radiotap.py \
	's/\Q(_CHAN, 2, \E/(_CHAN, 1, /' \
	test_every_header_decodes_to_the_values_that_went_in $RTAP
mutant "the A-MPDU reference is read as 16 bits" radiotap.py \
	's/\Q20: ((_AMPDU_REF, 0, \E.I.\),\),/20: ((_AMPDU_REF, 0, "H"),),/' \
	test_every_header_decodes_to_the_values_that_went_in $RTAP
mutant "the signal is read unsigned" radiotap.py \
	's/\Q5: ((_SIGNAL, 0, \E.b.\),\),/5: ((_SIGNAL, 0, "B"),),/' \
	test_every_header_decodes_to_the_values_that_went_in $RTAP
mutant "a good FCS is reported as bad" radiotap.py \
	's/\Qreturn not flags & 0x40\E/return bool(flags & 0x40)/' \
	test_every_header_decodes_to_the_values_that_went_in $RTAP
mutant "the rate is taken in units of 1000 kb/s" radiotap.py \
	's/\Qreturn rate * 500\E/return rate * 1000/' \
	test_every_header_decodes_to_the_values_that_went_in $RTAP
mutant "an MCS without a known index is reported" radiotap.py \
	's/\Qif not known & 0x02:\E/if False:/' \
	test_mcs_known_bits_decide_what_is_said $RTAP
mutant "a VHT user without a stream is reported" radiotap.py \
	's/\Qif not nss:\E/if False:/' \
	test_vht_known_bits_decide_what_is_said $RTAP
mutant "an extra word with a signal alone counts as a chain" radiotap.py \
	's/\Qelif [bit for bit, _ in fields] == [5, 11]:\E/elif [bit for bit, _ in fields][:1] == [5] and len(fields) > 1:/' \
	test_an_extra_word_with_other_fields_is_not_a_chain $RTAP
mutant "one key read alone comes from another field" radiotap.py \
	's/\Q(\E.antenna., _ANTENNA, /("antenna", _SIGNAL, /' \
	test_each_key_read_alone_equals_the_whole_dict $RTAP
mutant "a key of the dict comes from another slot" radiotap.py \
	's/\Q: r[_ANTENNA],\E/: r[_RATE],/' \
	test_every_header_decodes_to_the_values_that_went_in $RTAP

# ---- radiotap: the fuzz by itself must find these, or its agreement proves nothing ----
mutant "fuzz alone: fields are not aligned" radiotap.py \
	's/\Qat = (at + align - 1) & -align\E/pass/' \
	test_the_rule_and_the_second_reader_agree test_radiotap_fuzz
mutant "fuzz alone: bytes behind the last field are accepted" radiotap.py \
	's/\Qif at != it_len:\E/if False:/' \
	test_the_rule_and_the_second_reader_agree test_radiotap_fuzz
mutant "fuzz alone: an extended word without a namespace bit is accepted" radiotap.py \
	's/\Qelif not current:\E/elif False:/' \
	test_the_rule_and_the_second_reader_agree test_radiotap_fuzz
mutant "fuzz alone: both namespace bits in one word are accepted" radiotap.py \
	's/\Qif word & _NAMESPACE:\E(\n\s+raise RadiotapError\(\x27vendor_namespace\x27, \x27presence word %d opens a vendor)/if False:$1/' \
	test_the_rule_and_the_second_reader_agree test_radiotap_fuzz
mutant "fuzz alone: a remembered layout serves whatever presence words follow" radiotap.py \
	's/\Q(layout.tail is not None and buf[off + 8:off + layout.prefix] != layout.tail)\E/False/' \
	test_a_warm_memo_and_the_rule_agree test_radiotap_fuzz
mutant "fuzz alone: a remembered layout serves a buffer shorter than the header" radiotap.py \
	's/\Qelif layout.it_len > avail or \E/elif /' \
	test_a_warm_memo_and_the_rule_agree test_radiotap_fuzz
mutant "fuzz alone: the memo is keyed without it_len" radiotap.py \
	's/\Qkey = _KEY(buf, off)[0]\E\n/key = _KEY(buf, off)[0] & ~0xffff0000\n/' \
	test_a_warm_memo_and_the_rule_agree test_radiotap_fuzz

# ---- the capture filter ----
if ! run_tests test_bpf; then
	echo "BASELINE the unmutated scratch tree fails test_bpf:"
	tail -30 "$tmp/test.log"
	exit 1
fi
mutant "the filter reads it_len big-endian" _capture/bpf.py \
	's/\Q(_LDB_ABS, 0, 0, 3)\E/(_LDB_ABS, 0, 0, 7)/; s/\Q(_LDB_ABS, 0, 0, 2)\E/(_LDB_ABS, 0, 0, 3)/; s/\Q(_LDB_ABS, 0, 0, 7)\E/(_LDB_ABS, 0, 0, 2)/' \
	test_what_is_stored_is_what_the_definition_says test_bpf
mutant "a frame the filter cannot follow is dropped" _capture/bpf.py \
	's/(\(.keep_all.,\),\n\s*\(_RET_K, 0, 0, )SNAP_ALL\)/${1}0)/' \
	test_a_frame_the_filter_cannot_follow_is_kept_whole test_bpf
mutant "the first load is not behind a length test" _capture/bpf.py \
	's/(\(_LD_LEN, 0, 0, 0\),\n\s*\(_JGE_K, 0, .keep_all., )8\)/${1}0)/' \
	test_no_load_can_fall_outside_a_frame test_bpf
mutant "the radiotap version is not tested" _capture/bpf.py \
	's/\Q(_JEQ_K, 0, \E.keep_all.\Q, 0),\E/(_JEQ_K, 0, 0, 0),/' \
	test_what_is_stored_is_what_the_definition_says test_bpf
mutant "an it_len below the header is followed" _capture/bpf.py \
	's/(\(_OR_X, 0, 0, 0\),[^\n]*\n\s*\(_JGE_K, 0, .keep_all., )8\)/${1}0)/' \
	test_what_is_stored_is_what_the_definition_says test_bpf
mutant "a header that runs past the frame is followed" _capture/bpf.py \
	's/\Q(_JGE_X, 0, \E.keep_all.\Q, 0),\E/(_JGE_X, 0, 0, 0),/' \
	test_a_frame_the_filter_cannot_follow_is_kept_whole test_bpf
mutant "the guard accepts any link type" _capture/bpf.py \
	's/\Q(_JEQ_K, 0, \E.reject.\Q, linktype),\E/(_JEQ_K, 0, 0, linktype),/' \
	test_the_guard_rejects_other_link_types_our_own_frames_and_frames_without_a_device test_bpf
mutant "the guard keeps only our own transmissions" _capture/bpf.py \
	's/\Q(_JEQ_K, \E.reject.\Q, 0, _PACKET_OUTGOING),\E/(_JEQ_K, 0, "reject", _PACKET_OUTGOING),/' \
	test_the_guard_rejects_other_link_types_our_own_frames_and_frames_without_a_device test_bpf
mutant "sock_fprog is packed for one pointer size" _capture/bpf.py \
	's/\Qstruct.pack(\E.HP./struct.pack("=HI"/' \
	test_fprog_points_at_the_encoded_program test_bpf
mutant "drop-all stores frames" _capture/bpf.py \
	's/\QDROP_ALL = ((_RET_K, 0, 0, 0),)\E/DROP_ALL = ((_RET_K, 0, 0, SNAP_ALL),)/' \
	test_drop_all_stores_nothing test_bpf

# ---- the block walk: nothing a ring block says is trusted ----
if ! run_tests test_harvest; then
	echo "BASELINE the unmutated scratch tree fails test_harvest:"
	tail -30 "$tmp/test.log"
	exit 1
fi
mutant "blk_len is trusted" _capture/_py.py \
	's/\Qif used > block_bytes:\E/if False:/' \
	test_a_block_longer_than_a_block test_harvest
mutant "the first frame's offset is trusted" _capture/_py.py \
	's/\Qif first < _BLOCK_HDR or first > used:\E/if False:/' \
	test_a_first_frame_inside_the_block_header test_harvest
mutant "the frame count is trusted" _capture/_py.py \
	's/\Qif count > (used - first) \/\/ _FRAME_HDR:\E/if False:/' \
	test_a_count_no_block_could_hold test_harvest
mutant "a frame header may lie past the used bytes" _capture/_py.py \
	's/\Qif off + _FRAME_HDR > used:\E/if False:/' \
	test_a_next_offset_past_the_used_bytes test_harvest
mutant "frame bytes may lie past the used bytes" _capture/_py.py \
	's/\Qif mac < _FRAME_HDR or off + mac + cap > used:\E/if mac < _FRAME_HDR:/' \
	test_frame_bytes_past_the_used_bytes test_harvest
mutant "frame bytes may start inside the frame header" _capture/_py.py \
	's/\Qif mac < _FRAME_HDR or off + mac + cap > used:\E/if off + mac + cap > used:/' \
	test_a_data_offset_inside_the_frame_header test_harvest
mutant "tp_mac is taken as a constant" _capture/_py.py \
	's/\Qdata = base + off + mac\E/data = base + off + 96/' \
	test_each_frame_becomes_one_row test_harvest
mutant "a next offset may point into its own frame" _capture/_py.py \
	's/\Qif nxt < mac + cap:\E/if False:/' \
	test_a_next_offset_inside_its_own_frame test_harvest
mutant "more stored than on the wire is accepted" _capture/_py.py \
	's/\Qif cap > wire:\E/if False:/' \
	test_more_stored_than_was_on_the_wire test_harvest
mutant "the shape word ignores the radiotap version" _capture/_py.py \
	's/\Qif cap >= 8 and not ring[data]:\E/if cap >= 8:/' \
	test_the_shape_word_is_it_len_or_0 test_harvest
mutant "the shape word accepts an it_len past the stored bytes" _capture/_py.py \
	's/\Qif 8 <= it_len <= cap:\E/if 8 <= it_len:/' \
	test_the_shape_word_is_it_len_or_0 test_harvest

# ---- the ring: one leased block at a time, counted once, given back once ----
RING="test_ring test_ring_exits"
if ! run_tests $RING test_frame test_backend test_sample; then
	echo "BASELINE the unmutated scratch tree fails the ring, frame, backend or sample tests:"
	tail -30 "$tmp/test.log"
	exit 1
fi
mutant "a ring over the free memory is asked for" _capture/ring.py \
	's/\Qif block_bytes * blocks > mem_available \/\/ 4:\E/if False:/' \
	test_a_ring_over_a_quarter_of_the_free_memory $RING
mutant "a wait does not see a stop request" _capture/ring.py \
	's/\Qif self.stopped or self.ended:\E/if self.ended:/' \
	test_stop_ends_the_wait $RING
mutant "an interface that went down is an error" _capture/ring.py \
	's/\Qif event != -errno.ENETDOWN:\E/if True:/' \
	test_the_interface_went_down $RING
mutant "a gap in the block sequence is accepted" _capture/ring.py \
	's/\Qif seq != self._tally[3] + 1:\E/if False:/' \
	test_a_sequence_gap $RING
mutant "a block goes back while a slice of it is held" _capture/ring.py \
	's/\Qif _REFCOUNTS and self.exports() > 0:\E/if False:/' \
	test_a_kept_slice $RING
mutant "a release does not look at the sequence number" _capture/ring.py \
	's/\Qif seq == block.seq and status & _USER:\E/if status & _USER:/' \
	test_a_release_resumed_after_the_kernel_refilled_the_block $RING
mutant "frames left in a block are counted as returned" _capture/ring.py \
	's/\Qn = block.frames if self._taken is None else min(self._taken, block.frames)\E/n = block.frames/' \
	test_frames_taken_and_frames_left_in_a_block $RING
mutant "the kernel's counters are assigned, not summed" _capture/ring.py \
	's/\Qreturn sums[0] + packets - drops, sums[1] + drops, sums[2] + freezes\E/return packets - drops, drops, freezes/' \
	test_the_sums_survive_the_kernel_clearing_its_own $RING
mutant "drops are counted as stored" _capture/ring.py \
	's/\Qreturn sums[0] + packets - drops,\E/return sums[0] + packets,/' \
	test_stored_does_not_count_the_drops $RING
mutant "an unfinished statistics read still counts as exact where a read cannot land in its call" _capture/ring.py \
	's/\Q and not self._broken and self._reads_begun == self._reads_done\E/ and not self._broken/' \
	test_where_a_read_cannot_land_inside_its_call_an_interrupted_read_is_owned_up_to $RING
mutant "the kernel's answer is added to the sums and left in the log" _capture/ring.py \
	's/\Qself._counted = (self._counts(), [])\E/self._counted = (self._counts(), log)/' \
	test_the_sums_survive_the_kernel_clearing_its_own $RING
mutant "the sums are stored before the log is emptied" _capture/ring.py \
	's/\Q        self._counted = (self._counts(), [])\E/        self._counted = (self._counts(), log)\n        del log[:]/' \
	test_an_interrupt_at_every_line_and_the_reader_goes_on $RING
mutant "the statistics read is a plain call whose result is appended afterwards" _capture/backend.py \
	's/\Q_impl.land(log, self._sock.getsockopt, _SOL_PACKET, _PACKET_STATISTICS, STATS.size)\E/log.append(self._sock.getsockopt(_SOL_PACKET, _PACKET_STATISTICS, STATS.size))/' \
	test_the_read_lands_inside_its_call test_backend

# ---- close: stop the kernel, count, unmap, close the socket ----
mutant "a close does not stop the kernel first" _capture/ring.py \
	's/\Qself._hold.backend.attach(bpf.DROP_ALL)\E/pass/' \
	test_the_order $RING
mutant "a close does not count" _capture/ring.py \
	's/\Qif not drain or not self._quiet or self._done[_UNMAP] or self._done[_SHUT]:\E/if True:/' \
	test_the_order $RING
mutant "the kernel's open block is not counted" _capture/ring.py \
	's/(            total \+= count\n)(            if not status & _USER:\n                break\n)/$2$1/' \
	test_every_stored_frame_is_returned_or_unread $RING
mutant "a released block's old count is counted again" _capture/ring.py \
	's/\Qif block_seq != seq + 1:\E/if False:/' \
	test_released_blocks_are_not_counted_again $RING
mutant "the blocks are looked at once, not around the last read" _capture/ring.py \
	's/\Qif self._unseen == before:\E/if True:/' \
	test_a_frame_that_was_already_past_the_filter $RING
mutant "a close unmaps while the lease is alive" _capture/ring.py \
	's/            if hold\.lease is not None:\n                hold\.lease\.release\(\)\n                hold\.lease = None\n//' \
	test_a_block_still_held_was_handed_out $RING
mutant "a failed step ends the close" _capture/ring.py \
	's/\Qexcept Exception as error:                          # failed for good: go on\E\n\s*errors.append\(error\)/except Exception as error:\n                raise/' \
	test_every_step_runs_when_an_earlier_one_failed $RING
mutant "an error in a close is swallowed" _capture/ring.py \
	's/\n            raise first\n/\n            pass\n/' \
	test_every_step_runs_when_an_earlier_one_failed $RING
mutant "another error hides an interrupt" _capture/ring.py \
	's/\Qfirst = next((e for e in errors if not isinstance(e, Exception)), errors[0])\E/first = errors[0]/' \
	test_an_interrupt_is_raised_before_any_other_error $RING
mutant "a capture that was dropped is not closed" _capture/ring.py \
	's/\Qweakref.finalize(self, _let_go, self._hold, True)\E/weakref.finalize(self, int)/' \
	test_dropped_while_a_block_and_a_view_are_out $RING
mutant "a forked child may use the parent's capture" _capture/ring.py \
	's/\Qring._state = _FORKED\E/pass/' \
	test_the_child_cannot_touch_the_parents_capture $RING
mutant "an interrupted open keeps what it opened" _capture/ring.py \
	's/\Q            _let_go(self._hold, False)\E\n            raise/            raise/' \
	test_an_interrupt_at_every_line_of_an_open $RING

# ---- frames: owned copies, decoded when asked ----
mutant "a frame keeps a view of the ring" _capture/_py.py \
	's/\Qframe.data = view[at:at + cap].tobytes()\E/frame.data = view[at:at + cap]/' \
	test_making_frames_leaves_no_view_of_the_ring test_frame
mutant "the header is looked up at every read" _capture/frame.py \
	's/            return self\._rtap\n        except AttributeError:/            raise AttributeError\n        except AttributeError:/' \
	test_the_header_is_looked_up_once_per_frame test_frame
mutant "fcs_len does not come from the flag" _capture/frame.py \
	's/\Qreturn 4 if rtap is not None and rtap[\E.fcs_included.\Q] else 0\E/return 4 if rtap is not None else 0/' \
	test_fcs_len_comes_from_the_flag_alone test_frame
mutant "a header that fails the shape check is split anyway" _capture/frame.py \
	's/\Qreturn len(self.data)           # not a header\E/return 8                        # not a header/' \
	test_a_header_that_fails_the_shape_check_cannot_be_split test_frame

# ---- the capture socket ----
mutant "the socket delivers before it has its filter" _capture/backend.py \
	's/\Qsocket.socket(socket.AF_PACKET, socket.SOCK_RAW, 0)\E/socket.socket(socket.AF_PACKET, socket.SOCK_RAW, 3)/' \
	test_the_steps_in_order test_backend
mutant "a failed open leaves its socket open" _capture/backend.py \
	's/            if sock is not None:\n                sock\.close\(\)\n            self\._sock = self\._poller = None/            self._sock = self._poller = None/' \
	test_a_step_that_fails_undoes_the_steps_before_it test_backend
mutant "a failed open leaves its mapping" _capture/backend.py \
	's/            if mm is not None:\n                mm\.close\(\)\n            if sock is not None:/            if sock is not None:/' \
	test_a_step_that_fails_undoes_the_steps_before_it test_backend
mutant "an interface that is down is captured from" _capture/backend.py \
	's/\Qif not flags & _IFF_UP:\E/if False:/' \
	test_an_interface_that_is_down test_backend
mutant "an interface of any link type is captured from" _capture/backend.py \
	's/\Qif kind != self.linktype:\E/if False:/' \
	test_not_a_monitor_interface test_backend
mutant "a ring the kernel refused is not named" _capture/backend.py \
	's/.the kernel refused a ring of %s. % geometry/"the kernel refused a ring"/' \
	test_what_each_refusal_is_called test_backend

# ---- sample ----
mutant "sample counts the frames it left in a block as returned" _capture/session.py \
	's/\Qring.release(taken=len(got))\E/ring.release()/' \
	test_frames_up_to_the_limit test_sample
mutant "sample's deadline is per block" _capture/session.py \
	's/\Qblock = ring.next(-(-left \/\/ _NS_PER_MS))\E/block = ring.next(timeout_ms)/' \
	test_the_deadline_is_for_the_whole_sample test_sample
mutant "sample copies frame bodies when no payload was asked" _capture/session.py \
	's/\Qstore = \E.full. if payload else .radiotap./store = "full"/' \
	test_without_the_payload_the_kernel_cuts_to_the_header test_sample
mutant "an interrupted sample does not stop the kernel" _capture/session.py \
	's/\Qring.close(drain=False)\E/pass/' \
	test_an_interrupt_closes_the_capture_and_goes_on_up test_sample
mutant "a socket error leaves sample as an OSError" _capture/session.py \
	's/        if isinstance\(error, OSError\) and not isinstance\(error, CaptureError\):\n            raise _kernel\(error\) from None\n        raise\n/        raise\n/' \
	test_a_socket_error_is_a_capture_error test_sample
mutant "sample reports no malformed frame" _capture/session.py \
	's/\Qsum(1 for frame in frames if frame.rtap is None)\E/0/' \
	test_frames_whose_header_cannot_be_followed_are_delivered_and_counted test_sample

# ---- capture files: the two headers and one record ----
mutant "a pcap file says its timestamps are microseconds" pcap.py \
	's/\Q_PCAP_MAGIC_NS = 0xa1b23c4d\E/_PCAP_MAGIC_NS = 0xa1b2c3d4/' \
	test_the_file_header test_pcap
mutant "a pcap file says another link type" pcap.py \
	's/\QLINKTYPE_RADIOTAP = 127\E/LINKTYPE_RADIOTAP = 105/' \
	test_the_file_header test_pcap
mutant "a pcapng record is not padded to 32 bits" pcap.py \
	's/\Qpad = -cap % 4\E/pad = 0/' \
	test_a_packet_block test_pcap
mutant "a pcapng file does not say that its timestamps are nanoseconds" pcap.py \
	's/\Qpairs.append((_IF_TSRESOL, _NANOSECONDS))\E/pass/' \
	test_the_interface_block_without_anything_given test_pcap
mutant "the description takes the keys in the caller's order" pcap.py \
	's/\Qfor key in sorted(info, key=str):\E/for key in info:/' \
	test_the_same_input_gives_the_same_bytes test_pcap
mutant "a value that cannot be read back is written" pcap.py \
	's/ or .;. in value or any\(/ or any(/' \
	test_what_a_description_cannot_carry_is_refused test_pcap
mutant "the section header does not name its writer" pcap.py \
	's/\Q[(_SHB_USERAPPL, \E/[(_SHB_USERAPPL + 1, /' \
	test_the_section_header_names_the_writer test_pcap

# ---- write_records: a block's frames as file records ----
mutant "the record that crosses the room is written" _capture/_py.py \
	's/\Qsize = 16 + cap\E\n(\s+)\Qif written + pending + size > room:\E/size = 16 + cap\n${1}if False:/' \
	test_the_record_that_would_cross_the_room_is_not_written test_write_records
mutant "the frame limit is ignored" _capture/_py.py \
	's/\Qn = min(count, limit)\E/n = count/' \
	test_a_limit_of_frames test_write_records
mutant "a write that took only a part is not finished" _capture/_py.py \
	's/\Qif sent >= total:\E/if True:/' \
	test_a_write_that_takes_only_part_is_finished test_write_records
mutant "slices of the ring stay in the list when a write fails" _capture/_py.py \
	's/    finally:\n        del iov\[:\]\n\n\ndef _records/    finally:\n        pass\n\n\ndef _records/' \
	test_a_failed_write_goes_up_and_leaves_no_view_of_the_ring test_write_records
mutant "a header cut short on purpose counts as malformed" _capture/_py.py \
	's/\Qor it_len > wire:\E/or it_len > cap:/' \
	test_cut_and_malformed_are_counted_for_the_frames_written test_write_records
mutant "a frame stored whole counts as cut" _capture/_py.py \
	's/\Qif cap < wire:\E\n(\s+)\Qcut += 1\E/if cap <= wire:\n${1}cut += 1/' \
	test_every_frame_becomes_one_record test_write_records
mutant "every buffer of a block goes into one write call" _capture/_py.py \
	's/\Qif len(iov) + 3 > _IOV_MAX:\E/if False:/' \
	test_a_block_of_many_frames_takes_several_write_calls test_write_records
mutant "a pcapng record's closing length lies behind the wrong padding" _capture/_py.py \
	's/\Qclosing(heads, at_head + 28 + pad, size)\E/closing(heads, at_head + 28, size)/' \
	test_every_frame_becomes_one_record test_write_records

# ---- the filter that stores a byte count ----
mutant "a byte count stores frames the guard rejects" _capture/bpf.py \
	's/\Qreturn [(_RET_K, 0, 0, store), (\E.reject.\Q,), (_RET_K, 0, 0, 0)]\E/return [(_RET_K, 0, 0, store), ("reject",), (_RET_K, 0, 0, store)]/' \
	test_the_guard_rejects_other_link_types_our_own_frames_and_frames_without_a_device test_bpf
mutant "a byte count of zero is taken" _capture/bpf.py \
	's/\Qif not 1 <= store <= 0xffffffff:\E/if not 0 <= store <= 0xffffffff:/' \
	test_an_unknown_store_is_an_invalid_argument test_bpf
mutant "a byte count too large is told only the lower bound" _capture/bpf.py \
	's/\Qmust be 1 to %d, not %d\E. % \(0xffffffff, store\)/must be at least 1, not %d%.0s\x27 % (store, 0xffffffff)/' \
	test_an_unknown_store_is_an_invalid_argument test_bpf

# ---- capture(): frames into a new file ----
mutant "the file is made by a plain call, whose result an interrupt can lose" _capture/session.py \
	's/_impl\.land\(made, open, path, .xb., 0, None, None, None, True, _PRIVATE\)/made.append(open(path, "xb", 0, opener=_PRIVATE))/' \
	test_an_interrupt_wherever_one_can_arrive test_capture_file
mutant "land appends after the call has returned" _capture/_impl.py \
	's/\Qout.extend(map(call, *[(arg,) for arg in args]))\E/out.append(call(*args))/' \
	test_an_interrupt_wherever_one_can_arrive test_capture_file
mutant "an existing file is overwritten" _capture/session.py \
	's/_impl\.land\(made, open, path, .xb., 0, /_impl.land(made, open, path, "wb", 0, /; s/\Qif os.path.lexists(path):\E/if False:/' \
	test_an_existing_file_is_never_overwritten test_capture_file
mutant "a capture file takes the mode the umask leaves" _capture/session.py \
	's/\Qpartial(os.open, mode=0o600)\E/partial(os.open, mode=0o666)/' \
	test_the_file_is_its_owners_alone_whatever_the_umask test_capture_file
mutant "an existing file is not looked for before the capture opens" _capture/session.py \
	's/\Qif os.path.lexists(path):\E/if False:/' \
	test_an_existing_file_is_never_overwritten test_capture_file
mutant "a block whose write did not finish stays in the file" _capture/session.py \
	's/\Qos.ftruncate(out.fileno(), state[0])\E/pass/' \
	test_an_interrupt_inside_a_write_cuts_the_file_back_to_its_last_whole_block test_capture_file
mutant "the held block is counted as written whole" _capture/session.py \
	's/\Qtaken=state[5] if held.seq == state[4] else 0\E/taken=None/' \
	test_max_frames_is_exact_inside_a_block test_capture_file
mutant "an interrupt in a capture into a file goes up" _capture/session.py \
	's/        except KeyboardInterrupt:\n            ended = .interrupted./        except ZeroDivisionError:\n            ended = "interrupted"/' \
	test_an_interrupt_ends_the_capture_and_it_returns test_capture_file
mutant "a capture that was refused leaves its empty file" _capture/session.py \
	's/\Q_quietly(os.unlink, path)\E/pass/' \
	test_a_header_that_cannot_be_written_leaves_no_file test_capture_file
mutant "max_bytes does not reach the writer" _capture/session.py \
	's/\Qroom = _NO_LIMIT if max_bytes is None else max_bytes - size\E/room = _NO_LIMIT/' \
	test_max_bytes_bounds_the_file_and_the_crossing_record_is_not_written test_capture_file
mutant "max_frames is counted per block" _capture/session.py \
	's/\Qmin(block.frames, max_frames - frames)\E/min(block.frames, max_frames)/' \
	test_frames_go_to_a_new_pcapng_file test_capture_file
mutant "the duration is not looked at" _capture/session.py \
	's/            if wait <= 0:\n                return .duration./            if False:\n                return "duration"/' \
	test_a_duration_on_a_silent_channel test_capture_file
mutant "a snap length is not given to the kernel" _capture/session.py \
	's/\Qbpf.capture_program(backend.linktype, \E.full.\Q if snaplen is None else snaplen)\E/bpf.capture_program(backend.linktype, "full")/' \
	test_a_snap_length_is_cut_in_the_kernel_and_named_everywhere test_capture_file
mutant "a failed write does not say what the file still holds" _capture/session.py \
	's/\Qraise _write_failed(error, path, frames, size) from None\E/raise/' \
	test_a_write_that_fails_ends_the_capture_with_the_file_whole test_capture_file
mutant "a capture without a bound is started" _capture/session.py \
	's/\Qif duration_ms is None and max_frames is None and max_bytes is None:\E/if False:/' \
	test_at_least_one_bound test_capture_file

# ---- the comparison with tcpdump: what may pass ----
mutant "a capture that dropped frames is compared anyway" ../../tests/capdiff.py \
	's/\Qelif report[\E.kernel_dropped.\Q] != 0:\E/elif False:/' \
	test_what_makes_a_window_void test_capture_real
mutant "tcpdump's own drops are read from anywhere in its output" ../../tests/capdiff.py \
	's/\Qre.search(r\E.\Q(?m)^(\d+) packets dropped by kernel\E.\Q, tcpdump_said)\E/re.search(r"(\\d+) packets dropped by kernel", tcpdump_said[-1:] + "0 packets dropped by kernel")/' \
	test_what_makes_a_window_void test_capture_real
mutant "frames in another order pass" ../../tests/capdiff.py \
	's/\Qif theirs[at] == first and theirs[at:at + n] == ours:\E/if theirs[at] == first and sorted(theirs[at:at + n]) == sorted(ours):/' \
	test_a_frame_missing_changed_or_out_of_order_fails test_capture_real

# ---- the pcap reader: link type, clocks, a walk that trusts no length ----
mutant "microsecond timestamps are read as nanoseconds" pcap.py \
	's/\Qper = 1 if magic == _PCAP_MAGIC_NS else 1000\E/per = 1/' \
	test_microseconds_in_both_byte_orders test_pcap_read
mutant "a pcap file of another link type is read as radiotap" pcap.py \
	's/\Qif linktype != LINKTYPE_RADIOTAP and _other(linktype, on_other_linktype):\E/if False:/' \
	test_a_file_that_is_not_radiotap_is_refused test_pcap_read
mutant "a pcapng interface of another link type is read as radiotap" pcap.py \
	's/\Qif its_type != LINKTYPE_RADIOTAP and _other(its_type, on_other_linktype):\E/if False:/' \
	test_a_file_that_is_not_radiotap_is_refused test_pcap_read
mutant "a record that runs past the end is returned cut short" pcap.py \
	's/\Qif at + incl > end:\E/if False:/' \
	test_a_record_that_runs_past_the_end_ends_the_walk_with_the_frames_so_far test_pcap_read
mutant "a frame's length is taken from what was stored" pcap.py \
	's/\Qsec * 1000000000 + frac * per, orig,\E/sec * 1000000000 + frac * per, incl,/' \
	test_records_are_stepped_by_the_stored_length_and_no_length_is_corrected test_pcap_read
mutant "a power-of-two clock is read as a power of ten" pcap.py \
	's/\Qif tsresol & 0x80:\E/if False:/' \
	test_both_byte_orders_and_every_clock_resolution test_pcap_read
mutant "the closing length of a pcapng block is not checked" pcap.py \
	's/\Qdata, at + total - 4)[0] != total:\E/data, at + total - 4)[0] != total and False:/' \
	test_a_pcapng_block_that_lies_about_its_length_is_refused test_pcap_read

# ---- the stream: one reader, every frame handed out once or counted unread ----
mutant "a block left in the middle is counted as handed out whole" _capture/session.py \
	's/\Qtaken = cur[2] - length_hint(cur[1])\E/taken = None/' \
	test_frames_left_in_a_block_are_counted_unread test_stream
mutant "the next read does not take up what is left of the block" _capture/session.py \
	's/\Qand length_hint(cur[1]) and not self._ring.stopped):\E/and False):/' \
	test_the_next_call_takes_up_where_the_last_one_stopped test_stream
mutant "a block leased and never handed out is skipped" _capture/session.py \
	's/\Q            if cur is None or cur[0] != held.seq:\E\n\Q                return held\E\n/            if cur is None or cur[0] != held.seq:\n                pass\n/' \
	test_an_interrupt_wherever_one_can_arrive test_stream
mutant "a second reader is let in" _capture/session.py \
	's/\Qif reader is not None and reader.gi_frame is not None:\E/if False:/' \
	test_one_iterator_at_a_time test_stream
mutant "stop is looked at only while the ring waits" _capture/session.py \
	's/        if ring.stopped:\n            self.ended = .interrupted.\n            return None\n        held = ring.held/        held = ring.held/' \
	test_stop_ends_the_stream_at_the_next_block test_stream
mutant "a bound on the frames is counted per block" _capture/session.py \
	's/\Qleft -= before - length_hint(it)\E/left -= before/' \
	test_the_next_call_takes_up_where_the_last_one_stopped test_stream
mutant "a reader still alive goes on after the close" _capture/session.py \
	's/\Q            reader.close()              # a reader still alive ends here\E/            pass  #/' \
	test_a_reader_that_is_still_alive_hands_out_nothing_after_the_close test_stream
mutant "a pcapng simple packet block is stepped over" pcap.py \
	's/\Qelif kind in (2, 3):\E/elif False:/' \
	test_simple_packet_blocks_are_refused_not_skipped test_pcap_read
mutant "a pcapng interface's time offset is dropped" pcap.py \
	's/\Q_ns(high << 32 | low, tsresol) + offset\E/_ns(high << 32 | low, tsresol)/' \
	test_the_interface_time_offset_is_added test_pcap_read
mutant "two threads both get a reader" _capture/session.py \
	's/\Q_impl.land(held, _ACQUIRE, self._lock)\E/pass/' \
	test_two_threads_cannot_both_get_a_reader test_stream
# only the test named: the sweep of the whole stream would wait for good on the lock this mutant leaves taken
mutant "an interrupt as the lock is taken leaves it taken" _capture/session.py \
	's/\Q_impl.land(held, _ACQUIRE, self._lock)\E/held.append(self._lock.acquire())/' \
	test_an_interrupt_in_the_hand_out_of_a_reader_leaves_the_capture_readable \
	test_stream.EveryWayOut.test_an_interrupt_in_the_hand_out_of_a_reader_leaves_the_capture_readable
mutant "the report of a close refused for a kept slice is lost" _capture/session.py \
	's/\Qerror.report = self._report\E/pass/' \
	test_a_close_refused_for_a_kept_slice_still_says_the_report test_stream

# ---- the spool: whole blocks only, converted through the capture's record writer ----
mutant "a block whose write failed stays in the spool" _capture/spool.py \
	's/\Q                os.ftruncate(fd, size)\E/                pass/' \
	test_a_write_that_fails_cuts_the_spool_back_to_its_last_whole_block test_spool
mutant "a block that runs past the end of the spool is read" _capture/spool.py \
	's/\Qif nxt > end:\E/if False:/' \
	test_a_spool_cut_short_ends_with_the_blocks_before test_spool
mutant "a block read short from a spool cut during the conversion is converted" _capture/spool.py \
	's/\Qif len(data) < n:\E/if False:/' \
	test_a_spool_cut_short_while_it_converts_is_refused_and_the_interpreter_lives test_spool
mutant "a conversion that failed leaves its file" _capture/spool.py \
	's/\Q_quietly(os.unlink, out)\E/pass/' \
	test_a_block_that_lies_is_refused_and_no_file_is_left test_spool
mutant "the record total is summed over the slices" _capture/spool.py \
	's/\Q_py._send(fd, iov, total)\E/_py._send(fd, iov, sum(b.nbytes for b in iov))/' \
	test_an_interrupt_wherever_one_can_arrive test_spool
mutant "a spool block that does not rise is read" _capture/spool.py \
	's/\Qif blocks and seq <= blocks[-1][0]:\E/if False:/' \
	test_a_spool_whose_blocks_do_not_rise_is_refused test_spool
mutant "a spool's info text is read without its round trip through describe()" _capture/spool.py \
	's/\Qif pcap.describe(info) != description:\E/if False:/' \
	test_a_spool_whose_info_text_no_capture_file_can_carry_is_refused test_spool
mutant "a spool's info text that is not UTF-8 is read as U+FFFD" _capture/spool.py \
	"s/\\Qdescription = texts[name:].decode('utf-8')\\E/description = texts[name:].decode('utf-8', 'replace')/" \
	test_a_spool_whose_info_text_no_capture_file_can_carry_is_refused test_spool
mutant "a spool's info text that describe() would not write leaves as a ValueError" _capture/spool.py \
	"s/\\Qraise _refuse('an info text\\E/raise ValueError('an info text/" \
	test_a_spool_whose_info_text_no_capture_file_can_carry_is_refused test_spool
mutant "a spool's interface name that is not UTF-8 is read as U+FFFD" _capture/spool.py \
	"s/\\Qifname = texts[:name].decode('utf-8')\\E/ifname = texts[:name].decode('utf-8', 'replace')/" \
	test_a_spool_whose_interface_name_create_would_not_take_is_refused test_spool
mutant "a spool's interface name is read without the test create() makes" _capture/spool.py \
	's/\Qif not _an_ifname(ifname):\E\n(\s+raise _refuse)/if False:\n$1/' \
	test_a_spool_whose_interface_name_create_would_not_take_is_refused test_spool
mutant "an interface name with a NUL is one create() takes" _capture/spool.py \
	's/ and '"'"'\\0'"'"' not in ifname//' \
	test_arguments test_spool
mutant "an interface name over 255 characters is one create() takes" _capture/spool.py \
	's/\Q0 < len(ifname) <= 255\E/0 < len(ifname)/' \
	test_arguments test_spool
mutant "the spool writer takes a block that does not rise" _capture/spool.py \
	's/\Qif last is not None and seq <= last:\E/if False:/' \
	test_the_writer_refuses_a_block_that_does_not_rise test_spool

# ---- the hand vectors through tshark: what the builder never emits ----
mutant "the two 20 MHz halves of a 40 MHz channel read as 40" radiotap.py \
	's/\Q_MCS_BW_MHZ = (20, 40, 20, 20)\E/_MCS_BW_MHZ = (20, 40, 40, 40)/' \
	test_the_recorded_tshark_rows_agree_without_tshark test_capture_real
mutant "tshark's worked-out MCS rate is compared as the Rate field" ../../tests/capdiff.py \
	's/\QNone if not words[0] & 1 << 2 or one(\E/None if one(/' \
	test_the_recorded_tshark_rows_agree_without_tshark test_capture_real

# ---- the no-signal count: presence words only ----
mutant "a signal in the radiotap namespace is not seen" _capture/_py.py \
	's/\Qif radiotap and base == 0 and word & _P_SIGNAL:\E/if False:/' \
	test_a_signal_in_the_first_word test_no_signal
mutant "a continued namespace starts the field numbering again" _capture/_py.py \
	's/\Q            base += 32\E/            base = 0/' \
	test_bit_5_of_a_continued_namespace_is_field_37_not_a_signal test_no_signal
mutant "a vendor namespace is read as the radiotap one" _capture/_py.py \
	's/\Qradiotap, base = False, 0\E/radiotap, base = True, 0/' \
	test_bit_5_of_a_vendor_namespace_is_no_signal test_no_signal
mutant "the A-MPDU status is read from the last presence word" _capture/_py.py \
	's/\QNO_SIGNAL_AMPDU if first & _P_AMPDU\E/NO_SIGNAL_AMPDU if word \& _P_AMPDU/' \
	test_the_ampdu_status_counts_only_in_the_first_word test_no_signal
mutant "a header not all stored is judged" _capture/_py.py \
	's/\Q or it_len > wire or it_len > cap:\E/ or it_len > wire:/' \
	test_headers_that_cannot_be_judged test_no_signal
mutant "a presence chain may run one word past the bound" _capture/_py.py \
	's/\Qfor _ in range(_P_WORDS):\E/for _ in range(_P_WORDS + 1):/' \
	test_headers_that_cannot_be_judged test_no_signal
mutant "the file writer does not count the A-MPDU ones" _capture/_py.py \
	's/\Q            if how == NO_SIGNAL_AMPDU:\E\n\Q                quiet_ampdu += 1\E\n//' \
	test_every_frame_becomes_one_record test_write_records
mutant "a sample reports no no-signal count" _capture/session.py \
	's/\Qno_signal_count(frames)), payload)\E/None), payload)/' \
	test_the_document_is_the_catalogs test_sample

echo "capture mutants: $((total - fail)) of $total killed"
[ "$fail" -eq 0 ] || exit 1
rm -rf "$tmp"
