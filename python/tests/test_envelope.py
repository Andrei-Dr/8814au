# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Every answer of call() is an Envelope of the catalog: ok or error, nothing else, no key the schema lacks."""
import copy

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
ENV = {'$ref': '#/components/schemas/Envelope'}


def envelopes():
    w = fake.world(with_vif=True)
    t = fake.FakeTransport(w)
    c = ops.Caller(M, ops.REGISTRY, t)
    yield c.call('iface.info', {'ifname': 'wlan0'})
    yield c.call('driver.doctor', {})
    yield c.call('iface.info', {'ifname': 'wlan7'})
    yield c.call('link.set_state', {'ifname': 'wlan0', 'up': False})
    yield c.call('link.set_state', {'ifname': 'wlan0', 'up': False}, allow=['disruptive'])
    yield c.call('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, dry_run=True)
    yield c.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437})
    yield c.call('no.such_op', {})
    yield ops.Caller(M, ops.REGISTRY, fake.FakeTransport(fake.world(rtw_api=None))).call('params.read', {})


def test_every_answer_is_an_envelope():
    for env in envelopes():
        assert _schema.validate(env, ENV, M.schemas) == [], env


def test_the_envelope_is_closed():
    ok = next(envelopes())
    bad = copy.deepcopy(ok)
    bad['extra'] = 1
    assert _schema.validate(bad, ENV, M.schemas) != []
    bad = copy.deepcopy(ok)
    bad['ok'] = False
    assert _schema.validate(bad, ENV, M.schemas) != []


def test_doctor_is_closed():
    env = next(e for e in envelopes() if e['op'] == 'driver.doctor')
    sch = M.methods['driver.doctor']['result']['schema']
    bad = copy.deepcopy(env['result'])
    bad['capabilities']['CAP_SYS_ADMIN'] = True
    assert _schema.validate(bad, sch, M.schemas) != []
    bad = copy.deepcopy(env['result'])
    bad['ops']['iface.info']['why'] = 'x'
    assert _schema.validate(bad, sch, M.schemas) != []


def test_every_write_op_declares_and_keeps_the_shape_of_previous():
    import fake as F
    writes = [m for m in M.catalog['methods'] if m['x-safety'] != 'read']
    assert writes and all('x-previous' in m for m in writes), [m['name'] for m in writes if 'x-previous' not in m]
    runs = [('link.set_state', {'ifname': 'wlan0', 'up': False}, F.world()),
            ('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, F.world(iftype='station')),
            ('iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, F.world()),
            ('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}, F.world()),
            ('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}, F.with_live_gauges(F.world())),
            ('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 80}, F.world()),
            ('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437}, F.world()),
            ('iface.add_monitor', {'adapter': 'phy0', 'name': 'mon0'}, F.world()),
            ('iface.del', {'ifname': 'mon0'}, F.world(with_vif=True)),
            ('iface.del', {'ifname': 'mon9'}, F.world())]
    seen = set()
    for op, args, w in runs:
        env = ops.Caller(M, ops.REGISTRY, F.FakeTransport(w)).call(op, args, allow=['disruptive'])
        assert env['ok'] is True, (op, env)
        errs = _schema.validate(env['previous'], M.methods[op]['x-previous'], M.schemas)
        assert errs == [], (op, env['previous'], errs)
        seen.add(op)
    assert seen == set(m['name'] for m in writes)
