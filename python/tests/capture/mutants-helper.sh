# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
#
# The mutants of the C capture helper and of what chooses and checks it. Read by mutants.sh (it is not a
# script of its own: it uses that file's scratch tree, its counters and its mutant function).
#
# A mutant of the C sources is compiled into the scratch tree's helper and must then fail a test of the
# helper: its own tests, the engine's comparison with the Python implementation, or the run of the C core
# under the sanitizers. A mutant that does not compile is an error of this list. The other sections of
# mutants.sh run without a helper in the scratch tree (their tests are of the Python implementation), so
# this section builds one when it begins and takes it away when it ends.
#
# Each entry: name | file | perl substitution | the test that must fail | the test module that holds it.
# A mutant that makes the helper read or write outside its memory names a test of test_cfast_host: there the
# sanitizers stop it and the test fails; inside the interpreter it would take the test run down with it.

helper_src=python/src/rtl8814au/_capture/_cfast
cp "$root"/python/tests/capture/*.c "$tmp/tree/python/tests/" || exit 2
cp "$root/python/hatch_build.py" "$tmp/tree/python/" || exit 2

build_helper() {
	CFLAGS="-Werror" "$PYTHON" "$tmp/tree/python/hatch_build.py" >"$tmp/build.log" 2>&1
}

# the tests of the helper: fewer inputs than a gate runs, a helper or a sanitizer that is missing is a failure
run_helper_tests() {
	(cd "$tmp/tree/python/tests" && PYTHONDONTWRITEBYTECODE=1 PYTHONPATH="$tmp/tree/python/src" \
		RTL8814AU_FUZZ_N=3000 RTL8814AU_REQUIRE_C=1 RTL8814AU_REQUIRE_SANITIZERS=1 \
		perl -e 'alarm 600; exec @ARGV' "$PYTHON" -m unittest "$@") >"$tmp/test.log" 2>&1
}

# hmutant NAME FILE SUBST WANT MODULES...: as mutant(), with the helper rebuilt around the tests when FILE is
# one of its C sources
hmutant() {
	name=$1 file=$2 subst=$3 want=$4
	shift 4
	total=$((total + 1))
	cp "$tmp/tree/$file" "$tmp/orig" || exit 2
	perl -0pi -e "$subst" "$tmp/tree/$file"
	c=; case "$file" in *.c|*.h) c=1 ;; esac
	if cmp -s "$tmp/orig" "$tmp/tree/$file"; then
		echo "STALE    $name: the pattern does not match $file"
		fail=$((fail + 1))
	elif [ -n "$c" ] && ! build_helper; then
		echo "WRONG    $name: the mutated helper does not compile"
		tail -3 "$tmp/build.log" | sed 's/^/    /'
		fail=$((fail + 1))
	elif run_helper_tests "$@"; then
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
	if [ -n "$c" ]; then build_helper || exit 2; fi
}

build_helper || { echo "BASELINE the helper does not build in the scratch tree:"; tail -5 "$tmp/build.log"; exit 1; }
if ! run_helper_tests test_fast test_equivalence test_cfast_host test_engine_info; then
	echo "BASELINE the unmutated scratch tree fails the helper's tests:"
	tail -30 "$tmp/test.log"
	exit 1
fi
if grep -qE 'skipped' "$tmp/test.log"; then
	echo "BASELINE a test of the helper was skipped in the scratch tree:"
	tail -5 "$tmp/test.log"
	exit 1
fi

# ---- the walk: every bound of core.c ----
hmutant "C: a block longer than a block is walked" $helper_src/core.c \
	's/\Qif ((uint64_t)used > (uint64_t)block_bytes)\E/if (0)/' \
	test_a_block_longer_than_a_block test_fast
hmutant "C: a first frame inside the block header is taken" $helper_src/core.c \
	's/\Qif (first < CAP_BLOCK_HDR || first > used)\E/if (first > used)/' \
	test_a_first_frame_inside_the_block_header test_fast
hmutant "C: a frame count no block could hold is believed" $helper_src/core.c \
	's/\Qif (count > (used - first) \/ CAP_FRAME_HDR)\E/if (0)/' \
	test_a_count_no_block_could_hold test_fast
hmutant "C: a frame header is read past the used bytes" $helper_src/core.c \
	's/\Qif (off + CAP_FRAME_HDR > used)\E/if (off > used)/' \
	test_the_packages_inputs_in_their_rings_and_alone test_cfast_host
hmutant "C: frame bytes past the used bytes are taken" $helper_src/core.c \
	's/\Qif (mac < CAP_FRAME_HDR || off + taken > used)\E/if (mac < CAP_FRAME_HDR)/' \
	test_the_packages_inputs_in_their_rings_and_alone test_cfast_host
hmutant "C: a data offset inside the frame header is taken" $helper_src/core.c \
	's/\Qif (mac < CAP_FRAME_HDR || off + taken > used)\E/if (off + taken > used)/' \
	test_a_data_offset_inside_the_frame_header test_fast
hmutant "C: more stored than was on the wire passes" $helper_src/core.c \
	's/\Qif (cap > wire)\E/if (0)/' \
	test_more_stored_than_was_on_the_wire test_fast
hmutant "C: a next offset inside its own frame is followed" $helper_src/core.c \
	's/\Qif ((uint64_t)nxt < taken) {\E/if (0) {/' \
	test_a_next_offset_inside_its_own_frame test_fast
hmutant "C: the shape word is given for a header longer than the stored bytes" $helper_src/core.c \
	's/\Qif (it_len >= 8 && it_len <= cap)\E/if (it_len >= 8)/' \
	test_the_shape_word_is_it_len_or_0 test_fast
hmutant "C: the shape word is given whatever the version" $helper_src/core.c \
	's/\Qif (cap >= 8 && !p[mac]) {\E/if (cap >= 8) {/' \
	test_the_shape_word_is_it_len_or_0 test_fast
hmutant "C: it_len is read in the machine's byte order of the wrong end" $helper_src/core.c \
	's/\Qit_len = (uint32_t)p[mac + 2] | (uint32_t)p[mac + 3] << 8;\E/it_len = (uint32_t)p[mac + 3] | (uint32_t)p[mac + 2] << 8;/' \
	test_the_shape_word_is_it_len_or_0 test_fast
hmutant "C: a table one row short is filled" $helper_src/core.c \
	's/\Qitems < (uint64_t)CAP_WORDS * w.count\E/items + CAP_WORDS < (uint64_t)CAP_WORDS * w.count/' \
	test_edges_of_the_arguments test_cfast_host
hmutant "C: the row of the frame before a refused link is not written" $helper_src/core.c \
	's/\Qif (got < 0 && !e->frame_ok)\E/if (got < 0)/' \
	test_the_rows_written_before_a_refusal_are_the_twins test_fast
hmutant "C: a refusal in other words than the twin's" $helper_src/core.c \
	's/\Q"frame %lld: %lld bytes stored of %lld"\E/"frame %lld: %lld bytes stored, of %lld"/' \
	test_a_refusal_is_the_twins_word_for_word test_fast
hmutant "C: the count is believed once the block header alone lies in the ring" $helper_src/core.c \
	's/\Qif (block_in_ring(ring_len, base, block_bytes) < 0)\E(\n\t\treturn refuse[^\n]*\n\tn = )/if (base < 0 || (uint64_t)base > ring_len || ring_len - (uint64_t)base < CAP_BLOCK_HDR)$1/' \
	test_frames_checks_the_whole_block_before_sizing_anything_by_its_count test_fast
hmutant "C: the count is read before the block header is found in the ring" $helper_src/core.c \
	's/\Qif (block_in_ring(ring_len, base, block_bytes) < 0)\E\n\t\treturn refuse[^\n]*\n(\tn = )/(void)ring_len;\n$1/' \
	test_edges_of_the_arguments test_cfast_host
hmutant "Python: frames() sizes its table before the whole block is found in the ring" python/src/rtl8814au/_capture/_py.py \
	's/\Q    _in_ring(ring, base, block_bytes)\E\n(\Q    count = _BLOCK\E)/$1/' \
	test_frames_checks_the_whole_block_before_sizing_anything_by_its_count test_harvest
hmutant "Python: write_records() sizes its table before the whole block is found in the ring" python/src/rtl8814au/_capture/_py.py \
	's/(\Qdef write_records(\E[\s\S]*?)\Q    _in_ring(ring, base, block_bytes)\E\n/$1/' \
	test_the_whole_block_is_checked_before_anything_is_sized_by_its_count test_write_records

hmutant "C: a signal in the radiotap namespace is not seen" $helper_src/core.c \
	's/(#define RT_P_SIGNAL\t)\(1u << 5\)/$1(1u << 6)/' \
	test_the_packages_inputs_in_their_rings_and_alone test_cfast_host
hmutant "C: a continued namespace starts the field numbering again" $helper_src/core.c \
	's/\Qbase += 32;\E/base = 0;/' \
	test_the_packages_inputs_in_their_rings_and_alone test_cfast_host
# ---- the binding: frames, their class, the collector ----
hmutant "C: frames() makes a window one frame short" $helper_src/module.c \
	's/\Qhi = bound(end, w.count);\E/hi = bound(end, w.count);\n\tif (hi > 0)\n\t\thi--;/' \
	test_a_window_of_the_block test_fast
hmutant "C: frames() takes a start below zero" $helper_src/module.c \
	's/\Qat_least_zero("start", start) < 0 || \E//' \
	test_a_window_below_zero_is_refused_by_name_before_the_ring_is_read test_fast
hmutant "C: frames() takes a limit below zero" $helper_src/module.c \
	's/\Q || at_least_zero("limit", limit) < 0\E//' \
	test_a_window_below_zero_is_refused_by_name_before_the_ring_is_read test_fast
hmutant "C: frames() lets a window end overflow" $helper_src/module.c \
	's/\Qend = start > LLONG_MAX - limit ? LLONG_MAX : start + limit;\E/end = start > LLONG_MAX - limit ? 0 : start + limit;/' \
	test_the_window_is_the_twins_for_any_start_and_limit test_fast
hmutant "C: write_records() takes a limit below zero" $helper_src/module.c \
	's/\t\Qif (at_least_zero("limit", limit) < 0)\E\n\t\treturn NULL;\n//' \
	test_a_limit_below_zero_is_refused_by_name_before_the_ring_is_read test_fast
hmutant "Python: frames() takes a start below zero" python/src/rtl8814au/_capture/_py.py \
	's/\Q    _at_least_zero(\E.start.\Q, start)\E\n//' \
	test_a_window_below_zero_is_refused_by_name_before_the_ring_is_read test_harvest
hmutant "Python: write_records() takes a limit below zero" python/src/rtl8814au/_capture/_py.py \
	's/(\Q(kind,))\E\n)\Q    _at_least_zero(\E.limit.\Q, limit)\E\n/$1/' \
	test_a_limit_below_zero_is_refused_by_name_before_the_ring_is_read test_write_records
hmutant "Python: a value below zero is taken" python/src/rtl8814au/_capture/_py.py \
	's/\Q    if value < 0:\E/    if value < -1:/' \
	test_a_window_below_zero_is_refused_by_name_before_the_ring_is_read test_harvest
hmutant "C: frames() makes frames of any class" $helper_src/module.c \
	's/\Q!PyType_IsSubtype((PyTypeObject *)cls, (PyTypeObject *)state->frame_base)\E/0/' \
	test_only_its_own_frame_classes_can_be_made test_fast
hmutant "C: a frame's time is its seconds alone" $helper_src/module.c \
	's/\Q(unsigned long long)f.sec * 1000000000ULL + f.nsec\E/(unsigned long long)f.sec * 1000000000ULL/' \
	test_one_frame_per_stored_frame test_fast
hmutant "C: the collector is not told what a frame keeps" $helper_src/module.c \
	's/\t\QPy_VISIT(((FrameBase *)self)->rtap);\E\n//' \
	test_a_cycle_through_what_a_frame_keeps_is_collected test_fast
hmutant "C: what a frame says can be set" $helper_src/module.c \
	's/\Q{"len", T_OBJECT_EX, offsetof(FrameBase, len), READONLY, NULL}\E/{"len", T_OBJECT_EX, offsetof(FrameBase, len), 0, NULL}/' \
	test_what_a_frame_says_cannot_be_set test_fast
hmutant "C: a refused block is a ValueError" $helper_src/module.c \
	's/\Qif (e->reason == CAP_TABLE) {\E/if (e->reason == CAP_TABLE || e->reason == CAP_CHAIN) {/' \
	test_a_chain_that_ends_early test_fast

# ---- the record writer ----
hmutant "C: the record that crosses the room is written" $helper_src/core.c \
	's/\Qif ((int64_t)(r->bytes + size) > r->room) {\E/if ((int64_t)r->bytes > r->room) {/' \
	test_the_record_that_would_cross_the_room_is_not_written test_fast
hmutant "C: the limit of frames is one too many" $helper_src/core.c \
	's/\Qif (r->limit <= 0) {\E/if (r->limit < 0) {/' \
	test_a_limit_of_frames test_fast
hmutant "C: a pcapng record is not padded" $helper_src/core.c \
	's/\Qpad = (0u - f.cap) & 3u;\E/pad = 0;/' \
	test_every_frame_becomes_one_record test_fast
hmutant "C: a pcapng record closes with another length" $helper_src/core.c \
	's/\Qstore32(head + 28 + pad, (uint32_t)size);\E/store32(head + 28 + pad, (uint32_t)size - pad);/' \
	test_every_frame_becomes_one_record test_fast
hmutant "C: a pcap record's header is taken one word early in the ring" $helper_src/core.c \
	's/\Qpieces[n].base = w->ring + f.hdr + 4;\E/pieces[n].base = w->ring + f.hdr;/' \
	test_every_frame_becomes_one_record test_fast
hmutant "C: cut frames are not counted" $helper_src/core.c \
	's/\Qif (f.cap < f.wire)\E/if (0)/' \
	test_cut_and_malformed_are_counted_for_the_frames_written test_fast
hmutant "C: three stored bytes are judged as a header" $helper_src/core.c \
	's/\Qif (!f.shape && f.cap >= 4) {\E/if (!f.shape && f.cap >= 3) {/' \
	test_cut_and_malformed_are_counted_for_the_frames_written test_fast
hmutant "C: a header longer than its frame is not malformed" $helper_src/core.c \
	's/\Qif (data[0] || it_len < 8 || it_len > f.wire)\E/if (data[0] || it_len < 8)/' \
	test_cut_and_malformed_are_counted_for_the_frames_written test_fast
hmutant "C: after a write that took a part, the rest starts one byte late" $helper_src/core.c \
	's/\Qpieces[first].base = (const uint8_t *)pieces[first].base + sent;\E/pieces[first].base = (const uint8_t *)pieces[first].base + sent + 1;/' \
	test_the_packages_inputs_in_their_rings_and_alone test_cfast_host
hmutant "C: after a write that took a part, the rest keeps its whole length" $helper_src/core.c \
	's/\t\t\Qpieces[first].len -= sent;\E\n//' \
	test_the_packages_inputs_in_their_rings_and_alone test_cfast_host
hmutant "C: the writer writes a block before it has checked all of it" $helper_src/module.c \
	's/\t\Qwhile ((got = cap_next(&w, &f, &e)) > 0)\E\n\t\t\Q;\E\n/\tgot = 0;\n\t(void)f;\n/' \
	test_a_block_that_lies_late_is_refused_before_a_byte_is_written test_fast
hmutant "C: a kind that is neither is written as pcapng" $helper_src/module.c \
	's/\t\Qif (kind > CAP_PCAPNG) {\E/\tif (kind > CAP_PCAPNG)\n\t\tkind = CAP_PCAPNG;\n\tif (0) {/' \
	test_an_unknown_kind_is_refused test_fast
hmutant "C: a write that a signal ended before it wrote is not tried again" $helper_src/module.c \
	's/\Qif (error == EINTR && PyErr_CheckSignals() == 0)\E/if (0)/' \
	test_a_signal_while_the_writer_waits_does_not_end_the_write test_fast

# ---- apply ----
hmutant "C: a value is read beyond the bytes of the header" $helper_src/core.c \
	's/\Qif ((uint64_t)at + size[entry[1]] > avail)\E/if ((uint64_t)at + size[entry[1]] > avail + 1)/' \
	test_radiotap_values_are_read_where_the_layout_says_and_never_outside_the_header test_cfast_host
hmutant "C: a signed value is read unsigned" $helper_src/core.c \
	's/\Q*value = p[0] < 128 ? p[0] : (int64_t)p[0] - 256;\E/*value = p[0];/' \
	test_every_header_the_drivers_builder_emits test_fast
hmutant "C: a 16-bit value is read from the wrong end" $helper_src/core.c \
	's/\Q*value = (int64_t)((uint32_t)p[0] | (uint32_t)p[1] << 8);\E/*value = (int64_t)((uint32_t)p[1] | (uint32_t)p[0] << 8);/' \
	test_every_header_the_drivers_builder_emits test_fast
hmutant "C: a slot one beyond the record is written" $helper_src/core.c \
	's/\Qif (entry[0] >= slots || entry[1] > CAP_U32)\E/if (entry[0] > slots || entry[1] > CAP_U32)/' \
	test_random_tables_and_headers_end_in_a_record_or_a_refusal test_fast
hmutant "C: a header that ends behind the buffer is read" $helper_src/module.c \
	's/\Qelse if (off < 0 || avail < 0 || off > buf.len || avail > buf.len - off)\E/else if (off < 0 || avail < 0 || off > buf.len)/' \
	test_values_are_never_read_outside_the_bytes_given test_fast

# ---- which implementation serves a capture, and what is said about it ----
hmutant "the frame maker ignores RTL8814AU_FORCE_PY" python/src/rtl8814au/_capture/_impl.py \
	's/\Q    mod = helper()\E\n\Q    if _does(mod, \E.harvest.\Q):\E/    mod = _installed()\n    if _does(mod, "harvest"):/' \
	test_the_frame_maker_is_pythons_without_a_helper_and_when_it_is_switched_off test_engine_info
hmutant "the record writer ignores RTL8814AU_FORCE_PY" python/src/rtl8814au/_capture/_impl.py \
	's/\Q    mod = helper()\E\n\Q    if _does(mod, \E.writer.\Q):\E/    mod = _installed()\n    if _does(mod, "writer"):/' \
	test_the_record_writer_is_what_the_writer_job_names test_engine_info
hmutant "a helper with a part of a job is given the job" python/src/rtl8814au/_capture/_impl.py \
	's/\Q        if not hasattr(mod, name):\E\n\Q            return False\E\n\Q    return True\E/        if hasattr(mod, name):\n            return True\n    return False/' \
	test_a_job_the_helper_has_only_a_part_of_is_python test_engine_info
hmutant "the parser is called C for frames Python makes" python/src/rtl8814au/_capture/_impl.py \
	's/\Q((\E.parser.\Q, (\E.apply.\Q, \E.harvest.\Q, \E.frames.\Q, \E.FrameBase.\Q)),\E/(("parser", ("apply",)),/' \
	test_the_parser_is_the_helpers_only_for_frames_the_helper_makes test_engine_info
hmutant "a helper's frames do not read their record through its apply" python/src/rtl8814au/_capture/frame.py \
	's/\Q            found._apply = self._apply\E\n//' \
	test_a_frames_full_rtap_is_read_through_the_class_parser_and_single_keys_are_not test_engine_info
hmutant "a refused header is kept with its traceback" python/src/rtl8814au/_capture/frame.py \
	's/\Qself._rtap = error.with_traceback(None)\E/self._rtap = error/' \
	test_a_frame_whose_header_was_refused test_fast
hmutant "a layout is packed with its signed values as unsigned" python/src/rtl8814au/radiotap.py \
	's/\Q_KIND = {\E.B.\Q: 0, \E.b.\Q: 1,\E/_KIND = {"B": 0, "b": 0,/' \
	test_every_header_the_drivers_builder_emits test_fast
hmutant "a layout is packed without its last value" python/src/rtl8814au/radiotap.py \
	's/\Qfor slot, at, code in table])\E/for slot, at, code in table[:-1]])/' \
	test_every_header_the_drivers_builder_emits test_fast

# ---- the comparison itself ----
hmutant "equivalence() does not look at the frames" python/src/rtl8814au/_capture/_equiv.py \
	's/\Q            out += [_harvested(mod.harvest, case), _framed(mod.frames, helper_frame(mod.FrameBase), case)]\E/            out += [_harvested(mod.harvest, case), _framed(_py.frames, PyFrame, case)]/' \
	test_every_way_of_lying_is_caught_and_its_first_input_runs_again test_equivalence
hmutant "equivalence() does not look at the rows written before a refusal" python/src/rtl8814au/_capture/_equiv.py \
	's/\Q    return answer, table.tobytes()\E/    return answer, (table.tobytes() if isinstance(answer, int) else b"")/' \
	test_every_way_of_lying_is_caught_and_its_first_input_runs_again test_equivalence
hmutant "equivalence() does not look at the file's bytes" python/src/rtl8814au/_capture/_equiv.py \
	's/\Q    return answer, sink.take()\E/    return answer, len(sink.take())/' \
	test_every_way_of_lying_is_caught_and_its_first_input_runs_again test_equivalence
hmutant "equivalence() takes a list for a tuple" python/src/rtl8814au/_capture/_equiv.py \
	's/\Q        answer = (type(answer), tuple(answer)) if isinstance(answer, tuple) else answer\E/        answer = (tuple, tuple(answer))/' \
	test_every_way_of_lying_is_caught_and_its_first_input_runs_again test_equivalence
hmutant "equivalence() does not look at the types of a record's values" python/src/rtl8814au/_capture/_equiv.py \
	's/\Q        return type(record), [(type(value), value) for value in record]\E/        return tuple, list(record)/' \
	test_every_way_of_lying_is_caught_and_its_first_input_runs_again test_equivalence
hmutant "equivalence() vouches for a helper it could not ask" python/src/rtl8814au/_capture/_equiv.py \
	's/\Q    try:\E\n\Q        return answers(mod, case, sink, jobs) != want\E\n\Q    except Exception:\E\n\Q        sink.take()\E\n\Q        return True\E/    try:\n        return answers(mod, case, sink, jobs) != want\n    except Exception:\n        sink.take()\n        return False/' \
	test_it_never_raises_whatever_the_helper_is test_equivalence
hmutant "equivalence() vouches for a job it cannot compare" python/src/rtl8814au/_capture/_equiv.py \
	's/\Q    unknown = [job for job in jobs if job not in JOBS]\E/    unknown = []/' \
	test_a_helper_with_a_job_this_version_cannot_compare_is_not_vouched_for test_equivalence
hmutant "equivalence() does not run the kept inputs" python/src/rtl8814au/_capture/_equiv.py \
	's/\Q        seen = compare(mod, kept(), jobs)\E/        seen = (0, 0, None)/' \
	test_the_number_of_inputs_can_be_asked_for test_equivalence
hmutant "the inputs are never damaged" python/src/rtl8814au/_capture/_equiv.py \
	's/\Q    damaged = rng.below(10) < 6\E/    damaged = False/' \
	test_they_reach_every_answer test_equivalence
hmutant "a helper is called absent when it is there and switched off" python/src/rtl8814au/_capture/_impl.py \
	's/\Q    mod = _installed()\E\n\Q    if mod is None:\E\n\Q        return {\E.status.\Q: \E.absent./    mod = helper()\n    if mod is None:\n        return {"status": "absent"/' \
	test_the_answer_is_about_what_is_installed_not_about_what_is_switched_off test_equivalence

# the other sections test the Python implementation: no helper in the scratch tree from here on
find "$tmp/tree" -name '_fast*.so' -delete
