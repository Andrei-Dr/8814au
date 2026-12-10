# SPDX-License-Identifier: GPL-2.0
"""opset.py, rule C4: the SDK's @op functions are exactly the catalog's methods, with the same parameters."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import opset  # noqa: E402
from test_imports import tree  # noqa: E402

CAT = {'methods': [
    {'name': 'iface.info', 'params': [{'name': 'ifname', 'required': True, 'schema': {}}]},
    {'name': 'iface.set_channel', 'params': [{'name': 'ifname', 'required': True, 'schema': {}},
                                             {'name': 'freq', 'required': True, 'schema': {}},
                                             {'name': 'width', 'required': False, 'schema': {}}]},
    {'name': 'monitor.sample', 'params': [{'name': 'ifname', 'required': True, 'schema': {}}]}]}
OPS = '''from .ops import op


@op('iface.info')
def info(ctx, ifname):
    pass


@op('iface.set_channel')
def chan(ctx, ifname, freq, width=20):
    pass
'''
PENDING = {'pending': [{'requires': {'op': 'monitor.sample'}, 'until': 'the capture engine lands'}]}


class OpSet(unittest.TestCase):
    def errs(self, src, pending=PENDING, cat=CAT):
        return opset.check(tree({'a.py': src}), cat, pending)[0]

    def test_good_with_a_pending_op(self):
        errs, listed = opset.check(tree({'a.py': OPS}), CAT, PENDING)
        self.assertEqual((errs, listed), ([], ['monitor.sample']))

    def test_a_catalog_method_without_an_op(self):
        e = self.errs(OPS, pending={'pending': []})
        self.assertTrue(any('monitor.sample' in x and 'no @op' in x for x in e), e)

    def test_an_op_without_a_catalog_method(self):
        e = self.errs(OPS + "\n\n@op('iface.set_txpower')\ndef p(ctx, ifname):\n    pass\n")
        self.assertTrue(any('iface.set_txpower' in x and 'not a method of the catalog' in x for x in e), e)

    def test_a_parameter_that_differs(self):
        e = self.errs(OPS.replace('def chan(ctx, ifname, freq, width=20)', 'def chan(ctx, ifname, frequency, width=20)'))
        self.assertTrue(any('iface.set_channel' in x and 'freq' in x for x in e), e)

    def test_requiredness_that_differs(self):
        e = self.errs(OPS.replace('def chan(ctx, ifname, freq, width=20)', 'def chan(ctx, ifname, freq, width)'))
        self.assertTrue(any('width' in x and 'required' in x for x in e), e)

    def test_a_pending_op_that_exists_is_stale(self):
        e = self.errs(OPS + "\n\n@op('monitor.sample')\ndef s(ctx, ifname):\n    pass\n")
        self.assertTrue(any('stale' in x and 'monitor.sample' in x for x in e), e)

    def test_twice(self):
        e = self.errs(OPS + "\n\n@op('iface.info')\ndef again(ctx, ifname):\n    pass\n")
        self.assertTrue(any('twice' in x for x in e), e)

    def test_an_interpreter_too_old_to_parse_the_sdk_says_not_run(self):
        # a rule that did not run is never reported as a pass: its own exit status, NOT_RUN, which check.sh prints
        saved = sys.version_info
        try:
            sys.version_info = (3, 9, 0)
            self.assertEqual(opset.main(['.']), opset.NOT_RUN)
        finally:
            sys.version_info = saved
        self.assertNotIn(opset.NOT_RUN, (0, 1))


if __name__ == '__main__':
    unittest.main()
