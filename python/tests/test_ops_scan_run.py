# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""scan.run over the fake kernel: the scan multicast group joined before TRIGGER_SCAN, the wait for the
interface's end event within the call's timeout, then the GET_SCAN dump with fresh null on every entry: the driver
re-reports its whole cache at the end of every scan, a declined one too, so cfg80211's last-seen times cannot tell a
BSS heard during this scan from a cached one. Refusals before anything is sent: the monitor vif, a monitor interface, a down one, and
arguments the live wiphy does not take."""
import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
OP = 'scan.run'
TRIGGER = 'NL80211_CMD_TRIGGER_SCAN'
SSID_IE = b'\x00\x0ertl8814au-test'
FRESH = {'NL80211_BSS_BSSID': '02:00:00:00:02:01', 'NL80211_BSS_FREQUENCY': 2437, 'NL80211_BSS_SEEN_MS_AGO': 0,
         'NL80211_BSS_INFORMATION_ELEMENTS': SSID_IE}
STALE = dict(FRESH, NL80211_BSS_BSSID='02:00:00:00:02:02', NL80211_BSS_SEEN_MS_AGO=600000)


def station(bsses=(FRESH,), outcome='done', w=None):
    w = fake.world(iftype='station') if w is None else w
    return fake.with_scan(fake.with_bsses(w, 'wlan0', bsses), 'wlan0', outcome)


def run(args, w=None, **kw):
    t = fake.FakeTransport(station() if w is None else w)
    kw.setdefault('allow', ['transmit'])
    return ops.Caller(M, ops.REGISTRY, t).call(OP, args, **kw), t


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
    assert r['bsses'][0]['fresh'] is None and r['bsses'][0]['ssid'] == 'rtl8814au-test'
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


def test_a_disabled_channel_is_refused_before_anything_is_sent():
    w = station(w=fake.synthetic_channels(fake.world(iftype='station')))
    env, t = run({'ifname': 'wlan0', 'freqs': [2412, 2484]}, w)
    assert '2484' in refused(env, t, 'invalid_argument')['message']


def test_no_entry_is_judged_fresh_or_stale_from_its_last_seen_time():
    # a declined scan completes with the driver's cached list re-reported, so every entry reads just seen
    # (_rtw_cfg80211_surveydone_event_callback); the seen times stay in the answer, the op judges none of them
    env, t = run({'ifname': 'wlan0'}, station(bsses=(FRESH, STALE)))
    r = valid(env)
    assert [(b['seen_ms_ago'], b['fresh']) for b in r['bsses']] == [(0, None), (600000, None)]
    assert env['warnings'] == []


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
