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
