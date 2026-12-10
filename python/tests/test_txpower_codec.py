# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The TX power attributes: a power in mBm is signed.

cfg80211 hands the driver an int (rdev_set_tx_power(..., int mbm)) and the
driver takes -10000..10000 mBm; nl80211 carries it in a u32 attribute
(nla_get_u32 / nla_put_u32 of DBM_TO_MBM(dbm)), so a power below 0 dBm
travels as its two's complement. Bytes written out by hand are the oracle.
"""
import struct

from rtl8814au import _nl80211
from rtl8814au.manifest import load

M = load()
C = _nl80211.Codec(M)
LEVEL = M.value('nl80211_attrs', 'NL80211_ATTR_WIPHY_TX_POWER_LEVEL')
SETTING = M.value('nl80211_attrs', 'NL80211_ATTR_WIPHY_TX_POWER_SETTING')
IFINDEX = M.value('nl80211_attrs', 'NL80211_ATTR_IFINDEX')


def tlv(t, payload):
    n = 4 + len(payload)
    return struct.pack('=HH', n, t) + payload + b'\0' * ((4 - n % 4) % 4)


def message(cmd, attrs):
    """A whole nl80211 message: netlink header, genl header, ATTRS (bytes)."""
    payload = struct.pack('=BBH', M.value('nl80211_commands', cmd), 1, 0) + attrs
    return struct.pack('=IHHII', 16 + len(payload), 0x1c, 0, 0, 0) + payload


def test_a_power_below_0_dbm_decodes_negative():
    raw = message('NL80211_CMD_NEW_INTERFACE', tlv(IFINDEX, struct.pack('=I', 5)) +
                  tlv(LEVEL, struct.pack('=i', -500)))
    assert C.decode(raw)['attrs']['NL80211_ATTR_WIPHY_TX_POWER_LEVEL'] == -500


def test_the_recorded_power_decodes_as_recorded():
    # the TX power level of the recorded GET_INTERFACE reply: 0x00000708
    raw = message('NL80211_CMD_NEW_INTERFACE', tlv(LEVEL, bytes.fromhex('08070000')))
    assert C.decode(raw)['attrs']['NL80211_ATTR_WIPHY_TX_POWER_LEVEL'] == 1800


def test_a_negative_request_encodes_as_the_kernel_reads_it():
    raw = C.encode('NL80211_CMD_SET_WIPHY', {'NL80211_ATTR_IFINDEX': 5, 'NL80211_ATTR_WIPHY_TX_POWER_SETTING': 2,
                                             'NL80211_ATTR_WIPHY_TX_POWER_LEVEL': -500})
    assert raw[20:] == (tlv(IFINDEX, struct.pack('=I', 5)) + tlv(SETTING, struct.pack('=I', 2)) +
                        tlv(LEVEL, struct.pack('=i', -500)))


# the regulatory attributes, as nl80211_put_regdom() writes them (net/wireless/nl80211.c, v6.1 and v6.12):
# ALPHA2 a string, DFS_REGION a u8 (only when set), REG_RULES a nest whose children are numbered from 0, each
# rule seven u32s
def A(name):
    return M.value('nl80211_attrs', name)


def R(name):
    return M.value('nl80211_reg_rule_attr', name)


def rule(flags, start, end, bw, gain, eirp, cac):
    return b''.join(tlv(R(n), struct.pack('=I', v)) for n, v in (
        ('NL80211_ATTR_REG_RULE_FLAGS', flags), ('NL80211_ATTR_FREQ_RANGE_START', start),
        ('NL80211_ATTR_FREQ_RANGE_END', end), ('NL80211_ATTR_FREQ_RANGE_MAX_BW', bw),
        ('NL80211_ATTR_POWER_RULE_MAX_ANT_GAIN', gain), ('NL80211_ATTR_POWER_RULE_MAX_EIRP', eirp),
        ('NL80211_ATTR_DFS_CAC_TIME', cac)))


def test_a_regulatory_domain_decodes_with_its_rules():
    rules = tlv(0, rule(0, 2402000, 2472000, 40000, 0, 2000, 0)) + tlv(1, rule(0x10 | 0x80, 5250000, 5330000,
                                                                              80000, 0, 2300, 60000))
    raw = message('NL80211_CMD_GET_REG', tlv(A('NL80211_ATTR_REG_ALPHA2'), b'00\0') +
                  tlv(A('NL80211_ATTR_DFS_REGION'), b'\x02') + tlv(A('NL80211_ATTR_REG_RULES') | 0x8000, rules))
    a = C.decode(raw)['attrs']
    assert a['NL80211_ATTR_REG_ALPHA2'] == '00'
    assert a['NL80211_ATTR_DFS_REGION'] == 2
    assert a['NL80211_ATTR_REG_RULES'][1] == {
        'NL80211_ATTR_REG_RULE_FLAGS': 0x90, 'NL80211_ATTR_FREQ_RANGE_START': 5250000,
        'NL80211_ATTR_FREQ_RANGE_END': 5330000, 'NL80211_ATTR_FREQ_RANGE_MAX_BW': 80000,
        'NL80211_ATTR_POWER_RULE_MAX_ANT_GAIN': 0, 'NL80211_ATTR_POWER_RULE_MAX_EIRP': 2300,
        'NL80211_ATTR_DFS_CAC_TIME': 60000}
    assert len(a['NL80211_ATTR_REG_RULES']) == 2


def test_a_rule_with_a_power_spectral_density_keeps_it():
    # v6.12 nl80211_put_regdom: nla_put_s8(NL80211_ATTR_POWER_RULE_PSD) for a rule with NL80211_RRF_PSD
    psd = rule(0x100000, 5945000, 6425000, 320000, 0, 2400, 0) + tlv(R('NL80211_ATTR_POWER_RULE_PSD'), b'\xfd')
    raw = message('NL80211_CMD_GET_REG', tlv(A('NL80211_ATTR_REG_ALPHA2'), b'00\0') +
                  tlv(A('NL80211_ATTR_REG_RULES') | 0x8000, tlv(0, psd)))
    assert C.decode(raw)['attrs']['NL80211_ATTR_REG_RULES'][0]['NL80211_ATTR_POWER_RULE_PSD'] == -3


def test_a_country_encodes_as_iw_sends_it():
    # iw reg set: NLA_PUT_STRING(msg, NL80211_ATTR_REG_ALPHA2, alpha2), the policy takes 2 or 3 bytes
    raw = C.encode('NL80211_CMD_REQ_SET_REG', {'NL80211_ATTR_REG_ALPHA2': 'US'})
    assert raw[20:] == tlv(A('NL80211_ATTR_REG_ALPHA2'), b'US\0')


def test_a_channel_carries_its_dfs_times():
    F = 'nl80211_frequency_attr'
    freq = b''.join(tlv(M.value(F, n), v) for n, v in (
        ('NL80211_FREQUENCY_ATTR_FREQ', struct.pack('=I', 5260)), ('NL80211_FREQUENCY_ATTR_RADAR', b''),
        ('NL80211_FREQUENCY_ATTR_DFS_STATE', struct.pack('=I', 0)),
        ('NL80211_FREQUENCY_ATTR_DFS_TIME', struct.pack('=I', 1234)),
        ('NL80211_FREQUENCY_ATTR_DFS_CAC_TIME', struct.pack('=I', 60000))))
    band = tlv(M.value('nl80211_band_attr', 'NL80211_BAND_ATTR_FREQS'), tlv(0, freq))
    raw = message('NL80211_CMD_NEW_WIPHY', tlv(A('NL80211_ATTR_WIPHY_BANDS'), tlv(1, band)))
    ch = C.decode(raw)['attrs']['NL80211_ATTR_WIPHY_BANDS'][1]['NL80211_BAND_ATTR_FREQS'][0]
    assert ch['NL80211_FREQUENCY_ATTR_DFS_TIME'] == 1234
    assert ch['NL80211_FREQUENCY_ATTR_DFS_CAC_TIME'] == 60000
