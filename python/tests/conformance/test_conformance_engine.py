# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The capture engine's rows (decisions 20, 25, 26): the engine driver.identity declares is the one the run
expects (the forced pure-Python pass included), the engine's own C-against-Python self-check, and the
monitor.sample timing line with its budget; every row names the interpreter that ran it."""
import argparse
import hashlib
import io
import json
import os
import platform
import sys
import tempfile
import unittest

from rtl8814au import _capture
from rtl8814au.conformance import runner
from rtl8814au.conformance.cases import driver_identity, monitor_sample
from rtl8814au.conformance.check import Ctx, Fail, Skip

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_conformance_runner import SRCV, module, ok, tree  # noqa: E402

PURE = {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python',
        'writer': 'python'}
HELPER = dict(PURE, c_extension='present', c_extension_version='1', parser='c', harvest='c', writer='c')
OFF = dict(PURE, c_extension='present-but-disabled', c_extension_version='1')


class FS(object):
    def read(self, path):
        return 'CapEff:\t000001ffffffffff\n' if path == '/proc/self/status' else None

    def listdir(self, path):
        return None

    def realpath(self, path):
        return None


def ident_call(engine, frames=100, duration_ms=150):
    def call(op, args, **kw):
        res = {'driver.identity': {'capture_engine': engine},
               'iface.info': {'ifname': 'wlan0', 'iftype': 'monitor', 'up': True, 'freq': 2437, 'width': 20},
               'adapter.capabilities': {'bands': {'2ghz': {'freqs': [2412, 2437], 'disabled': [], 'widths': [20, 40],
                                                          'flags': {}}}},
               'link.set_state': {}, 'iface.set_channel': {}, 'iface.set_type': {},
               'monitor.sample': {'frames': [{'ts_ns': 1}] * frames,
                                  'capture': {'duration_ms': duration_ms, 'frames_returned': frames}}}[op]
        return {'ok': True, 'op': op, 'result': res, 'changed': False, 'previous': {}, 'warnings': []}
    return call


def ctx(call, **args):
    a = dict(ifname='wlan0', expect_engine=None, sample_budget_ms=None)
    a.update(args)
    return Ctx(call, FS(), argparse.Namespace(**a), 'driver.identity')


class Declared(unittest.TestCase):
    def test_the_expected_engine_passes(self):
        for want, eng in (('absent', PURE), ('present', HELPER), ('present-but-disabled', OFF)):
            driver_identity.case_capture_engine_is_the_one_expected(ctx(ident_call(eng), expect_engine=want))

    def test_another_engine_fails(self):
        with self.assertRaisesRegex(Fail, "c_extension 'present', the run expects 'present-but-disabled'"):
            driver_identity.case_capture_engine_is_the_one_expected(ctx(ident_call(HELPER),
                                                                        expect_engine='present-but-disabled'))

    def test_a_disabled_helper_that_still_parses_fails(self):
        with self.assertRaisesRegex(Fail, 'without the helper'):
            driver_identity.case_capture_engine_is_the_one_expected(
                ctx(ident_call(dict(OFF, parser='c')), expect_engine='present-but-disabled'))

    def test_an_unknown_engine_is_a_usage_error(self):
        rc = runner.main(['--json', '--srcversion', SRCV, '--expect-engine', 'maybe'], stdout=io.StringIO(),
                         stderr=io.StringIO())
        self.assertEqual(rc, 2)

    def test_no_expectation_is_not_proven(self):
        with self.assertRaisesRegex(Skip, 'no --expect-engine'):
            driver_identity.case_capture_engine_is_the_one_expected(ctx(ident_call(PURE)))


class Equivalence(unittest.TestCase):
    """The engine's own step: _capture.equivalence() -> {status absent|pass|fail, inputs, differences, first,
    verdict}; absent and pass pass, the verdict line is what a failure says."""

    def setUp(self):
        self.had = hasattr(_capture, 'equivalence')
        self.old = getattr(_capture, 'equivalence', None)

    def tearDown(self):
        if self.had:
            _capture.equivalence = self.old
        elif hasattr(_capture, 'equivalence'):
            del _capture.equivalence

    def run_case(self, status, verdict):
        _capture.equivalence = lambda: {'status': status, 'inputs': 27840, 'differences': 0, 'first': None,
                                        'verdict': verdict}
        driver_identity.case_capture_engine_equivalence(ctx(ident_call(PURE)))

    def test_pass_and_absent_pass(self):
        self.run_case('pass', 'C and Python agree on 27840 inputs')
        self.run_case('absent', 'c_extension absent: nothing to compare')

    def test_a_difference_fails_with_the_engines_verdict(self):
        verdict = 'capture broken: the C and Python parsers disagree on 3 inputs (first: 00000800)'
        with self.assertRaisesRegex(Fail, 'capture broken: the C and Python parsers disagree on 3 inputs'):
            self.run_case('fail', verdict)

    def test_an_engine_without_equivalence_is_not_proven(self):
        if hasattr(_capture, 'equivalence'):
            del _capture.equivalence
        with self.assertRaisesRegex(Skip, r'exports no equivalence\(\)'):
            driver_identity.case_capture_engine_equivalence(ctx(ident_call(PURE)))


class Timing(unittest.TestCase):
    def test_inside_the_budget_passes_and_says_the_numbers(self):
        c = ctx(ident_call(PURE), sample_budget_ms=60000)
        c.cap_net_raw = c.cap_net_admin = True
        monitor_sample.case_timing_100_frames(c)

    def test_over_the_budget_fails(self):
        c = ctx(ident_call(PURE), sample_budget_ms=0)
        c.cap_net_raw = c.cap_net_admin = True
        with self.assertRaisesRegex(Fail, r'100 frames: wall 150 ms, cpu [0-9.]+ ms, budget 0 ms'):
            monitor_sample.case_timing_100_frames(c)

    def test_wall_time_is_the_captures_own_duration(self):
        """Wall time is capture.duration_ms (the engine's clock around the capture), not a stopwatch around the
        call: a capture that says it took 70 s fails a 60 s budget however fast the call returned."""
        c = ctx(ident_call(PURE, duration_ms=70000), sample_budget_ms=60000)
        c.cap_net_raw = c.cap_net_admin = True
        with self.assertRaisesRegex(Fail, r'wall 70000 ms'):
            monitor_sample.case_timing_100_frames(c)

    def test_no_budget_is_reported_not_proven(self):
        c = ctx(ident_call(PURE))
        c.cap_net_raw = c.cap_net_admin = True
        with self.assertRaisesRegex(Skip, r'no --sample-budget-ms: 100 frames: wall [0-9.]+ ms'):
            monitor_sample.case_timing_100_frames(c)

    def test_a_budget_is_a_number(self):
        rc = runner.main(['--json', '--srcversion', SRCV, '--sample-budget-ms', 'soon'], stdout=io.StringIO(),
                         stderr=io.StringIO())
        self.assertEqual(rc, 2)

    def test_fewer_frames_is_not_a_timing(self):
        c = ctx(ident_call(PURE, frames=40), sample_budget_ms=60000)
        c.cap_net_raw = c.cap_net_admin = True
        with self.assertRaisesRegex(Skip, 'heard 40 of 100 frames'):
            monitor_sample.case_timing_100_frames(c)


class Columns(unittest.TestCase):
    def test_every_row_names_the_interpreter(self):
        with tempfile.TemporaryDirectory() as root:
            tree(root)
            out = io.StringIO()
            rc = runner.main(['--json', '--srcversion', SRCV], call=lambda op, args, **kw: {'ok': True}, root=root,
                             modules=[module('driver.identity', a=ok)], stdout=out, stderr=io.StringIO(), ops=None)
        row = json.loads(out.getvalue().splitlines()[0])
        with open(os.path.realpath(sys.executable), 'rb') as f:
            sha = hashlib.sha256(f.read()).hexdigest()
        self.assertEqual(rc, 0)
        self.assertEqual((row['interpreter'], row['python']), (sha, platform.python_version()))


if __name__ == '__main__':
    unittest.main()
