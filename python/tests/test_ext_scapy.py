# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""rtl8814au.ext.scapy: frames to scapy packets and back to monitor.inject's hex."""
import ext_frames
import pytest

from rtl8814au import _inject
from rtl8814au._capture.frame import SampleResult
from rtl8814au.errors import CaptureError
from rtl8814au.ext._source import inject_hex

ext_frames.library('scapy')
from scapy.layers.dot11 import Dot11, Dot11Beacon, Dot11FCS, RadioTap  # noqa: E402
from rtl8814au.ext import scapy as adapter  # noqa: E402


def test_frames_become_radiotap_packets():
    frames = [f for f, _ in ext_frames.recorded()]
    packets = adapter.to_scapy(frames)
    assert len(packets) == 3 and all(p.haslayer(RadioTap) for p in packets)
    assert packets[0].haslayer(Dot11Beacon) and packets[0].addr2 == '02:00:00:00:00:02'
    assert packets[0][Dot11Beacon].network_stats()['ssid'] == 'lab'
    assert packets[1].haslayer(Dot11FCS)                       # the radiotap flags say the FCS is there
    assert bytes(packets[1]) == frames[1].data                 # nothing changed on the way


def test_capture_clock_is_kept_to_the_nanosecond():
    packets = adapter.to_scapy([f for f, _ in ext_frames.recorded()])
    assert int(packets[0].time * 10**9) == 1700000000123456789
    assert int(packets[1].time * 10**9) == 1700000001000000001


def test_sample_dict_and_payload_dicts_read_alike():
    frames = [f for f, _ in ext_frames.recorded()]
    sample = SampleResult(frames, None, True)
    from_object = [bytes(p) for p in adapter.to_scapy(sample)]
    docs = [f.to_json(True) for f in frames]
    assert [bytes(p) for p in adapter.to_scapy(docs)] == from_object
    assert [bytes(p) for p in adapter.to_scapy({'frames': docs})] == from_object
    assert bytes(adapter.to_scapy(docs[0])[0]) == from_object[0]       # one frame in, one packet out


def test_a_sample_reply_of_an_interface_call_is_a_source():
    from rtl8814au.objects import Reply
    docs = [f.to_json(True) for f, _ in ext_frames.recorded()]
    reply = Reply({'ok': True, 'result': {'frames': docs, 'capture': {}}})
    assert len(adapter.to_scapy(reply)) == 3


def test_dict_without_payload_says_how_to_get_it():
    frame = ext_frames.recorded()[0][0]
    with pytest.raises(CaptureError, match='payload=true'):
        adapter.to_scapy(frame.to_json(False))


def test_to_inject_round_trips_recorded_frames():
    recorded = ext_frames.recorded()
    hexes = adapter.to_inject(adapter.to_scapy([f for f, _ in recorded]))
    assert hexes == [dot11.hex() for _, dot11 in recorded]     # radiotap gone, the FCS of frame 2 gone
    assert _inject.parse_frames(hexes) == [dot11 for _, dot11 in recorded]    # what monitor.inject accepts


def test_to_inject_takes_bare_dot11_and_one_packet():
    assert adapter.to_inject(Dot11(ext_frames.BEACON)) == [ext_frames.BEACON.hex()]
    with_fcs = Dot11FCS(ext_frames.with_fcs(ext_frames.DATA))
    assert adapter.to_inject([with_fcs]) == [ext_frames.DATA.hex()]


def test_a_scapy_built_frame_goes_to_inject():
    packet = RadioTap() / Dot11(type=0, subtype=12, addr1='02:00:00:00:00:01', addr2='02:00:00:00:00:02',
                                addr3='02:00:00:00:00:02')
    hexes = adapter.to_inject(packet)
    assert hexes[0].startswith('c000') and len(hexes[0]) == 48


def test_what_is_not_a_frame_is_refused():
    with pytest.raises(CaptureError):
        adapter.to_scapy([object()])
    with pytest.raises(CaptureError):
        adapter.to_inject([b'not a packet'])
    with pytest.raises(CaptureError, match='shorter than an ACK'):
        inject_hex([b'\xd4\x00'])
