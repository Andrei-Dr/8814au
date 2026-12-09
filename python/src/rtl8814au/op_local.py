# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Ops answered from the manifest, the module's sysfs files and its wiphy: manifest.get, params.read, ops.list."""
from . import __version__
from .discovery import module_name, sys_module
from .errors import Rtl8814auError
from .ops import CAPS, NOT_BUILT, on_module, op

@op('manifest.get')
def manifest_get(ctx, part='versions'):
    m = ctx.manifest
    if part == 'versions':
        return {'rtw_api': m.rtw_api, 'major': m.ident['major'], 'minor': m.ident['minor'],
                'catalog': m.catalog['info']['version'], 'package': __version__}
    return m.part(part)


@op('params.read')
def params_read(ctx, names=None):
    params_dir = sys_module(ctx.manifest) + '/parameters'
    live = ctx.transport.listdir(params_dir)
    if live is None:
        raise Rtl8814auError('not_found', 'module %s is not loaded (no %s)'
                             % (module_name(ctx.manifest), params_dir), hint='load the module; driver.identity shows what is loaded')
    if names is not None:
        missing = sorted(set(names) - set(live))
        if missing:
            raise Rtl8814auError('not_found', 'the loaded module has no parameter %s' % ', '.join(missing),
                                 hint='params.read with no names lists every parameter it has')
        live = [n for n in live if n in set(names)]
    match = ctx.live.match()
    labeled = match not in ('absent', 'other_major')
    if match == 'other_major':
        ctx.warnings.append('the module was built from API %s, another MAJOR than this SDK\'s %s: its parameters '
                            'come unlabeled' % (ctx.live.module()['rtw_api'], ctx.manifest.rtw_api))
    facts = dict((p['name'], p) for p in ctx.manifest.params['params']) if labeled else {}
    out = []
    for name in sorted(live):
        value = ctx.transport.read('%s/%s' % (params_dir, name))
        entry = {'name': name, 'value': (value or '').rstrip('\n')}
        p = facts.get(name)
        if p is not None:
            entry.update({'type': p['type'], 'perm': p['perm'], 'live': p['live'],
                          'read_after_load': p['read_after_load'], 'default': p['default'], 'text': p['doc']})
        elif labeled:
            ctx.warnings.append('%s is not in the manifest: the module has a parameter this SDK does not know'
                                % name)
        out.append(entry)
    return {'labeled': labeled, 'params': out}


def _unconditional(method):
    """The method's x-requires that hold for every call: not those that depend on an argument."""
    out = []
    for r in method.get('x-requires', []):
        if 'when' in r or any(isinstance(v, str) and v.startswith('$param:') for v in r.values()):
            continue
        out.append(r)
    return out


def availability(ctx):
    """[(method, reason or None)] for every catalog method, for this process and the loaded module."""
    live = ctx.live
    caps = set(ctx.transport.caps())
    match = live.match()
    ours = sorted(i for i in live.wiphys() if live.ours(i))
    out = []
    for m in ctx.manifest.catalog['methods']:
        need = m['x-privilege']
        reason = None
        if m['name'] not in ctx.registry.ops:
            reason = NOT_BUILT
        elif need in CAPS and need not in caps:
            reason = 'this process lacks %s' % need
        elif need == 'root' and ctx.transport.euid() != 0:
            reason = 'this process is not root'
        elif match == 'other_major' and m['x-safety'] != 'read':
            reason = ('the module was built from API %s, another MAJOR than this SDK\'s %s: writes are refused in '
                      'strict mode' % (live.module()['rtw_api'], ctx.manifest.rtw_api))
        elif m.get('x-requires') and on_module(m):
            ok, why = live.evaluate(dict(m, **{'x-requires': _unconditional(m)}), {}, None)
            reason = None if ok else why
        elif m.get('x-requires'):
            if not ours:
                reason = 'no adapter of module %s is present' % module_name(ctx.manifest)
            else:
                # judged on every adapter of the driver: available when it holds on one of them (a call acts on
                # the adapter its ifname or adapter names); a warning names each adapter it does not hold on
                held = dict(m, **{'x-requires': _unconditional(m)})
                fails = []
                for i in ours:
                    ok, why = live.evaluate(held, {}, i)
                    if not ok:
                        fails.append('%s: %s' % (live.wiphys()[i].get('NL80211_ATTR_WIPHY_NAME'), why))
                if len(fails) == len(ours):
                    reason = '; '.join(fails)
                else:
                    ctx.warnings.extend('%s is not available on %s' % (m['name'], f) for f in fails)
        out.append((m, reason))
    return out


@op('ops.list')
def ops_list(ctx, available_only=False, safety=None):
    out = []
    for m, reason in availability(ctx):
        if safety is not None and m['x-safety'] != safety:
            continue
        if available_only and reason is not None:
            continue
        out.append({'name': m['name'], 'summary': m['summary'], 'safety': m['x-safety'],
                    'privilege': m['x-privilege'], 'available': reason is None, 'reason': reason})
    return {'ops': out}
