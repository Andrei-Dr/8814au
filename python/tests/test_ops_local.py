# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""manifest.get and params.read: what the SDK carries, and the loaded module's parameters labeled by it."""
import fake
from rtl8814au import _schema, ops
from rtl8814au.manifest import load

M = load()


def call(op, args=None, w=None, **kw):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t).call(op, args or {}, **kw)


def valid(env):
    assert env['ok'] is True, env
    m = M.methods[env['op']]
    assert _schema.validate(env['result'], m['result']['schema'], M.schemas) == []
    return env['result']


def test_manifest_versions_by_default():
    r = valid(call('manifest.get'))
    assert r == {'rtw_api': M.rtw_api, 'major': 1, 'minor': 0, 'catalog': M.catalog['info']['version'],
                 'package': __import__('rtl8814au').__version__}


def test_manifest_parts_are_the_files():
    assert valid(call('manifest.get', {'part': 'params'})) == M.params
    assert valid(call('manifest.get', {'part': 'catalog'}))['methods'] == M.catalog['methods']
    assert call('manifest.get', {'part': 'secrets'})['error']['code'] == 'invalid_argument'


def test_params_labeled_from_the_manifest():
    env = call('params.read')
    r = valid(env)
    assert r['labeled'] is True
    names = [p['name'] for p in r['params']]
    assert names == sorted(names) == ['rtw_api', 'rtw_drv_log_level', 'rtw_inject_hold_us', 'rtw_led_ctrl',
                                    'rtw_unknown_one']
    hold = [p for p in r['params'] if p['name'] == 'rtw_inject_hold_us'][0]
    assert hold == {'name': 'rtw_inject_hold_us', 'value': '0', 'type': 'uint', 'perm': '0644', 'live': True,
                    'read_after_load': True, 'default': '0',
                    'text': [p for p in M.params['params'] if p['name'] == 'rtw_inject_hold_us'][0]['doc']}
    unknown = [p for p in r['params'] if p['name'] == 'rtw_unknown_one'][0]
    assert unknown == {'name': 'rtw_unknown_one', 'value': 'x'}
    assert any('rtw_unknown_one' in w for w in env['warnings'])


def test_params_by_name():
    r = valid(call('params.read', {'names': ['rtw_led_ctrl']}))
    assert [p['name'] for p in r['params']] == ['rtw_led_ctrl']
    env = call('params.read', {'names': ['rtw_led_ctrl', 'rtw_nope']})
    assert env['ok'] is False and env['error']['code'] == 'not_found' and 'rtw_nope' in env['error']['message']


def test_params_of_a_module_without_rtw_api_are_unlabeled():
    env = call('params.read', w=fake.world(rtw_api=None))
    r = valid(env)
    assert r['labeled'] is False
    assert all(set(p) == {'name', 'value'} for p in r['params'])


def test_params_when_the_module_is_not_loaded():
    w = fake.world()
    w['files'] = {k: v for k, v in w['files'].items() if not k.startswith(fake.SYS_MODULE)}
    env = call('params.read', w=w)
    assert env['ok'] is False and env['error']['code'] == 'not_found'
