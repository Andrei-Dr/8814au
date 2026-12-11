# SPDX-License-Identifier: GPL-2.0
"""imports.py, rule C9: the SDK's core imports the standard library and pyroute2 only, pyroute2 from three files."""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import imports  # noqa: E402

POLICY = {'package': 'rtl8814au', 'stdlib': ['os', 'json', 'struct'], 'pyroute2_files': ['_nl80211.py'],
          'scoped': {'subprocess': ['mcp_relay.py']}}


def tree(files):
    d = tempfile.mkdtemp(prefix='am-imports.')
    for rel, text in files.items():
        p = os.path.join(d, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'w') as f:
            f.write(text)
    return d


class Imports(unittest.TestCase):
    def errs(self, files):
        return imports.check(tree(files), POLICY)

    def test_good(self):
        self.assertEqual(self.errs({
            'ops.py': 'import os\nfrom json import dumps\nfrom . import errors\nfrom .x import y\n'
                      'import rtl8814au.manifest\n',
            '_nl80211.py': 'import struct\nfrom pyroute2.netlink import genlmsg\n',
            'sub/a.py': 'def f():\n    import os.path\n'}), [])

    def test_a_third_party_module_fails(self):
        e = self.errs({'ops.py': 'import requests\n'})
        self.assertEqual(len(e), 1)
        self.assertIn('ops.py:1', e[0])
        self.assertIn('requests', e[0])

    def test_pyroute2_outside_its_files_fails_even_inside_a_function(self):
        e = self.errs({'ops.py': 'def f():\n    from pyroute2 import IPRoute\n'})
        self.assertTrue(any('pyroute2' in x and 'ops.py:2' in x for x in e), e)

    def test_a_scoped_module_is_allowed_in_its_files_only(self):
        self.assertEqual(self.errs({'mcp_relay.py': 'import subprocess\n'}), [])
        e = self.errs({'ops.py': 'def f():\n    import subprocess\n'})
        self.assertEqual(len(e), 1, e)
        self.assertIn('ops.py:2: imports subprocess; only mcp_relay.py may', e[0])

    def test_ext_may_import_anything_but_may_not_register_an_op(self):
        self.assertEqual(self.errs({'ext/scapy.py': 'import scapy\n'}), [])
        e = self.errs({'ext/scapy.py': 'from ..ops import op\n@op("monitor.scapy")\ndef f(ctx):\n    pass\n'})
        self.assertTrue(any('@op' in x for x in e), e)

    def test_conformance_is_not_core(self):
        self.assertEqual(self.errs({'conformance/linux.py': 'import ctypes\nimport hashlib\n'}), [])
        self.assertTrue(self.errs({'ops.py': 'import ctypes\n'}))

    def test_unparsable_file_fails_closed(self):
        self.assertTrue(self.errs({'ops.py': 'def (:\n'}))


if __name__ == '__main__':
    unittest.main()


class TooOld(unittest.TestCase):
    def test_an_interpreter_too_old_to_parse_the_sdk_says_not_run(self):
        saved = sys.version_info
        try:
            sys.version_info = (3, 9, 0)
            self.assertEqual(imports.main(['.']), imports.NOT_RUN)
        finally:
            sys.version_info = saved
