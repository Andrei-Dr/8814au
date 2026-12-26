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


CASES = [(args, opts, scenario, t.WINDOW_REPLIES) for args, opts, scenario, _ in t.WINDOW_CASES] + [
    ({}, {}, None, []),                                                  # no answer at all
    ({'match': {'addr2': '02:00:00:00:00:09'}}, {}, None, t.WINDOW_REPLIES),     # a rule nothing matches
    ({'count': 2}, {}, 'errors', t.WINDOW_REPLIES),                       # a frame the kernel refused
    ({'frames': None, 'pcap': PCAP}, {}, None, t.WINDOW_REPLIES),        # a pcap replayed
    ({'frames': None, 'pcap': PCAP, 'count': 3}, {}, None, t.WINDOW_REPLIES),
    ({'frames': [t.PROBE.hex(), t.PROBE.hex()]}, {}, None, t.WINDOW_REPLIES),
    ({'window_ms': 5000, 'count': 2, 'interval_ms': 10}, {'timeout_ms': 300}, 'stopped', t.WINDOW_REPLIES),
    ({'frames': None, 'pcap': RADIOTAP, 'count': 2}, {}, 'errors', t.WINDOW_REPLIES),     # radiotap stepped over
    ({'window_ms': None, 'count': None}, {}, None, t.WINDOW_REPLIES),               # nulls take the defaults
]


@pytest.mark.parametrize('args,opts,scenario,replies', CASES)
def test_every_end_the_sdks_exchange_gives_passes_the_relays_check(monkeypatch, tmp_path, args, opts, scenario,
                                                                   replies):
    files = {PCAP: lambda: replay(tmp_path, [t.PROBE, t.PROBE]), RADIOTAP: lambda: replay(tmp_path, [t.PROBE], 127)}
    args = dict((k, files[v]() if k == 'pcap' else v) for k, v in args.items())
    monkeypatch.setattr(t, '_scenario', _errors)
    direct = t.exchange_env(monkeypatch, args, replies=replies, scenario=scenario, **opts)
    monkeypatch.undo()
    monkeypatch.setattr(t, '_scenario', _errors)
    a = dict({'ifname': 'wlan0', 'frames': [t.PROBE.hex()], 'window_ms': 50}, **args)
    sent = dict({'dry_run': False, 'strict': True, 'timeout_ms': ops.DEFAULT_TIMEOUT_MS, 'allow': ['transmit']}, **opts)
    params = {'op': 'monitor.exchange', 'args': a, 'opts': sent}
    here = mcp_relay.call_files(t.M, 'monitor.exchange', params)
    there, _ = t.wired(here)
    harvested = t.over_the_wire(t.exchange_env(monkeypatch, args, files=there, replies=replies, scenario=scenario,
                                               **opts))
    assert direct['ok'] is True, direct
    assert harvested['result']['$harvest'] == 'exchange', harvested
    why = mcp_relay._result_why(t.M, 'monitor.exchange', params, harvested, here)
    assert why is None, (why, harvested['result'], harvested['warnings'])
    relayed = mcp_relay._finish(harvested, here)
    assert json.dumps(relayed, separators=(',', ':')) == json.dumps(direct, separators=(',', ':'))


def test_the_cases_reach_every_path_of_the_end():
    # sends refused, a cut window, the deadline's stop, a radar channel, the interface down, no answer, a pcap
    assert {s for _, _, s, _ in CASES} >= {None, 'errors', 'stopped', 'radar', 'down'}
    assert any(r == [] for _, _, _, r in CASES) and {a.get('pcap') for a, _, _, _ in CASES} >= {PCAP, RADIOTAP}
    assert any(o.get('timeout_ms') for _, o, _, _ in CASES)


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
