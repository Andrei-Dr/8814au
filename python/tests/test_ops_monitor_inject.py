# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.inject over the fake transport: the refusal list, the bytes that reach the socket, and the warnings.

Every call goes through the SDK's own path (ops.Caller) with allow=['transmit']; the fake runs the real
sending loop (test_inject_transport.py), so counts, pacing and the deadline here are the loop's rules on a
scripted kernel. The frame is a made-up probe request on the fixtures' locally administered addresses.
"""
import os
import struct
import sys

import pytest

sys.path.insert(0, __file__.rsplit('/', 1)[0])
import fake  # noqa: E402
from rtl8814au import _schema, ops  # noqa: E402
from rtl8814au.manifest import load  # noqa: E402

M = load()
EMPTY = '0000080000000000'                                     # the header of nothing asked
PROBE = ('40 00 3c 00 ff ff ff ff ff ff 02 00 00 00 00 01 02 00 00 00 00 01 00 00').replace(' ', '')
OTHER = PROBE.replace('00010000', '00020000')                  # a second frame, same length
TX_EMPTY = {'rate_kbps': None, 'mcs': None, 'vht': None, 'no_ack': False, 'retries': None, 'protect': None,
            'timestamp': False}


def caller(w=None):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t), t


def inj(c, params, allow=('transmit',), **kw):
    return c.call('monitor.inject', params, allow=allow, **kw)


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods['monitor.inject']['result']['schema'], M.schemas) == []
    return env['result']


def fail(env, code='invalid_argument'):
    assert env['ok'] is False, env
    assert env['error']['code'] == code, env
    return env['error']['message']


def write_pcap(path, linktype, frames):
    data = struct.pack('=IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 262144, linktype)
    for f in frames:
        data += struct.pack('=IIII', 0, 0, len(f), len(f)) + f
    path.write_bytes(data)
    return str(path)


def radiotap(flags, tail=b'', body=b''):
    head = struct.pack('<BBHI', 0, 0, 8 + len(tail), flags) + tail
    return head + body


# ---- a real send ----

def test_one_frame_goes_out_behind_an_empty_radiotap_header():
    c, t = caller()
    env = inj(c, {'ifname': 'wlan0', 'frames': [PROBE]})
    assert valid(env) == {'sent': 1, 'errors': 0, 'first_errno': None, 'backpressure_waits': 0,
                          'bytes': 24, 'elapsed_ns': 0, 'stopped_at_deadline': False, 'pps': None,
                          'path': 'send', 'qdisc_bypass': True}
    assert env['changed'] is True and env['previous'] is None
    assert t.sent[-1] == {'inject': 'wlan0', 'buffers': [bytes.fromhex(EMPTY + PROBE)], 'bytes': 24}


def test_the_tx_header_and_the_frame_unchanged_make_the_buffer():
    c, t = caller()
    inj(c, {'ifname': 'wlan0', 'frames': [PROBE], 'tx': {'rate_kbps': 6000, 'no_ack': True}})
    head = bytes.fromhex('00000c00048000000c000800')
    assert t.sent[-1]['buffers'] == [head + bytes.fromhex(PROBE)]


def test_rts_for_a_group_frame_is_sent_and_the_warning_names_what_the_driver_passes_over():
    # the probe goes to the broadcast address: no station answers an RTS ahead of it, so the driver sends the
    # frame without it and counts the request (api/radiotap.json tx.ignored rts); the SDK sends it as asked
    c, t = caller()
    env = inj(c, {'ifname': 'wlan0', 'frames': [PROBE], 'tx': {'protect': 'rts'}})
    assert valid(env)['sent'] == 1
    assert t.sent[-1]['buffers'] == [bytes.fromhex('00000a0000800000' '0400' + PROBE)]
    w = ' '.join(env['warnings'])
    assert 'rts' in w and 'tx_inject_req_ignored' in w and 'group address' in w


def test_rts_for_a_unicast_frame_that_waits_for_its_ack_names_nothing():
    unicast = PROBE.replace('ffffffffffff', '020000000002', 1)
    c, t = caller()
    env = inj(c, {'ifname': 'wlan0', 'frames': [unicast], 'tx': {'protect': 'rts'}})
    assert valid(env)['sent'] == 1
    assert not any('tx_inject_req_ignored' in x for x in env['warnings'])


def test_cts_to_self_names_nothing_for_any_frame():
    c, t = caller()
    env = inj(c, {'ifname': 'wlan0', 'frames': [PROBE], 'tx': {'protect': 'cts', 'no_ack': True}})
    assert valid(env)['sent'] == 1
    assert t.sent[-1]['buffers'] == [bytes.fromhex('00000a0000800000' '0a00' + PROBE)]
    assert not any('tx_inject_req_ignored' in x for x in env['warnings'])


def test_count_sends_the_whole_list_count_times_in_order():
    c, t = caller()
    r = valid(inj(c, {'ifname': 'wlan0', 'frames': [PROBE, OTHER], 'count': 3}))
    assert r['sent'] == 6 and r['bytes'] == 6 * 24
    sent = t.sent[-1]['buffers']
    assert [bytes.fromhex(EMPTY + x) for x in (PROBE, OTHER)] * 3 == sent


def test_the_interval_paces_the_sends_and_pps_tells_the_rate():
    c, _ = caller()
    r = valid(inj(c, {'ifname': 'wlan0', 'frames': [PROBE], 'count': 3, 'interval_ms': 10}))
    assert r['elapsed_ns'] == 20_000_000 and r['pps'] == 150.0


def test_the_deadline_stops_the_loop_and_the_op_says_so():
    c, _ = caller()
    env = inj(c, {'ifname': 'wlan0', 'frames': [PROBE], 'count': 100, 'interval_ms': 10}, timeout_ms=60)
    r = valid(env)
    # the exact count the deadline catches depends on the host's own overhead per send (the pace is the
    # interval plus whatever the host took), so the test bounds it: at least one send, a few short of
    # the plan, and the call saying so with the number it actually sent
    assert 1 <= r['sent'] <= 6 and r['stopped_at_deadline'] is True
    # the pace is the interval at least per send, and the deadline bounds the call to within a send of itself;
    # pps is what THIS call measured, not a pinned rate: a loaded host lands fewer frames in the 60 ms
    assert (r['sent'] - 1) * 10_000_000 <= r['elapsed_ns'] <= 110_000_000
    assert r['pps'] == round(r['sent'] * 1e9 / r['elapsed_ns'], 1)
    assert 'stopped at timeout_ms: %d of 100 frames sent' % r['sent'] in ' '.join(env['warnings'])


# ---- the dry run: the exact bytes, nothing sent ----

def test_the_dry_run_records_the_bytes_the_real_call_would_send():
    c, t = caller()
    env = inj(c, {'ifname': 'wlan0', 'frames': [PROBE, OTHER], 'count': 2}, dry_run=True, allow=())
    assert env['dry_run'] is True and env['result'] is None and t.sent == []
    assert env['would_send'] == [{'kind': 'packet', 'msg': 'inject', 'ifname': 'wlan0',
                                  'radiotap_hex': EMPTY, 'frame_hex': PROBE, 'tx': TX_EMPTY,
                                  'count': 2, 'interval_ms': 0, 'frames': 2}]


def test_the_dry_run_shows_the_normalized_tx():
    c, _ = caller()
    env = inj(c, {'ifname': 'wlan0', 'frames': [PROBE],
                  'tx': {'mcs': {'index': 7, 'sgi': True}, 'retries': 3}}, dry_run=True)
    tx = env['would_send'][0]['tx']
    assert tx == dict(TX_EMPTY, mcs={'index': 7, 'bw': 20, 'sgi': True, 'ldpc': False, 'stbc': 0,
                                   'sideband': None}, retries=3)
    assert env['would_send'][0]['radiotap_hex'] == '00000c0000000a0003070407'


# ---- the refusals ----

def test_without_the_transmit_allow_nothing_is_sent():
    c, t = caller()
    m = fail(inj(c, {'ifname': 'wlan0', 'frames': [PROBE]}, allow=()))
    assert 'transmit' in m and t.sent == []


def test_a_station_interface_is_refused_as_wrong_state():
    c, _ = caller(fake.world(iftype='station'))
    m = fail(inj(c, {'ifname': 'wlan0', 'frames': [PROBE]}), 'wrong_state')
    assert 'monitor' in m


def test_an_interface_with_no_channel_sends_nowhere():
    w = fake.world()
    w['ifaces']['wlan0'].update(freq=None, width=None, center_freq1=None)
    c, _ = caller(w)
    env = inj(c, {'ifname': 'wlan0', 'frames': [PROBE]})
    m = fail(env, 'wrong_state')
    assert 'iface.set_channel' in env['error']['hint'] and 'channel' in m


@pytest.mark.parametrize('params', [
    {'ifname': 'wlan0'},                                                    # neither frames nor pcap
    {'ifname': 'wlan0', 'frames': [PROBE], 'pcap': '/tmp/x.pcap'},          # both
])
def test_exactly_one_of_frames_and_pcap(params):
    c, _ = caller()
    m = fail(inj(c, params))
    assert 'frames' in m and 'pcap' in m


@pytest.mark.parametrize('frames', [[], [1], ['de ad'], ['zz' * 4], ['0x' + PROBE], ['ff' * 9]])
def test_frame_arguments_refused_with_a_specific_message(frames):
    c, t = caller()
    fail(inj(c, {'ifname': 'wlan0', 'frames': frames}))
    assert t.sent == []


@pytest.mark.parametrize('count', [0, 1.5, '3', -1, 1000001])
def test_count_is_a_plain_whole_number_of_a_bounded_call(count):
    c, _ = caller()
    m = fail(inj(c, {'ifname': 'wlan0', 'frames': [PROBE], 'count': count}))
    assert 'count' in m


@pytest.mark.parametrize('interval_ms', [-1, '10', 60001])
def test_the_interval_is_a_bounded_whole_number(interval_ms):
    c, _ = caller()
    m = fail(inj(c, {'ifname': 'wlan0', 'frames': [PROBE], 'interval_ms': interval_ms}))
    assert 'interval_ms' in m


@pytest.mark.parametrize('tx', [{'power': 20}, {'rate_kbps': '6000'}, {'rate_kbps': 5000},
                                {'mcs': {'index': 0, 'bw': 40}}, {'no_ack': 1},
                                {'no_ack': True, 'retries': 3}, {'retries': 64},
                                {'mcs': {'index': 32}}, {'vht': {'mcs': 0, 'nss': 1}}])
def test_a_tx_the_driver_cannot_send_is_refused_by_its_own_name(tx):
    c, t = caller()
    m = fail(inj(c, {'ifname': 'wlan0', 'frames': [PROBE], 'tx': tx}))
    assert t.sent == []
    assert sorted(tx)[0] in m


# ---- the pcap source ----

def test_a_pcap_of_linktype_105_sends_its_frames(tmp_path):
    f1, f2 = bytes.fromhex(PROBE), bytes.fromhex(OTHER)
    p = write_pcap(tmp_path / 'probes.pcap', 105, [f1, f2])
    c, t = caller()
    r = valid(inj(c, {'ifname': 'wlan0', 'pcap': p}))
    assert r['sent'] == 2 and r['bytes'] == 48
    assert t.sent[-1]['buffers'] == [bytes.fromhex(EMPTY) + f1, bytes.fromhex(EMPTY) + f2]


def test_a_radiotap_pcap_loses_its_header_and_its_fcs(tmp_path):
    dot11 = bytes.fromhex(PROBE)
    p = write_pcap(tmp_path / 'heard.pcap', 127, [radiotap((1 << 1) | (1 << 26), b'\x10', dot11 + b'abcd')])
    c, t = caller()
    r = valid(inj(c, {'ifname': 'wlan0', 'pcap': p}))
    assert r['sent'] == 1 and r['bytes'] == 24
    assert t.sent[-1]['buffers'] == [bytes.fromhex(EMPTY) + dot11]


def test_a_pcap_of_another_link_type_names_it(tmp_path):
    p = write_pcap(tmp_path / 'eth.pcap', 1, [b'\x00' * 60])
    c, _ = caller()
    m = fail(inj(c, {'ifname': 'wlan0', 'pcap': p}))
    assert '1' in m and ('802.3' in m or 'link type' in m)


def test_a_pcap_without_frames_is_refused(tmp_path):
    p = write_pcap(tmp_path / 'empty.pcap', 105, [])
    c, _ = caller()
    assert 'no frames' in fail(inj(c, {'ifname': 'wlan0', 'pcap': p}))


def test_a_pcap_that_cannot_be_read_is_refused(tmp_path):
    c, _ = caller()
    m = fail(inj(c, {'ifname': 'wlan0', 'pcap': str(tmp_path / 'nope.pcap')}))
    assert 'nope.pcap' in m


def test_a_truncated_pcap_is_refused(tmp_path):
    p = tmp_path / 'cut.pcap'
    full = struct.pack('=IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 262144, 105) + struct.pack('=IIII', 0, 0, 26, 26)
    p.write_bytes(full + b'\x40' * 10)                            # record says 26 bytes, 10 are there
    c, _ = caller()
    assert 'truncat' in fail(inj(c, {'ifname': 'wlan0', 'pcap': str(p)}))


# ---- the radar warning ----

def test_a_radar_channel_warns_after_the_frames_went_out():
    w = fake.synthetic_channels()
    w['ifaces']['wlan0'].update(freq=5260, width=0, center_freq1=5260)
    c, _ = caller(w)
    env = inj(c, {'ifname': 'wlan0', 'frames': [PROBE]})
    assert valid(env)['sent'] == 1
    assert [w2 for w2 in env['warnings'] if 'radar or no-IR' in w2 and 'the frames were sent' in w2]


def test_the_dry_run_on_a_radar_channel_promises_nothing_about_the_air():
    w = fake.synthetic_channels()
    w['ifaces']['wlan0'].update(freq=5260, width=0, center_freq1=5260)
    c, _ = caller(w)
    env = inj(c, {'ifname': 'wlan0', 'frames': [PROBE]}, dry_run=True)
    assert not [x for x in env['warnings'] if 'radar' in x]


# ---- what sent counts ----

def test_the_description_counts_a_driver_dropped_frame_in_sent_like_every_accepted_one():
    # the kernel answers acceptance and nothing else: a frame the driver drops after taking the slot (a rate
    # it cannot send, a channel-plan or stopped-interface drop) is counted in sent, and take() counts every
    # slot the kernel answered (transport_linux.py) — the schema must not promise the opposite
    d = M.schemas['Injection']['description']
    assert 'is in sent too' in d, d
    assert 'netdev statistics' in d, d
    assert 'not in sent' not in d, d


# ---- a frame longer than the interface MTU ----

def test_the_link_view_carries_the_device_maximum_as_max_mtu():
    # the fake answers what the real transport answers (test_transport_sockets.py): max_mtu when the kernel
    # reports IFLA_MAX_MTU, None when it does not
    w = fake.world()
    w['ifaces']['wlan0']['max_mtu'] = 2304
    assert fake.FakeTransport(w).link('wlan0')['max_mtu'] == 2304
    assert fake.FakeTransport(fake.world()).link('wlan0')['max_mtu'] is None


def mtu_world(mtu, max_mtu=None):
    w = fake.world()
    w['ifaces']['wlan0']['mtu'] = mtu
    if max_mtu is not None:
        w['ifaces']['wlan0']['max_mtu'] = max_mtu
    return w


@pytest.mark.parametrize('mtu', [1500, 2304])
def test_a_buffer_longer_than_the_interface_mtu_is_refused_naming_the_mtu_read_live(mtu):
    """The kernel answers a packet socket's send of more than the device MTU with EMSGSIZE (the ring path with
    EINVAL or a refused kick): refuse up front, with the MTU of this interface and the command that raises it."""
    c, t = caller(mtu_world(mtu))
    frame = PROBE + 'ab' * (mtu - len(PROBE) // 2 - 7)       # 8 bytes of radiotap + frame = MTU + 1
    env = inj(c, {'ifname': 'wlan0', 'frames': [frame]})
    m = fail(env)
    assert 'MTU %d' % mtu in m and 'nothing was sent' in m, m
    assert 'ip link set wlan0 mtu %d' % (mtu + 1) in env['error']['hint'], env['error']['hint']
    assert t.sent == []


def test_a_buffer_of_exactly_the_mtu_is_sent():
    c, _ = caller(mtu_world(1500))
    frame = PROBE + 'ab' * (1500 - len(PROBE) // 2 - 8)      # 8 bytes of radiotap + frame = MTU
    assert valid(inj(c, {'ifname': 'wlan0', 'frames': [frame]}))['sent'] == 1


def test_a_refusal_within_the_device_maximum_still_suggests_raising_the_mtu():
    # the device allows more than the current MTU: raising it is a fix the device can follow, so the hint
    # keeps the command naming the longest buffer, as before the device maximum was read
    c, t = caller(mtu_world(1500, 2304))
    frame = PROBE + 'ab' * (1500 - len(PROBE) // 2 - 7)      # 8 bytes of radiotap + frame = MTU + 1
    env = inj(c, {'ifname': 'wlan0', 'frames': [frame]})
    fail(env)
    assert 'ip link set wlan0 mtu 1501' in env['error']['hint'], env['error']['hint']
    assert 'not reported' not in env['error']['hint'], env['error']['hint']
    assert t.sent == []


def test_the_largest_frame_of_the_plan_decides_and_the_dry_run_refuses_too():
    c, t = caller(mtu_world(1500))
    big = PROBE + 'ab' * 1500
    fail(inj(c, {'ifname': 'wlan0', 'frames': [PROBE, big]}, dry_run=True))
    assert t.sent == []


def test_a_buffer_past_the_device_maximum_names_it_and_caps_the_frame_instead_of_the_mtu():
    # the shape the kernel answers "mtu greater than device maximum" for: MTU at the device maximum, so the
    # ip link command of the old hint cannot be followed. The hint must be one the device can answer: a
    # frame cap that leaves room for the radiotap header of this plan, and no command that cannot work.
    c, t = caller(mtu_world(1500, 1500))
    frame = PROBE + 'ab' * (1536 - len(PROBE) // 2 - 8)      # 8 bytes of radiotap + frame = 1536
    env = inj(c, {'ifname': 'wlan0', 'frames': [frame]})
    m = fail(env)
    assert 'device allows at most 1500' in m and 'nothing was sent' in m, m
    h = env['error']['hint']
    assert 'ip link' not in h, h
    assert 'no longer than 1492' in h, h                     # 1500 minus the 8-byte radiotap header of the plan
    assert t.sent == []


def test_the_frame_cap_in_the_hint_follows_the_plan_and_not_a_constant():
    # the cap is the reported maximum minus this plan's own header: a tx vector that asks for the present
    # fields in the radiotap header leaves less room, and the hint must say so
    c, _ = caller(mtu_world(1500, 1500))
    frame = PROBE + 'ab' * (1536 - len(PROBE) // 2 - 8)
    env = inj(c, {'ifname': 'wlan0', 'frames': [frame], 'tx': {'no_ack': True}})
    m = fail(env)
    assert 'device allows at most 1500' in m, m
    h = env['error']['hint']
    assert 'ip link' not in h, h
    assert 'no longer than 1490' in h, h                     # this plan's header carries tx flags: 10 bytes


def test_the_hint_suggests_raising_only_if_the_device_allows_it_when_the_maximum_is_not_reported():
    # no IFLA_MAX_MTU in the dump: the SDK cannot know whether the command would work, and says so
    c, t = caller(mtu_world(1500))
    frame = PROBE + 'ab' * (1500 - len(PROBE) // 2 - 7)      # 8 bytes of radiotap + frame = MTU + 1
    env = inj(c, {'ifname': 'wlan0', 'frames': [frame]})
    fail(env)
    h = env['error']['hint']
    assert 'ip link set wlan0 mtu 1501' in h, h
    assert 'only if the device allows it' in h and 'not reported' in h, h
    assert t.sent == []


def test_the_frames_and_the_transmit_vector_are_parsed_once_per_call(monkeypatch):
    # the binder's check of the args computes them; the op sends what it computed and parses nothing again
    from rtl8814au import _inject
    counts = {}
    for name in ('parse_frames', 'check_tx_shape'):
        def counted(*a, _real=getattr(_inject, name), _name=name, **kw):
            counts[_name] = counts.get(_name, 0) + 1
            return _real(*a, **kw)
        monkeypatch.setattr(_inject, name, counted)
    c, t = caller()
    valid(inj(c, {'ifname': 'wlan0', 'frames': [PROBE, OTHER], 'tx': {'rate_kbps': 6000, 'no_ack': True}}))
    assert t.sent[-1]['buffers'][1].endswith(bytes.fromhex(OTHER))
    assert counts == {'parse_frames': 1, 'check_tx_shape': 1}
