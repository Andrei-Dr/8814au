# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""params.set over the fake kernel: only a parameter the driver reads after load, written once and read back.

A string parameter whose manifest carries a grammar (pattern, max_len) is checked against it here too: the SDK
refuses a write the driver's parser would refuse, before anything reaches sysfs."""
import copy

import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()
P = fake.SYS_MODULE + '/parameters/'
MOD = M.params['module']['name']
LIVE = 'rtw_inject_hold_us'
HOLD = 'rtw_phydm_hold'
GOOD = 'igi=30,dtp=hold'
LONG = 'igi=30,' * 18 + 'igi=30'  # the grammar allows a name twice; 132 bytes is more than the parser reads


def caller(w=None, m=None):
    t = fake.FakeTransport(w)
    return ops.Caller(m or M, ops.REGISTRY, t), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods[env['op']]['result']['schema'], M.schemas) == []
    return env['result']


def world(**kw):
    w = fake.world(**kw)
    w['files'][P + 'rtw_country_code'] = '\n'
    w['files'][P + 'rtw_gro_flush_us'] = '0\n'
    return w


def facts(name):
    return [p for p in M.params['params'] if p['name'] == name][0]


def test_the_manifest_says_what_this_test_needs():
    assert facts(LIVE)['live'] is True and facts(LIVE)['type'] == 'uint'
    assert facts('rtw_country_code')['live'] is False
    assert facts('rtw_gro_flush_us')['perm'] == '0444'
    hold = facts(HOLD)
    assert hold['type'] == 'charp' and hold['live'] is True and int(hold['perm'], 8) & 0o200
    assert isinstance(hold['pattern'], str) and hold['pattern'].startswith('^') and hold['pattern'].endswith('$')
    assert hold['max_len'] == 128 and len(LONG) == 132 > 128


def hold_world():
    w = world()
    w['files'][P + HOLD] = 'none\n'
    return w


def manifest_without_grammar():
    """M with the hold's pattern and max_len taken back out: a manifest that declares no grammar for it."""
    params = [{k: v for k, v in p.items() if k not in ('pattern', 'max_len')} if p['name'] == HOLD else p
              for p in M.params['params']]
    m = copy.copy(M)
    m.params = dict(M.params, params=params)
    return m


def test_a_value_outside_the_grammar_is_refused_with_the_grammar_in_the_hint():
    w = hold_world()
    c, t = caller(w)
    env = c.call('params.set', {'name': HOLD, 'value': 'igi=80'})
    e = env['error']
    assert e['code'] == 'invalid_argument' and t.sent == []
    assert HOLD in e['message'] and 'igi=80' in e['message'] and 'nothing was written' in e['message']
    assert facts(HOLD)['pattern'] in e['hint']
    assert w['files'][P + HOLD] == 'none\n'


def test_the_refusal_names_the_first_part_that_does_not_fit_the_grammar():
    c, t = caller(hold_world())
    e = c.call('params.set', {'name': HOLD, 'value': 'igi=30,foo=1,ra=hold'})['error']
    assert e['code'] == 'invalid_argument' and t.sent == []
    assert 'foo=1' in e['message'], e['message']


def test_a_write_over_the_length_the_driver_reads_is_refused_by_its_own_error():
    w = hold_world()
    c, t = caller(w)
    env = c.call('params.set', {'name': HOLD, 'value': LONG})
    e = env['error']
    # the grammar has no length (it allows a name twice); the parser's cap is the second, separate refusal
    assert e['code'] == 'invalid_argument' and t.sent == []
    assert '128' in e['message'] and '132' in e['message'] and 'nothing was written' in e['message']
    assert w['files'][P + HOLD] == 'none\n'


def test_a_write_that_fits_the_grammar_is_written_once_and_read_back():
    w = hold_world()
    c, t = caller(w)
    env = c.call('params.set', {'name': HOLD, 'value': GOOD})
    assert valid(env) == {'name': HOLD, 'value': GOOD, 'requested': GOOD}
    assert t.sent == [{'sysfs': P + HOLD, 'value': GOOD}]
    assert env['changed'] is True and env['previous'] == {'value': 'none'}
    assert w['files'][P + HOLD] == GOOD + '\n'


def test_a_charp_without_a_grammar_keeps_the_behavior_of_one_line_text():
    # the grammar is what the manifest declares: without it every one-line text still goes through, and
    # the one-line rule (newline, NUL) is untouched in both cases
    w = hold_world()
    c, t = caller(w, manifest_without_grammar())
    env = c.call('params.set', {'name': HOLD, 'value': 'igi=80'})
    assert valid(env)['value'] == 'igi=80' and t.sent == [{'sysfs': P + HOLD, 'value': 'igi=80'}]
    c2, t2 = caller(hold_world())
    env = c2.call('params.set', {'name': HOLD, 'value': 'igi=30\nigi=31'})
    assert env['error']['code'] == 'invalid_argument' and 'one line' in env['error']['message'] and t2.sent == []


def test_a_live_parameter_is_written_and_read_back():
    w = world()
    c, t = caller(w)
    env = c.call('params.set', {'name': LIVE, 'value': 250})
    assert valid(env) == {'name': LIVE, 'value': '250', 'requested': '250'}
    assert t.sent == [{'sysfs': P + LIVE, 'value': '250'}]
    assert env['changed'] is True and env['previous'] == {'value': '0'}
    assert w['files'][P + LIVE] == '250\n'


def test_the_value_in_force_is_not_written_again():
    c, t = caller(world())
    env = c.call('params.set', {'name': LIVE, 'value': 0})
    assert valid(env) == {'name': LIVE, 'value': '0', 'requested': '0'}
    assert env['changed'] is False and t.sent == []


def test_a_load_time_parameter_is_refused_with_how_to_set_it():
    w = world()
    c, t = caller(w)
    env = c.call('params.set', {'name': 'rtw_country_code', 'value': 'US'})
    e = env['error']
    # the module is in a state (loaded) in which a write changes nothing: wrong_state, the hint says how to reload
    assert e['code'] == 'wrong_state' and t.sent == []
    assert 'modprobe %s rtw_country_code=US' % MOD in e['hint'] and 'options %s' % MOD in e['hint']
    assert 'modprobe -r %s' % MOD in e['hint']
    assert w['files'][P + 'rtw_country_code'] == '\n'


def test_a_read_only_parameter_is_refused():
    c, t = caller(world())
    env = c.call('params.set', {'name': 'rtw_gro_flush_us', 'value': 5})
    e = env['error']
    assert e['code'] == 'wrong_state' and t.sent == []
    assert 'modprobe %s rtw_gro_flush_us=5' % MOD in e['hint'] and 'modprobe -r %s' % MOD in e['hint']


def test_params_set_never_answers_unsupported_for_a_parameter_of_a_module_of_this_manifest():
    c, t = caller(world())
    for name, value in (('rtw_country_code', 'US'), ('rtw_gro_flush_us', 5), ('rtw_unknown_one', 1),
                        ('rtw_no_such_one', 1)):
        env = c.call('params.set', {'name': name, 'value': value})
        assert env['ok'] is False and env['error']['code'] != 'unsupported', (name, env['error'])
    assert t.sent == []


def test_a_name_neither_the_manifest_nor_the_module_has_is_an_invalid_argument():
    c, t = caller(world())
    env = c.call('params.set', {'name': 'rtw_no_such_one', 'value': 1})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []
    assert 'params.read' in env['error']['hint']


def test_an_unknown_name_names_the_closest_parameters_of_the_manifest():
    c, t = caller(world())
    env = c.call('params.set', {'name': 'rtw_inject_hold', 'value': 1})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []
    assert LIVE in env['error']['hint'], env['error']


def test_an_unknown_name_on_a_module_of_another_manifest_names_the_module_s_own_closest_parameters():
    # this SDK's manifest is not the module's: the module's own parameter list is the one that knows its names
    c, t = caller(world(rtw_api='1.7+000000000000'))
    env = c.call('params.set', {'name': 'rtw_unknown_on', 'value': 1})
    e = env['error']
    assert e['code'] == 'invalid_argument' and t.sent == [], e
    assert 'the loaded module' in e['hint'] and 'rtw_unknown_one' in e['hint'], e
    c, t = caller(world())
    e = c.call('params.set', {'name': 'rtw_inject_hold', 'value': 1})['error']
    assert 'this SDK\'s manifest' in e['hint'] and LIVE in e['hint'], e


def test_a_parameter_of_the_manifest_the_module_does_not_have_is_not_found():
    w = world()
    del w['files'][P + 'rtw_country_code']
    c, t = caller(w)
    env = c.call('params.set', {'name': 'rtw_country_code', 'value': 'US'})
    assert env['error']['code'] == 'not_found' and 'params.read' in env['error']['hint'] and t.sent == []


def test_a_parameter_the_manifest_does_not_know_is_refused():
    c, t = caller(world())
    env = c.call('params.set', {'name': 'rtw_unknown_one', 'value': 'x'})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []
    hint = env['error']['hint']
    assert 'params.read' in hint and 'closest names' in hint
    named = hint.split(': ', 1)[1].split(';', 1)[0].split(', ')
    assert len(named) == 3 and set(named) <= set(p['name'] for p in M.params['params']), hint


def test_a_module_without_rtw_api_is_refused():
    c, t = caller(world(rtw_api=None))
    env = c.call('params.set', {'name': LIVE, 'value': 250})
    assert env['error']['code'] == 'unsupported' and 'rtw_api' in env['error']['message'] and t.sent == []


def test_a_module_without_rtw_api_is_refused_by_the_op_requirement_before_any_name_is_looked_up():
    # the catalog's x-requires (the module reports an rtw_api) answers, as for every op: unsupported, nothing written
    assert {'api': '>=1.0'} in M.methods['params.set']['x-requires']
    c, t = caller(world(rtw_api=None))
    for name in (LIVE, 'rtw_no_such_one', 'rtw_country_code'):
        env = c.call('params.set', {'name': name, 'value': 1})
        e = env['error']
        assert e['code'] == 'unsupported' and 'rtw_api' in e['message'] and t.sent == [], (name, e)
        assert e['hint'] == 'monitor.profile and ops.list show what holds', e


def test_a_module_that_is_not_loaded_is_not_found_not_unsupported():
    w = world(rtw_api=None)
    w['files'] = dict((k, v) for k, v in w['files'].items() if not k.startswith(fake.SYS_MODULE))
    env = caller(w)[0].call('params.set', {'name': LIVE, 'value': 250})
    assert env['error']['code'] == 'not_found', env['error']


def test_a_module_of_another_manifest_is_refused():
    # same MAJOR, other facts: its parameters may be read after load or not, whatever this SDK's manifest says
    for api, strict in (('1.0+000000000000', True), ('1.7+000000000000', True), ('2.0+000000000000', False)):
        c, t = caller(world(rtw_api=api))
        env = c.call('params.set', {'name': LIVE, 'value': 250}, strict=strict)
        assert env['error']['code'] == 'drift' and api in env['error']['message'], api
        assert 'SDK of the module' in env['error']['hint'] and t.sent == []


def test_every_refusal_says_what_to_do():
    cases = ({'name': 'rtw_country_code', 'value': 'US'}, {'name': 'rtw_gro_flush_us', 'value': 5},
             {'name': 'rtw_no_such_one', 'value': 1}, {'name': 'rtw_unknown_one', 'value': 'x'},
             {'name': LIVE, 'value': 2 ** 32}, {'name': LIVE, 'value': 'x'})
    c, t = caller(world())
    for args in cases:
        env = c.call('params.set', args)
        assert env['ok'] is False and env['error']['hint'], (args, env['error'])
    w = world()
    w['uid'] = 1000
    env = caller(w)[0].call('params.set', {'name': LIVE, 'value': 250})
    assert env['ok'] is False and env['error']['hint'], env['error']


def test_values_are_checked_against_the_type_before_anything_is_written():
    c, t = caller(world())
    for v in ('0x10', ' 250', '2.5', -1, 2 ** 32, True, 'x'):
        env = c.call('params.set', {'name': LIVE, 'value': v})
        assert env['error']['code'] == 'invalid_argument', v
    assert t.sent == []


def test_a_name_that_is_no_parameter_name_is_refused_by_the_schema():
    c, t = caller(world())
    env = c.call('params.set', {'name': '../../../etc/passwd', 'value': 1})
    assert env['error']['code'] == 'invalid_argument' and t.sent == []


def test_not_root_is_permission_with_nothing_written():
    # the call path's privilege check (x-privilege root: effective uid 0) refuses before the op runs
    w = world()
    w['uid'] = 1000
    c, t = caller(w)
    env = c.call('params.set', {'name': LIVE, 'value': 250})
    assert env['error']['code'] == 'permission' and t.sent == [] and w['files'][P + LIVE] == '0\n'


def test_dry_run_writes_nothing():
    w = world()
    c, t = caller(w)
    env = c.call('params.set', {'name': LIVE, 'value': 250}, dry_run=True)
    assert env['ok'] is True and env['result'] is None
    assert env['changed'] is True and env['previous'] == {'value': '0'}
    assert env['would_send'] == [{'kind': 'sysfs', 'path': P + LIVE, 'value': '250'}] and t.sent == []


def test_without_the_module_it_is_not_found():
    w = world()
    w['files'] = dict((k, v) for k, v in w['files'].items() if not k.startswith(fake.SYS_MODULE))
    env = caller(w)[0].call('params.set', {'name': LIVE, 'value': 250})
    assert env['error']['code'] == 'not_found'


def test_a_read_back_that_fails_after_the_write_keeps_previous(monkeypatch):
    import errno as E
    from rtl8814au.transport import TransportError
    w = world()
    c, t = caller(w)
    real = t.read

    def after_write(path):
        if path == P + LIVE and t.sent:
            raise TransportError(E.EIO, 'Input/output error')
        return real(path)
    monkeypatch.setattr(t, 'read', after_write)
    env = c.call('params.set', {'name': LIVE, 'value': 250})
    assert env['ok'] is True, env
    assert env['previous'] == {'value': '0'} and env['changed'] is None
    assert env['result']['value'] is None and env['result']['requested'] == '250'
    assert any('could not be read back' in x for x in env['warnings'])


def test_the_name_schema_takes_every_name_the_manifest_lists_and_nothing_a_path_could_use():
    """Real module parameters have uppercase letters (rtw_FileMaskEfuse, rtw_RFE_type): the schema is the
    manifest's own list's, not a lowercase guess."""
    schema = M.schemas['ParamName']
    names = [p['name'] for p in M.params['params']]
    assert any(n != n.lower() for n in names)
    for n in names:
        assert _schema.validate(n, schema, M.schemas) == [], n
    for bad in ('', 'a/b', '../rtw_api', 'a b', 'a\x00b', '1abc', '_abc', 'rtw-x', 'x' * 65):
        assert _schema.validate(bad, schema, M.schemas) != [], repr(bad)
