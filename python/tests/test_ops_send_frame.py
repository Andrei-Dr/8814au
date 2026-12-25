# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.send_frame over the fake kernel: one caller-supplied management frame through NL80211_CMD_FRAME on a
socket of the op's own, joined to nl80211's mlme group before the frame is sent, then the wait for that frame's
TX status event, matched by cookie and interface, within the call's timeout; the socket is closed on every path.
Refusals before anything is sent, each read from the live wiphy and interface: the wiphy's TX frame types for the
interface's type, a frame too short for cfg80211, a frequency the adapter lacks or has disabled, a wait without
the wiphy's off-channel flag, a wait past its maximum, a down interface. Another frequency without the flag is
sent with the frequency alone, as nl80211 passes it to the driver. Every frame here is
OPAQUE: its first two octets select a management subtype the modeled wiphy lists, the rest is filler."""
import errno

import fake
from rtl8814au import ops
from rtl8814au.manifest import load

M = load()
OP = 'iface.send_frame'
FRAME_CMD = 'NL80211_CMD_FRAME'
OPAQUE = 'd000' + 'ee' * 30
MAX_WAIT = next(m['attrs']['NL80211_ATTR_MAX_REMAIN_ON_CHANNEL_DURATION'] for m in fake._recorded(fake.SPLIT)
                if 'NL80211_ATTR_MAX_REMAIN_ON_CHANNEL_DURATION' in m['attrs'])


def station(freq=None, **kw):
    """wlan0 a station whose wiphy lists its frame types (fake.with_frame_types); FREQ: the channel it is on."""
    w = fake.with_frame_types(fake.world(iftype='station'), **kw)
    if freq is not None:
        w['ifaces']['wlan0'].update(freq=freq, width=0, center_freq1=freq)
    return w


def run(args, w=None, **kw):
    t = fake.FakeTransport(station() if w is None else w)
    kw.setdefault('allow', ['transmit'])
    return ops.Caller(M, ops.REGISTRY, t).call(OP, dict({'ifname': 'wlan0', 'frame': OPAQUE}, **args), **kw), t


def frames_sent(t):
    return [s for s in t.sent if s['cmd'] == FRAME_CMD]


def refused(env, t, code):
    assert env['ok'] is False and env['error']['code'] == code, env
    assert 'nothing was sent' in env['error']['message'], env['error']
    assert frames_sent(t) == [] and t.frame_txs == [], 'refused, yet a socket was opened or a frame sent'
    return env['error']


# the frame and its status

def test_the_frame_goes_out_as_given_and_its_tx_status_comes_back():
    env, t = run({})
    assert env['ok'] is True, env
    assert env['result'] == {'ifname': 'wlan0', 'len': 32, 'freq_mhz': None, 'off_channel': False, 'wait_ms': None,
                             'status_requested': True, 'cookie': 1, 'acked': True}
    sent, = frames_sent(t)
    assert sent['attrs'] == {'NL80211_ATTR_IFINDEX': fake.IFINDEX, 'NL80211_ATTR_FRAME': bytes.fromhex(OPAQUE)}
    tx, = t.frame_txs
    assert tx.waited == [(1, fake.IFINDEX)] and tx.closed
    # the socket joined the mlme group (as it opened) before the frame went out on it
    assert t.calls.index(('nl80211', 'mlme multicast group')) < t.calls.index(('nl80211', FRAME_CMD))


def test_a_frame_the_peer_did_not_acknowledge_answers_acked_false():
    env, t = run({}, fake.with_frame_tx(station(), 'not_acked'))
    assert env['ok'] is True and env['result']['acked'] is False, env
    assert t.frame_txs[0].closed


def test_another_cookies_and_another_interfaces_status_do_not_answer():
    w = fake.with_frame_tx(station(), 'acked', others=[(7, fake.IFINDEX, False), (1, 99, False)])
    env, t = run({}, w)
    assert env['result']['acked'] is True and t.frame_txs[0].waited == [(1, fake.IFINDEX)], env


def test_dont_wait_for_ack_sends_the_flag_and_asks_for_no_status():
    env, t = run({'dont_wait_for_ack': True})
    assert env['ok'] is True, env
    r = env['result']
    assert (r['status_requested'], r['cookie'], r['acked']) == (False, None, None), r
    assert frames_sent(t)[0]['attrs']['NL80211_ATTR_DONT_WAIT_FOR_ACK'] is True
    assert t.frame_txs[0].waited == [] and t.frame_txs[0].closed


def test_no_status_within_the_timeout_is_a_timeout_naming_the_cookie():
    env, t = run({}, fake.with_frame_tx(station(), 'no_status'))
    assert env['ok'] is False and env['error']['code'] == 'timeout', env
    assert 'cookie 1' in env['error']['message'] and env['error']['retryable'] is False, env['error']
    assert t.frame_txs[0].closed


def test_the_kernels_refusal_keeps_its_errno_and_closes_the_socket():
    for outcome, code, num in (('ebusy', 'busy', errno.EBUSY), ('enotconn', 'kernel', errno.ENOTCONN),
                               ('einval', 'invalid_argument', errno.EINVAL)):
        env, t = run({}, fake.with_frame_tx(station(), outcome))
        assert env['ok'] is False and (env['error']['code'], env['error']['errno']) == (code, num), env
        assert env['error']['transport']['cmd'] == FRAME_CMD, env['error']
        assert t.frame_txs[0].closed, outcome


def test_the_interfaces_channel_is_the_default_frequency():
    env, t = run({}, station(freq=2437))
    assert env['result']['freq_mhz'] == 2437 and env['result']['off_channel'] is False, env
    assert frames_sent(t)[0]['attrs']['NL80211_ATTR_WIPHY_FREQ'] == 2437


def test_a_dry_run_names_the_request_and_opens_no_socket():
    env, t = run({}, dry_run=True, allow=[])
    assert env['ok'] is True and env['dry_run'] is True, env
    w, = env['would_send']
    assert w == {'kind': 'nl80211', 'cmd': FRAME_CMD,
                 'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX, 'NL80211_ATTR_FRAME': OPAQUE}}, w
    assert t.frame_txs == [] and frames_sent(t) == []


# refusals before anything is sent

def test_a_wiphy_that_lists_no_frame_types_is_unsupported():
    refused(*run({}, fake.world(iftype='station')), 'unsupported')


def test_a_monitor_interface_is_refused_naming_monitor_inject():
    env, t = run({}, fake.with_frame_types(fake.world()))
    e = refused(env, t, 'wrong_state')
    assert 'monitor.inject' in e['hint'], e


def test_a_frame_too_short_for_cfg80211_is_refused():
    env, t = run({'frame': 'd000' + 'ee' * 22})
    assert '24 octets' in refused(env, t, 'invalid_argument')['message']


def test_a_frame_that_is_not_a_management_frame_is_refused():
    refused(*run({'frame': '0800' + 'ee' * 30}), 'invalid_argument')


def test_a_subtype_the_wiphy_does_not_list_for_the_type_is_refused():
    w = station(tx={'station': [0x40]})
    e = refused(*run({}, w), 'invalid_argument')
    assert '0x40' in e['hint'], e


def test_a_frequency_the_adapter_lacks_or_has_disabled_is_refused():
    refused(*run({'freq': 2000}), 'invalid_argument')
    refused(*run({'freq': 2484}, fake.synthetic_channels(station())), 'invalid_argument')


def test_another_frequency_without_the_wiphys_off_channel_flag_goes_out_with_the_frequency_alone():
    # nl80211_tx_mgmt hands WIPHY_FREQ to the driver with no off-channel test: what it answers comes back
    env, t = run({'freq': 5180}, station(freq=2437))
    assert env['ok'] is True, env
    r = env['result']
    assert (r['freq_mhz'], r['off_channel'], r['acked']) == (5180, False, True) and r['cookie'] is not None, env
    a = frames_sent(t)[0]['attrs']
    assert a['NL80211_ATTR_WIPHY_FREQ'] == 5180 and 'NL80211_ATTR_OFFCHANNEL_TX_OK' not in a, a
    assert t.frame_txs[0].closed
    env, t = run({'freq': 5180}, fake.with_frame_tx(station(freq=2437), 'einval'))
    assert env['ok'] is False, env
    assert (env['error']['code'], env['error']['errno']) == ('invalid_argument', errno.EINVAL), env
    assert len(frames_sent(t)) == 1 and t.frame_txs[0].closed


def test_another_frequency_on_a_wiphy_with_off_channel_transmit_asks_for_it():
    env, t = run({'freq': 5180}, station(freq=2437, offchannel=True))
    assert env['ok'] is True and env['result']['off_channel'] is True, env
    a = frames_sent(t)[0]['attrs']
    assert (a['NL80211_ATTR_WIPHY_FREQ'], a['NL80211_ATTR_OFFCHANNEL_TX_OK']) == (5180, True)


def test_a_frequency_without_a_channel_in_force_is_sent_as_given():
    env, t = run({'freq': 5180})
    assert env['result']['off_channel'] is False and env['result']['freq_mhz'] == 5180, env
    assert 'NL80211_ATTR_OFFCHANNEL_TX_OK' not in frames_sent(t)[0]['attrs']


def test_a_wait_needs_the_flag_and_at_most_the_wiphys_maximum():
    refused(*run({'wait_ms': 20}), 'unsupported')
    e = refused(*run({'wait_ms': MAX_WAIT + 1}, station(offchannel=True)), 'invalid_argument')
    assert str(MAX_WAIT) in e['message'], e
    env, t = run({'wait_ms': MAX_WAIT}, station(offchannel=True))
    assert env['ok'] is True and env['result']['wait_ms'] == MAX_WAIT, env
    assert frames_sent(t)[0]['attrs']['NL80211_ATTR_DURATION'] == MAX_WAIT


def test_a_down_interface_is_refused():
    refused(*run({}, fake.with_link_down(station(), 'wlan0')), 'wrong_state')


def test_a_frame_that_is_not_hex_is_refused_by_the_schema():
    env, t = run({'frame': 'xyz'})
    assert env['error']['code'] == 'invalid_argument' and t.frame_txs == [], env
