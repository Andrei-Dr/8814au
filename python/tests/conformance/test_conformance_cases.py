# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Every shipped case passes against the SDK itself over the fake transport, privileged and not.

The call is the SDK's own call path (ops.Caller over the fake transport);
the readback is a sysfs view derived from the same fake world (fakefs.py).
A case module may wait only for an op api/pending.json lists (rule C4's list of
methods not implemented yet), and so may a case that reaches such an op; any
other missing op fails. A row the fake transport gets wrong against the
kernel is listed in FAKE_GAPS with the kernel source, and must not pass.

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
# not pass here (so the gap stays seen) and the entry goes when the fake answers like the kernel
FAKE_GAPS = {
    ('reg.set', 'round_trip_and_back'):
        'the fake regulatory database has no 00, so a user hint of 00 never applies; the kernel puts the world '
        'domain back (net/wireless/reg.c, reg_query_database for 00 answers world_regdom)',
    # the recorded wiphy dump predates the map's typing of NL80211_ATTR_TX_FRAME_TYPES (owed: mgmt_frame_types), so
    # the fake's default dump lists none and the op refuses as unsupported; the kernel lists them for this driver
    # (net/wireless/nl80211.c, nl80211_send_mgmt_stypes over rtw_cfg80211_default_mgmt_stypes).
    # test_the_send_frame_cases_pass_where_the_wiphy_lists_its_frame_types runs them where it does
    ('iface.send_frame', 'a_dry_run_names_the_frame_as_given'):
        'the default dump lists no TX frame types; nl80211_send_mgmt_stypes puts them for this driver',
    ('iface.send_frame', 'a_frequency_other_than_the_interfaces_is_named_as_given'):
        'the default dump lists no TX frame types; nl80211_send_mgmt_stypes puts them for this driver',
    ('iface.send_frame', 'the_interface_in_monitor_mode_is_refused_naming_monitor_inject'):
        'the default dump lists no TX frame types; nl80211_send_mgmt_stypes puts them for this driver',
}


def build_world(unknown_param=False, load_country=False, **kw):
    w = fake.world(**kw)
    if 'caps' in kw and not kw['caps']:
        w['uid'] = 1000  # the unprivileged pass runs as a user, not as root without capabilities
    if not unknown_param:
        del w['files'][PARAMS + 'rtw_unknown_one']
    if load_country:
        # a module loaded with a country: the first one the fake's regulatory database has
        w['files'][PARAMS + 'rtw_country_code'] = sorted(w['reg']['domains'])[0] + '\n'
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


def run_cases(mod, w, ifname='wlan0', argv=()):
    t = fake.FakeTransport(w)
    caller = ops.Caller(M, ops.REGISTRY, t)
    srcv = w['files']['/sys/module/8814au/srcversion'].strip()
    out, err = io.StringIO(), io.StringIO()
    rc = runner.main(['--json', '--srcversion', srcv, '--ifname', ifname] + list(argv), call=caller.call,
                     modules=[mod],
                     stdout=out, stderr=err, fs=FakeFS(t), ops=sorted(M.methods))
    rows = [json.loads(x) for x in out.getvalue().splitlines()]
    return rc, rows, err.getvalue(), t


class Cases(unittest.TestCase):
    def each(self, argv=(), **world):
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
                rc, rows, err, _ = run_cases(mod, w, argv=argv)
                self.assertEqual(len(rows), len(runner.case_functions(mod)))
                pending = [r for r in rows if r['verdict'] == 'fail' and NOT_YET in r['detail']]
                waits = sorted(set(r['detail'].split(NOT_YET, 1)[1].split("'", 1)[0] for r in pending))
                self.assertFalse(set(waits) - PENDING_OPS, 'cases wait for ops that are not pending: %s' % waits)
                gaps = sorted((r['op'], r['case']) for r in rows if (r['op'], r['case']) in FAKE_GAPS)
                for g in gaps:
                    self.assertNotIn('pass', [r['verdict'] for r in rows if (r['op'], r['case']) == g],
                                     'fake gap %s %s: it passes now, drop it from FAKE_GAPS' % g)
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

    def test_a_module_loaded_with_a_country(self):
        self.each(argv=['--change-regulatory-domain'], load_country=True)

    def test_a_driver_that_knows_a_base_tx_power(self):
        """The recorded interface reply has no TX power level, so in the default world the set_txpower cases that
        need a power in force skip; in a world whose driver knows a base power (owed: base_tx_power) they run. The
        case on the channel's maximum needs one, which a recording does not keep (owed: channel_regulatory)."""
        self.each(base_mbm=fake.MODELED_BASE_MBM)
        mod, = [m for m in runner.discover() if m.OP == 'iface.set_txpower']
        _, rows, _, _ = run_cases(mod, fake.synthetic_channels(build_world(base_mbm=fake.MODELED_BASE_MBM)))
        self.assertEqual([r['case'] for r in rows if r['verdict'] not in ('pass', 'n/a')], [])
        self.assertGreaterEqual(sum(r['verdict'] == 'pass' for r in rows), 5)

    def test_the_send_frame_cases_pass_where_the_wiphy_lists_its_frame_types(self):
        """In a world whose wiphy dump carries this driver's TX frame types (owed: mgmt_frame_types) every
        iface.send_frame case passes, and none sent a frame or opened a frame transmit socket: each is a dry run."""
        mod, = [m for m in runner.discover() if m.OP == 'iface.send_frame']
        _, rows, _, t = run_cases(mod, fake.with_frame_types(build_world()))
        self.assertEqual([(r['case'], r['detail']) for r in rows if r['verdict'] not in ('pass', 'n/a')], [])
        self.assertGreaterEqual(sum(r['verdict'] == 'pass' for r in rows), 5)
        self.assertEqual(([s for s in t.sent if s.get('cmd') == 'NL80211_CMD_FRAME'], t.frame_txs), ([], []))

    def test_the_readback_and_the_sdk_see_one_user(self):
        """The runner's Uid (fakefs, /proc/self/status) and the SDK's euid (the fake transport) are one fact of the
        world, root in the privileged pass and a user in the unprivileged one."""
        for world, root in (({}, True), ({'caps': ()}, False)):
            with self.subTest(world=world):
                t = fake.FakeTransport(build_world(**world))
                uid = int(FakeFS(t).read('/proc/self/status').split('Uid:', 1)[1].split()[1])
                self.assertEqual((uid, uid == 0), (t.euid(), root))

    def test_the_watch_case_accepts_an_event_of_this_wiphy_that_has_no_name(self):
        """An event whose wiphy is the adapter's is delivered whatever ifindex the watch knows (the op says so,
        and its unit world pins delivery with the name null): the case checks that the names agree, not that
        the ifindex is one of its own - an interface of the adapter created while the watch runs is exactly
        that event on a live rig."""
        import test_ops_events_watch as E
        row, _ = self.watch_row('a_bounded_watch_ends_with_its_window',
                                nl=[(50, E.disconnect(wiphy=fake.WIPHY, ifindex=99))])
        self.assertEqual((row['verdict'], row['detail']), ('pass', ''), row['detail'])

    def retune(self, nl=(), link=()):
        """The row of events.watch's retune case over a world whose subscriptions answer NL and LINK."""
        return self.watch_row('a_monitor_retune_is_recorded', nl, link)

    def watch_row(self, case, nl=(), link=()):
        """The named events.watch row over a world whose subscriptions answer NL and LINK."""
        mod, = [m for m in runner.discover() if m.OP == 'events.watch']
        w = fake.with_link_events(fake.with_events(build_world(), list(nl)), list(link))
        _, rows, _, t = run_cases(mod, w)
        row, = [r for r in rows if r['case'] == case]
        return row, t

    def test_the_watch_case_accepts_an_event_whose_old_fields_are_unknown(self):
        """A plain channel switch of the watched adapter (exactly what a live lab can deliver): center_freq2 is
        null in the data and in the old values, and the op names both in absent (the Event schema says old.<field>
        for a null old field). The case's absent check must agree with the op, not with the data nulls alone."""
        import test_ops_events_watch as E
        idx = fake.world()['ifaces']['wlan0']['ifindex']
        row, _ = self.watch_row('a_bounded_watch_ends_with_its_window', nl=[(50, E.ch_switch(2462, ifindex=idx))])
        self.assertEqual((row['verdict'], row['detail']), ('pass', ''), row['detail'])

    def test_the_channel_case_skips_when_the_watch_ended_before_the_channel_was_set(self):
        """A scripted watch ends at once (the fake's clock is its script's): the channel set came after it, so the
        case cannot judge the poll and says so; it still put the channel back."""
        row, t = self.watch_row('a_monitor_channel_set_during_a_watch_is_reported_with_old_and_new')
        self.assertEqual(row['verdict'], 'skip', row)
        self.assertIn('ended before the channel was set', row['detail'])
        self.assertIn(('nl80211', 'NL80211_CMD_SET_CHANNEL'), t.calls)
        self.assertEqual(t.w['ifaces']['wlan0']['freq'], fake.world()['ifaces']['wlan0']['freq'])

    def test_the_channel_case_finds_the_polled_change_by_its_old_and_new_channel(self):
        from rtl8814au.conformance.cases import events_watch as ev

        def e(kind='channel', ifname='wlan0', old=2412, new=5180, by='sdk_poll'):
            return {'kind': kind, 'ifname': ifname, 'emitted_by': by, 'cmd': 'NL80211_CMD_GET_INTERFACE',
                    'old': {'freq': old}, 'data': {'freq': new}}
        self.assertTrue(ev.polled_change([e(kind='link'), e()], 'wlan0', 2412, 5180))
        for wrong in (e(ifname='wlan1'), e(old=2437), e(new=5200), e(by='kernel'), e(kind='ch_switch')):
            self.assertFalse(ev.polled_change([wrong], 'wlan0', 2412, 5180), wrong)

    def test_the_retune_case_records_the_control_and_what_came_between_the_controls(self):
        """The controls are a link down and up before the channel is set and one after it: the watch was
        listening when the retune happened only if it saw both pairs, and the retune window is the events
        between the second event of the first pair and the first event of the second."""
        import test_ops_events_watch as E
        idx = fake.world()['ifaces']['wlan0']['ifindex']
        control = [(10, E.newlink(idx, False)), (20, E.newlink(idx, True)),
                   (70, E.newlink(idx, False)), (80, E.newlink(idx, True))]
        row, t = self.retune(link=control)
        self.assertEqual((row['verdict'], row['detail']), ('pass', 'control: 4 link events; retune: 0 events ()'))
        # the case did retune and did flap the link twice, and put both back
        self.assertIn(('nl80211', 'NL80211_CMD_SET_CHANNEL'), t.calls)
        flaps = [(s['ifindex'], s['up']) for s in t.sent if s.get('rtnl') == 'set_link']
        self.assertIn([(idx, False), (idx, True)], [flaps[k:k + 2] for k in range(len(flaps))])
        self.assertEqual(t.w['ifaces']['wlan0']['up'], fake.world()['ifaces']['wlan0']['up'])
        self.assertEqual(t.w['ifaces']['wlan0']['freq'], fake.world()['ifaces']['wlan0']['freq'])
        row, _ = self.retune(nl=[(50, E.ch_switch(2462, ifindex=idx)), (60, E.DW)], link=control)
        self.assertEqual((row['verdict'], row['detail']),
                         ('pass', 'control: 4 link events; retune: 2 events (ch_switch, disconnect)'))

    def test_the_retune_case_watches_with_a_timeout_past_its_window(self):
        """The watch's window is 8000 ms (a link down and up reloads the firmware, and the retune is bracketed
        by two of them), and its call timeout is the window plus 10000 ms: the op never cuts the window to the
        time the call has left."""
        import test_ops_events_watch as E
        from rtl8814au.conformance.cases import events_watch as ev
        idx = fake.world()['ifaces']['wlan0']['ifindex']
        control = [(10, E.newlink(idx, False)), (20, E.newlink(idx, True)),
                   (70, E.newlink(idx, False)), (80, E.newlink(idx, True))]
        mod, = [m for m in runner.discover() if m.OP == 'events.watch']
        w = fake.with_link_events(fake.with_events(build_world(), []), control)
        t = fake.FakeTransport(w)
        caller = ops.Caller(M, ops.REGISTRY, t)
        seen = []

        def look(op, args, **kw):
            seen.append((op, args, kw))
            return caller.call(op, args, **kw)

        srcv = w['files']['/sys/module/8814au/srcversion'].strip()
        runner.main(['--json', '--srcversion', srcv, '--ifname', 'wlan0'], call=look, modules=[mod],
                    stdout=io.StringIO(), stderr=io.StringIO(), fs=FakeFS(t), ops=sorted(M.methods))
        watches = [(a, k) for op, a, k in seen if op == 'events.watch' and 'timeout_ms' in k]
        polled = [(a, k) for a, k in watches if a.get('kinds') == ['channel']]   # the channel case's own watch
        self.assertEqual([(a['duration_ms'], k['timeout_ms']) for a, k in polled],
                         [(ev.POLL_WATCH_MS, ev.POLL_WATCH_MS + 10000)])
        watches = [w for w in watches if w not in polled]
        self.assertEqual(len(watches), 1, seen)
        args, kw = watches[0]
        self.assertEqual(ev.WATCH_MS, 8000)  # a link down and up reloads the firmware: the window fits both flaps
        self.assertEqual(args['duration_ms'], ev.WATCH_MS)
        self.assertEqual(kw['timeout_ms'], ev.WATCH_MS + 10000)

    def test_the_retune_case_skips_when_the_pre_retune_control_was_not_seen(self):
        """Two link events prove only that the watch listened by the toggle, not by the channel set: one pair
        is not the control this case makes, and a watch that cannot have listened across the retune records
        nothing."""
        import test_ops_events_watch as E
        idx = fake.world()['ifaces']['wlan0']['ifindex']
        row, _ = self.retune(link=[(60, E.newlink(idx, False)), (70, E.newlink(idx, True))])
        self.assertEqual(row['verdict'], 'skip')
        self.assertIn('2 link events', row['detail'])

    def test_the_retune_case_skips_when_the_control_was_not_seen(self):
        row, _ = self.retune()
        self.assertEqual(row['verdict'], 'skip')
        self.assertIn('0 link events', row['detail'])


    def test_the_phydm_hold_row_of_in_force_is_the_parameters_text(self):
        """rtw_phydm_hold is a text parameter: nothing held reads `none`, not a number, and the case compares
        the field with the file's text."""
        mod = [m for m in runner.discover() if m.OP == 'counters.telemetry'][0]
        w = build_world()
        w['files'][PARAMS + 'rtw_phydm_hold'] = 'none\n'
        _, rows, err, _ = run_cases(mod, w)
        row, = [r for r in rows if r['case'] == 'cfo_is_missing_exactly_where_a_link_is']
        self.assertEqual((row['verdict'], row['detail']), ('pass', ''), err)

    def test_setup_puts_a_monitor_channel_back_when_only_the_width_changed(self):
        """What a station round trip can leave behind: the monitor back on its own frequency at another width
        and center (a station holds no channel; coming back, the driver tunes its own). The setup compares
        frequency, width and center frequency and puts the channel back when any of them differs."""
        mod = [m for m in runner.discover() if m.OP == 'iface.set_power_save'][0]
        w = build_world()
        orig = dict(w['ifaces']['wlan0'])
        t = fake.FakeTransport(w)
        caller = ops.Caller(M, ops.REGISTRY, t)
        channels = []

        def look(op, args, **kw):
            env = caller.call(op, args, **kw)
            if op == 'iface.set_type' and env.get('ok') and args.get('iftype') == 'monitor' \
                    and w['ifaces']['wlan0']['iftype'] == fake.IFTYPE['monitor']:
                # the rig's answer to the type change back: the frequency stayed, the width did not
                w['ifaces']['wlan0'].update(freq=orig['freq'], width=2, center_freq1=orig['freq'] + 5)
            if op == 'iface.set_channel' and env.get('ok'):
                channels.append(dict(args))
            return env

        srcv = w['files']['/sys/module/8814au/srcversion'].strip()
        out, errout = io.StringIO(), io.StringIO()
        runner.main(['--json', '--srcversion', srcv, '--ifname', 'wlan0'], call=look, modules=[mod],
                    stdout=out, stderr=errout, fs=FakeFS(t), ops=sorted(M.methods))
        rows = [json.loads(x) for x in out.getvalue().splitlines()]
        self.assertEqual([r['case'] for r in rows if r['verdict'] in ('fail', 'error')], [], errout.getvalue())
        self.assertEqual(channels, [{'ifname': 'wlan0', 'freq': orig['freq'], 'width': '20_noht',
                                     'center_freq1': orig['center_freq1']}])  # the recorded channel is 20 MHz no-HT
        now = w['ifaces']['wlan0']
        self.assertEqual((now['freq'], now['width'], now['center_freq1']),
                         (orig['freq'], orig['width'], orig['center_freq1']))

    def test_set_mac_on_a_vif_that_has_the_all_zero_address(self):
        """A vif the driver never gave an address reads 00:00:00:00:00:00, which the op refuses: the case's cleanup
        must not try to put that back (it read the address live; the op takes no all-zero one)."""
        mod, = [m for m in runner.discover() if m.OP == 'iface.set_mac']
        w = build_world(with_vif=True)
        w['ifaces']['mon0']['mac'] = '00:00:00:00:00:00'
        rc, rows, err, _ = run_cases(mod, w)
        row, = [r for r in rows if r['case'] == 'a_down_vif_takes_an_address_and_gives_it_back']
        self.assertEqual((row['verdict'], row['detail']), ('pass', row['detail']), err)

    def test_a_live_parameter_the_manifest_does_not_know_fails(self):
        mod = [m for m in runner.discover() if m.OP == 'manifest.get'][0]
        _, rows, _, _ = run_cases(mod, build_world(unknown_param=True, rtw_api=None))
        row = [r for r in rows if r['case'] == 'live_parameters_are_in_the_manifest'][0]
        self.assertEqual((row['verdict'], row['detail']),
                         ('fail', "live parameters the manifest does not know: ['rtw_unknown_one']"))


if __name__ == '__main__':
    unittest.main()
