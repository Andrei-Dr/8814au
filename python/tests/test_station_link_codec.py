# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""station.link through the real nl80211 message classes, not the fake's dicts: the GET_STATION request carrying
the linked BSSID is encoded as the kernel reads it (nl80211_get_station: NL80211_ATTR_MAC, nla_data of 6 bytes),
and the AP's NEW_STATION answer is decoded from the bytes nl80211_send_station writes. Bytes written out by hand
are the oracle."""
import struct

import fake
from rtl8814au import _nl80211, _schema, ops
from rtl8814au.manifest import load

M = load()
C = _nl80211.Codec(M)
AP = '02:00:00:00:02:01'
SSID = b'rtl8814au-test'
IES = b'\x00' + bytes([len(SSID)]) + SSID
ASSOCIATED = M.value('nl80211_bss_status', 'NL80211_BSS_STATUS_ASSOCIATED')


def nla(set_name, name, payload=b'', nested=False):
    """One netlink attribute of SET_NAME, numbered by the vendored names (padded to 4 as the kernel puts it)."""
    n = 4 + len(payload)
    t = M.value(set_name, name) | (0x8000 if nested else 0)
    return struct.pack('=HH', n, t) + payload + b'\0' * (-n % 4)


def message(cmd, attrs, flags=0):
    genl = struct.pack('=BBH', M.value('nl80211_commands', cmd), 1, 0) + attrs
    return struct.pack('=IHHII', 16 + len(genl), 0x1c, flags, 1, 0) + genl


def answer(ifindex):
    """The AP's entry as nl80211_send_station writes it for this driver's fill: STA_INFO nested, TX_BITRATE in it."""
    si, ri, top = 'nl80211_sta_info', 'nl80211_rate_info', 'nl80211_attrs'
    rate = (nla(ri, 'NL80211_RATE_INFO_BITRATE32', struct.pack('=I', 8667))
            + nla(ri, 'NL80211_RATE_INFO_VHT_MCS', b'\x09') + nla(ri, 'NL80211_RATE_INFO_VHT_NSS', b'\x02')
            + nla(ri, 'NL80211_RATE_INFO_80_MHZ_WIDTH'))
    info = (nla(si, 'NL80211_STA_INFO_INACTIVE_TIME', struct.pack('=I', 120))
            + nla(si, 'NL80211_STA_INFO_SIGNAL', struct.pack('=b', -41))
            + nla(si, 'NL80211_STA_INFO_RX_PACKETS', struct.pack('=I', 1000))
            + nla(si, 'NL80211_STA_INFO_TX_PACKETS', struct.pack('=I', 900))
            + nla(si, 'NL80211_STA_INFO_TX_BITRATE', rate, nested=True))
    return message('NL80211_CMD_NEW_STATION', nla(top, 'NL80211_ATTR_IFINDEX', struct.pack('=I', ifindex))
                   + nla(top, 'NL80211_ATTR_MAC', bytes.fromhex(AP.replace(':', '')))
                   + nla(top, 'NL80211_ATTR_STA_INFO', info, nested=True))


def test_the_get_station_request_carries_the_bssid_as_six_bytes():
    raw = C.encode('NL80211_CMD_GET_STATION', {'NL80211_ATTR_IFINDEX': 5, 'NL80211_ATTR_MAC': AP})
    assert raw[16] == M.value('nl80211_commands', 'NL80211_CMD_GET_STATION')
    assert raw[20:] == (nla('nl80211_attrs', 'NL80211_ATTR_IFINDEX', struct.pack('=I', 5))
                        + nla('nl80211_attrs', 'NL80211_ATTR_MAC', bytes.fromhex('020000000201')))


def test_station_link_reads_the_ap_through_the_real_codec():
    sent = []

    class Wire(fake.FakeTransport):
        """The fake world, but the station read crosses the wire format both ways: the request as the encoded
        bytes the kernel would parse, the answer decoded from the bytes the kernel writes."""

        def nl80211(self, cmd, attrs=None, dump=False):
            if cmd != 'NL80211_CMD_GET_STATION' or dump:
                return fake.FakeTransport.nl80211(self, cmd, attrs, dump)
            raw = C.encode(cmd, attrs)
            sent.append(raw)
            req = C.decode(raw)['attrs']
            assert req == attrs  # what the kernel reads back is what the op asked for
            return [C.decode(answer(req['NL80211_ATTR_IFINDEX']))]

    w = fake.world(iftype='station')
    b = {'NL80211_BSS_BSSID': AP, 'NL80211_BSS_FREQUENCY': 5180, 'NL80211_BSS_BEACON_INTERVAL': 100,
         'NL80211_BSS_INFORMATION_ELEMENTS': IES, 'NL80211_BSS_SIGNAL_MBM': -4100, 'NL80211_BSS_SEEN_MS_AGO': 800,
         'NL80211_BSS_STATUS': ASSOCIATED}
    fake.with_bsses(w, 'wlan0', [b])
    env = ops.Caller(M, ops.REGISTRY, Wire(w)).call('station.link', {'ifname': 'wlan0'})
    assert env['ok'] is True, env
    r = env['result']
    assert _schema.validate(r, M.methods['station.link']['result']['schema'], M.schemas) == []
    assert len(sent) == 1 and bytes.fromhex('020000000201') in sent[0]
    assert r['connected'] is True and r['bssid'] == AP and r['ssid'] == SSID.decode()
    s = r['station']
    assert s['mac'] == AP and s['signal_dbm'] == -41 and s['rx_packets'] == 1000 and s['tx_packets'] == 900
    assert s['tx_bitrate'] == {'kbps': 866700, 'mcs': None, 'vht_mcs': 9, 'vht_nss': 2, 'width_mhz': 80,
                               'short_gi': False}
