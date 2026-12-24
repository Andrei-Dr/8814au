# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""scan.run over the fake kernel: the scan multicast group joined before TRIGGER_SCAN, the wait for the
interface's end event within the call's timeout, then the GET_SCAN dump. fresh marks an entry heard during THIS
scan: the driver reports only the entries heard since its previous report when a scan ends, so seen_ms_ago is the
real age of what the adapter heard, and an entry older than the scan window (the trigger sent to its end event)
is not this scan's; a scan that ends with no fresh entry carries a warning that it heard nothing new. Refusals before
anything is sent: the monitor vif, a monitor interface, a down one, and arguments the live wiphy does not take."""
import time

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
OP = 'scan.run'
TRIGGER = 'NL80211_CMD_TRIGGER_SCAN'
SSID_IE = b'\x00\x0ertl8814au-test'
FRESH = {'NL80211_BSS_BSSID': '02:00:00:00:02:01', 'NL80211_BSS_FREQUENCY': 2437, 'NL80211_BSS_SEEN_MS_AGO': 0,
         'NL80211_BSS_INFORMATION_ELEMENTS': SSID_IE}


def heard(ms, last):
    """An entry the adapter last heard MS ago (None: the kernel gave no seen time); LAST is the BSSID's last byte."""
    e = {k: v for k, v in FRESH.items() if k != 'NL80211_BSS_SEEN_MS_AGO'}
    e['NL80211_BSS_BSSID'] = '02:00:00:00:02:%02x' % last
    if ms is not None:
        e['NL80211_BSS_SEEN_MS_AGO'] = ms
    return e


# the golden fresh table, on a clock where the scan runs exactly 500 ms from the trigger sent to its end event
# (the trigger call and the dump cost 250 ms each): A (80) and B (500, equal counts) are fresh, C (501) and
# D (9000) are not, E (no seen time) is judged none
A, B, C, D, E = heard(80, 0x0A), heard(500, 0x0B), heard(501, 0x0C), heard(9000, 0x0D), heard(None, 0x0E)


def linked(ms, last):
    """An entry the kernel marks with NL80211_BSS_STATUS: only the BSS the interface itself is linked to carries
    one. The driver re-reports that entry with a now-stamp at every scan end, so it reads fresh whatever the scan
    heard."""
    return dict(heard(ms, last), NL80211_BSS_STATUS=1)


class Clock(object):
    """time.monotonic on a clock the test holds, advanced COST_S by every nl80211 call of the transport (the
    pattern of test_ops_reg.Clock) and WAIT_S by the wait for the scan's end event: the op's own clock, so the
    fresh cases do not depend on the box's load."""

    def __init__(self, monkeypatch, transport, cost_s, wait_s=0.0):
        self.now = 1000.0
        real = transport.nl80211

        def timed(*a, **kw):
            self.now += cost_s
            return real(*a, **kw)

        real_events = transport.scan_events

        def scan_events(ifindex):
            sub = real_events(ifindex)
            real_wait = sub.wait

            def wait(deadline):
                self.now += wait_s
                return real_wait(deadline)

            sub.wait = wait
            return sub

        monkeypatch.setattr(time, 'monotonic', lambda: self.now)
        monkeypatch.setattr(transport, 'nl80211', timed)
        monkeypatch.setattr(transport, 'scan_events', scan_events)


def station(bsses=(FRESH,), outcome='done', w=None):
    w = fake.world(iftype='station') if w is None else w
    return fake.with_scan(fake.with_bsses(w, 'wlan0', bsses), 'wlan0', outcome)


def run(args, w=None, **kw):
    t = fake.FakeTransport(station() if w is None else w)
    kw.setdefault('allow', ['transmit'])
    return ops.Caller(M, ops.REGISTRY, t).call(OP, args, **kw), t


def run_clocked(monkeypatch, bsses, args=None):
    """scan.run over the test's clock: every nl80211 call costs 250 ms and the wait for the scan-end event costs
    500 ms, so the window from the trigger sent to the scan's end event is exactly 500 ms."""
    t = fake.FakeTransport(station(bsses=bsses))
    clock = Clock(monkeypatch, t, 0.250, wait_s=0.500)
    env = ops.Caller(M, ops.REGISTRY, t).call(OP, dict({'ifname': 'wlan0'}, **(args or {})), allow=['transmit'])
    return env, t, clock


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[OP]['result']['schema'], M.schemas) == []
    return env['result']


def refused(env, t, code):
    assert env['ok'] is False and env['error']['code'] == code, env
    assert 'nothing was sent' in env['error']['message'], env['error']
    assert t.sent == [] and ('nl80211', 'scan multicast group') not in t.calls
    return env['error']


def trigger(**attrs):
    return {'cmd': TRIGGER, 'attrs': dict({'NL80211_ATTR_IFINDEX': fake.IFINDEX}, **attrs)}


def test_an_active_scan_sends_the_wildcard_and_answers_what_it_found():
    env, t = run({'ifname': 'wlan0'})
    r = valid(env)
    assert t.sent == [trigger(NL80211_ATTR_SCAN_SSIDS=[''])]  # one empty SSID: the wildcard probe
    assert r['ifname'] == 'wlan0' and r['passive'] is False and r['elapsed_ms'] >= 0
    assert [b['bssid'] for b in r['bsses']] == ['02:00:00:00:02:01']
    assert r['bsses'][0]['fresh'] is True and r['bsses'][0]['ssid'] == 'rtl8814au-test'  # seen 0 ms ago: this scan heard it
    assert env['warnings'] == []
    sub = t.scan_subs[fake.IFINDEX]
    assert sub.closed and sub.waited is not None  # bounded by the call's deadline


def test_named_ssids_are_probed_for():
    env, t = run({'ifname': 'wlan0', 'ssids': ['rtl8814au-test', '']})
    valid(env)
    assert t.sent == [trigger(NL80211_ATTR_SCAN_SSIDS=['rtl8814au-test', ''])]


def test_a_32_byte_non_ascii_ssid_is_sent_as_given():
    ssid = 'é' * 16  # 16 characters, 32 bytes of UTF-8: the most an SSID holds
    env, t = run({'ifname': 'wlan0', 'ssids': [ssid]})
    valid(env)
    assert t.sent == [trigger(NL80211_ATTR_SCAN_SSIDS=[ssid])]


def test_a_passive_scan_sends_no_ssid():
    # cfg80211_rtw_scan: no SSID in the request is a passive survey (SCAN_PASSIVE)
    env, t = run({'ifname': 'wlan0', 'passive': True})
    assert valid(env)['passive'] is True
    assert t.sent == [trigger()]


def test_the_frequencies_asked_are_sent():
    env, t = run({'ifname': 'wlan0', 'freqs': [2412, 5180]})
    valid(env)
    assert t.sent == [trigger(NL80211_ATTR_SCAN_FREQUENCIES=[2412, 5180], NL80211_ATTR_SCAN_SSIDS=[''])]


def test_arguments_the_wiphy_does_not_take_are_refused_before_anything_is_sent():
    for args in ({'passive': True, 'ssids': ['rtl8814au-test']},  # a passive scan probes for nothing
                 {'freqs': [2300]},                                # no channel of this adapter
                 {'freqs': []},
                 {'ssids': ['x' * 33]},                            # an SSID is at most 32 bytes
                 {'ssids': ['é' * 16 + 'x']},                 # 17 characters, 33 bytes of UTF-8
                 {'ssids': [''] * 10}):                            # the wiphy's MAX_NUM_SCAN_SSIDS is 9
        env, t = run(dict({'ifname': 'wlan0'}, **args))
        refused(env, t, 'invalid_argument')


def dwell_station():
    """A station whose wiphy advertises NL80211_EXT_FEATURE_SET_SCAN_DWELL (a module that takes a scan's dwell)."""
    return station(w=fake.edit_wiphy(fake.world(iftype='station'), ext_features=['SET_SCAN_DWELL']))


def test_a_dwell_per_channel_is_sent_in_tus():
    env, t = run({'ifname': 'wlan0', 'freqs': [2412], 'dwell_tu': 50}, dwell_station())
    valid(env)
    assert t.sent == [trigger(NL80211_ATTR_SCAN_FREQUENCIES=[2412], NL80211_ATTR_SCAN_SSIDS=[''],
                              NL80211_ATTR_MEASUREMENT_DURATION=50)]
    env, t = run({'ifname': 'wlan0', 'passive': True, 'dwell_tu': 100, 'dwell_mandatory': True}, dwell_station())
    valid(env)
    assert t.sent == [trigger(NL80211_ATTR_MEASUREMENT_DURATION=100, NL80211_ATTR_MEASUREMENT_DURATION_MANDATORY=True)]


def test_a_dwell_is_refused_when_the_wiphy_does_not_take_one():
    # nl80211 hands a dwell over without looking at the feature; a module that does not advertise it drops it
    env, t = run({'ifname': 'wlan0', 'dwell_tu': 50})
    err = refused(env, t, 'unsupported')
    assert 'SET_SCAN_DWELL' in err['message'] and 'adapter.capabilities' in err['hint']


def test_a_dwell_the_driver_cannot_hold_is_its_invalid_argument():
    # cfg80211_rtw_scan: the survey holds a dwell of at most 65535 ms; past it the request is refused (EINVAL)
    env, t = run({'ifname': 'wlan0', 'dwell_tu': 64000}, dwell_station())
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    assert 'dwell' in env['error']['hint']
    assert t.sent == [trigger(NL80211_ATTR_SCAN_SSIDS=[''], NL80211_ATTR_MEASUREMENT_DURATION=64000)]


def test_dwell_arguments_are_checked_before_anything_is_sent():
    for args in ({'dwell_mandatory': True},  # mandatory names no dwell
                 {'dwell_tu': 0},           # 0 names none: omit it
                 {'dwell_tu': 65536}):      # past what the nl80211 u16 carries
        env, t = run(dict({'ifname': 'wlan0'}, **args), dwell_station())
        assert env['ok'] is False and env['error']['code'] == 'invalid_argument', (args, env)
        assert t.sent == [], args


def test_a_disabled_channel_is_refused_before_anything_is_sent():
    w = station(w=fake.synthetic_channels(fake.world(iftype='station')))
    env, t = run({'ifname': 'wlan0', 'freqs': [2412, 2484]}, w)
    assert '2484' in refused(env, t, 'invalid_argument')['message']


def test_fresh_marks_only_the_entries_this_scan_heard(monkeypatch):
    # the golden table on a 500 ms trigger-to-dump window: equal counts as fresh, one ms older as not, an entry
    # the kernel gave no seen time for judged none
    env, t, _ = run_clocked(monkeypatch, (A, B, C, D, E))
    r = valid(env)
    assert r['elapsed_ms'] == 500
    assert [(b['bssid'][-2:], b['seen_ms_ago'], b['fresh']) for b in r['bsses']] == [
        ('0a', 80, True), ('0b', 500, True), ('0c', 501, False), ('0d', 9000, False), ('0e', None, None)]
    assert env['warnings'] == []


def test_a_scan_that_heard_nothing_new_says_so(monkeypatch):
    # the driver may decline a scan (traffic, a link in progress, another one); it then reports nothing and the
    # entries keep their old age: the answer must say the scan heard nothing new and the entries are older results
    env, t, _ = run_clocked(monkeypatch, (C, D))
    r = valid(env)
    assert [b['fresh'] for b in r['bsses']] == [False, False]
    assert len(env['warnings']) == 1 and 'heard nothing new' in env['warnings'][0]
    assert 'declin' in env['warnings'][0]


def test_one_entry_this_scan_heard_is_enough_to_stay_quiet(monkeypatch):
    env, t, _ = run_clocked(monkeypatch, (C, A))
    valid(env)
    assert env['warnings'] == []


def test_a_declined_scan_while_linked_still_warns(monkeypatch):
    # the catalog: a scan the driver declines (traffic, a link in progress, another scan) reports nothing new
    # nearby. Associated, the driver declined this one and re-reported only the linked BSS with a now-stamp: the
    # linked BSS reads fresh (documented) and must not silence the refusal detector
    env, t, _ = run_clocked(monkeypatch, (linked(5, 0xAA), C))
    r = valid(env)
    assert [(b['bssid'][-2:], b['seen_ms_ago'], b['status'], b['fresh']) for b in r['bsses']] == [
        ('aa', 5, 'associated', True), ('0c', 501, None, False)]
    assert any('heard nothing new' in w for w in env['warnings']), \
        'the linked BSS alone silenced the refusal detector: %r' % env['warnings']


def test_an_entry_heard_before_the_trigger_was_sent_is_not_fresh(monkeypatch):
    # the kernel computes seen_ms_ago when the GET_SCAN dump runs: if the freshness window is measured to the end
    # of the dump, the dump's own time widens it back over the trigger and credits a frame heard before
    # TRIGGER_SCAN left the stack. On this clock: the trigger call costs 250 ms (it is sent at +250), the scan
    # runs 500 ms (it ends at +750) and the dump costs 250 ms (it is read at +1000). An entry last heard 800 ms
    # before the dump was read was heard at +200: before the trigger was sent, so not this scan's
    t = fake.FakeTransport(station(bsses=(heard(800, 0x0F),)))
    Clock(monkeypatch, t, 0.250, wait_s=0.500)
    env = ops.Caller(M, ops.REGISTRY, t).call(OP, {'ifname': 'wlan0'}, allow=['transmit'])
    r = valid(env)
    assert r['elapsed_ms'] == 500  # the scan itself: from the trigger sent to its end event, not the dump's time
    assert r['bsses'][0]['fresh'] is False
    assert any('heard nothing new' in w for w in env['warnings']), env['warnings']


def test_entries_without_a_seen_time_are_not_fresh_and_warn(monkeypatch):
    # null is not fresh: a dump of nothing but entries the kernel gave no seen time for heard nothing this scan
    # as far as the op can tell, and the caller is told so
    env, t, _ = run_clocked(monkeypatch, (E,))
    assert valid(env)['bsses'][0]['fresh'] is None
    assert len(env['warnings']) == 1 and 'heard nothing new' in env['warnings'][0]


def test_the_catalog_describes_the_fresh_rule_of_the_fixed_driver():
    # the driver no longer re-reports its whole cache at every scan end: the descriptions that said every entry
    # reads as just seen are wrong and must be gone
    d = M.methods['scan.run']['description']
    for gone in ('whole cached list', 'reads as just seen', 'fresh is null on each'):
        assert gone not in d, gone
    assert 'heard during this scan' in d
    assert 'linked BSS' in d  # it is reported at every scan end: it reads fresh even when the scan was declined
    d = M.methods['scan.results']['description']
    assert 'whole cached list' not in d and 'dates the last scan end' not in d
    assert 'last heard' in d
    d = M.schemas['Bss']['properties']['fresh']['description']
    assert 'judges no entry' not in d


def test_an_empty_result_is_answered_with_a_warning():
    env, t = run({'ifname': 'wlan0'}, station(bsses=()))
    assert valid(env)['bsses'] == [] and len(env['warnings']) == 1


def test_an_aborted_scan_is_busy_and_retryable():
    env, t = run({'ifname': 'wlan0'}, station(outcome='aborted'))
    assert env['ok'] is False and env['error']['code'] == 'busy', env
    assert env['error']['retryable'] is True and 'abort' in env['error']['message']
    assert 'monitor vif' not in env['error']['hint']  # not the default busy hint
    assert len(t.sent) == 1 and t.scan_subs[fake.IFINDEX].closed


def test_a_scan_already_running_is_busy_with_a_scan_hint():
    env, t = run({'ifname': 'wlan0'}, station(outcome='busy'))
    assert env['ok'] is False and env['error']['code'] == 'busy', env
    assert 'monitor vif' not in env['error']['hint'] and 'scan' in env['error']['hint']
    assert t.scan_subs[fake.IFINDEX].closed


def test_the_driver_failing_to_queue_the_scan_is_a_kernel_error_with_a_hint():
    env, t = run({'ifname': 'wlan0'}, station(outcome='eperm'))
    assert env['ok'] is False and env['error']['code'] == 'kernel', env
    assert 'scan' in env['error']['hint']


def test_no_end_event_within_the_timeout_is_a_retryable_timeout():
    env, t = run({'ifname': 'wlan0'}, station(outcome='timeout'))
    assert env['ok'] is False and env['error']['code'] == 'timeout', env
    assert env['error']['retryable'] is True and 'scan.results' in env['error']['hint']
    assert len(t.sent) == 1 and t.scan_subs[fake.IFINDEX].closed


def test_the_monitor_vif_is_refused_even_down():
    # the driver refuses the vif's scan (EOPNOTSUPP); no op gives it one: invalid_argument before its link state
    w = fake.with_link_down(station(w=fake.world(iftype='station', with_vif=True)), 'mon0')
    env, t = run({'ifname': 'mon0'}, w)
    assert '"ifname": "wlan0"' in refused(env, t, 'invalid_argument')['hint']


def test_a_monitor_interface_is_refused_with_the_op_that_fixes_it():
    env, t = run({'ifname': 'wlan0'}, station(w=fake.world()))
    assert 'iface.set_type {"ifname": "wlan0", "iftype": "station"}' in refused(env, t, 'wrong_state')['hint']


def test_a_down_interface_is_refused_with_the_op_that_fixes_it():
    env, t = run({'ifname': 'wlan0'}, fake.with_link_down(station(), 'wlan0'))
    assert 'link.set_state {"ifname": "wlan0", "up": true}' in refused(env, t, 'wrong_state')['hint']


def test_a_dry_run_names_the_trigger_and_neither_subscribes_nor_waits():
    env, t = run({'ifname': 'wlan0'}, dry_run=True)
    assert env['ok'] is True and env['dry_run'] is True
    assert env['would_send'] == [dict(trigger(NL80211_ATTR_SCAN_SSIDS=['']), kind='nl80211')]
    assert t.sent == [] and ('nl80211', 'scan multicast group') not in t.calls


def test_it_transmits_so_it_runs_only_when_allowed():
    env, t = run({'ifname': 'wlan0'}, allow=())
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument' and 'transmit' in env['error']['message']
    assert t.sent == []


def test_without_cap_net_admin_nothing_is_sent():
    env, t = run({'ifname': 'wlan0'}, station(w=fake.world(iftype='station', caps=())))
    assert env['ok'] is False and env['error']['code'] == 'permission'
    assert t.sent == []
