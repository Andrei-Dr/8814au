# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Every end document the SDK's own monitor.exchange gives on the radio host, on every path it has, passes the
relay's check of a relayed exchange's end and finishes to the direct answer. The producer runs on the fake
adapter; this file also runs on the pure-Python capture path (each engine)."""
import json
import os
import struct
import sys

import pytest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import fake  # noqa: E402
import test_mcp_relay as t  # noqa: E402
from rtl8814au import mcp_relay, ops  # noqa: E402

PCAP, RADIOTAP = '{pcap}', '{radiotap pcap}'


def _errors(name, transport, scenario=t._scenario):
    """The window scenarios, and 'errors': the kernel refused the plan's last frame (ENOBUFS)."""
    if name != 'errors':
        return scenario(name, transport)
    inject = transport.inject

    def refused(*a):
        res = inject(*a)
        return dict(res, sent=res['sent'] - 1, errors=1, first_errno=105)
    transport.inject = refused


def replay(tmp_path, frames, linktype=105):
    """A capture file of FRAMES: 802.11 (105), or radiotap (127) with a bare header before each."""
    data = struct.pack('=IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 262144, linktype)
    for f in frames:
        f = bytes.fromhex('0000080000000000') + f if linktype == 127 else f
        data += struct.pack('=IIII', 0, 0, len(f), len(f)) + f
    path = tmp_path / ('replay-%d.pcap' % linktype)
    path.write_bytes(data)
    return str(path)


def _host(names, monkeypatch):
    """The radio host's adapter changed so that the host itself warns: 'absent' (a module with no rtw_api),
    'other' (a module of another MAJOR, taken with strict off), 'dfs' (each radar channel in a DFS state this SDK
    does not know: one warning per channel)."""
    world = fake.world
    if 'absent' in names or 'other' in names:
        api = None if 'absent' in names else '%d.0' % (int(t.M.rtw_api.split('.')[0]) + 1)
        monkeypatch.setattr(fake, 'world', lambda *a, **kw: world(*a, **dict(kw, rtw_api=api)))
    if 'dfs' in names:
        monkeypatch.setattr(fake, 'SYNTHETIC_CHANNELS', dict(
            (f, dict(s, NL80211_FREQUENCY_ATTR_DFS_STATE=99) if 'NL80211_FREQUENCY_ATTR_DFS_STATE' in s else s)
            for f, s in fake.SYNTHETIC_CHANNELS.items()))


R, RTS = t.WINDOW_REPLIES, {'protect': 'rts', 'no_ack': True}       # an RTS before a group frame sent with no_ack
CASES = [(args, opts, scenario, R, ()) for args, opts, scenario, _ in t.WINDOW_CASES] + [
    ({}, {}, None, [], ()),                                                  # no answer at all
    ({'match': {'addr2': '02:00:00:00:00:09'}}, {}, None, R, ()),            # a rule nothing matches
    ({'count': 2}, {}, 'errors', R, ()),                                     # a frame the kernel refused
    ({'frames': None, 'pcap': PCAP}, {}, None, R, ()),                       # a pcap replayed
    ({'frames': None, 'pcap': PCAP, 'count': 3}, {}, None, R, ()),
    ({'frames': [t.PROBE.hex(), t.PROBE.hex()]}, {}, None, R, ()),
    ({'window_ms': 5000, 'count': 2, 'interval_ms': 10}, {'timeout_ms': 300}, 'stopped', R, ()),
    ({'frames': None, 'pcap': RADIOTAP, 'count': 2}, {}, 'errors', R, ()),   # radiotap stepped over
    ({'window_ms': None, 'count': None}, {}, None, R, ()),                   # nulls take the defaults
    # the radio host's own warnings, before the window's
    ({'tx': RTS}, {}, None, R, ()), ({}, {}, None, R, ('absent',)), ({}, {'strict': False}, None, R, ('other',)),
    ({}, {}, 'radar', R, ('dfs',)),
    ({'tx': RTS, 'count': 1000, 'frames': [t.PROBE.hex()] * 1000, 'window_ms': 5000}, {'strict': False,
                                                                                      'timeout_ms': 300},
     'radar', R, ('other', 'dfs')),
]


@pytest.mark.parametrize('args,opts,scenario,replies,host', CASES)
def test_every_end_the_sdks_exchange_gives_passes_the_relays_check(monkeypatch, tmp_path, args, opts, scenario,
                                                                   replies, host):
    files = {PCAP: lambda: replay(tmp_path, [t.PROBE, t.PROBE]), RADIOTAP: lambda: replay(tmp_path, [t.PROBE], 127)}
    args = dict((k, files[v]() if k == 'pcap' else v) for k, v in args.items())
    monkeypatch.setattr(t, '_scenario', _errors)
    _host(host, monkeypatch)
    direct = t.exchange_env(monkeypatch, args, replies=replies, scenario=scenario, **opts)
    monkeypatch.undo()
    monkeypatch.setattr(t, '_scenario', _errors)
    _host(host, monkeypatch)
    a = dict({'ifname': 'wlan0', 'frames': [t.PROBE.hex()], 'window_ms': 50}, **args)
    sent = dict({'dry_run': False, 'strict': True, 'timeout_ms': ops.DEFAULT_TIMEOUT_MS, 'allow': ['transmit']}, **opts)
    params = {'op': 'monitor.exchange', 'args': a, 'opts': sent}
    here = mcp_relay.call_files(t.M, 'monitor.exchange', params)
    there, _ = t.wired(here)
    harvested = t.over_the_wire(t.exchange_env(monkeypatch, args, files=there, replies=replies, scenario=scenario,
                                               **opts))
    assert direct['ok'] is True, direct
    assert harvested['result']['$harvest'] == 'exchange', harvested
    assert bool(harvested['warnings']) == bool(host or args.get('tx')), harvested['warnings']
    # the SDK's own wording is never cut: the longest here (the RTS one, 1000 frames) is 290 characters
    assert all(len(w) < 300 for w in harvested['warnings']), harvested['warnings']
    why = mcp_relay._result_why(t.M, 'monitor.exchange', params, harvested, here)
    assert why is None, (why, harvested['result'], harvested['warnings'])
    relayed = mcp_relay._finish(harvested, here)
    assert json.dumps(relayed, separators=(',', ':')) == json.dumps(direct, separators=(',', ':'))


def test_the_cases_reach_every_path_of_the_end():
    # sends refused, a cut window, the deadline's stop, a radar channel, the interface down, no answer, a pcap
    assert {s for _, _, s, _, _ in CASES} >= {None, 'errors', 'stopped', 'radar', 'down'}
    assert any(r == [] for _, _, _, r, _ in CASES) and {a.get('pcap') for a, _, _, _, _ in CASES} >= {PCAP, RADIOTAP}
    assert any(o.get('timeout_ms') for _, o, _, _, _ in CASES)
    assert {n for _, _, _, _, h in CASES for n in h} == {'absent', 'other', 'dfs'}


@pytest.mark.parametrize('args,opts', [({'window_ms': 50.0}, {}), ({'count': 2.0}, {}), ({'max_answers': 3.0}, {}),
                                       ({}, {'timeout_ms': 300.0}), ({'interval_ms': 0.0}, {})])
def test_an_integral_float_takes_no_step_and_no_exchange_ends_on_one(monkeypatch, args, opts):
    # the binder takes an integer as an int only: direct mode refuses the float, and the relay's own bind of the
    # same call takes no step, so no end the relay checks carries one
    direct = t.exchange_env(monkeypatch, args, **opts)
    assert direct['ok'] is False and direct['error']['code'] == 'invalid_argument', direct
    a = dict({'ifname': 'wlan0', 'frames': [t.PROBE.hex()], 'window_ms': 50}, **args)
    sent = dict({'dry_run': False, 'strict': True, 'timeout_ms': ops.DEFAULT_TIMEOUT_MS, 'allow': ['transmit']}, **opts)
    here = mcp_relay.call_files(t.M, 'monitor.exchange', {'op': 'monitor.exchange', 'args': a, 'opts': sent})
    assert here.barred and 'invalid_argument' in here.barred, here.barred
