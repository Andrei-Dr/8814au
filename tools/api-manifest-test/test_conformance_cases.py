# SPDX-License-Identifier: GPL-2.0
"""conformance_cases.py (rule C5): catalog methods and case modules, one to one."""
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import conformance_cases as cc  # noqa: E402


class C5(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        os.makedirs(os.path.join(self.root, 'api'))
        os.makedirs(os.path.join(self.root, cc.CASES))
        self.catalog([('iface.info', 'iface_info')])
        self.case('iface_info', "OP = 'iface.info'\n\n\ndef case_a(ctx):\n    pass\n")
        self.case('_setup', 'x = 1\n')

    def tearDown(self):
        self.tmp.cleanup()

    def catalog(self, methods):
        with open(os.path.join(self.root, 'api/openrpc.json'), 'w') as f:
            json.dump({'methods': [{'name': n, 'x-conformance': c} for n, c in methods]}, f)

    def case(self, stem, text):
        with open(os.path.join(self.root, cc.CASES, stem + '.py'), 'w') as f:
            f.write(text)

    def test_one_to_one_passes(self):
        out, summary = cc.check(self.root)
        self.assertEqual(out, [])
        self.assertEqual(summary, '1 methods, 1 case modules, 1 cases')

    def test_method_without_a_module(self):
        self.catalog([('iface.info', 'iface_info'), ('iface.del', 'iface_del')])
        out, _ = cc.check(self.root)
        self.assertEqual(len(out), 1)
        self.assertIn('iface.del: no case module', out[0])

    def test_module_without_a_method(self):
        self.case('iface_bogus', "OP = 'iface.bogus'\n\ndef case_a(ctx):\n    pass\n")
        out, _ = cc.check(self.root)
        self.assertEqual(len(out), 1)
        self.assertIn('iface_bogus.py: no catalog method names it', out[0])

    def test_wrong_op_and_no_cases(self):
        self.case('iface_info', "OP = 'iface.list'\n")
        out, _ = cc.check(self.root)
        self.assertEqual(len(out), 2)
        self.assertIn("declares OP 'iface.list'", out[0])
        self.assertIn('no case_ function', out[1])

    def test_x_conformance_must_follow_the_name(self):
        self.catalog([('iface.info', 'info')])
        out, _ = cc.check(self.root)
        self.assertIn("x-conformance 'info' is not 'iface_info'", out[0])


if __name__ == '__main__':
    unittest.main()
