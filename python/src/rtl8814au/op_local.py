# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Ops answered from the manifest and the module's sysfs files: manifest.get, params.read."""
from . import __version__
from .discovery import SYS_MODULE
from .errors import Rtl8814auError
from .ops import op

PARAMS_DIR = SYS_MODULE + '/parameters'


@op('manifest.get')
def manifest_get(ctx, part='versions'):
    m = ctx.manifest
    if part == 'versions':
        return {'rtw_api': m.rtw_api, 'major': m.ident['major'], 'minor': m.ident['minor'],
                'catalog': m.catalog['info']['version'], 'package': __version__}
    return m.part(part)


@op('params.read')
def params_read(ctx, names=None):
    live = ctx.transport.listdir(PARAMS_DIR)
    if live is None:
        raise Rtl8814auError('not_found', 'module 8814au is not loaded (no %s)' % PARAMS_DIR,
                             hint='load the module; driver.identity shows what is loaded')
    if names is not None:
        missing = sorted(set(names) - set(live))
        if missing:
            raise Rtl8814auError('not_found', 'the loaded module has no parameter %s' % ', '.join(missing),
                                 hint='params.read with no names lists every parameter it has')
        live = [n for n in live if n in set(names)]
    labeled = ctx.live.match() != 'absent'
    facts = dict((p['name'], p) for p in ctx.manifest.params['params']) if labeled else {}
    out = []
    for name in sorted(live):
        value = ctx.transport.read('%s/%s' % (PARAMS_DIR, name))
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
