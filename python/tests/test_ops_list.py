# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""ops.list: every catalog op, available or the reason it is not, for this process and the loaded module."""
import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()


def listing(args=None, w=None):
    env = ops.Caller(M, ops.REGISTRY, fake.FakeTransport(w)).call('ops.list', args or {})
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods['ops.list']['result']['schema'], M.schemas) == []
    return dict((o['name'], o) for o in env['result']['ops']), [o['name'] for o in env['result']['ops']]


def test_every_catalog_op_in_catalog_order():
    by, order = listing()
    assert order == [m['name'] for m in M.catalog['methods']]
    o = by['iface.set_type']
    assert (o['safety'], o['privilege'], o['summary']) == ('disruptive', 'CAP_NET_ADMIN',
                                                            M.methods['iface.set_type']['summary'])


def test_available_with_privileges_and_our_adapter():
    by, _ = listing()
    built = [n for n in by if n in ops.REGISTRY.ops]
    assert all(by[n]['available'] and by[n]['reason'] is None for n in built), \
        [(n, by[n]['reason']) for n in built if not by[n]['available']]


def test_an_op_this_build_does_not_implement_is_unavailable():
    import json
    import os
    from rtl8814au import manifest
    with open(os.path.join(manifest.api_dir(), 'pending.json'), encoding='utf-8') as f:
        pending = [p['requires']['op'] for p in json.load(f)['pending'] if 'op' in p['requires']]
    assert pending, 'no pending op left: this test has done its job; drop it with the last entry'
    by, _ = listing()
    for n in pending:
        assert by[n]['available'] is False and 'not implemented in this SDK build' in by[n]['reason'], by[n]
    env = ops.Caller(M, ops.REGISTRY, fake.FakeTransport()).call(pending[0], {'ifname': 'wlan0'})
    assert env['error']['code'] == 'unavailable' and 'not implemented in this SDK build' in env['error']['message']


def test_a_missing_capability_is_the_reason():
    by, _ = listing(w=fake.world(caps=()))
    assert by['link.set_state']['available'] is False and 'CAP_NET_ADMIN' in by['link.set_state']['reason']
    assert by['iface.list']['available'] is True
    # a CAP_NET_RAW op, with a stand-in registered so the privilege is what is judged
    reg = ops.Registry()
    reg.ops = dict(ops.REGISTRY.ops, **{'monitor.sample': lambda ctx, **kw: {}})
    env = ops.Caller(M, reg, fake.FakeTransport(fake.world(caps=()))).call('ops.list', {})
    o = [x for x in env['result']['ops'] if x['name'] == 'monitor.sample'][0]
    assert o['available'] is False and 'CAP_NET_RAW' in o['reason']


def test_a_requirement_the_module_lacks_is_the_reason():
    w = fake.edit_wiphy(fake.world(), drop_commands=['NL80211_CMD_SET_CHANNEL'])
    by, _ = listing(w=w)
    assert by['iface.set_channel']['available'] is False
    assert 'NL80211_CMD_SET_CHANNEL' in by['iface.set_channel']['reason']


def test_writes_are_unavailable_across_an_api_major():
    by, _ = listing(w=fake.world(rtw_api='2.0+000000000000'))
    assert by['iface.del']['available'] is False and 'MAJOR' in by['iface.del']['reason']
    assert by['iface.info']['available'] is True


def test_no_adapter_of_this_driver():
    w = fake.world()
    del w['wiphys'][fake.WIPHY]
    w['ifaces'] = {k: v for k, v in w['ifaces'].items() if v['wiphy'] != fake.WIPHY}
    by, _ = listing(w=w)
    assert by['iface.set_channel']['available'] is False and '8814au' in by['iface.set_channel']['reason']
    assert by['manifest.get']['available'] is True


def test_an_op_on_the_module_itself_is_judged_by_the_module_without_an_adapter():
    # params.set acts on no interface or adapter: its requirement is the module's own (it reports rtw_api)
    w = fake.world()
    del w['wiphys'][fake.WIPHY]
    w['ifaces'] = {k: v for k, v in w['ifaces'].items() if v['wiphy'] != fake.WIPHY}
    by, _ = listing(w=w)
    assert by['params.set']['available'] is True, by['params.set']
    by, _ = listing(w=fake.world(rtw_api=None))
    assert by['params.set']['available'] is False and 'rtw_api' in by['params.set']['reason'], by['params.set']


def test_filters():
    by, order = listing({'safety': 'disruptive'})
    assert order == ['link.set_state', 'iface.set_type', 'iface.del', 'iface.set_mac']
    by, order = listing({'safety': 'transmit'})
    assert order == ['scan.run']
    by, order = listing({'available_only': True}, w=fake.world(caps=()))
    assert 'link.set_state' not in order and 'iface.list' in order
