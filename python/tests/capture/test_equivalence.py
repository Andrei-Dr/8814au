# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""equivalence(): the installed C helper and the Python implementation, asked the same things.

Two halves. The check itself must be able to fail: a helper that lies in any one way is caught, named, and
the input that caught it can be run again. And the helper that is built here must pass it, over the inputs the
package makes, the inputs it keeps, and every radiotap header the driver's own builder can emit.
"""
import array
import os
import struct
import sys
import tempfile
import types
import unittest

import withhelper
from rtl8814au import _capture, radiotap
from rtl8814au._capture import _equiv, _impl, _py
from rtl8814au._capture.frame import PyFrame

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir))     # rtap_oracle is one up
import rtap_oracle  # noqa: E402

FAST = 'rtl8814au._capture._fast'
KEYS = ['differences', 'first', 'inputs', 'status', 'verdict']


class PyBase(object):
    __slots__ = ('ts_ns', 'len', 'cap_len', 'data', '_rtap')


def twin(**replaced):
    """A stand-in helper that answers exactly as the Python implementation does, except where replaced."""
    mod = types.ModuleType(FAST)
    mod.ABI, mod.VERSION, mod.FrameBase = _impl.ABI, 'twin', PyBase
    mod.harvest, mod.frames, mod.write_records = _py.harvest, _py.frames, _py.write_records
    mod.apply = lambda table, buf, off, avail: radiotap._Layout(buf, off).record(buf, off)
    for name, value in replaced.items():
        setattr(mod, name, value)
    return mod


def shape_off_by_one(ring, base, block_bytes, table):
    count = _py.harvest(ring, base, block_bytes, table)
    for row in range(count):
        if table[row * _py.WORDS + 6]:
            table[row * _py.WORDS + 6] += 1
    return count


def one_frame_short(ring, base, block_bytes, start, limit, cls):
    return _py.frames(ring, base, block_bytes, start, limit, cls)[:-1]


def another_reason(ring, base, block_bytes, table):
    try:
        return _py.harvest(ring, base, block_bytes, table)
    except _py.RingCorrupt as error:
        raise _py.RingCorrupt('chain' if error.reason != 'chain' else 'block_len', 'said otherwise') from None


def another_sentence(ring, base, block_bytes, start, limit, cls):
    try:
        return _py.frames(ring, base, block_bytes, start, limit, cls)
    except _py.RingCorrupt as error:
        raise _py.RingCorrupt(error.reason, 'the same reason in other words') from None


def never_refuses(ring, base, block_bytes, table):
    try:
        return _py.harvest(ring, base, block_bytes, table)
    except _py.RingCorrupt:
        return 0


def a_view_for_the_bytes(ring, base, block_bytes, start, limit, cls):
    made = _py.frames(ring, base, block_bytes, start, limit, cls)
    for frame in made:
        frame.data = bytearray(frame.data)
    return made


def the_wrong_class(ring, base, block_bytes, start, limit, cls):
    made = _py.frames(ring, base, block_bytes, start, limit, PyBase)
    return made


def a_second_late(ring, base, block_bytes, start, limit, cls):
    made = _py.frames(ring, base, block_bytes, start, limit, cls)
    for frame in made[:1]:
        frame.ts_ns += 1
    return made


def blows_up(*args):
    raise RuntimeError('the helper fell over')


def rows_not_written(ring, base, block_bytes, table):
    scratch = array.array('I', bytes(table))
    try:
        count = _py.harvest(ring, base, block_bytes, scratch)
    except _py.RingCorrupt:
        raise                                   # the rows of the good frames before it stay unwritten
    table[:] = scratch
    return count


def record_changed(change):
    def apply(table, buf, off, avail):
        return change(radiotap._Layout(buf, off).record(buf, off))
    return apply


def reads_one_byte_off(table, buf, off, avail):
    layout = radiotap._Layout(buf, off)
    return layout._pick(layout._unpack(bytes(buf[off:off + avail]) + b'\x00', layout.prefix + 1) + (None,))


def through(change):
    """A record writer that writes what the Python one writes, changed by change(bytes)."""
    def write(fd, ring, base, block_bytes, kind, limit, room):
        sink = _equiv.Sink()
        try:
            counts = _py.write_records(sink.w, ring, base, block_bytes, kind, limit, room)
            data = change(sink.take())
        finally:
            sink.close()
        if data:
            os.write(fd, data)
        return counts
    return write


def counts_one_more_cut(fd, ring, base, block_bytes, kind, limit, room):
    frames, written, cut, malformed, quiet, quiet_ampdu = _py.write_records(fd, ring, base, block_bytes, kind,
                                                                           limit, room)
    return frames, written, cut + (1 if frames else 0), malformed, quiet, quiet_ampdu


def counts_in_a_list(*args):
    return list(_py.write_records(*args))


def no_room(fd, ring, base, block_bytes, kind, limit, room):
    return _py.write_records(fd, ring, base, block_bytes, kind, limit, 1 << 62)


def no_limit(fd, ring, base, block_bytes, kind, limit, room):
    return _py.write_records(fd, ring, base, block_bytes, kind, 1 << 62 if limit >= 0 else limit, room)


def any_kind(fd, ring, base, block_bytes, kind, limit, room):
    return _py.write_records(fd, ring, base, block_bytes, kind if kind in (0, 1) else 0, limit, room)


def writes_a_lying_block(fd, ring, base, block_bytes, kind, limit, room):
    try:
        return _py.write_records(fd, ring, base, block_bytes, kind, limit, room)
    except _py.RingCorrupt:
        os.write(fd, b'half a record')
        raise


LIARS = {'a record without its last byte': dict(write_records=through(lambda data: data[:-1])),
         'one bit of the file flipped': dict(write_records=through(lambda data: data[:9] + bytes([data[9] ^ 1]) + data[10:] if len(data) > 9 else data)),
         'one more cut frame counted': dict(write_records=counts_one_more_cut),
         'counts in a list': dict(write_records=counts_in_a_list), 'the room ignored': dict(write_records=no_room),
         'the limit ignored': dict(write_records=no_limit), 'any kind taken': dict(write_records=any_kind),
         'bytes written before a refusal': dict(write_records=writes_a_lying_block),
         'the writer raises': dict(write_records=blows_up),
         'a record in a list': dict(apply=record_changed(list)),
         'a signed value read unsigned': dict(apply=record_changed(
             lambda r: tuple(v + 256 if i == 4 and v is not None and v < 0 else v for i, v in enumerate(r)))),
         'an absent value as 0': dict(apply=record_changed(lambda r: tuple(0 if v is None else v for v in r))),
         'a record one slot short': dict(apply=record_changed(lambda r: r[:-1])),
         'values read one byte off': dict(apply=reads_one_byte_off),
         'apply raises': dict(apply=blows_up),
         'shape off by one': dict(harvest=shape_off_by_one), 'one frame short': dict(frames=one_frame_short),
         'another reason': dict(harvest=another_reason), 'another sentence': dict(frames=another_sentence),
         'never refuses': dict(harvest=never_refuses), 'bytes that are a bytearray': dict(frames=a_view_for_the_bytes),
         'frames of the wrong class': dict(frames=the_wrong_class), 'a time off by one': dict(frames=a_second_late),
         'harvest raises': dict(harvest=blows_up), 'frames raises': dict(frames=blows_up),
         'rows before a refusal missing': dict(harvest=rows_not_written)}


def differs(mod, case):
    sink = _equiv.Sink()
    try:
        return _equiv.differs(mod, case, sink)
    finally:
        sink.close()


class Installed(unittest.TestCase):
    """equivalence() over stand-in helpers put where the real one is looked for."""

    def setUp(self):
        self.env = os.environ.pop('RTL8814AU_FORCE_PY', None)
        self.mod = sys.modules.pop(FAST, None)
        self.attr = _capture.__dict__.pop('_fast', None)
        _impl.forget()

    def tearDown(self):
        os.environ.pop('RTL8814AU_FORCE_PY', None)
        if self.env is not None:
            os.environ['RTL8814AU_FORCE_PY'] = self.env
        sys.modules.pop(FAST, None)
        _capture.__dict__.pop('_fast', None)
        if self.mod is not None:
            sys.modules[FAST] = self.mod
        if self.attr is not None:
            _capture._fast = self.attr
        _impl.forget()

    def install(self, mod):
        sys.modules[FAST] = mod         # None makes "from . import _fast" raise ImportError
        _impl.forget()

    def test_without_a_helper_there_is_nothing_to_compare_and_that_passes(self):
        self.install(None)
        self.assertEqual(_capture.equivalence(), {
            'status': 'absent', 'inputs': 0, 'differences': 0, 'first': None,
            'verdict': 'c_extension absent: nothing to compare'})

    def test_a_helper_that_answers_as_python_does_passes(self):
        self.install(twin())
        result = _capture.equivalence()
        self.assertEqual(sorted(result), KEYS)
        self.assertEqual((result['status'], result['differences'], result['first']), ('pass', 0, None))
        self.assertGreaterEqual(result['inputs'], _equiv.ROUNDS)
        self.assertIn('agree on %d inputs' % result['inputs'], result['verdict'])

    def test_every_way_of_lying_is_caught_and_its_first_input_runs_again(self):
        for name, replaced in LIARS.items():
            liar = twin(**replaced)
            self.install(liar)
            result = _capture.equivalence()
            self.assertEqual(sorted(result), KEYS, name)
            self.assertEqual(result['status'], 'fail', name)
            self.assertGreater(result['differences'], 0, name)
            self.assertLessEqual(result['differences'], result['inputs'], name)
            self.assertRegex(result['verdict'], r'^capture broken: the C and Python parsers disagree on %d inputs '
                             r'\(first: (kept input|input|header) \d+\)$' % result['differences'], name)
            # "first" is a line for equiv_inputs.txt: it holds the input whole
            if result['first'].startswith('rtap '):
                self.assertIn('apply', replaced, name)
                case = _equiv.parse_header(result['first'])
                self.assertEqual(_equiv.header_line(case), result['first'], name)
                self.assertTrue(_equiv.header_differs(liar, case), name)
                self.assertFalse(_equiv.header_differs(twin(), case), name)
            else:
                self.assertNotIn('apply', replaced, name)
                case = _equiv.parse(result['first'])
                self.assertEqual(_equiv.line_of(case), result['first'], name)
                self.assertTrue(differs(liar, case), name)
                self.assertFalse(differs(twin(), case), name)

    def test_the_answer_is_about_what_is_installed_not_about_what_is_switched_off(self):
        self.install(twin(frames=one_frame_short))
        os.environ['RTL8814AU_FORCE_PY'] = '1'
        self.assertEqual(_capture.equivalence()['status'], 'fail')
        self.install(twin())
        self.assertEqual(_capture.equivalence()['status'], 'pass')

    def test_it_never_raises_whatever_the_helper_is(self):
        broken = twin()
        del broken.frames, broken.FrameBase, broken.write_records     # then it does no job at all
        for mod in (broken, twin(harvest=None), twin(frames=5), twin(FrameBase=int), twin(write_records=None),
                    twin(write_records=lambda *a: None), twin(apply=None), twin(apply=lambda *a: None),
                    twin(FrameBase=5)):                 # this one cannot even be asked: no frame class can be made
            self.install(mod)
            result = _capture.equivalence()
            self.assertEqual(result['status'], 'fail', result)
            self.assertTrue(result['verdict'].startswith('capture broken: '), result['verdict'])

    def test_a_helper_with_a_job_this_version_cannot_compare_is_not_vouched_for(self):
        result = _equiv.run(twin(), ['harvest', 'a job of a later version'])
        self.assertEqual((result['status'], result['inputs']), ('fail', 0))
        self.assertIn('a job of a later version', result['verdict'])
        self.assertTrue(result['verdict'].startswith('capture broken: '))

    def test_a_helper_is_compared_in_the_jobs_it_does_and_in_no_other(self):
        writer_only = twin(harvest=blows_up)
        del writer_only.frames                      # then it does neither the harvest nor the parser job
        self.install(writer_only)
        self.assertEqual(_capture.engine_info(), {'c_extension': 'present', 'c_extension_version': 'twin',
                                                  'parser': 'python', 'harvest': 'python', 'writer': 'c'})
        self.assertEqual(_capture.equivalence()['status'], 'pass')

    def test_the_number_of_inputs_can_be_asked_for(self):
        self.install(twin())
        kept = len(list(_equiv.kept())) + len(list(_equiv.kept_headers()))
        self.assertEqual(_capture.equivalence(rounds=50)['inputs'], 50 + 50 + kept)     # ring blocks, headers
        os.environ['RTL8814AU_EQUIV_N'] = '70'
        self.addCleanup(os.environ.pop, 'RTL8814AU_EQUIV_N', None)
        self.assertEqual(_capture.equivalence()['inputs'], 70 + 70 + kept)
        # the kept inputs are part of every run
        block, header = next(c for _, c in _equiv.corpus(1)), next(c for _, c in _equiv.headers(1))
        self.addCleanup(setattr, _equiv, 'kept', _equiv.kept)
        self.addCleanup(setattr, _equiv, 'kept_headers', _equiv.kept_headers)
        _equiv.kept = lambda: iter([('kept input 9', block)])
        _equiv.kept_headers = lambda: iter([('kept input 10', header), ('kept input 11', header)])
        self.assertEqual(_capture.equivalence(rounds=50)['inputs'], 50 + 50 + 3)

    def test_a_kept_input_is_run_and_named(self):
        liar = twin(frames=one_frame_short)
        case = next(case for _, case in _equiv.corpus(200) if differs(liar, case))
        path = os.path.join(self.enterContext(tempfile.TemporaryDirectory()), 'kept.txt')
        with open(path, 'w', encoding='ascii') as f:
            f.write('# a comment\n\n%s\n' % _equiv.line_of(case))
        header = next(case for _, case in _equiv.headers(5))
        with open(path, 'a', encoding='ascii') as f:
            f.write('%s\n' % _equiv.header_line(header))
        self.assertEqual(list(_equiv.kept(path)), [('kept input 3', case)])
        self.assertEqual(_equiv.compare(liar, _equiv.kept(path)), (1, 1, ('kept input 3', _equiv.line_of(case))))
        self.assertEqual(list(_equiv.kept_headers(path)), [('kept input 4', header)])
        self.assertEqual(_equiv.compare_headers(twin(apply=blows_up), _equiv.kept_headers(path)),
                         (1, 1, ('kept input 4', _equiv.header_line(header))))


class Inputs(unittest.TestCase):
    """The inputs must keep reaching everything the two sides can say: a corpus that was all refusals, or
    had none, would compare nothing."""

    def test_the_same_inputs_everywhere(self):
        first = [_equiv.line_of(case) for _, case in _equiv.corpus(40)]
        self.assertEqual([_equiv.line_of(case) for _, case in _equiv.corpus(40)], first)
        self.assertEqual(len(set(first)), 40)
        self.assertNotEqual([_equiv.line_of(case) for _, case in _equiv.corpus(40, seed=1)], first)

    def test_they_reach_every_answer(self):
        harvests, frame_answers, windows, files = {}, {}, set(), {}
        sink = _equiv.Sink()
        self.addCleanup(sink.close)
        for _, case in _equiv.corpus(_equiv.ROUNDS):
            (answer, _), framed, (wrote, data) = _equiv.answers(None, case, sink)
            if isinstance(wrote[0], type):
                count, size, cut, malformed, quiet, quiet_ampdu = wrote[1]
                self.assertEqual(size, len(data))
                for kind in ((case[6], 'frames', min(count, 2)), 'cut' if cut else 'none cut',
                             'malformed' if malformed else 'none malformed',
                             'no signal, A-MPDU' if quiet_ampdu else 'no signal, none A-MPDU',
                             'no signal, unknown' if quiet > quiet_ampdu else 'no signal, none unknown',
                             'the room ended it' if count < min(case[7], struct.unpack_from('=I', case[0], case[1] + 12)[0]) else 'all of it'):
                    files[kind] = files.get(kind, 0) + 1
            else:
                files[wrote[:2]] = files.get(wrote[:2], 0) + 1
            kind = answer[:2] if isinstance(answer, tuple) else 'read'
            harvests[kind] = harvests.get(kind, 0) + 1
            kind = framed[:2] if isinstance(framed, tuple) else 'made'
            frame_answers[kind] = frame_answers.get(kind, 0) + 1
            if isinstance(framed, list):
                windows.add(min(len(framed), 3))
        reasons = ('block_len', 'first_offset', 'chain', 'frame_header', 'frame_data', 'frame_lengths')
        for reason in reasons:
            self.assertGreaterEqual(harvests.get(('RingCorrupt', reason), 0), 10, (reason, harvests))
            self.assertGreaterEqual(frame_answers.get(('RingCorrupt', reason), 0), 10, (reason, frame_answers))
        self.assertGreaterEqual(harvests.get(('ValueError', None), 0), 10, harvests)
        self.assertGreaterEqual(harvests['read'], _equiv.ROUNDS // 5, harvests)
        self.assertGreaterEqual(frame_answers['made'], _equiv.ROUNDS // 5, frame_answers)
        self.assertEqual(windows, {0, 1, 2, 3})
        for kind in [(k, 'frames', n) for k in (_py.PCAP, _py.PCAPNG) for n in (0, 1, 2)] + [
                'cut', 'none cut', 'malformed', 'none malformed', 'the room ended it', 'all of it',
                'no signal, A-MPDU', 'no signal, none A-MPDU', 'no signal, unknown', 'no signal, none unknown',
                ('ValueError', None)] + [('RingCorrupt', reason) for reason in reasons]:
            self.assertGreaterEqual(files.get(kind, 0), 10, (kind, files))
        self.assertEqual(set(harvests) | set(frame_answers),
                         set(('RingCorrupt', r) for r in reasons) | {('ValueError', None), 'read', 'made'})

    def test_the_headers_are_headers_the_rule_follows_of_many_shapes(self):
        shapes, chains, undecoded, values = set(), set(), 0, set()
        for _, (buf, off) in _equiv.headers(_equiv.ROUNDS):
            layout = radiotap._Layout(buf, off)             # raises if the rule cannot follow it
            shapes.add(layout.packed)
            chains.add((len(layout.record(buf, off)) - radiotap._FIXED) // 2)
            undecoded += bool(layout.undecoded)
            values.update(code for _, _, code in layout.table)
            self.assertEqual(radiotap.parse_rx(buf, off).to_dict()['it_len'], layout.it_len)
        self.assertGreater(len(shapes), _equiv.ROUNDS // 4)
        self.assertEqual(chains, {0, 1, 2, 3, 4})
        self.assertGreater(undecoded, _equiv.ROUNDS // 10)
        self.assertEqual(values, {'B', 'b', 'H', 'I'})
        self.assertEqual([c for _, c in _equiv.headers(30)], [c for _, c in _equiv.headers(30)])

    def test_a_block_as_the_test_kernel_lays_it(self):
        import fakekernel
        frames = [(b'\x00\x00\x12\x00' + bytes(14), 40, 7, 9), (b'', 3, 8, 1)]
        ours, theirs = bytearray(4096), bytearray(4096)
        self.assertEqual(_equiv.lay_block(ours, 0, frames, 82), fakekernel.write_block(theirs, 0, frames, tp_mac=82))
        self.assertEqual(ours, theirs)

    def test_blocks_of_payloads_hold_each_payload_once_in_order(self):
        payloads = [bytes([i % 256]) * (i % 90) for i in range(300)]
        got = []
        for case in _equiv.blocks_of(payloads, block_bytes=1024):
            ring, base, block_bytes, start, limit, rows, kind, most, room = case
            if kind == _py.PCAP:                    # each block comes once per kind of record
                got += [frame.data for frame in _py.frames(ring, base, block_bytes, start, limit, PyFrame)]
        self.assertEqual(got, payloads)


class TheHelperBuiltHere(unittest.TestCase):
    def setUp(self):
        self.fast = withhelper.helper(self)

    def test_it_passes_the_packages_own_check(self):
        result = _capture.equivalence()
        self.assertEqual((result['status'], result['differences']), ('pass', 0), result['verdict'])
        self.assertGreaterEqual(result['inputs'], _equiv.ROUNDS)

    def test_it_agrees_on_every_header_the_drivers_builder_emits(self):
        headers = [header for header, _ in rtap_oracle.vectors()]
        self.assertEqual(len(headers), rtap_oracle.LINES)
        inputs, differences, first = _equiv.compare_headers(
            self.fast, (('builder header', (b'\xee' * (i % 3) + h, i % 3)) for i, h in enumerate(headers)))
        self.assertEqual((inputs, differences, first), (rtap_oracle.LINES, 0, None))
        # whole, as a frame with a body behind it, and cut inside the header
        payloads = headers + [h + bytes(24) for h in headers[::7]] + [h[:len(h) - 1 - i % 9] for i, h in enumerate(headers[::5])]
        inputs, differences, first = _equiv.compare(self.fast, (('header block', case) for case in _equiv.blocks_of(payloads)))
        self.assertEqual((differences, first), (0, None))
        self.assertGreater(inputs, 500)

    def test_more_inputs_than_a_box_runs(self):
        rounds = int(os.environ.get('RTL8814AU_FUZZ_N', '20000'))
        inputs, differences, first = _equiv.compare(self.fast, _equiv.corpus(rounds, seed=20261209))
        self.assertEqual((inputs, differences, first), (rounds, 0, None))
        inputs, differences, first = _equiv.compare_headers(self.fast, _equiv.headers(rounds, seed=20261209))
        self.assertEqual((inputs, differences, first), (rounds, 0, None))


if __name__ == '__main__':
    unittest.main()
