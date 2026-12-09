# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The uAPI-word cases (one per decode site group) over a kernel newer than the vendored names: the fake's
answers with each closed-enum attribute rewritten to a value the names lack (test_uapi_unknown.NewerKernel). The
SDK passes them; an SDK that drops the warning or renames the value fails them."""
import copy
import io
import json
import os
import sys
import types
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fake  # noqa: E402
from fakefs import FakeFS  # noqa: E402
from test_uapi_unknown import NewerKernel, newer  # noqa: E402
from rtl8814au import ops  # noqa: E402
from rtl8814au.conformance import runner  # noqa: E402
from rtl8814au.conformance.cases import adapter_capabilities, iface_info, iface_list, reg_get  # noqa: E402
from rtl8814au.manifest import load  # noqa: E402

M = load()
CASES = [(iface_list, 'case_interface_types_are_uapi_words'),
         (iface_info, 'case_type_and_width_are_uapi_words'),
         (adapter_capabilities, 'case_interface_types_are_uapi_words'),
         (reg_get, 'case_dfs_region_and_state_are_uapi_words')]
N = dict((e, newer(e)) for e in ('nl80211_iftype', 'nl80211_chan_width', 'nl80211_dfs_regions', 'nl80211_dfs_state'))


def rewrite(cmd, a):
    """Every closed-enum attribute a case reads, at a value past the vendored names."""
    if cmd == 'NL80211_CMD_GET_INTERFACE' and a.get('NL80211_ATTR_IFNAME') == 'wlan0':
        a['NL80211_ATTR_IFTYPE'] = N['nl80211_iftype']
        if 'NL80211_ATTR_CHANNEL_WIDTH' in a:
            a['NL80211_ATTR_CHANNEL_WIDTH'] = N['nl80211_chan_width']
    elif cmd == 'NL80211_CMD_GET_WIPHY':
        if 'NL80211_ATTR_SUPPORTED_IFTYPES' in a:
            a['NL80211_ATTR_SUPPORTED_IFTYPES'] = list(a['NL80211_ATTR_SUPPORTED_IFTYPES']) + [N['nl80211_iftype']]
        if 'NL80211_ATTR_WIPHY_BANDS' in a:
            bands = copy.deepcopy(a['NL80211_ATTR_WIPHY_BANDS'])
            for b in bands.values():
                for f in b.get('NL80211_BAND_ATTR_FREQS') or []:
                    f['NL80211_FREQUENCY_ATTR_DFS_STATE'] = N['nl80211_dfs_state']
            a['NL80211_ATTR_WIPHY_BANDS'] = bands
    elif cmd == 'NL80211_CMD_GET_REG':
        a['NL80211_ATTR_DFS_REGION'] = N['nl80211_dfs_regions']


def run(mod, case, call_wrap=None):
    t = NewerKernel(rewrite, fake.world())
    call = ops.Caller(M, ops.REGISTRY, t).call
    one = types.ModuleType('uapi_words_' + mod.__name__.rsplit('.', 1)[-1])
    one.OP = mod.OP
    setattr(one, case, getattr(mod, case))
    out, err = io.StringIO(), io.StringIO()
    srcv = t.w['files']['/sys/module/8814au/srcversion'].strip()
    runner.main(['--json', '--srcversion', srcv, '--ifname', 'wlan0'], call=call_wrap(call) if call_wrap else call,
                modules=[one], stdout=out, stderr=err, fs=FakeFS(t), ops=sorted(M.methods))
    rows = [json.loads(x) for x in out.getvalue().splitlines()]
    return [(r['verdict'], r['detail']) for r in rows if r['case'] == case[len('case_'):]]


def no_warnings(call):
    def wrapped(op, args, **kw):
        env = call(op, args, **kw)
        return dict(env, warnings=[]) if env.get('ok') else env
    return wrapped


def renamed(call):
    """An SDK that maps an unknown value to the first word of its enum (what R55-1 forbids)."""
    first = dict(('unknown:%d' % n, None) for n in N.values())

    def swap(v):
        if isinstance(v, dict):
            return dict((k, swap(x)) for k, x in v.items())
        if isinstance(v, list):
            return [swap(x) for x in v]
        return 'station' if v in first else v

    def wrapped(op, args, **kw):
        env = call(op, args, **kw)
        return dict(env, result=swap(env['result'])) if env.get('ok') else env
    return wrapped


class UapiWords(unittest.TestCase):
    def test_the_sdk_passes_over_a_newer_kernel(self):
        for mod, case in CASES:
            with self.subTest(op=mod.OP):
                self.assertEqual([v for v, _ in run(mod, case)], ['pass'], run(mod, case))

    def test_a_dropped_warning_fails(self):
        for mod, case in CASES:
            with self.subTest(op=mod.OP):
                got = run(mod, case, no_warnings)
                self.assertEqual([v for v, _ in got], ['fail'], got)
                self.assertIn('no warning names it', got[0][1])

    def test_a_renamed_value_fails(self):
        # station is a word of nl80211_iftype only: every other enum's position fails as not one of its words, an
        # iftype position passes (the rename is indistinguishable there), so the cases with another enum fail
        for mod, case in CASES[1:2] + CASES[3:]:
            with self.subTest(op=mod.OP):
                got = run(mod, case, renamed)
                self.assertEqual([v for v, _ in got], ['fail'], got)
                self.assertIn('neither a word of its uAPI enum', got[0][1])
