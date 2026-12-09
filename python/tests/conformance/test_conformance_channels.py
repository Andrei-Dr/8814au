# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The channel helpers the cases share pick from whatever adapter adapter.capabilities describes: 2.4 GHz only,
5 GHz only, no 80 MHz, nothing disabled or flagged. An adapter without what a case needs is n/a, never a crash."""
import argparse
import unittest

from rtl8814au.conformance.check import Ctx, NotApplicable
from rtl8814au.conformance.cases import _setup


class FS(object):
    def read(self, path):
        return None

    def listdir(self, path):
        return None

    def realpath(self, path):
        return None


def band(freqs, widths=(20,), disabled=(), flags=None):
    return {'freqs': list(freqs), 'disabled': list(disabled), 'widths': list(widths), 'flags': dict(flags or {})}


TWO = band([2412, 2437, 2462], (20, 40))
FIVE = band(range(5180, 5321, 20), (20, 40, 80))


def ctx(bands, info=None):
    res = {'adapter.capabilities': {'bands': bands},
           'iface.info': info or {'ifname': 'wlan0', 'iftype': 'station', 'up': True, 'freq': None, 'width': None},
           'link.set_state': {}, 'iface.set_type': {}, 'iface.set_channel': {}}

    def call(op, args, **kw):
        return {'ok': True, 'op': op, 'result': res[op], 'changed': False, 'previous': {}, 'warnings': []}
    return Ctx(call, FS(), argparse.Namespace(ifname='wlan0'), 'iface.set_channel')


class Helpers(unittest.TestCase):
    def test_a_freq_on_one_band_adapters(self):
        self.assertEqual(_setup.a_freq(ctx({'2ghz': TWO})), ('2ghz', 2412))
        self.assertEqual(_setup.a_freq(ctx({'5ghz': FIVE})), ('5ghz', 5180))
        self.assertEqual(_setup.a_freq(ctx({'2ghz': TWO}), avoid=(2412,)), ('2ghz', 2437))
        with self.assertRaises(NotApplicable):
            _setup.a_freq(ctx({'5ghz': FIVE}), band='2ghz')
        with self.assertRaises(NotApplicable):
            _setup.a_freq(ctx({}))

    def test_a_freq_prefers_a_quiet_channel(self):
        b = band([5180, 5200], flags={'5180': ['no_ir'], '5200': []})
        self.assertEqual(_setup.a_freq(ctx({'5ghz': b})), ('5ghz', 5200))
        b = band([5260], flags={'5260': ['radar']})
        self.assertEqual(_setup.a_freq(ctx({'5ghz': b})), ('5ghz', 5260))

    def test_block_80(self):
        self.assertEqual(_setup.block_80(ctx({'5ghz': FIVE})), (5180, 5210))
        with self.assertRaises(NotApplicable):
            _setup.block_80(ctx({'2ghz': TWO}))
        with self.assertRaises(NotApplicable):
            _setup.block_80(ctx({'5ghz': band(range(5180, 5321, 20), (20, 40))}))
        gap = band([5180, 5200, 5240] + list(range(5260, 5321, 20)), (20, 40, 80), disabled=[5220])
        self.assertEqual(_setup.block_80(ctx({'5ghz': gap})), (5260, 5290))
        flagged = band(range(5180, 5321, 20), (20, 40, 80), flags={'5200': ['no_80mhz']})
        self.assertEqual(_setup.block_80(ctx({'5ghz': flagged})), (5260, 5290))
        loud = band(range(5180, 5321, 20), (20, 40, 80), flags={'5200': ['radar']})
        self.assertEqual(_setup.block_80(ctx({'5ghz': loud})), (5260, 5290))

    def test_a_disabled_channel_a_monitor_may_use_is_not_a_refusal_case(self):
        """v6.12 lets a monitor tune a disabled channel the kernel marks can_monitor: no wrong_state to expect."""
        from rtl8814au.conformance.cases import iface_set_channel
        b = band([5180], disabled=[5500], flags={'5500': ['can_monitor']})
        c = ctx({'5ghz': b}, info={'ifname': 'wlan0', 'iftype': 'monitor', 'up': True, 'freq': 5180, 'width': 20})
        c.cap_net_admin = True
        with self.assertRaises(NotApplicable):
            iface_set_channel.case_a_disabled_channel_is_an_invalid_argument(c)

    def test_the_restore_writes_back_the_width_word_iface_info_read(self):
        """iface.set_channel takes the width words iface.info reports, so a no-HT channel comes back as it was."""
        state = {'ifname': 'wlan0', 'iftype': 'monitor', 'up': True, 'freq': 2462, 'width': '20_noht',
                 'center_freq1': 2462}
        sent = []

        def call(op, args, **kw):
            if op == 'iface.set_channel':
                sent.append(dict(args))
                state.update(freq=args['freq'], width=args.get('width', 20))
            elif op == 'link.set_state':
                state['up'] = args['up']
            res = dict(state) if op == 'iface.info' else {}
            return {'ok': True, 'op': op, 'result': res, 'changed': True, 'previous': {}, 'warnings': []}
        c = Ctx(call, FS(), argparse.Namespace(ifname='wlan0'), 'iface.set_channel')
        c.cap_net_admin = True
        _setup.monitor(c)
        call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2412, 'width': 20})
        self.assertEqual(c.run_cleanups(), [])
        self.assertEqual(sent[-1], {'ifname': 'wlan0', 'freq': 2462, 'width': '20_noht', 'center_freq1': 2462})

    def test_listen_freq_keeps_the_labs_channel(self):
        """iface.info says '20_noht' for a monitor tuned without HT (iw's default): still the lab's channel."""
        for width in ('20_noht', 20, 80):
            orig = {'iftype': 'monitor', 'freq': 2462, 'width': width}
            self.assertEqual(_setup.listen_freq(ctx({'2ghz': TWO}), orig), 2462, width)
        self.assertEqual(_setup.listen_freq(ctx({'2ghz': TWO}), {'iftype': 'station', 'freq': 2462}), 2412)
        self.assertEqual(_setup.listen_freq(ctx({'5ghz': FIVE}), {'iftype': 'monitor', 'freq': 2462}), 5180)


if __name__ == '__main__':
    unittest.main()
