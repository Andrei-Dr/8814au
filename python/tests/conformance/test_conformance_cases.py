# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Every shipped case passes against the SDK itself over the fake transport, privileged and not.

The call is the SDK's own call path (ops.Caller over the fake transport);
the readback is a sysfs view derived from the same fake world (fakefs.py).
A case module may wait only for an op api/pending.json lists (rule C4's list of
methods not implemented yet), and so may a case that reaches such an op; any
other missing op fails. A row the fake transport gets wrong against the
kernel is listed in FAKE_GAPS with the kernel source, and must still fail.

The fake world is a build of this manifest: its made-up parameter is taken
out, and rtw_api is expected in the live parameter list but not in the
manifest until the driver commit that adds it lands (then nothing is
expected to fail).
"""
import io
import json
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import fake  # noqa: E402
from fakefs import FakeFS  # noqa: E402
from rtl8814au import ops  # noqa: E402
from rtl8814au.conformance import runner  # noqa: E402
from rtl8814au.manifest import load  # noqa: E402

M = load()
PARAMS = '/sys/module/8814au/parameters/'
NOT_YET = "no op '"
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..')
with open(os.path.join(ROOT, 'api', 'pending.json'), encoding='utf-8') as _f:
    # the only ops a case may wait for: the ones rule C4 lists as not implemented yet
    PENDING_OPS = frozenset(p['requires']['op'] for p in json.load(_f)['pending'] if 'op' in p['requires'])
# rows the fake transport gets wrong against the kernel, each with the kernel source that says so; the row must
# fail here (so the gap is seen) and the entry goes when the fake answers like the kernel
FAKE_GAPS = {
    ('iface.set_channel', 'frequency_without_a_channel_is_refused'):
        'the fake accepts a frequency with no channel; v6.1 nl80211_parse_chandef answers EINVAL',
}


def build_world(unknown_param=False, **kw):
    w = fake.world(**kw)
    if not unknown_param:
        del w['files'][PARAMS + 'rtw_unknown_one']
    return w


def expected_failures(w):
    """{(op, case): detail} the cases must report on this world (drift the world really has)."""
    known = set(p['name'] for p in M.params['params'])
    live = set(p[len(PARAMS):] for p in w['files'] if p.startswith(PARAMS))
    unknown = sorted(live - known)
    if not unknown:
        return {}
    return {('manifest.get', 'live_parameters_are_in_the_manifest'):
            'live parameters the manifest does not know: %s' % unknown}


def run_cases(mod, w, ifname='wlan0'):
    t = fake.FakeTransport(w)
    caller = ops.Caller(M, ops.REGISTRY, t)
    srcv = w['files']['/sys/module/8814au/srcversion'].strip()
    out, err = io.StringIO(), io.StringIO()
    rc = runner.main(['--json', '--srcversion', srcv, '--ifname', ifname], call=caller.call, modules=[mod],
                     stdout=out, stderr=err, fs=FakeFS(t), ops=sorted(M.methods))
    rows = [json.loads(x) for x in out.getvalue().splitlines()]
    return rc, rows, err.getvalue(), t


class Cases(unittest.TestCase):
    def each(self, **world):
        mods = runner.discover()
        self.assertTrue(mods)
        for mod in mods:
            with self.subTest(op=mod.OP, world=world):
                if mod.OP not in ops.REGISTRY.ops:
                    self.assertIn(mod.OP, PENDING_OPS, 'the SDK has no %s and api/pending.json does not list it'
                                  % mod.OP)
                    self.skipTest('%s is pending (api/pending.json)' % mod.OP)
                w = build_world(**world)
                want = expected_failures(w)
                rc, rows, err, _ = run_cases(mod, w)
                self.assertEqual(len(rows), len(runner.case_functions(mod)))
                pending = [r for r in rows if r['verdict'] == 'fail' and NOT_YET in r['detail']]
                waits = sorted(set(r['detail'].split(NOT_YET, 1)[1].split("'", 1)[0] for r in pending))
                self.assertFalse(set(waits) - PENDING_OPS, 'cases wait for ops that are not pending: %s' % waits)
                gaps = sorted((r['op'], r['case']) for r in rows if (r['op'], r['case']) in FAKE_GAPS)
                for g in gaps:
                    self.assertIn([r['verdict'] for r in rows if (r['op'], r['case']) == g], (['fail'], ['n/a']),
                                  'fake gap %s %s: no longer fails, drop it from FAKE_GAPS' % g)
                bad = dict(((r['op'], r['case']), r['detail']) for r in rows
                           if r['verdict'] in ('fail', 'error') and r not in pending
                           and (r['op'], r['case']) not in FAKE_GAPS)
                self.assertEqual(bad, dict((k, v) for k, v in want.items() if k[0] == mod.OP), err)
                if pending:
                    self.skipTest('reaches pending ops %s: %s' % (waits, sorted(r['case'] for r in pending)))

    def test_privileged(self):
        self.each()

    def test_unprivileged(self):
        self.each(caps=())

    def test_with_a_monitor_vif(self):
        self.each(with_vif=True)

    def test_without_rtw_api(self):
        self.each(rtw_api=None)

    def test_a_live_parameter_the_manifest_does_not_know_fails(self):
        mod = [m for m in runner.discover() if m.OP == 'manifest.get'][0]
        _, rows, _, _ = run_cases(mod, build_world(unknown_param=True, rtw_api=None))
        row = [r for r in rows if r['case'] == 'live_parameters_are_in_the_manifest'][0]
        self.assertEqual((row['verdict'], row['detail']),
                         ('fail', "live parameters the manifest does not know: ['rtw_unknown_one']"))


if __name__ == '__main__':
    unittest.main()
