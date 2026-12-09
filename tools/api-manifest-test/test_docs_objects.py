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


if __name__ == '__main__':
    unittest.main()
