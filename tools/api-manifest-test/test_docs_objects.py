# SPDX-License-Identifier: GPL-2.0
"""docs.py, rule C6 over the object API: every Python call the guides write against Client, Interface, Monitor or
Adapter names a method objgen.py binds, with arguments the catalog accepts (fenced python blocks and inline code)."""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', 'api-manifest'))
import docs  # noqa: E402
from test_objgen import BASE, catalog  # noqa: E402

CAT = catalog(BASE)


def problems(text):
    return docs.object_call_problems(CAT, 'g.md', text)


def block(*lines):
    return 'Intro.\n\n```python\n' + '\n'.join(lines) + '\n```\n'


class Calls(unittest.TestCase):
    def test_good_calls(self):
        self.assertEqual(problems(block(
            'import rtl8814au',
            "rtl8814au.Interface('wlan0').set_channel(5180, width=80)",
            "rtl8814au.Interface('wlan0').set_type('monitor', allow='disruptive')",
            "rtl8814au.Interface('wlan0').set_type('monitor', dry_run=True)",
            "rtl8814au.Interface('wlan0').counters.read(names=['rx_skip_crc_err'])",
            "rtl8814au.Interface('mon0').monitor.sample(max_frames=4)",
            "rtl8814au.Adapter('phy0').iface.add_monitor('mon0', flags=['fcsfail'])",
            "rtl8814au.Adapter('phy0').capabilities()",
            "rtl8814au.client().iface.set_channel('wlan0', 5180)",
            "rtl8814au.client().call('iface.info', {'ifname': 'wlan0'})",
            'rtl8814au.adapters()',
        )), [])

    def test_a_method_the_class_does_not_have(self):
        self.assertEqual(problems(block("rtl8814au.Interface('wlan0').set_chan(5180)")),
                         ['g.md:4: Interface has no method set_chan'])
        self.assertEqual(problems(block("rtl8814au.Interface('wlan0').counters.reed()")),
                         ['g.md:4: Interface.counters has no method reed'])

    def test_arguments(self):
        self.assertEqual(problems(block("rtl8814au.Interface('wlan0').set_channel(5180, wdth=80)")),
                         ['g.md:4: iface.set_channel: unknown parameter wdth'])
        self.assertEqual(problems(block("rtl8814au.Interface('wlan0').set_channel()")),
                         ['g.md:4: iface.set_channel: required parameter freq missing'])
        self.assertEqual(problems(block("rtl8814au.Interface('wlan0').set_channel(5180, 80)")),
                         ['g.md:4: iface.set_channel: Interface.set_channel takes 1 positional argument, not 2'])
        p = problems(block("rtl8814au.Interface('wlan0').set_channel('x')"))
        self.assertEqual(len(p), 1)
        self.assertTrue(p[0].startswith('g.md:4: iface.set_channel: freq'), p)

    def test_safety_options(self):
        self.assertEqual(problems(block("rtl8814au.Interface('wlan0').set_type('monitor')")),
                         ["g.md:4: iface.set_type is disruptive: it needs allow='disruptive' (or dry_run=True)"])
        self.assertEqual(problems(block("rtl8814au.Interface('wlan0').info(dry_run=True)")),
                         ['g.md:4: iface.info: Interface.info takes no dry_run'])

    def test_variables_and_loops(self):
        self.assertEqual(problems(block(
            "i = rtl8814au.Interface('wlan0')",
            "i.counters.read()",
            'c = rtl8814au.client()',
            "c.iface.info('wlan0')",
            'for a in rtl8814au.adapters():',
            "    a.iface.add_monitor('mon0')",
            'for x in c.interfaces():',
            '    x.info()',
        )), [])
        self.assertEqual(problems(block("i = rtl8814au.Interface('wlan0')", 'i.inf()')),
                         ['g.md:5: Interface has no method inf'])
        self.assertEqual(problems(block('for a in rtl8814au.adapters():', '    a.nope()')),
                         ['g.md:5: Adapter has no method nope'])

    def test_client_call_and_mirror(self):
        self.assertEqual(problems(block("rtl8814au.client().call('iface.nope', {})")),
                         ['g.md:4: iface.nope is not an op of the catalog'])
        p = problems(block('rtl8814au.client().iface.set_channel(5180)'))
        self.assertIn('g.md:4: iface.set_channel: required parameter freq missing', p)

    def test_inline_code(self):
        self.assertEqual(problems("Call `Interface('wlan0').set_channel(5180)` first.\n"), [])
        self.assertEqual(problems("Call `Interface('wlan0').set_chanel(5180)` first.\n"),
                         ['g.md:1: Interface has no method set_chanel'])

    def test_a_python_block_that_does_not_parse(self):
        p = problems(block('rtl8814au.Interface(.info()'))
        self.assertEqual(len(p), 1)
        self.assertTrue(p[0].startswith('g.md:4: the python block does not parse'), p)


class Gaps(unittest.TestCase):
    """The forms a reviewer showed C6 let through."""

    def test_module_level_call_in_either_quote_style(self):
        self.assertEqual(problems(block("rtl8814au.call('iface.nope', {})")),
                         ['g.md:4: iface.nope is not an op of the catalog'])
        self.assertEqual(problems(block("rtl8814au.call('iface.del', {'ifname': 'wlan0'})")),
                         ["g.md:4: iface.del is disruptive: it needs allow=['disruptive'] (or dry_run=True)"])
        self.assertEqual(problems(block("rtl8814au.call('iface.del', {'ifname': 'wlan0'}, allow=['disruptive'])",
                                        "rtl8814au.call('iface.del', {'ifname': 'wlan0'}, dry_run=True)")), [])
        self.assertEqual(problems(block("rtl8814au.call('iface.del', {'ifname': 'wlan0'}, allow='disruptive')")),
                         ["g.md:4: rtl8814au.call takes allow as a list of class names, not a string"])

    def test_client_call_checks_allow(self):
        self.assertEqual(problems(block("rtl8814au.client().call('iface.del', {'ifname': 'wlan0'})")),
                         ["g.md:4: iface.del is disruptive: it needs allow='disruptive' (or dry_run=True)"])
        self.assertEqual(problems(block("rtl8814au.client().call('iface.del', {'ifname': 'wlan0'}, allow='disruptive')")),
                         [])

    def test_import_aliases(self):
        self.assertEqual(problems(block('import rtl8814au as r', "r.Interface('wlan0').set_chan(1)")),
                         ['g.md:5: Interface has no method set_chan'])
        self.assertEqual(problems(block('from rtl8814au import Interface as I', "I('wlan0').set_chan(1)")),
                         ['g.md:5: Interface has no method set_chan'])
        self.assertEqual(problems(block('from rtl8814au import call', "call('iface.nope', {})")),
                         ['g.md:5: iface.nope is not an op of the catalog'])

    def test_an_element_of_a_discovery_list(self):
        self.assertEqual(problems(block("rtl8814au.interfaces()[0].set_type('monitor')")),
                         ["g.md:4: iface.set_type is disruptive: it needs allow='disruptive' (or dry_run=True)"])

    def test_names_carry_across_the_blocks_of_one_file(self):
        text = block("i = rtl8814au.Interface('wlan0')") + '\nMore text.\n\n```python\ni.set_chan(1)\n```\n'
        self.assertEqual(problems(text), ['g.md:10: Interface has no method set_chan'])

    def test_properties_and_fixed_methods(self):
        self.assertEqual(problems(block("rtl8814au.Interface('wlan0').ifname()")),
                         ['g.md:4: Interface.ifname is not a method'])
        self.assertEqual(problems(block('rtl8814au.client().options()')), ['g.md:4: Client.options is not a method'])
        self.assertEqual(problems(block("rtl8814au.client().interfaces('phy0', 'x')")),
                         ['g.md:4: Client.interfaces takes at most 1 positional argument, not 2'])
        self.assertEqual(problems(block("rtl8814au.client().adapters(1)")),
                         ['g.md:4: Client.adapters takes at most 0 positional arguments, not 1'])
        self.assertEqual(problems(block("rtl8814au.client().interfaces(adaptor='phy0')")),
                         ['g.md:4: Client.interfaces takes no keyword adaptor'])

    def test_a_pending_op_has_no_method_to_call(self):
        p = docs.object_call_problems(CAT, 'g.md', block("rtl8814au.Interface('mon0').monitor.sample()"),
                                      held=('monitor.sample',))
        self.assertEqual(p, ['g.md:4: monitor.sample: the op is pending in this build (api/pending.json): it has no '
                             'method yet'])

    def test_inline_signature_notation_is_not_a_call(self):
        self.assertEqual(problems("The form is `rtl8814au.call(op, args=None, *, dry_run=False, allow=())`.\n"), [])
        p = problems("Broken: `Interface('wlan0').info(,)`.\n")
        self.assertEqual(len(p), 1)
        self.assertTrue(p[0].startswith('g.md:1: the python code does not parse'), p)

    def test_an_option_given_as_a_variable_is_unchecked_not_a_crash(self):
        self.assertEqual(problems(block("rtl8814au.Interface('wlan0').set_type('monitor', allow=cls)")), [])


class Reference(unittest.TestCase):
    """docs/API.md and the op table show each op's object-API call and its tool, from objgen.binding."""

    def setUp(self):
        from test_docs import CATALOG
        self.cat = CATALOG

    def test_op_table_names_the_python_call(self):
        rows = dict((r.split('`')[1], r) for r in docs.op_table(self.cat).splitlines() if r.startswith('| `'))
        self.assertTrue(docs.op_table(self.cat).startswith('| Op | Python | Safety |'))
        self.assertIn('| `Interface.set_channel` |', rows['iface.set_channel'])
        self.assertIn('| `Monitor.capture` |', rows['monitor.capture'])
        self.assertIn('| `Interface.del_` |', rows['iface.del'])

    def test_api_md_rows(self):
        text = docs.api_md(self.cat)
        self.assertIn('| Python | `Interface(ifname).set_channel(freq, *, dry_run=False, timeout_ms=None)` |', text)
        self.assertIn('| Python, client | `client().iface.set_channel(ifname, freq, *, dry_run=False, timeout_ms=None)` |',
                      text)
        self.assertIn('| Python | `Monitor(ifname).capture(*, duration_ms=None, max_frames=None, timeout_ms=None)` |',
                      text)
        self.assertIn('| Tool | `rtl8814au_iface_set_channel`; options: dry_run, timeout_ms |', text)
        self.assertIn('| Tool | `rtl8814au_iface_set_type`; options: dry_run, allow, timeout_ms |', text)
        self.assertIn('| Tool | `rtl8814au_iface_info`; options: timeout_ms |', text)

    def test_a_pending_op_has_no_python_call_or_tool(self):
        text = docs.api_md(self.cat, held=('monitor.capture',))
        cap = text[text.index('### monitor.capture'):]
        cap = cap[:cap.index('\n### ')]
        self.assertIn('| Python, Tool | none yet: the op is pending in this build (api/pending.json) |', cap)
        self.assertNotIn('rtl8814au_monitor_capture', cap)
        rows = dict((r.split('`')[1], r) for r in docs.op_table(self.cat, ('monitor.capture',)).splitlines()
                    if r.startswith('| `'))
        self.assertIn('| `monitor.capture` | pending |', rows['monitor.capture'])

if __name__ == '__main__':
    unittest.main()
