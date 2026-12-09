# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_txpower, reg.get, reg.set and params.set from the command line and in the tool export."""
import io
import json

import fake
from rtl8814au import cli, export, ops
from rtl8814au.manifest import load

M = load()
OPS = ('iface.set_txpower', 'reg.get', 'reg.set', 'params.set')


def run(argv, w=None):
    out = io.StringIO()
    t = fake.FakeTransport(w)
    rc = cli.main(argv, caller=ops.Caller(M, ops.REGISTRY, t), stdout=out)
    return rc, json.loads(out.getvalue()), t


def test_set_txpower_takes_a_negative_power_as_a_flag():
    # a modeled driver with a base power (owed: base_tx_power)
    rc, env, t = run(['iface.set_txpower', '--ifname', 'wlan0', '--mode', 'fixed', '--mbm', '-500', '--allow',
                      'transmit'], w=fake.world(base_mbm=fake.MODELED_BASE_MBM))
    assert rc == 0 and env['result']['tx_power_mbm'] == -500
    assert t.sent[0]['attrs']['NL80211_ATTR_WIPHY_TX_POWER_LEVEL'] == -500


def test_set_txpower_without_allow_exits_1_with_nothing_sent():
    rc, env, t = run(['iface.set_txpower', '--ifname', 'wlan0', '--mode', 'auto'])
    assert rc == 1 and env['error']['code'] == 'invalid_argument' and t.sent == []


def test_params_set_takes_an_integer_value_as_a_flag():
    rc, env, t = run(['params.set', '--name', 'rtw_inject_hold_us', '--value', '250'])
    assert rc == 0 and env['result'] == {'name': 'rtw_inject_hold_us', 'value': '250', 'requested': '250'}


def test_reg_get_and_a_world_hint_as_flags(monkeypatch):
    from rtl8814au import op_reg
    monkeypatch.setattr(op_reg, 'POLL_S', 0)
    monkeypatch.setattr(op_reg, 'SETTLE_S', 0.01)
    rc, env, _ = run(['reg.get', '--adapter', fake.PHY])
    assert rc == 0 and env['result']['global']['alpha2'] == '00'
    rc, env, t = run(['reg.set', '--alpha2', '00', '--allow', 'persistent'])
    assert rc == 0 and t.sent[0]['attrs'] == {'NL80211_ATTR_REG_ALPHA2': '00'}


def test_the_four_ops_are_exported_as_tools():
    for fmt in export.FORMATS:
        out = io.StringIO()
        assert cli.main(['tools', '--format', fmt], caller=ops.Caller(M, ops.REGISTRY, fake.FakeTransport()),
                        stdout=out) == 0
        text = out.getvalue()
        for op in OPS:
            assert 'rtl8814au_' + op.replace('.', '_') in text, (fmt, op)
