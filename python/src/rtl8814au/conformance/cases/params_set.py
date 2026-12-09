# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""params.set: a live parameter written through the SDK reads back from the module's own sysfs file and is put
back; a load-time parameter, a wrong type and an unknown name are refused with the file untouched, and so is a
write to a module the SDK's manifest does not describe.

The round trip uses rtw_drv_log_level, the driver's log verbosity, when params.read shows it live: moving it
between 0 and 1 changes what the driver logs and nothing it does on the air."""
from ...manifest import load
from ..kernel import SYS_MOD

OP = 'params.set'
PARAMS = SYS_MOD + '/parameters/'
LIVE = 'rtw_drv_log_level'


def _is_root(ctx):
    return (ctx.status_field('Uid') or '').split()[1:2] == ['0']


def _root(ctx):
    ctx.only_when(_is_root(ctx), 'needs root (sysfs parameter files are written by root only)')


def _same_manifest(ctx):
    """params.read's parameters, on a module built from this SDK's manifest (its rtw_api, exactly)."""
    mod = ctx.read(PARAMS + 'rtw_api')
    ctx.only_when(mod is not None, 'the module has no rtw_api')
    ctx.only_when(mod == load().rtw_api, 'the module was built from API %s, the SDK carries %s' % (mod, load().rtw_api))
    return ctx.result('params.read')['params']


def case_live_parameter_round_trip(ctx):
    _root(ctx)
    ps = dict((p['name'], p) for p in _same_manifest(ctx))
    ctx.require(ps.get(LIVE, {}).get('live') is True, '%s is not a live parameter of this module' % LIVE)
    before = ctx.read(PARAMS + LIVE)
    ctx.require(before is not None and before.isdigit(), '%s reads %r' % (LIVE, before))
    other = 0 if int(before) != 0 else 1

    def restore():
        ctx.ok(OP, {'name': LIVE, 'value': int(before)})
        back = ctx.read(PARAMS + LIVE)
        if back != before:
            raise AssertionError('%s was %s, reads %s after putting it back' % (LIVE, before, back))
    ctx.defer(restore)
    env = ctx.ok(OP, {'name': LIVE, 'value': other})
    ctx.expect(ctx.read(PARAMS + LIVE) == str(other) and env['result']['value'] == str(other),
               'asked %d: sysfs %r, result %r' % (other, ctx.read(PARAMS + LIVE), env['result']))
    ctx.expect((env['changed'], env['previous']) == (True, {'value': before}),
               'changed %r previous %r, the file read %s' % (env['changed'], env['previous'], before))
    again = ctx.ok(OP, {'name': LIVE, 'value': other})
    ctx.expect(again['changed'] is False, 'a repeat reports changed %r' % again['changed'])


def _untouched(ctx, name, value, code):
    before = ctx.read(PARAMS + name)
    env = ctx.error(OP, {'name': name, 'value': value}, code)
    ctx.expect(ctx.read(PARAMS + name) == before, '%s changed after a refusal' % name)
    return env


def case_load_time_parameter_is_refused(ctx):
    _root(ctx)
    ps = [p for p in _same_manifest(ctx) if p.get('live') is False and p.get('type') in ('int', 'uint')
          and p.get('perm') == '0644']
    ctx.require(ps, 'no writable load-time parameter')
    name = ps[0]['name']
    env = _untouched(ctx, name, int(ctx.read(PARAMS + name) or 0) + 1, 'wrong_state')
    hint = env['error'].get('hint') or ''
    ctx.expect('load' in hint, 'a load-time parameter: the hint %r says nothing of a (re)load' % hint)


def _a_live_number(ctx, ps):
    """A live int or uint parameter the module has (LIVE first); refusal cases write nothing to it."""
    live = sorted((p['name'] != LIVE, p['name']) for p in ps
                  if p.get('live') is True and p.get('type') in ('int', 'uint'))
    ctx.require(live, 'the module has no live int or uint parameter')
    return live[0][1]


def case_wrong_type_is_refused(ctx):
    _root(ctx)
    _untouched(ctx, _a_live_number(ctx, _same_manifest(ctx)), 'loud', 'invalid_argument')


def case_unknown_parameter(ctx):
    """A name neither the manifest nor the module has, on a module built from this SDK's manifest (without one the
    module is refused first: unsupported or drift)."""
    _root(ctx)  # the privilege is checked first: a user is refused permission before the name is looked up
    _same_manifest(ctx)
    ctx.error(OP, {'name': 'rtw_no_such_param', 'value': 1}, 'invalid_argument')


def _any_param(ctx):
    """A parameter file the module has (LIVE when it has it), for the cases that must be refused before the write."""
    names = ctx.listdir(PARAMS)
    ctx.require(names, 'the module shows no parameters')
    return LIVE if LIVE in names else [n for n in names if n != 'rtw_api'][0]


def case_module_without_rtw_api_is_refused(ctx):
    ctx.only_when(ctx.read(PARAMS + 'rtw_api') is None, 'the module has rtw_api')
    _root(ctx)
    _untouched(ctx, _any_param(ctx), 1, 'unsupported')


def case_module_of_another_manifest_is_drift(ctx):
    mod = ctx.read(PARAMS + 'rtw_api')
    ctx.only_when(mod is not None and mod != load().rtw_api, 'the module has no rtw_api or this SDK\'s')
    _root(ctx)
    _untouched(ctx, _any_param(ctx), 1, 'drift')


def case_not_root_is_refused(ctx):
    ctx.only_when(not _is_root(ctx), 'runs as a user other than root only')
    _untouched(ctx, _a_live_number(ctx, _same_manifest(ctx)), 1, 'permission')
