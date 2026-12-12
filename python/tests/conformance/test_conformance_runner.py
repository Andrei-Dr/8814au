# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The conformance runner: step zero, one JSON line per case, verdicts, exit codes."""
import io
import json
import os
import tempfile
import types
import unittest

from rtl8814au.conformance import runner
from rtl8814au.conformance.check import Fail, NotApplicable, Skip

SRCV = '0123456789ABCDEF01234567'


def tree(root, srcversion=SRCV, rtw_api='1.0+0123456789ab', capeff='000001ffffffffff'):
    files = {
        'sys/module/8814au/srcversion': srcversion + '\n',
        'sys/module/8814au/version': 'v5.8.5.1_35583.20191029\n',
        'proc/sys/kernel/osrelease': '6.1.21+\n',
        'proc/sys/kernel/random/boot_id': '00000000-0000-4000-8000-000000000000\n',
        'proc/self/status': 'Name:\tpython3\nCapEff:\t%s\n' % capeff,
    }
    if rtw_api is not None:
        files['sys/module/8814au/parameters/rtw_api'] = rtw_api + '\n'
    for rel, text in files.items():
        p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'w') as f:
            f.write(text)


def module(op, **cases):
    m = types.ModuleType('case_' + op.replace('.', '_'))
    m.OP = op
    for name, fn in cases.items():
        setattr(m, 'case_' + name, fn)
    return m


def ok(ctx):
    pass


def fails(ctx):
    raise Fail('readback differs: 2412 != 2437')


def skips(ctx):
    raise Skip('needs CAP_NET_ADMIN')


def crashes(ctx):
    raise KeyError('ifindex')


class Runner(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        tree(self.root)

    def tearDown(self):
        self.tmp.cleanup()

    def run_main(self, argv, mods, call=None):
        out, err = io.StringIO(), io.StringIO()
        rc = runner.main(argv, call=call or (lambda op, args, **kw: {'ok': True}), root=self.root,
                         modules=mods, stdout=out, stderr=err, ops=None)
        lines = [json.loads(x) for x in out.getvalue().splitlines() if x.strip()]
        return rc, lines, err.getvalue()

    def test_step_zero_mismatch_prints_no_rows_and_fails(self):
        rc, lines, err = self.run_main(['--json', '--srcversion', 'FFFFFFFFFFFFFFFFFFFFFFFF'],
                                       [module('driver.identity', a=ok)])
        self.assertEqual(rc, 3)
        self.assertEqual(lines, [])
        self.assertIn('srcversion', err)

    def test_step_zero_needs_a_candidate(self):
        rc, lines, err = self.run_main(['--json'], [module('driver.identity', a=ok)])
        self.assertEqual(rc, 2)
        self.assertEqual(lines, [])

    def test_step_zero_without_a_loaded_module(self):
        os.remove(os.path.join(self.root, 'sys/module/8814au/srcversion'))
        rc, lines, err = self.run_main(['--json', '--srcversion', SRCV], [module('driver.identity', a=ok)])
        self.assertEqual((rc, lines), (3, []))
        self.assertIn('not loaded', err)

    def test_candidate_ko_gives_srcversion_and_module_sha(self):
        ko = os.path.join(self.root, 'm.ko')
        with open(ko, 'wb') as f:
            f.write(b'\x7fELF junk\0license=GPL\0srcversion=%s\0depends=cfg80211\0' % SRCV.encode())
        rc, lines, _ = self.run_main(['--json', '--candidate-ko', ko], [module('driver.identity', a=ok)])
        self.assertEqual(rc, 0)
        import hashlib
        with open(ko, 'rb') as f:
            want = hashlib.sha256(f.read()).hexdigest()
        self.assertEqual(lines[0]['module_sha'], want)
        self.assertEqual(lines[0]['srcversion'], SRCV)

    def test_one_line_per_case_with_the_identity_columns(self):
        rc, lines, _ = self.run_main(['--json', '--srcversion', SRCV, '--module-sha', 'abc123'],
                                     [module('driver.identity', first=ok, second=ok), module('iface.info', a=ok)])
        self.assertEqual(rc, 0)
        self.assertEqual([(x['op'], x['case']) for x in lines],
                         [('driver.identity', 'first'), ('driver.identity', 'second'), ('iface.info', 'a')])
        for x in lines:
            self.assertEqual(x['verdict'], 'pass')
            self.assertEqual((x['srcversion'], x['rtw_api'], x['kernel'], x['module_sha']),
                             (SRCV, '1.0+0123456789ab', '6.1.21+', 'abc123'))
            self.assertIsInstance(x['duration_ms'], float)
            self.assertEqual(sorted(x), sorted(runner.COLUMNS))

    def test_verdicts_and_exit_code(self):
        rc, lines, _ = self.run_main(['--json', '--srcversion', SRCV],
                                     [module('iface.set_channel', a=ok, b=fails, c=skips, d=crashes)])
        self.assertEqual(rc, 1)
        self.assertEqual([x['verdict'] for x in lines], ['pass', 'fail', 'skip', 'error'])
        self.assertIn('2412 != 2437', lines[1]['detail'])
        self.assertIn('CAP_NET_ADMIN', lines[2]['detail'])
        self.assertIn('KeyError', lines[3]['detail'])

    def test_a_passing_case_reports_the_text_it_returns_as_its_detail(self):
        rc, lines, _ = self.run_main(['--json', '--srcversion', SRCV], [module(
            'events.watch', said=lambda ctx: 'x', silent=lambda ctx: None, other=lambda ctx: 7)])
        self.assertEqual(rc, 0)
        self.assertEqual([(x['case'], x['verdict'], x['detail']) for x in lines],
                         [('said', 'pass', 'x'), ('silent', 'pass', ''), ('other', 'pass', '')])

    def test_a_passing_cases_detail_is_printed_on_its_line(self):
        out = io.StringIO()
        rc = runner.main(['--srcversion', SRCV], call=lambda op, args, **kw: {'ok': True}, root=self.root,
                         modules=[module('events.watch', said=lambda ctx: 'retune: 0 events ()')], stdout=out,
                         stderr=io.StringIO(), ops=None)
        self.assertEqual(rc, 0)
        self.assertIn('PASS  events.watch said - retune: 0 events ()', out.getvalue())

    def test_not_applicable_is_its_own_verdict_and_does_not_fail_the_run(self):
        def na(ctx):
            raise NotApplicable('runs without CAP_NET_ADMIN only')

        rc, lines, _ = self.run_main(['--json', '--srcversion', SRCV], [module('iface.del', a=na, b=ok)])
        self.assertEqual((rc, [x['verdict'] for x in lines]), (0, ['n/a', 'pass']))

    def test_skips_alone_do_not_fail_the_run(self):
        rc, _, _ = self.run_main(['--json', '--srcversion', SRCV], [module('iface.del', a=skips)])
        self.assertEqual(rc, 0)

    def test_no_rtw_api_is_null(self):
        os.remove(os.path.join(self.root, 'sys/module/8814au/parameters/rtw_api'))
        _, lines, _ = self.run_main(['--json', '--srcversion', SRCV], [module('driver.identity', a=ok)])
        self.assertIsNone(lines[0]['rtw_api'])

    def test_only_selects_ops(self):
        _, lines, _ = self.run_main(['--json', '--srcversion', SRCV, '--only', 'iface.info'],
                                    [module('driver.identity', a=ok), module('iface.info', a=ok)])
        self.assertEqual([x['op'] for x in lines], ['iface.info'])

    def test_only_with_an_unknown_op_is_a_usage_error(self):
        rc, lines, err = self.run_main(['--json', '--srcversion', SRCV, '--only', 'iface.inf'],
                                       [module('iface.info', a=ok)])
        self.assertEqual((rc, lines), (2, []))
        self.assertIn('iface.inf', err)

    def test_a_module_whose_op_is_not_in_the_catalog_is_refused(self):
        out, err = io.StringIO(), io.StringIO()
        rc = runner.main(['--json', '--srcversion', SRCV], call=lambda o, a, **kw: {}, root=self.root,
                         modules=[module('iface.bogus', a=ok)], stdout=out, stderr=err, ops=['iface.info'])
        self.assertEqual((rc, out.getvalue()), (2, ''))
        self.assertIn('iface.bogus', err.getvalue())

    def test_deferred_cleanups_run_after_each_case_even_on_failure(self):
        seen = []

        def changes_state(ctx):
            ctx.defer(lambda: seen.append('restored'))
            raise Fail('x')

        rc, lines, _ = self.run_main(['--json', '--srcversion', SRCV], [module('link.set_state', a=changes_state)])
        self.assertEqual(seen, ['restored'])
        self.assertEqual(lines[0]['verdict'], 'fail')

    def test_an_interrupt_still_runs_the_cleanups_reports_the_row_and_goes_on(self):
        """A Ctrl-C during a case must not leave the adapter as the case made it: the deferred restores run, the
        interrupted case is a row, and the interrupt reaches the caller (no later case runs)."""
        seen = []

        def interrupted(ctx):
            ctx.defer(lambda: seen.append('restored'))
            raise KeyboardInterrupt

        out, err = io.StringIO(), io.StringIO()
        with self.assertRaises(KeyboardInterrupt):
            runner.main(['--json', '--srcversion', SRCV], call=lambda op, args, **kw: {'ok': True}, root=self.root,
                        modules=[module('iface.set_type', a=interrupted, b=ok)], stdout=out, stderr=err, ops=None)
        rows = [json.loads(x) for x in out.getvalue().splitlines() if x.strip()]
        self.assertEqual(seen, ['restored'])
        self.assertEqual([(r['case'], r['verdict']) for r in rows], [('a', 'error')])
        self.assertIn('KeyboardInterrupt', rows[0]['detail'])

    def test_an_op_not_exercised_on_this_host_is_n_a_with_the_reason_and_nothing_runs(self):
        seen = []

        def sends(ctx):
            seen.append('ran')

        rc, lines, _ = self.run_main(['--json', '--srcversion', SRCV, '--not-here', 'reg.set'],
                                     [module('reg.set', a=sends, b=sends), module('iface.info', a=ok)])
        self.assertEqual((rc, seen), (0, []))
        self.assertEqual([(x['op'], x['case'], x['verdict']) for x in lines],
                         [('reg.set', 'a', 'n/a'), ('reg.set', 'b', 'n/a'), ('iface.info', 'a', 'pass')])
        self.assertEqual(lines[0]['detail'], 'reg.set is not exercised on this host (--not-here)')

    def test_not_here_with_an_unknown_op_is_a_usage_error(self):
        rc, lines, err = self.run_main(['--json', '--srcversion', SRCV, '--not-here', 'reg.sett'],
                                       [module('reg.set', a=ok)])
        self.assertEqual((rc, lines), (2, []))
        self.assertIn('reg.sett', err)

    def test_a_failing_cleanup_is_reported(self):
        def bad_cleanup(ctx):
            ctx.defer(lambda: (_ for _ in ()).throw(OSError('busy')))

        _, lines, _ = self.run_main(['--json', '--srcversion', SRCV], [module('iface.del', a=bad_cleanup)])
        self.assertEqual(lines[0]['verdict'], 'error')
        self.assertIn('cleanup', lines[0]['detail'])

    def test_cases_call_with_disruptive_and_transmit_allowed_unless_they_say_otherwise(self):
        seen = []

        def look(ctx):
            ctx.call('link.set_state', {'up': True})
            ctx.call('link.set_state', {'up': True}, allow=())

        self.run_main(['--json', '--srcversion', SRCV], [module('link.set_state', a=look)],
                      call=lambda op, args, **kw: seen.append(kw) or {'ok': True})
        self.assertEqual(seen, [{'allow': ('disruptive', 'transmit')}, {'allow': ()}])

    def test_a_cases_second_call_is_the_runs_own_call_when_the_run_was_given_one(self):
        seen = []

        def look(ctx):
            ctx.second_call('events.watch', {'adapter': 'wlan0'})

        self.run_main(['--json', '--srcversion', SRCV], [module('events.watch', a=look)],
                      call=lambda op, args, **kw: seen.append((op, args, kw)) or {'ok': True})
        self.assertEqual(seen, [('events.watch', {'adapter': 'wlan0'}, {'allow': ('disruptive', 'transmit')})])

    def test_a_cases_second_call_is_a_caller_of_its_own_when_the_run_uses_the_default_one(self):
        # a second thread of a case must not share the default caller's netlink socket
        first, second, made = [], [], []

        def own():
            made.append(1)
            return lambda op, args, **kw: second.append((op, kw)) or {'ok': True}

        def look(ctx):
            ctx.call('iface.info', {})
            ctx.second_call('events.watch', {})
            ctx.second_call('events.watch', {})

        real = runner.default_call, runner.own_call
        runner.default_call = lambda: (lambda op, args, **kw: first.append((op, kw)) or {'ok': True})
        runner.own_call = own
        try:
            out = io.StringIO()
            rc = runner.main(['--json', '--srcversion', SRCV], root=self.root,
                             modules=[module('events.watch', a=look)], stdout=out, stderr=io.StringIO(), ops=None)
        finally:
            runner.default_call, runner.own_call = real
        self.assertEqual(rc, 0, out.getvalue())
        self.assertEqual(first, [('iface.info', {'allow': ('disruptive', 'transmit')})])
        self.assertEqual(second, [('events.watch', {'allow': ('disruptive', 'transmit')})] * 2)
        self.assertEqual(made, [1])     # one caller of its own per case, made when first asked for

    def test_the_second_callers_transport_is_closed_when_the_case_ends(self):
        """The caller of its own opens netlink sockets of its own: the case's cleanup must close them (a run of
        many second-thread cases must not hold one transport per case until the interpreter collects them)."""
        closed = []

        def own():
            def call(op, args, **kw):
                return {'ok': True}

            call.close = lambda: closed.append(1)
            return call

        def look(ctx):
            ctx.second_call('events.watch', {})

        real = runner.default_call, runner.own_call
        runner.default_call = lambda: (lambda op, args, **kw: {'ok': True})
        runner.own_call = own
        try:
            out = io.StringIO()
            rc = runner.main(['--json', '--srcversion', SRCV], root=self.root,
                             modules=[module('events.watch', a=look)], stdout=out, stderr=io.StringIO(), ops=None)
        finally:
            runner.default_call, runner.own_call = real
        self.assertEqual(rc, 0, out.getvalue())
        self.assertEqual(closed, [1])

    def test_own_call_carries_the_close_of_the_transport_it_made(self):
        import rtl8814au.transport_linux as transport_linux
        made = []

        class FakeTransport(object):
            def close(self):
                made.append('closed')

        real = transport_linux.LinuxTransport
        transport_linux.LinuxTransport = FakeTransport
        try:
            second = runner.own_call()
        finally:
            transport_linux.LinuxTransport = real
        self.assertTrue(callable(getattr(second, 'close', None)), 'the second caller carries no closer')
        second.close()
        self.assertEqual(made, ['closed'])

    def test_the_catalog_comes_from_the_installed_manifest(self):
        root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..')
        with open(os.path.join(root, 'api', 'openrpc.json'), encoding='utf-8') as f:
            want = sorted(m['name'] for m in json.load(f)['methods'])
        self.assertEqual(runner.catalog_ops(), want)

    def test_shipped_case_modules_are_catalog_ops(self):
        ops = runner.catalog_ops()
        for m in runner.discover():
            self.assertIn(m.OP, ops, m.__name__)
            self.assertEqual(m.__name__.rsplit('.', 1)[1], m.OP.replace('.', '_'))

    def test_capabilities_come_from_capeff(self):
        tree(self.root, capeff='0000000000000000')
        got = {}

        def look(ctx):
            got['admin'], got['raw'] = ctx.cap_net_admin, ctx.cap_net_raw

        self.run_main(['--json', '--srcversion', SRCV], [module('ops.list', a=look)])
        self.assertEqual(got, {'admin': False, 'raw': False})
        tree(self.root, capeff='0000000000003000')
        self.run_main(['--json', '--srcversion', SRCV], [module('ops.list', a=look)])
        self.assertEqual(got, {'admin': True, 'raw': True})


if __name__ == '__main__':
    unittest.main()
