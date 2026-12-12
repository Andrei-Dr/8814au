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

INTFS_HOLD = INTFS.replace('uint loadparam(',
                           'char *rtw_phydm_hold = "none";\nmodule_param(rtw_phydm_hold, charp, 0644);\n'
                           'uint loadparam(')
CONF_HOLD = CONF + '#   rtw_phydm_hold=none  (live) Hold text\n'

# the defines of include/rtw_phydm_hold.h in the shape the real file has them:
# a pattern of joined literals under backslash continuations, a plain integer
HOLD_HEADER = ('#define RTW_PHYDM_HOLD_MAX_LEN\t128\n'
               '#define RTW_PHYDM_HOLD_PATTERN \\\n'
               '\t"^(none|" \\\n'
               '\t"(igi=([0-7][0-9a-fA-F]|auto)|dtp=(hold|auto))*)$"\n')
HOLD_PATTERN = '^(none|(igi=([0-7][0-9a-fA-F]|auto)|dtp=(hold|auto))*)$'


MAKEFILE = """CONFIG_RTL8812A = n
CONFIG_RTL8814A = y
CONFIG_USB_HCI = y
CONFIG_PCI_HCI = n
ifeq ($(CONFIG_RTL8812A), y)
ifeq ($(CONFIG_USB_HCI), y)
MODULE_NAME = 8812au
endif
endif
########### HAL_RTL8814A #################################
ifeq ($(CONFIG_RTL8814A), y)
#MODULE_NAME := commented
RTL871X = rtl8814a
ifeq ($(CONFIG_USB_HCI), y)
MODULE_NAME = 8814au
endif
ifeq ($(CONFIG_PCI_HCI), y)
MODULE_NAME = 8814ae
endif
endif
USER_MODULE_NAME ?=
ifneq ($(USER_MODULE_NAME),)
MODULE_NAME := $(USER_MODULE_NAME)
endif
obj-m := $(MODULE_NAME).o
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
                          '8814au.conf': CONF, 'tools/t/ignored.c': 'module_param(rtw_tool, int, 0644);\n',
                          'Makefile': MAKEFILE})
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


class ModuleName(unittest.TestCase):
    """The name the default build's module loads under (/sys/module/NAME): the Makefile's MODULE_NAME for the one
    chip and the one bus it sets to y."""

    def name(self, makefile):
        return facts_params.module_name(tree({'Makefile': makefile}))

    def test_the_default_chip_and_bus(self):
        self.assertEqual(self.name(MAKEFILE), {'name': '8814au', 'override': 'USER_MODULE_NAME'})

    def test_generate_carries_it(self):
        root = tree({'os_dep/linux/os_intfs.c': INTFS, 'core/use.c': USE, 'include/x.h': HDR, '8814au.conf': CONF,
                     'Makefile': MAKEFILE})
        self.assertEqual(facts_params.generate(root)['module']['name'], '8814au')

    def test_the_bus_picks_the_name(self):
        self.assertEqual(self.name(MAKEFILE.replace('CONFIG_USB_HCI = y', 'CONFIG_USB_HCI = n')
                                   .replace('CONFIG_PCI_HCI = n', 'CONFIG_PCI_HCI = y'))['name'], '8814ae')

    def test_two_chips_fail_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.name(MAKEFILE.replace('CONFIG_RTL8812A = n', 'CONFIG_RTL8812A = y'))

    def test_no_bus_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.name(MAKEFILE.replace('CONFIG_USB_HCI = y', 'CONFIG_USB_HCI = n'))

    def test_a_later_active_assignment_wins(self):
        self.assertEqual(self.name(MAKEFILE.replace('obj-m :=', 'MODULE_NAME := renamed\nobj-m :='))['name'],
                         'renamed')

    def test_an_inactive_platform_block_does_not_rename(self):
        mk = MAKEFILE.replace('USER_MODULE_NAME ?=', 'CONFIG_PLATFORM_X = n\nifeq ($(CONFIG_PLATFORM_X), y)\n'
                              'MODULE_NAME := wlan\nelse ifeq ($(CONFIG_PCI_HCI), y)\nMODULE_NAME := pci\nendif\n'
                              'USER_MODULE_NAME ?=')
        self.assertEqual(self.name(mk)['name'], '8814au')

    def test_the_override_variable_set_by_the_makefile_renames(self):
        self.assertEqual(self.name(MAKEFILE.replace('USER_MODULE_NAME ?=', 'USER_MODULE_NAME := rtwx\n'
                                                    'USER_MODULE_NAME ?='))['name'], 'rtwx')

    def test_a_name_under_a_condition_it_cannot_evaluate_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.name(MAKEFILE.replace('obj-m :=', 'ifeq ($(shell uname -m), x86_64)\nMODULE_NAME := x\nendif\n'
                                       'obj-m :='))

    def test_an_unbalanced_block_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.name(MAKEFILE.replace('RTL871X = rtl8814a\n', 'RTL871X = rtl8814a\nifeq ($(X), y)\n'))


class CallbackParam(unittest.TestCase):
    """module_param_cb(name, &ops, &var, perm): the type is the variable's, from its declaration."""

    def facts(self, decl):
        intfs = INTFS.replace('uint loadparam(', decl + 'module_param_cb(rtw_api, &rtw_api_ops, &rtw_api, 0444);\n'
                                                     'uint loadparam(')
        conf = CONF + '#   rtw_api=(build)  The API id\n'
        return facts_params.generate(tree({'os_dep/linux/os_intfs.c': intfs, 'core/use.c': USE, 'include/x.h': HDR,
                                           '8814au.conf': conf, 'Makefile': MAKEFILE}))

    def test_a_char_pointer_is_charp(self):
        p = dict((x['name'], x) for x in self.facts('static char *rtw_api = RTW_API_ID;\n')['params'])['rtw_api']
        self.assertEqual((p['type'], p['perm'], p['array']), ('charp', '0444', None))

    def test_an_unknown_variable_type_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.facts('static struct thing rtw_api;\n')


class ParamGrammar(unittest.TestCase):
    """pattern and max_len: the grammar a parameter's value must fit, read from the defines the driver's own
    parser is tested against (include/rtw_phydm_hold.h for rtw_phydm_hold). A parameter without one carries
    nulls; a declared grammar the header does not have fails closed."""

    def hold(self, header=HOLD_HEADER):
        files = {'os_dep/linux/os_intfs.c': INTFS_HOLD, 'core/use.c': USE, 'include/x.h': HDR,
                 '8814au.conf': CONF_HOLD, 'Makefile': MAKEFILE}
        if header is not None:
            files['include/rtw_phydm_hold.h'] = header
        facts = facts_params.generate(tree(files))
        return dict((p['name'], p) for p in facts['params'])

    def test_the_pattern_and_the_cap_come_from_the_defines(self):
        self.assertEqual(self.hold()['rtw_phydm_hold']['pattern'], HOLD_PATTERN)
        self.assertEqual(self.hold()['rtw_phydm_hold']['max_len'], 128)

    def test_a_parameter_without_a_grammar_carries_nulls(self):
        p = self.hold()['rtw_s']
        self.assertIsNone(p['pattern'])
        self.assertIsNone(p['max_len'])

    def test_a_tree_without_the_parameter_needs_no_header(self):
        facts = facts_params.generate(tree({'os_dep/linux/os_intfs.c': INTFS, 'core/use.c': USE,
                                            'include/x.h': HDR, '8814au.conf': CONF, 'Makefile': MAKEFILE}))
        self.assertTrue(all(p['pattern'] is None for p in facts['params']))

    def test_a_missing_header_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.hold(header=None)

    def test_a_missing_pattern_define_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.hold(header='#define RTW_PHYDM_HOLD_MAX_LEN\t128\n')

    def test_a_missing_cap_define_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.hold(header='#define RTW_PHYDM_HOLD_PATTERN "^(none|igi=auto)"\n')

    def test_an_unanchored_pattern_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.hold(header=HOLD_HEADER.replace('"^(none|"', '"(none|"'))

    def test_a_pattern_with_an_escape_fails_closed(self):
        with self.assertRaises(facts_params.FactsError):
            self.hold(header=HOLD_HEADER.replace('"^(none|"', '"^(none\\x2C"'))

    def test_a_grammar_on_a_parameter_that_is_not_text_fails_closed(self):
        files = {'os_dep/linux/os_intfs.c': INTFS_HOLD.replace('module_param(rtw_phydm_hold, charp, 0644)',
                                                               'module_param(rtw_phydm_hold, uint, 0644)'),
                 'core/use.c': USE, 'include/x.h': HDR, '8814au.conf': CONF_HOLD, 'Makefile': MAKEFILE,
                 'include/rtw_phydm_hold.h': HOLD_HEADER}
        with self.assertRaises(facts_params.FactsError):
            facts_params.generate(tree(files))


class Sources(unittest.TestCase):
    """Where each parameter's documentation is copied from (the provenance gate blames these lines)."""

    def test_each_parameter_names_its_conf_line(self):
        root = tree({'os_dep/linux/os_intfs.c': INTFS, 'core/use.c': USE, 'include/x.h': HDR, '8814au.conf': CONF})
        src = facts_params.sources(root)
        self.assertEqual(src, [('rtw_a', '8814au.conf', 3), ('rtw_b', '8814au.conf', 4), ('rtw_arr', '8814au.conf', 5),
                               ('rtw_s', '8814au.conf', 6)])


if __name__ == '__main__':
    unittest.main()
