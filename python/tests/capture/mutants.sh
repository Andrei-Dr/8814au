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
cp "$root/include/rtw_rx_radiotap.h" "$tmp/tree/include/" || exit 2
cp "$root/tools/rx-parser-test/Makefile" "$root/tools/rx-parser-test/rtap_vectors.c" \
	"$root/tools/rx-parser-test/rxparse_host.h" "$tmp/tree/tools/rx-parser-test/" || exit 2
find "$tmp/tree" -name __pycache__ -prune -exec rm -rf {} +

run_tests() {
	(cd "$tmp/tree/python/tests" && PYTHONDONTWRITEBYTECODE=1 PYTHONPATH="$tmp/tree/python/src" \
		RTL8814AU_FUZZ_N=20000 "$PYTHON" -m unittest "$@") >"$tmp/test.log" 2>&1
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
mutant "a vendor namespace is walked as if it were radiotap fields" radiotap.py \
	's/\Qif word & _VENDOR:\E/if False:/' \
	test_vendor_namespace $RTAP
mutant "an extended word without a namespace bit is accepted" radiotap.py \
	's/\Qif not word & _NAMESPACE:\E/if False:/' \
	test_an_extended_word_without_a_namespace $RTAP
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
	's/\Qif not word & _NAMESPACE:\E/if False:/' \
	test_the_rule_and_the_second_reader_agree test_radiotap_fuzz
mutant "fuzz alone: the checks of a presence word run in another order" radiotap.py \
	's/(        if word & _VENDOR:\n            raise [^\n]*\n)(        words\.append\(word\)\n        if not word & _EXT:\n            break\n        if not word & _NAMESPACE:\n            raise [^\n]*\n[^\n]*\n)/$2$1/' \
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

echo "capture mutants: $((total - fail)) of $total killed"
[ "$fail" -eq 0 ] || exit 1
rm -rf "$tmp"
