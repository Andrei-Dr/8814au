# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The one call path: envelope, argument check, capability gate, privileges, dry run, strict mode, errors."""
import errno

import fake
from rtl8814au import ops
from rtl8814au.errors import Rtl8814auError
from rtl8814au.manifest import load
from rtl8814au.transport import TransportError

M = load()


def registry():
    reg = ops.Registry()

    @reg.op('iface.info')
    def info(ctx, ifname):
        return {'ifname': ifname, 'seen': ctx.live.iface(ifname)['ifindex']}

    @reg.op('iface.set_monitor_flags')
    def setflags(ctx, ifname, flags):
        i = ctx.live.iface(ifname)
        ctx.nl80211('NL80211_CMD_SET_INTERFACE', {'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_IFTYPE': fake.IFTYPE['monitor'],
                                                  'NL80211_ATTR_MNTR_FLAGS': ['NL80211_MNTR_FLAG_' + f.upper()
                                                                              for f in flags]})
        return ops.Result({'ifname': ifname, 'flags': flags, 'active': {}}, changed=True, previous={'flags': None})

    @reg.op('link.set_state')
    def link(ctx, ifname, up):
        i = ctx.live.iface(ifname)
        if ctx.transport.link(ifname)['up'] == up:
            return ops.Result({'ifname': ifname, 'up': up}, changed=False, previous={'up': up})
        ctx.write('rtnetlink', {'msg': 'RTM_NEWLINK', 'ifindex': i['ifindex'], 'up': up},
                  lambda: ctx.transport.set_link(i['ifindex'], up))
        return ops.Result({'ifname': ifname, 'up': up}, changed=True, previous={'up': not up})

    @reg.op('iface.set_channel')
    def chan(ctx, ifname, freq, width=20, center_freq1=None):
        i = ctx.live.iface(ifname)
        ctx.nl80211('NL80211_CMD_SET_CHANNEL', {'NL80211_ATTR_IFINDEX': i['ifindex'], 'NL80211_ATTR_WIPHY_FREQ': freq})
        return ops.Result({'ifname': ifname}, changed=True, previous={})

    @reg.op('monitor.sample')
    def sample(ctx, ifname, max_frames=16, wait_ms=2000, payload=False):
        return {'sampled': ifname}

    @reg.op('iface.del')
    def boom(ctx, ifname):
        raise TransportError(errno.EBUSY, 'Device or resource busy', extack='vif in use')
    return reg


def monitor_world(**kw):
    w = fake.world(**kw)
    w['ifaces']['wlan0']['iftype'] = 6
    return w


def call(op, args, w=None, **kw):
    t = fake.FakeTransport(w)
    return ops.Caller(M, registry(), t).call(op, args, **kw), t


def test_ok_envelope():
    env, _ = call('iface.info', {'ifname': 'wlan0'})
    assert env['ok'] is True
    assert env['op'] == 'iface.info'
    assert env['api'] == {'sdk': M.rtw_api, 'driver': M.rtw_api, 'match': 'exact'}
    assert env['result'] == {'ifname': 'wlan0', 'seen': fake.IFINDEX}
    assert env['warnings'] == []
    assert 'changed' not in env


def test_set_op_reports_changed_and_previous():
    env, t = call('link.set_state', {'ifname': 'wlan0', 'up': False}, allow=['disruptive'])
    assert env['ok'] and env['changed'] is True and env['previous'] == {'up': True}
    env2 = ops.Caller(M, registry(), t).call('link.set_state', {'ifname': 'wlan0', 'up': False}, allow=['disruptive'])
    assert env2['changed'] is False


def test_unknown_op_and_bad_args():
    env, _ = call('iface.nope', {})
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument'
    env, t = call('iface.info', {'ifname': 'wlan0', 'bogus': 1})
    assert env['error']['code'] == 'invalid_argument' and '$.bogus' in env['error']['message']


def test_missing_interface_and_other_driver():
    env, _ = call('iface.info', {'ifname': 'nope0'})
    assert env['error']['code'] == 'not_found'
    env, _ = call('iface.info', {'ifname': 'wlan9'})
    assert env['error']['code'] == 'not_our_driver'


def reads_no_monitor_flag(monkeypatch):
    """A manifest whose build reads no monitor flag (monitor_flags_read []), whatever this tree's build reads."""
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=[]))


def test_fcsfail_refused_without_sending_when_the_module_does_not_read_it(monkeypatch):
    reads_no_monitor_flag(monkeypatch)
    env, t = call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': ['fcsfail']}, w=monitor_world())
    assert env['ok'] is False
    assert env['error']['code'] == 'unsupported'
    assert 'fcsfail' in env['error']['message']
    assert t.sent == []


def test_no_flags_is_not_gated_by_fcsfail():
    env, t = call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}, w=monitor_world())
    assert env['ok'] is True
    assert t.sent[0]['attrs']['NL80211_ATTR_MNTR_FLAGS'] == []


def test_fcsfail_allowed_when_the_manifest_has_the_flag_and_the_module_matches(monkeypatch):
    monkeypatch.setattr(M, 'nl80211', dict(M.nl80211, monitor_flags_read=['FCSFAIL']))
    env, t = call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': ['fcsfail']}, w=monitor_world())
    assert env['ok'] is True, env
    env, t = call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': ['fcsfail']}, w=monitor_world(rtw_api=None))
    assert env['error']['code'] == 'unsupported' and 'rtw_api' in env['error']['message']
    assert t.sent == []


def test_permission_checked_before_sending():
    env, t = call('link.set_state', {'ifname': 'wlan0', 'up': False}, w=fake.world(caps=()), allow=['disruptive'])
    assert env['error']['code'] == 'permission'
    assert 'CAP_NET_ADMIN' in env['error']['message']
    assert t.sent == []


def test_dry_run_sends_nothing_and_shows_the_request():
    env, t = call('link.set_state', {'ifname': 'wlan0', 'up': False}, dry_run=True)
    assert env['ok'] is True and env['dry_run'] is True
    assert env['would_send'] == [{'kind': 'rtnetlink', 'msg': 'RTM_NEWLINK', 'ifindex': fake.IFINDEX, 'up': False}]
    assert t.sent == []
    env, t = call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}, w=monitor_world(), dry_run=True)
    assert env['would_send'][0]['cmd'] == 'NL80211_CMD_SET_INTERFACE'
    assert t.sent == []


def test_dry_run_still_reports_the_gate(monkeypatch):
    reads_no_monitor_flag(monkeypatch)
    env, t = call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': ['fcsfail']}, w=monitor_world(), dry_run=True)
    assert env['ok'] is False and env['error']['code'] == 'unsupported'


def test_strict_mode_refuses_writes_across_majors_reads_still_work():
    w = fake.world(rtw_api='2.0+000000000000')
    env, t = call('link.set_state', {'ifname': 'wlan0', 'up': False}, w=w, allow=['disruptive'])
    assert env['error']['code'] == 'drift' and t.sent == []
    env, t = call('link.set_state', {'ifname': 'wlan0', 'up': False}, w=fake.world(rtw_api='2.0+000000000000'), allow=['disruptive'],
                  strict=False)
    assert env['ok'] is True and any('MAJOR' in x for x in env['warnings'])
    env, _ = call('iface.info', {'ifname': 'wlan0'}, w=fake.world(rtw_api='2.0+000000000000'))
    assert env['ok'] is True


def test_no_rtw_api_warns_on_reads():
    env, _ = call('iface.info', {'ifname': 'wlan0'}, w=fake.world(rtw_api=None))
    assert env['ok'] and env['api']['match'] == 'absent'
    assert any('rtw_api' in x for x in env['warnings'])


def test_kernel_error_maps_errno_and_extack():
    env, _ = call('iface.del', {'ifname': 'wlan0'}, allow=['disruptive'])
    e = env['error']
    assert e['code'] == 'busy' and e['errno'] == errno.EBUSY and e['errno_name'] == 'EBUSY'
    assert e['extack'] == 'vif in use'


def test_errors_are_values_not_exceptions_and_codes_are_the_catalogs():
    assert set(Rtl8814auError.CODES) == set(M.catalog['x-error-codes'])


def test_a_disruptive_op_needs_its_class_allowed():
    env, t = call('link.set_state', {'ifname': 'wlan0', 'up': False})
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument'
    assert 'allows disruptive' in env['error']['message']
    assert env['error']['hint'] == ('allow it (CLI --allow disruptive, Python allow=[\'disruptive\'], MCP "allow": '
                                    '["disruptive"]), or try it first as a dry run (CLI --dry-run, Python '
                                    'dry_run=True, MCP "dry_run": true)')
    assert t.sent == []


def test_allowing_the_class_runs_it():
    env, t = call('link.set_state', {'ifname': 'wlan0', 'up': False}, allow=['disruptive'])
    assert env['ok'] is True and env['changed'] is True


def test_a_dry_run_needs_no_allow():
    env, t = call('link.set_state', {'ifname': 'wlan0', 'up': False}, dry_run=True)
    assert env['ok'] is True and env['dry_run'] is True and t.sent == []


def test_a_reversible_op_needs_no_allow():
    env, _ = call('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []})
    assert not (env['ok'] is False and env['error']['code'] == 'invalid_argument'), env


def test_an_unknown_allow_class_is_refused():
    env, t = call('iface.info', {'ifname': 'wlan0'}, allow=['everything'])
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument' and 'everything' in env['error']['message']


def test_call_options_are_keyword_only():
    import pytest
    with pytest.raises(TypeError):
        ops.Caller(M, registry(), fake.FakeTransport(None)).call('iface.info', {'ifname': 'wlan0'}, True)


PRECONDITIONED = (('iface.set_monitor_flags', {'ifname': 'wlan0', 'flags': []}),
                  ('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437}),
                  ('monitor.sample', {'ifname': 'wlan0'}))


def test_preconditions_come_from_the_catalog():
    have = dict((m['name'], m.get('x-preconditions', [])) for m in M.catalog['methods'])
    assert [n for n, p in have.items() if p] == ['monitor.sample', 'monitor.inject', 'monitor.capture',
                                                  'monitor.exchange',
                                                      'iface.set_monitor_flags',
                                                  'iface.set_channel', 'iface.send_frame']
    for n in ('monitor.sample', 'monitor.capture', 'monitor.exchange', 'iface.set_monitor_flags', 'iface.set_channel'):
        assert have[n][0] == {'iface_type': 'monitor', 'fixed_by': 'iface.set_type'}
        assert {'code': 11, 'message': 'wrong_state'} in M.methods[n]['errors']
    assert have['iface.set_channel'][1:] == [{'up_ifaces': 'monitors_only', 'fixed_by': 'link.set_state'}]


def test_wrong_state_on_a_station_with_nothing_sent():
    for op, args in PRECONDITIONED:
        env, t = call(op, args, w=fake.world(iftype='station'))
        assert env['ok'] is False, (op, env)
        e = env['error']
        assert e['code'] == 'wrong_state' and e['retryable'] is False, (op, e)
        assert 'wlan0' in e['message'] and 'station' in e['message'] and 'monitor' in e['message']
        assert 'iface.set_type' in e['hint'] and 'monitor' in e['hint'], e['hint']
        assert t.sent == [], (op, t.sent)


def test_a_dry_run_is_refused_the_same_way():
    env, t = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437}, w=fake.world(iftype='station'),
                  dry_run=True)
    assert env['error']['code'] == 'wrong_state' and t.sent == []


def test_preconditions_hold_on_a_monitor_interface():
    for op, args in PRECONDITIONED:
        env, _ = call(op, args, w=monitor_world())
        assert env['ok'] is True, (op, env)


def test_the_live_type_is_read_at_call_time():
    w = monitor_world()
    t = fake.FakeTransport(w)
    caller = ops.Caller(M, registry(), t)
    assert caller.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437})['ok'] is True
    w['ifaces']['wlan0']['iftype'] = 2
    assert caller.call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437})['error']['code'] == 'wrong_state'


def test_a_missing_capability_is_still_unsupported_not_wrong_state():
    w = fake.edit_wiphy(fake.world(iftype='station'), drop_commands=['NL80211_CMD_SET_CHANNEL'])
    env, _ = call('iface.set_channel', {'ifname': 'wlan0', 'freq': 2437}, w=w)
    assert env['error']['code'] == 'unsupported'


def test_wrong_state_is_an_error_code_of_the_catalog():
    assert 'wrong_state' in Rtl8814auError.CODES
    assert 'wrong_state' in M.catalog['x-error-codes']


def test_timeout_is_checked_before_every_kernel_call(monkeypatch):
    clock = [100.0]
    monkeypatch.setattr(ops.time, 'monotonic', lambda: clock[0])

    class Slow(fake.FakeTransport):
        def nl80211(self, cmd, attrs=None, dump=False):
            clock[0] += 0.010  # every nl80211 exchange takes 10 ms
            return fake.FakeTransport.nl80211(self, cmd, attrs, dump)

    t = Slow(monitor_world())
    env = ops.Caller(M, ops.REGISTRY, t).call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 80},
                                              timeout_ms=15)
    assert env['ok'] is False and env['error']['code'] == 'timeout' and env['error']['retryable'] is True
    assert '15 ms' in env['error']['message'] and t.sent == []
    clock[0] = 100.0
    t = Slow(monitor_world())
    env = ops.Caller(M, ops.REGISTRY, t).call('iface.set_channel', {'ifname': 'wlan0', 'freq': 5180, 'width': 80},
                                              timeout_ms=1000)
    assert env['ok'] is True and len(t.sent) == 1


def test_a_timeout_before_the_module_is_read_is_still_an_envelope(monkeypatch):
    clock = [100.0]
    monkeypatch.setattr(ops.time, 'monotonic', lambda: clock[0])

    class Stuck(fake.FakeTransport):
        def read(self, path):
            clock[0] += 1.0
            return fake.FakeTransport.read(self, path)

    env = ops.Caller(M, ops.REGISTRY, Stuck()).call('iface.info', {'ifname': 'wlan0'}, timeout_ms=5)
    assert env['ok'] is False and env['error']['code'] == 'timeout'
    assert env['api'] == {'sdk': M.rtw_api, 'driver': None, 'match': None}


def test_eperm_after_the_privilege_gate_is_the_drivers_refusal():
    # the driver's change_iface answers -EPERM for its own failures (device removed, netdev_open failed, ...)
    import errno as E

    class Refusing(fake.FakeTransport):
        def nl80211(self, cmd, attrs=None, dump=False):
            if cmd == 'NL80211_CMD_SET_INTERFACE':
                self.sent.append({'cmd': cmd, 'attrs': attrs})
                raise TransportError(E.EPERM, 'Operation not permitted')
            return fake.FakeTransport.nl80211(self, cmd, attrs, dump)

    env = ops.Caller(M, ops.REGISTRY, Refusing(fake.world(iftype='station'))).call(
        'iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, allow=['disruptive'])
    e = env['error']
    assert e['code'] == 'kernel' and e['errno_name'] == 'EPERM'
    assert 'CAP_NET_ADMIN' in e['hint'] and 'driver' in e['hint']


def test_a_dry_run_of_an_op_that_writes_a_file_creates_none():
    # monitor.capture is a read for the radio but creates its file: x-effects ["file"] makes a dry run of it
    # answer the file it would write, without running it
    assert M.methods['monitor.capture']['x-effects'] == ['file']
    reg = registry()
    ran = []
    reg.ops['monitor.capture'] = lambda ctx, **kw: ran.append(kw) or {}
    t = fake.FakeTransport(monitor_world())
    env = ops.Caller(M, reg, t).call('monitor.capture', {'ifname': 'wlan0', 'path': '/tmp/x.pcapng',
                                                         'max_frames': 1}, dry_run=True)
    assert env['ok'] is True and env['dry_run'] is True and env['result'] is None and ran == []
    assert env['would_send'] == [{'kind': 'file', 'path': '/tmp/x.pcapng'}]


def test_a_root_op_is_refused_to_another_user_before_anything_runs():
    reg = registry()
    ran = []
    reg.ops['x.root'] = lambda ctx, **kw: ran.append(kw) or {}
    import copy
    m = copy.copy(load())
    meth = dict(m.methods['manifest.get'], name='x.root', **{'x-privilege': 'root', 'params': []})
    m.methods = dict(m.methods, **{'x.root': meth})
    w = fake.world()
    w['uid'] = 1000
    env = ops.Caller(m, reg, fake.FakeTransport(w)).call('x.root', {})
    assert env['error']['code'] == 'permission' and 'root' in env['error']['message'] and ran == []
    w['uid'] = 0
    assert ops.Caller(m, reg, fake.FakeTransport(w)).call('x.root', {})['ok'] is True


def test_an_explicit_null_for_an_optional_param_is_its_default():
    # tool-calling models send null for a param they leave out
    env, _ = call('iface.info', {'ifname': 'wlan0'})
    from rtl8814au import _schema
    out, errs = _schema.bind_params(M.methods['monitor.sample'], {'ifname': 'wlan0', 'max_frames': None,
                                                                  'payload': None}, M.schemas)
    assert errs == [] and out['max_frames'] == 16 and out['payload'] is False


def test_nothing_escapes_call_as_an_exception():
    reg = registry()

    def broken(ctx, ifname):
        raise TypeError('a bug')
    reg.ops['iface.info'] = broken
    env = ops.Caller(M, reg, fake.FakeTransport()).call('iface.info', {'ifname': 'wlan0'})
    assert env['ok'] is False and env['error']['code'] == 'kernel' and 'TypeError' in env['error']['message']


def test_a_kernel_error_names_the_request_it_answered():
    import errno as E

    class Refusing(fake.FakeTransport):
        def nl80211(self, cmd, attrs=None, dump=False):
            if cmd == 'NL80211_CMD_SET_INTERFACE':
                raise TransportError(E.EINVAL, 'Invalid argument', extack='bad type')
            return fake.FakeTransport.nl80211(self, cmd, attrs, dump)

    env = ops.Caller(M, ops.REGISTRY, Refusing(fake.world(iftype='station'))).call(
        'iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, allow=['disruptive'])
    assert env['error']['transport'] == {'kind': 'nl80211', 'cmd': 'NL80211_CMD_SET_INTERFACE',
                                         'attrs': {'NL80211_ATTR_IFINDEX': fake.IFINDEX, 'NL80211_ATTR_IFTYPE': fake.IFTYPE['monitor']}}


def test_a_timeout_after_a_write_says_the_write_was_sent(monkeypatch):
    clock = [100.0]
    monkeypatch.setattr(ops.time, 'monotonic', lambda: clock[0])

    class SlowAfter(fake.FakeTransport):
        def nl80211(self, cmd, attrs=None, dump=False):
            out = fake.FakeTransport.nl80211(self, cmd, attrs, dump)
            if cmd == 'NL80211_CMD_SET_INTERFACE':
                clock[0] += 10.0
            return out

    env = ops.Caller(M, ops.REGISTRY, SlowAfter(fake.world(iftype='station'))).call(
        'iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, allow=['disruptive'], timeout_ms=1000)
    assert env['error']['code'] == 'timeout' and 'NL80211_CMD_SET_INTERFACE was sent' in env['error']['message']


def test_a_kernel_eopnotsupp_after_sending_is_kernel_and_names_the_mismatch():
    # x-requires already held when the request went out, so the module's EOPNOTSUPP is a catalog/driver mismatch,
    # not "the driver cannot do this": kernel, with the errno, and a hint that says so and names the op
    class Refuses(fake.FakeTransport):
        def nl80211(self, cmd, attrs=None, dump=False):
            if cmd == 'NL80211_CMD_SET_INTERFACE':
                self.sent.append({'cmd': cmd, 'attrs': attrs})
                raise TransportError(errno.EOPNOTSUPP, 'Operation not supported')
            return fake.FakeTransport.nl80211(self, cmd, attrs, dump)

    env = ops.Caller(M, ops.REGISTRY, Refuses(fake.world(iftype='station'))).call(
        'iface.set_type', {'ifname': 'wlan0', 'iftype': 'monitor'}, allow=['disruptive'])
    e = env['error']
    # errno 95's name is the host's (Linux Python calls it ENOTSUP, macOS EOPNOTSUPP)
    assert e['code'] == 'kernel' and e['errno'] == errno.EOPNOTSUPP, e
    assert e['errno_name'] == errno.errorcode[e['errno']], e
    assert 'iface.set_type' in e['hint'] and 'catalog' in e['hint'], e['hint']
