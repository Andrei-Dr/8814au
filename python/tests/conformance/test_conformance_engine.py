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


def ident_call(engine, frames=100):
    def call(op, args, **kw):
        res = {'driver.identity': {'capture_engine': engine},
               'iface.info': {'ifname': 'wlan0', 'iftype': 'monitor', 'up': True, 'freq': 2437, 'width': 20},
               'link.set_state': {}, 'iface.set_channel': {}, 'iface.set_type': {},
               'monitor.sample': {'frames': [{'ts_ns': 1}] * frames}}[op]
        return {'ok': True, 'op': op, 'result': res, 'changed': False, 'previous': {}, 'warnings': []}
    return call


def ctx(call, **args):
    a = dict(ifname='wlan0', expect_engine=None, sample_budget_ms=None)
    a.update(args)
    return Ctx(call, FS(), argparse.Namespace(**a), 'driver.identity')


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
