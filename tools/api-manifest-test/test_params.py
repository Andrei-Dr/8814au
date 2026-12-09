# SPDX-License-Identifier: GPL-2.0
"""facts_params.py: api/params.json from the module_param sites and 8814au.conf."""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import ctext  # noqa: E402
import facts_params  # noqa: E402

INTFS = """
int rtw_a = 1;
module_param(rtw_a, int, 0644);
MODULE_PARM_DESC(rtw_a, "rtw_a: text");
#ifdef CONFIG_B
uint rtw_b = 0x10;
module_param(rtw_b, uint, 0444);
#endif
int rtw_arr[4] = {1, 2, 3, 4};
int rtw_arr_num = 0;
module_param_array(rtw_arr, int, &rtw_arr_num, 0644);
char *rtw_s = "x";
module_param(rtw_s, charp, 0644);
uint loadparam(_adapter *padapter)
{
\tregistry_par->a = rtw_a;
\tregistry_par->b = rtw_b;
\tregistry_par->s = rtw_s;
\treturn 1;
}
"""

USE = """
#include "x.h"
/* rtw_s in a comment does not count */
void f(void) { if (rtw_a) g(); }
"""

HDR = 'extern int rtw_b;\nextern char *rtw_s;\n'

CONF = """# head
options 8814au rtw_a=1
#   rtw_a=1  (live) Text of a
#   rtw_b=0x10  (CONFIG_B) Text of b
#   rtw_arr=1,2,3,4  Array text
#   rtw_s=x  String text
"""


def tree(files):
    d = tempfile.mkdtemp(prefix='am-params.')
    for rel, text in files.items():
        p = os.path.join(d, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'w') as f:
            f.write(text)
    return d


class Params(unittest.TestCase):
    def setUp(self):
        self.root = tree({'os_dep/linux/os_intfs.c': INTFS, 'core/use.c': USE, 'include/x.h': HDR,
                          '8814au.conf': CONF, 'tools/t/ignored.c': 'module_param(rtw_tool, int, 0644);\n'})
        self.facts = facts_params.generate(self.root)
        self.by = {p['name']: p for p in self.facts['params']}

    def test_names_sorted_tools_ignored(self):
        self.assertEqual([p['name'] for p in self.facts['params']], ['rtw_a', 'rtw_arr', 'rtw_b', 'rtw_s'])
        self.assertEqual(self.facts['count'], 4)

    def test_type_perm_array(self):
        self.assertEqual(self.by['rtw_b']['type'], 'uint')
        self.assertEqual(self.by['rtw_b']['perm'], '0444')
        self.assertEqual(self.by['rtw_arr']['array'], {'count_var': 'rtw_arr_num'})
        self.assertIsNone(self.by['rtw_a']['array'])

    def test_guard_and_file(self):
        self.assertEqual(self.by['rtw_b']['guard'], ['CONFIG_B'])
        self.assertEqual(self.by['rtw_a']['guard'], [])
        self.assertEqual(self.by['rtw_a']['file'], 'os_dep/linux/os_intfs.c')

    def test_conf_fields(self):
        self.assertEqual(self.by['rtw_b']['default'], '0x10')
        self.assertEqual(self.by['rtw_b']['build_option'], 'CONFIG_B')
        self.assertEqual(self.by['rtw_b']['doc'], 'Text of b')
        self.assertTrue(self.by['rtw_a']['live'])
        self.assertEqual(self.by['rtw_a']['doc'], 'Text of a')
        self.assertFalse(self.by['rtw_s']['live'])
        self.assertIsNone(self.by['rtw_s']['build_option'])

    def test_read_after_load(self):
        # rtw_a: f() reads it; rtw_b: loadparam and an extern only; rtw_s: loadparam and a comment only
        self.assertTrue(self.by['rtw_a']['read_after_load'])
        self.assertFalse(self.by['rtw_b']['read_after_load'])
        self.assertFalse(self.by['rtw_s']['read_after_load'])
        self.assertFalse(self.by['rtw_arr']['read_after_load'])

    def test_undocumented_parameter_fails_closed(self):
        root = tree({'a.c': 'int rtw_z;\nmodule_param(rtw_z, int, 0644);\nuint loadparam(void)\n{\n}\n',
                     '8814au.conf': '#   rtw_q=0  q\n'})
        with self.assertRaises(facts_params.FactsError):
            facts_params.generate(root)

    def test_unknown_macro_fails_closed(self):
        root = tree({'a.c': 'module_param_cb(rtw_z, &ops, &v, 0644);\nuint loadparam(void)\n{\n}\n',
                     '8814au.conf': '#   rtw_z=0  z\n'})
        with self.assertRaises(facts_params.FactsError):
            facts_params.generate(root)

    def test_no_loadparam_fails_closed(self):
        root = tree({'a.c': 'int rtw_z;\nmodule_param(rtw_z, int, 0644);\n', '8814au.conf': '#   rtw_z=0  z\n'})
        with self.assertRaises((facts_params.FactsError, ctext.CError)):
            facts_params.generate(root)


class CallbackParam(unittest.TestCase):
    """module_param_cb(name, &ops, &var, perm): the type is the variable's, from its declaration."""

    def facts(self, decl):
        intfs = INTFS.replace('uint loadparam(', decl + 'module_param_cb(rtw_api, &rtw_api_ops, &rtw_api, 0444);\n'
                                                     'uint loadparam(')
        conf = CONF + '#   rtw_api=(build)  The API id\n'
        return facts_params.generate(tree({'os_dep/linux/os_intfs.c': intfs, 'core/use.c': USE, 'include/x.h': HDR,
                                           '8814au.conf': conf}))

    def test_a_char_pointer_is_charp(self):
        p = dict((x['name'], x) for x in self.facts('static char *rtw_api = RTW_API_ID;\n')['params'])['rtw_api']
        self.assertEqual((p['type'], p['perm'], p['array']), ('charp', '0444', None))

    def test_an_unknown_variable_type_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.facts('static struct thing rtw_api;\n')


class Sources(unittest.TestCase):
    """Where each parameter's documentation is copied from (the provenance gate blames these lines)."""

    def test_each_parameter_names_its_conf_line(self):
        root = tree({'os_dep/linux/os_intfs.c': INTFS, 'core/use.c': USE, 'include/x.h': HDR, '8814au.conf': CONF})
        src = facts_params.sources(root)
        self.assertEqual(src, [('rtw_a', '8814au.conf', 3), ('rtw_b', '8814au.conf', 4), ('rtw_arr', '8814au.conf', 5),
                               ('rtw_s', '8814au.conf', 6)])


if __name__ == '__main__':
    unittest.main()
