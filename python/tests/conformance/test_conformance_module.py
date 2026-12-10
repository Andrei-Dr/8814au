# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The driver's module name is typed nowhere in the conformance package, and a case checks the one the SDK names
against the module sysfs binds the adapter to."""
import argparse
import os
import re
import unittest

from rtl8814au import discovery
from rtl8814au.conformance import kernel
from rtl8814au.conformance.cases import driver_identity
from rtl8814au.conformance.check import Ctx, Fail
from rtl8814au.manifest import load

PKG = os.path.dirname(os.path.abspath(kernel.__file__))


class FS(object):
    """wlan0 on phy0, whose device is bound to module MOD."""

    def __init__(self, mod):
        self.mod = mod

    def read(self, path):
        return {'sys/class/net/wlan0/ifindex': '4', 'sys/class/net/wlan0/phy80211/index': '0'}.get(path.lstrip('/'))

    def listdir(self, path):
        return None

    def realpath(self, path):
        return {'sys/class/net/wlan0/phy80211': '/sys/devices/x/ieee80211/phy0',
                'sys/class/ieee80211/phy0/device/driver/module': '/sys/module/' + self.mod}.get(path.lstrip('/'))


def ctx(mod):
    return Ctx(lambda op, args, **kw: None, FS(mod), argparse.Namespace(ifname='wlan0'), driver_identity.OP)


class Module(unittest.TestCase):
    def test_the_name_has_one_source(self):
        self.assertEqual(kernel.MODULE, discovery.module_name(load()))
        typed = []
        for root, _, files in os.walk(PKG):
            for f in files:
                if f.endswith('.py'):
                    with open(os.path.join(root, f), encoding='utf-8') as fh:
                        for n, line in enumerate(fh, 1):
                            if re.search(r"['\"/]%s['\"/]" % re.escape(kernel.MODULE), line):
                                typed.append('%s:%d' % (f, n))
        self.assertEqual(typed, [], 'the module name typed in the conformance package')

    def test_a_wiphy_bound_to_another_module_fails(self):
        driver_identity.case_the_adapters_module_is_the_one_the_sdk_names(ctx(kernel.MODULE))
        with self.assertRaises(Fail):
            driver_identity.case_the_adapters_module_is_the_one_the_sdk_names(ctx('rtw88_8814au'))


if __name__ == '__main__':
    unittest.main()
