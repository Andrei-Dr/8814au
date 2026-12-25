# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""not_our_driver for an interface that exists but is not a wireless interface (an Ethernet, a bridge): the kernel
lists it in /sys/class/net, nl80211 does not report it. Every op that takes an interface or an adapter answers it with nothing sent, as the error
table says ("the interface or wiphy is not bound to this driver"); a name no interface has stays not_found."""
import fake
import pytest

from rtl8814au import export, ops
from rtl8814au.manifest import load

M = load()
ETH = 'eth0'  # the fake host's Ethernet (fake.world: netdevs)


def sample(name, schema):
    """A valid value of a required parameter, so the call gets as far as the interface lookup."""
    s = export.inline(schema, M.schemas)
    if 'enum' in s:
        return s['enum'][0]
    if name == 'path':
        return '/var/tmp/capture.pcapng'  # a capture file path: the file itself is never reached (refusal first)
    if name == 'frame':
        return 'd000' + 'ee' * 30  # opaque hex text (iface.send_frame): the frame itself is never reached
    return {'boolean': False, 'integer': 2437 if name == 'freq' else s.get('minimum', 1), 'array': [],
            'string': '02:00:00:00:10:01' if name == 'mac' else 'x'}[s['type']]


def extra_args(m):
    """Required parameters are not always enough to reach the interface lookup: the checks of the args alone come
    before the interface is named, so monitor.capture must carry a bound too (x-params-any-of),
    adapter.set_wiphy_params a parameter (x-params-any-of) and monitor.inject and monitor.exchange one source of
    frames (their own check of their args)."""
    if m['name'] == 'monitor.capture':
        return {'duration_ms': 1}
    if m['name'] == 'adapter.set_wiphy_params':
        return {'retry_short': 20}
    if m['name'] in ('monitor.inject', 'monitor.exchange'):
        return {'frames': ['40003c00ffffffffffff020000000001020000000001' '0000']}     # a probe request
    return {}


def methods_taking(param):
    return [m for m in M.catalog['methods'] if m['name'] in ops.REGISTRY.ops
            and param in [p['name'] for p in m['params']]]


def args_for(m, **given):
    args = dict((p['name'], sample(p['name'], p['schema'])) for p in m['params'] if p.get('required'))
    args.update(extra_args(m))
    args.update(given)
    return args


def run(op, args, dry_run=False):
    t = fake.FakeTransport()
    safety = M.methods[op]['x-safety']
    allow = [safety] if safety in ops.GUARDED else []
    env = ops.Caller(M, ops.REGISTRY, t).call(op, args, allow=allow, dry_run=dry_run)
    return env, t


def test_the_fake_host_has_an_ethernet_that_nl80211_does_not_report():
    t = fake.FakeTransport()
    assert t.read('/sys/class/net/%s/ifindex' % ETH) is not None
    names = [msg['attrs'].get('NL80211_ATTR_IFNAME') for msg in t.nl80211('NL80211_CMD_GET_INTERFACE', {}, dump=True)]
    assert ETH not in names and 'wlan0' in names


@pytest.mark.parametrize('m', methods_taking('ifname'), ids=lambda m: m['name'])
@pytest.mark.parametrize('dry_run', [False, True])
def test_every_ifname_op_answers_not_our_driver_for_another_kind_of_interface(m, dry_run):
    env, t = run(m['name'], args_for(m, ifname=ETH), dry_run)
    assert env['ok'] is False and env['error']['code'] == 'not_our_driver', env
    assert ETH in env['error']['message'] and env['error']['hint']
    assert t.sent == []


@pytest.mark.parametrize('m', methods_taking('adapter'), ids=lambda m: m['name'])
def test_every_adapter_op_answers_not_our_driver_for_another_kind_of_interface(m):
    env, t = run(m['name'], args_for(m, adapter=ETH, **({'name': 'mon9'} if m['name'] == 'iface.add_monitor' else {})))
    assert env['ok'] is False and env['error']['code'] == 'not_our_driver', env
    assert t.sent == []


@pytest.mark.parametrize('m', methods_taking('ifname'), ids=lambda m: m['name'])
def test_a_name_no_interface_has_stays_not_found(m):
    env, t = run(m['name'], args_for(m, ifname='nope0'))
    if m['name'] == 'iface.del':  # idempotent: deleting what is not there changes nothing
        assert env['ok'] is True and env['result'] == {'ifname': 'nope0', 'deleted': False}, env
    else:
        assert env['ok'] is False and env['error']['code'] == 'not_found', env
    assert t.sent == []


def test_a_monitor_vif_cannot_take_the_name_of_another_kind_of_interface():
    env, t = run('iface.add_monitor', {'adapter': fake.PHY, 'name': ETH})
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    assert ETH in env['error']['message'] and t.sent == []
