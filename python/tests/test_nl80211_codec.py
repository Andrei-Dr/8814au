# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The nl80211 codec: numbers from the vendored uAPI names, types from the map.

Independent oracles: pyroute2's own nl80211 message class for the attributes
it types, and TLV bytes written out by hand for the nested ones.
"""
import struct

from pyroute2.netlink.nl80211 import nl80211cmd

from rtl8814au import _nl80211
from rtl8814au.manifest import load

M = load()
C = _nl80211.Codec(M)


def tlv(t, payload):
    n = 4 + len(payload)
    return struct.pack('=HH', n, t) + payload + b'\0' * ((4 - n % 4) % 4)


def u32(v):
    return struct.pack('=I', v)


def oracle(cmd, attrs):
    """pyroute2's own encoding of an nl80211 message (its tables, its types)."""
    msg = nl80211cmd()
    msg['cmd'] = cmd
    msg['version'] = 0
    msg['attrs'] = attrs
    msg.encode()
    return bytes(msg.data)


def body(raw):
    """The attributes of an encoded message: past the 16-byte netlink and 4-byte genl headers."""
    return raw[20:]


def test_scalar_attributes_encode_as_pyroute2_does():
    ours = C.encode('NL80211_CMD_SET_CHANNEL', {
        'NL80211_ATTR_IFINDEX': 7, 'NL80211_ATTR_WIPHY_FREQ': 5180, 'NL80211_ATTR_CHANNEL_WIDTH': 3,
        'NL80211_ATTR_CENTER_FREQ1': 5210})
    theirs = oracle(65, [('NL80211_ATTR_IFINDEX', 7), ('NL80211_ATTR_WIPHY_FREQ', 5180),
                         ('NL80211_ATTR_CHANNEL_WIDTH', 3), ('NL80211_ATTR_CENTER_FREQ1', 5210)])
    assert body(ours) == body(theirs)
    assert ours[16] == M.value('nl80211_commands', 'NL80211_CMD_SET_CHANNEL') == 65


def test_string_and_wiphy_encode_as_pyroute2_does():
    ours = C.encode('NL80211_CMD_NEW_INTERFACE', {'NL80211_ATTR_WIPHY': 0, 'NL80211_ATTR_IFNAME': 'mon0',
                                                  'NL80211_ATTR_IFTYPE': 6})
    theirs = oracle(7, [('NL80211_ATTR_WIPHY', 0), ('NL80211_ATTR_IFNAME', 'mon0'), ('NL80211_ATTR_IFTYPE', 6)])
    assert body(ours) == body(theirs)


def test_monitor_flags_nest_by_hand():
    raw = C.encode('NL80211_CMD_SET_INTERFACE', {'NL80211_ATTR_IFINDEX': 7, 'NL80211_ATTR_IFTYPE': 6,
                                                 'NL80211_ATTR_MNTR_FLAGS': ['NL80211_MNTR_FLAG_FCSFAIL']})
    assert body(raw) == tlv(3, u32(7)) + tlv(5, u32(6)) + tlv(23, tlv(1, b''))
    raw = C.encode('NL80211_CMD_SET_INTERFACE', {'NL80211_ATTR_IFINDEX': 7, 'NL80211_ATTR_IFTYPE': 6,
                                                 'NL80211_ATTR_MNTR_FLAGS': []})
    assert body(raw).endswith(tlv(23, b''))


def test_decode_scalars_and_flags_and_unknown_attrs():
    raw = C.encode('NL80211_CMD_NEW_INTERFACE', {'NL80211_ATTR_IFINDEX': 7, 'NL80211_ATTR_IFNAME': 'wlan1',
                                                 'NL80211_ATTR_MAC': '02:00:00:00:00:01'})
    raw = raw + tlv(0x3ff, b'\x01\x02')   # an attribute the map does not type: ignored
    raw = struct.pack('=I', len(raw)) + raw[4:]
    msg = C.decode(raw)
    assert msg['cmd'] == 'NL80211_CMD_NEW_INTERFACE'
    assert msg['attrs'] == {'NL80211_ATTR_IFINDEX': 7, 'NL80211_ATTR_IFNAME': 'wlan1',
                            'NL80211_ATTR_MAC': '02:00:00:00:00:01'}


def test_power_save_state_encodes_and_decodes_as_a_u32():
    # NL80211_ATTR_PS_STATE is 93 in the uAPI, a u32 of enum nl80211_ps_state (1 = NL80211_PS_ENABLED);
    # pyroute2 types it 'hex', so the oracle is the bytes written by hand
    raw = C.encode('NL80211_CMD_SET_POWER_SAVE', {'NL80211_ATTR_IFINDEX': 7, 'NL80211_ATTR_PS_STATE': 1})
    assert body(raw) == tlv(3, u32(7)) + tlv(93, u32(1))
    reply = C.encode('NL80211_CMD_GET_POWER_SAVE', {'NL80211_ATTR_PS_STATE': 0})
    assert C.decode(reply)['attrs'] == {'NL80211_ATTR_PS_STATE': 0}


def test_scan_lists_encode_as_numbered_children_and_decode_back():
    # NL80211_ATTR_SCAN_FREQUENCIES (44): nested u32s; NL80211_ATTR_SCAN_SSIDS (45): nested SSIDs, an empty one the
    # wildcard. The kernel reads the children in order (nla_for_each_nested) and ignores their type: iw numbers
    # them from 1.
    attrs = {'NL80211_ATTR_IFINDEX': 7, 'NL80211_ATTR_SCAN_FREQUENCIES': [2412, 5180],
             'NL80211_ATTR_SCAN_SSIDS': [b'', b'rtl8814au-test']}
    raw = C.encode('NL80211_CMD_TRIGGER_SCAN', attrs)
    assert body(raw) == (tlv(3, u32(7)) + tlv(44, tlv(1, u32(2412)) + tlv(2, u32(5180)))
                         + tlv(45, tlv(1, b'') + tlv(2, b'rtl8814au-test')))
    assert C.decode(raw)['attrs'] == attrs
    assert body(C.encode('NL80211_CMD_TRIGGER_SCAN', {'NL80211_ATTR_SCAN_SSIDS': []})) == tlv(45, b'')


def test_scan_ssids_given_as_text_encode_as_their_utf8_bytes():
    # scan.run passes the SSIDs from JSON as text: ASCII, the empty wildcard, 32 bytes (IEEE80211_MAX_SSID_LEN) and
    # non-ASCII, whose length is its UTF-8 bytes, not its characters (16 characters, 32 bytes). The 32-byte bound is
    # scan.run's, before anything is encoded (test_ops_scan_run): the codec encodes what it is given.
    text = ['rtl8814au-test', '', 'x' * 32, 'é' * 16]
    raw = C.encode('NL80211_CMD_TRIGGER_SCAN', {'NL80211_ATTR_SCAN_SSIDS': text})
    want = [b'rtl8814au-test', b'', b'x' * 32, b'\xc3\xa9' * 16]
    assert body(raw) == tlv(45, b''.join(tlv(n, s) for n, s in enumerate(want, 1)))
    assert C.decode(raw)['attrs'] == {'NL80211_ATTR_SCAN_SSIDS': want}  # the kernel's answer is bytes


def wiphy_reply(extra):
    raw = C.encode('NL80211_CMD_NEW_WIPHY', {'NL80211_ATTR_WIPHY': 0})
    raw = raw + extra
    return struct.pack('=I', len(raw)) + raw[4:]


def test_decode_nested_sets_written_by_hand():
    iftypes = tlv(32, tlv(2, b'') + tlv(6, b''))                    # SUPPORTED_IFTYPES: station, monitor
    cmds = tlv(50, tlv(1, u32(6)) + tlv(2, u32(7)))                 # SUPPORTED_COMMANDS: items
    ciphers = tlv(57, u32(0x000fac04) + u32(0x000fac02))            # CIPHER_SUITES: u32 list
    freq = tlv(1, tlv(1, u32(2412)) + tlv(6, u32(2000))) + tlv(2, tlv(1, u32(2467)) + tlv(2, b''))
    bands = tlv(22, tlv(0, tlv(1, freq)))                           # WIPHY_BANDS: band 0 -> FREQS list
    comb = tlv(120, tlv(1, tlv(1, tlv(1, tlv(1, u32(2)) + tlv(2, tlv(2, b'')))) + tlv(2, u32(2))))
    msg = C.decode(wiphy_reply(iftypes + cmds + ciphers + bands + comb))
    a = msg['attrs']
    assert a['NL80211_ATTR_SUPPORTED_IFTYPES'] == ['NL80211_IFTYPE_STATION', 'NL80211_IFTYPE_MONITOR']
    assert a['NL80211_ATTR_SUPPORTED_COMMANDS'] == [6, 7]
    assert a['NL80211_ATTR_CIPHER_SUITES'] == [0x000fac04, 0x000fac02]
    assert a['NL80211_ATTR_WIPHY_BANDS'] == {0: {'NL80211_BAND_ATTR_FREQS': [
        {'NL80211_FREQUENCY_ATTR_FREQ': 2412, 'NL80211_FREQUENCY_ATTR_MAX_TX_POWER': 2000},
        {'NL80211_FREQUENCY_ATTR_FREQ': 2467, 'NL80211_FREQUENCY_ATTR_DISABLED': True}]}}
    assert a['NL80211_ATTR_INTERFACE_COMBINATIONS'] == [{
        'NL80211_IFACE_COMB_LIMITS': [{'NL80211_IFACE_LIMIT_MAX': 2,
                                       'NL80211_IFACE_LIMIT_TYPES': ['NL80211_IFTYPE_STATION']}],
        'NL80211_IFACE_COMB_MAXNUM': 2}]


def test_a_flag_the_vendored_names_lack_keeps_its_number():
    # a kernel newer than the vendored names may list an interface type they do not have: the decoder keeps its
    # number (the op names it unknown:<N>), never None and never a dropped entry
    n = max(v for _, v in M.enums['nl80211_iftype']) + 5
    comb = tlv(120, tlv(1, tlv(1, tlv(1, tlv(1, u32(2)) + tlv(2, tlv(2, b'') + tlv(n, b''))))))
    msg = C.decode(wiphy_reply(tlv(32, tlv(2, b'') + tlv(n, b'')) + comb))
    assert msg['attrs']['NL80211_ATTR_SUPPORTED_IFTYPES'] == ['NL80211_IFTYPE_STATION', n]
    # a nested flags set (an interface combination's limit types) decodes by the same rule
    limits = msg['attrs']['NL80211_ATTR_INTERFACE_COMBINATIONS'][0]['NL80211_IFACE_COMB_LIMITS']
    assert limits[0]['NL80211_IFACE_LIMIT_TYPES'] == ['NL80211_IFTYPE_STATION', n]


def test_a_short_attribute_is_an_error_not_a_guess():
    bad = wiphy_reply(tlv(57, b'\x01\x02\x03'))                       # 3 bytes are no u32 list
    try:
        C.decode(bad)
    except _nl80211.CodecError as e:
        assert 'NL80211_ATTR_CIPHER_SUITES' in str(e)
    else:
        raise AssertionError('decoded a 3-byte u32 list')


def test_our_numbers_equal_pyroute2s_where_both_have_the_name():
    pr_attrs = dict((n, i) for i, (n, _) in enumerate(nl80211cmd.nla_map))
    ours = dict(M.enums['nl80211_attrs'])
    both = set(n for n in set(pr_attrs) & set(ours) if not n.startswith(('NUM_', '__')))
    assert len(both) > 250
    assert dict((n, ours[n]) for n in both) == dict((n, pr_attrs[n]) for n in both)


def test_every_map_attribute_has_a_codec_type():
    for set_name, attrs in M.map['sets'].items():
        for a, t in attrs.items():
            assert C.kind(t) is not None, (set_name, a, t)


# the two raw messages of the events.watch brief, spelled as bytes by hand (not by this Codec) so a decode also
# checks the codec: nlmsg_len, type (nl80211's family id, 28 here), flags, seq, port, then the genl header
# (cmd byte, version 1) and the attributes.
MLME_DISCONNECT = '280000001c0000000000000000000000300100000800010000000000080003000500000004004700'
MLME_CONNECT = ('440000001c00000000000000000000002e010000080001000000000008000300050000000a000600'
                '02000000000100000600480001000000040041000800f80001000000')


def test_the_map_decodes_the_connect_and_disconnect_event_attributes():
    d = C.decode(bytes.fromhex(MLME_DISCONNECT))
    assert d['cmd'] == 'NL80211_CMD_DISCONNECT'
    assert d['attrs'] == {'NL80211_ATTR_WIPHY': 0, 'NL80211_ATTR_IFINDEX': 5,
                          'NL80211_ATTR_DISCONNECTED_BY_AP': True}
    c = C.decode(bytes.fromhex(MLME_CONNECT))
    assert c['cmd'] == 'NL80211_CMD_CONNECT'
    assert c['attrs'] == {'NL80211_ATTR_WIPHY': 0, 'NL80211_ATTR_IFINDEX': 5,
                          'NL80211_ATTR_MAC': '02:00:00:00:00:01', 'NL80211_ATTR_STATUS_CODE': 1,
                          'NL80211_ATTR_TIMED_OUT': True, 'NL80211_ATTR_TIMEOUT_REASON': 1}

def test_the_map_decodes_the_channel_switch_and_mic_event_attributes():
    # CH_SWITCH_STARTED_NOTIFY (110): IFINDEX 5, WIPHY_FREQ 5180, CHANNEL_WIDTH 3, CENTER_FREQ1 5210,
    # CH_SWITCH_COUNT 10, no BLOCK_TX flag and no CENTER_FREQ2 (the kernel sends neither)
    s = C.decode(bytes.fromhex(
        '3c0000001c00000000000000000000006e0100000800030005000000080026003c14000008009f0003000000'
        '0800a0005a1400000800b7000a000000'))
    assert s['cmd'] == 'NL80211_CMD_CH_SWITCH_STARTED_NOTIFY'
    assert s['attrs'] == {'NL80211_ATTR_IFINDEX': 5, 'NL80211_ATTR_WIPHY_FREQ': 5180,
                          'NL80211_ATTR_CHANNEL_WIDTH': 3, 'NL80211_ATTR_CENTER_FREQ1': 5210,
                          'NL80211_ATTR_CH_SWITCH_COUNT': 10}
    # MICHAEL_MIC_FAILURE (41): IFINDEX 5, MAC, KEY_TYPE 0, no KEY_IDX and no KEY_SEQ
    m = C.decode(bytes.fromhex(
        '300000001c00000000000000000000002901000008000300050000000a00060002000000000200000800370000000000'))
    assert m['cmd'] == 'NL80211_CMD_MICHAEL_MIC_FAILURE'
    assert m['attrs'] == {'NL80211_ATTR_IFINDEX': 5, 'NL80211_ATTR_MAC': '02:00:00:00:00:02',
                          'NL80211_ATTR_KEY_TYPE': 0}


# opaque bytes: the first two octets name a management subtype, the rest is filler; the codec carries a frame and
# never reads one
OPAQUE = bytes([0xd0, 0x00]) + b'\xee' * 30


def test_the_frame_command_encodes_its_attributes_and_its_reply_decodes():
    # NL80211_CMD_FRAME (59): IFINDEX 7, FRAME (51) the caller's bytes as they are, WIPHY_FREQ (38) 2412,
    # DURATION (87) a u32, OFFCHANNEL_TX_OK (108) and DONT_WAIT_FOR_ACK (142) flags; the reply carries COOKIE (88),
    # a u64
    raw = C.encode('NL80211_CMD_FRAME', {'NL80211_ATTR_IFINDEX': 7, 'NL80211_ATTR_FRAME': OPAQUE,
                                         'NL80211_ATTR_WIPHY_FREQ': 2412, 'NL80211_ATTR_DURATION': 20,
                                         'NL80211_ATTR_OFFCHANNEL_TX_OK': True,
                                         'NL80211_ATTR_DONT_WAIT_FOR_ACK': True})
    assert body(raw) == (tlv(3, u32(7)) + tlv(51, OPAQUE) + tlv(38, u32(2412)) + tlv(87, u32(20)) + tlv(108, b'')
                         + tlv(142, b''))
    reply = C.decode(C.encode('NL80211_CMD_FRAME', {'NL80211_ATTR_COOKIE': 2 ** 40 + 3}))
    assert reply == {'cmd': 'NL80211_CMD_FRAME', 'attrs': {'NL80211_ATTR_COOKIE': 2 ** 40 + 3}}


def test_the_tx_status_event_decodes_its_cookie_and_ack_flag():
    # NL80211_CMD_FRAME_TX_STATUS (60) as nl80211_frame_tx_status puts it: WIPHY, IFINDEX, WDEV, FRAME, COOKIE and
    # the ACK flag (92) only when acked
    for ack in (True, False):
        attrs = (tlv(1, u32(0)) + tlv(3, u32(5)) + tlv(153, struct.pack('=Q', 1)) + tlv(51, OPAQUE)
                 + tlv(88, struct.pack('=Q', 9)) + (tlv(92, b'') if ack else b''))
        raw = struct.pack('=IHHII', 20 + len(attrs), 0x1c, 0, 0, 0) + bytes([60, 1, 0, 0]) + attrs
        want = {'NL80211_ATTR_WIPHY': 0, 'NL80211_ATTR_IFINDEX': 5, 'NL80211_ATTR_WDEV': 1,
                'NL80211_ATTR_FRAME': OPAQUE, 'NL80211_ATTR_COOKIE': 9}
        if ack:
            want['NL80211_ATTR_ACK'] = True
        assert C.decode(raw) == {'cmd': 'NL80211_CMD_FRAME_TX_STATUS', 'attrs': want}


def test_the_wiphy_frame_types_decode_per_interface_type():
    # NL80211_ATTR_TX_FRAME_TYPES (99) as nl80211_send_mgmt_stypes puts it: one nest per interface type (its type
    # the iftype number, empty when the type sends none), each a run of NL80211_ATTR_FRAME_TYPE (101) u16 children,
    # one per management subtype the type may send ((subtype << 4) | IEEE80211_FTYPE_MGMT)
    def u16(v):
        return struct.pack('=H', v)
    types = tlv(99, tlv(0, b'') + tlv(2, tlv(101, u16(0x40)) + tlv(101, u16(0xd0))) + tlv(6, b''))
    a = C.decode(wiphy_reply(types))['attrs']
    assert a['NL80211_ATTR_TX_FRAME_TYPES'] == {0: [], 2: [0x40, 0xd0], 6: []}
