# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""rtl8814au.ext.dpkt: frames to dpkt radiotap packets and back to monitor.inject's hex."""
import ext_frames
import pytest

from rtl8814au import _inject
from rtl8814au._capture.frame import SampleResult
from rtl8814au.errors import CaptureError
from rtl8814au.ext._source import inject_hex

ext_frames.library('dpkt')
import dpkt  # noqa: E402
from rtl8814au.ext import dpkt as adapter  # noqa: E402


def test_frames_become_radiotap_packets():
    frames = [f for f, _ in ext_frames.recorded()]
    packets = adapter.to_dpkt(frames)
    assert len(packets) == 3 and all(isinstance(p, dpkt.radiotap.Radiotap) for p in packets)
    assert isinstance(packets[0].data, dpkt.ieee80211.IEEE80211)
    assert packets[0].data.type == dpkt.ieee80211.MGMT_TYPE
    assert packets[0].data.subtype == dpkt.ieee80211.M_BEACON
    assert packets[0].raw == frames[0].data and packets[0].data.raw == ext_frames.BEACON


def test_with_ts_pairs_the_capture_clock():
    frames = [f for f, _ in ext_frames.recorded()]
    pairs = adapter.to_dpkt(frames, with_ts=True)
    assert [ts for ts, _ in pairs] == [f.ts_ns for f in frames]


def test_sample_and_payload_dicts_read_alike():
    frames = [f for f, _ in ext_frames.recorded()]
    docs = [f.to_json(True) for f in frames]
    expected = [bytes(p) for p in adapter.to_dpkt(SampleResult(frames, None, True))]
    assert [bytes(p) for p in adapter.to_dpkt(docs)] == expected
    assert [bytes(p) for p in adapter.to_dpkt({'frames': docs})] == expected
    assert len(adapter.to_dpkt(docs[0])) == 1


def test_dict_without_payload_says_how_to_get_it():
    with pytest.raises(CaptureError, match='payload=true'):
        adapter.to_dpkt(ext_frames.recorded()[0][0].to_json(False))


def test_to_inject_round_trips_recorded_frames():
    recorded = ext_frames.recorded()
    hexes = adapter.to_inject(adapter.to_dpkt([f for f, _ in recorded]))
    assert hexes == [dot11.hex() for _, dot11 in recorded]     # radiotap gone, the FCS of frame 2 gone
    assert _inject.parse_frames(hexes) == [dot11 for _, dot11 in recorded]


def test_to_inject_takes_the_inner_dot11_and_one_packet():
    packet = adapter.to_dpkt(ext_frames.recorded()[1][0])[0]
    assert adapter.to_inject(packet.data) == [ext_frames.DATA.hex()]     # the FCS is not in .data.raw
    assert adapter.to_inject(packet) == [ext_frames.DATA.hex()]


def test_a_packet_dpkt_cannot_write_back_is_refused():
    bare = dpkt.ieee80211.IEEE80211(ext_frames.BEACON)
    with pytest.raises(CaptureError, match='without .raw'):
        adapter.to_inject(bare)


def test_what_is_not_a_frame_is_refused():
    with pytest.raises(CaptureError):
        adapter.to_dpkt([object()])
    with pytest.raises(CaptureError, match='frame 0'):
        adapter.to_dpkt([{'rtap_raw': '00', 'dot11': ''}])
    with pytest.raises(CaptureError):
        adapter.to_inject([b'not a packet'])
    with pytest.raises(CaptureError, match='shorter than an ACK'):
        inject_hex([b'\xd4\x00'])
