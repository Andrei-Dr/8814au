# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""params.set: a module parameter the driver reads after load, written through sysfs and read back.

Every parameter of this module is 0644 in sysfs except one, but a write only
changes the module's variable: a parameter the driver copies into its
registry at load (loadparam()) and never reads again keeps doing what it did.
The manifest (api/params.json) says which ones it reads after load (`live`),
and only a module built from that manifest (its rtw_api equal to this
SDK's) can be held to it. A string parameter whose manifest declares a grammar
(`pattern`, `max_len`) has its value checked against it here, before anything
reaches sysfs: the same words the driver's own parser is tested with. The
driver stays the authority for what a regex cannot say (a name twice, `none`
between items): a write that fits the grammar and the cap and the parser still
refuses comes back from the kernel as a refused write, as any other.
"""
import difflib
import re

from .discovery import module_name, sys_module
from .errors import Rtl8814auError
from .ops import Result, op
from .transport import TransportError

RANGE = {'int': (-2 ** 31, 2 ** 31 - 1), 'uint': (0, 2 ** 32 - 1)}


def _text(module, p, value):
    """VALUE as the text the parameter's store parses, or invalid_argument."""
    kind = p['type']
    if kind in RANGE:
        lo, hi = RANGE[kind]
        if isinstance(value, str) and re.fullmatch(r'-?[0-9]+', value):
            value = int(value)  # decimal text, as the command line gives every value of an untyped param
        if isinstance(value, bool) or not isinstance(value, int):
            raise Rtl8814auError('invalid_argument', '%s is an %s parameter: give an integer, not %r; nothing was '
                                 'written' % (p['name'], kind, value), hint='for example {"name": "%s", "value": %s}'
                                 % (p['name'], p['default'] if p['default'] is not None else 0))
        if not lo <= value <= hi:
            raise Rtl8814auError('invalid_argument', '%d is outside the %s range %d..%d; nothing was written'
                                 % (value, kind, lo, hi),
                                 hint='params.read shows the parameter\'s text, which says what values it takes')
        return '%d' % value
    if kind == 'charp':
        if not isinstance(value, str) or '\n' in value or '\0' in value:
            raise Rtl8814auError('invalid_argument', '%s takes one line of text; nothing was written' % p['name'],
                                 hint='give it as a JSON string without a newline')
        pattern = p.get('pattern')
        if pattern is not None:
            cap = p.get('max_len')
            grammar = 'the grammar of %s: %s%s' % (p['name'], pattern,
                                                   '' if cap is None else '; at most %d bytes' % cap)
            if cap is not None and len(value) > cap:
                # the parser's own order: the length before the syntax, so the error names what the
                # driver refuses first
                raise Rtl8814auError('invalid_argument',
                                     '%s: %d bytes is more than the %d the driver reads; nothing was written'
                                     % (p['name'], len(value), cap), hint=grammar)
            if re.fullmatch(pattern, value) is None:
                # the first comma part that does not fit on its own, when there is one: the grammar is
                # anchored, so a part failing alone is where the value stops fitting
                part = next((x for x in value.split(',') if re.fullmatch(pattern, x) is None), None)
                raise Rtl8814auError('invalid_argument',
                                     '%s: %r does not fit the grammar of %s%s; nothing was written'
                                     % (p['name'], value, p['name'],
                                        '' if part is None else ': %r is the first part that does not' % part),
                                     hint=grammar)
        return value
    raise Rtl8814auError('unavailable', '%s is a %s parameter, which params.set does not write; nothing was written'
                         % (p['name'], kind), hint=_load_time_hint(module, p['name'], value))


def _load_time_hint(module, name, value):
    """How to set NAME at load, for MODULE (the name the build loads under, discovery.module_name)."""
    v = value if not isinstance(value, bool) else int(value)
    return ('set it when the module loads: modprobe %s %s=%s, or a line "options %s %s=%s" in '
            '/etc/modprobe.d/%s.conf; the module must be unloaded first (modprobe -r %s), and every adapter '
            'of this driver goes away until it loads again' % (module, name, v, module, name, v, module, module))


def _closest_hint(name, names, where):
    """The hint of an unknown NAME: the closest names of WHERE's list NAMES, and where the whole list is."""
    close = difflib.get_close_matches(name, names, n=3, cutoff=0)  # the three closest, however far
    return ('the closest names in %s: %s; params.read lists every parameter the module has and which are live'
            % (where, ', '.join(close)))


@op('params.set')
def params_set(ctx, name, value):
    t = ctx.transport
    module = module_name(ctx.manifest)
    params_dir = sys_module(ctx.manifest) + '/parameters'
    have = t.listdir(params_dir)
    if have is None:
        raise Rtl8814auError('not_found', 'module %s is not loaded (no %s)' % (module, params_dir),
                             hint='load the module; driver.identity shows what is loaded')
    known = [x['name'] for x in ctx.manifest.params['params']]
    if name not in have and name not in known:
        # this SDK's manifest names the parameters only of a module built from it; any other module's own list does
        exact = ctx.live.match() == 'exact'
        raise Rtl8814auError('invalid_argument', 'neither the loaded module nor this SDK\'s manifest has a parameter '
                             '%s; nothing was written' % name,
                             hint=_closest_hint(name, known, 'this SDK\'s manifest') if exact else
                             _closest_hint(name, [n for n in have if n != 'rtw_api'], 'the loaded module'))
    if name not in have:
        raise Rtl8814auError('not_found', 'the loaded module has no parameter %s' % name,
                             hint='params.read lists every parameter it has and which are live')
    # a module without rtw_api never gets here: the catalog's x-requires ({"api": ">=1.0"}) refused it (unsupported)
    if ctx.live.match() != 'exact':
        raise Rtl8814auError('drift', 'the module was built from API %s and this SDK carries the manifest of %s: '
                             'which parameters a module reads after load is a fact of the tree it was built from, so '
                             'this SDK cannot vouch for %s; nothing was written'
                             % (ctx.live.module()['rtw_api'], ctx.manifest.rtw_api, name),
                             hint='use the SDK of the module\'s tree (manifest.get and driver.identity show both '
                                  'ids), or ' + _load_time_hint(module, name, value))
    p = dict((x['name'], x) for x in ctx.manifest.params['params']).get(name)
    if p is None:
        raise Rtl8814auError('invalid_argument', 'the module has a parameter %s that this SDK\'s manifest does not '
                             'know, so whether it is read after load cannot be known; nothing was written' % name,
                             hint=_closest_hint(name, known, 'this SDK\'s manifest'))
    # the module is loaded, and a loaded module no longer reads these: the state (loaded) is what refuses them
    if not p['live']:
        raise Rtl8814auError('wrong_state', '%s is read at load only and the module is loaded: a write would change '
                             'nothing the driver does; nothing was written' % name,
                             hint=_load_time_hint(module, name, value))
    if not int(p['perm'], 8) & 0o200:
        raise Rtl8814auError('wrong_state', '%s is read-only (%s) while the module is loaded; nothing was written'
                             % (name, p['perm']),
                             hint='a read-only parameter is set only when the module loads: ' +
                                  _load_time_hint(module, name, value))
    text = _text(module, p, value)
    path = '%s/%s' % (params_dir, name)  # name is one of the module's own parameter files (listed above)
    before = (t.read(path) or '').rstrip('\n')
    if before == text:
        return Result({'name': name, 'value': before, 'requested': text}, changed=False, previous={'value': before})
    ctx.write('sysfs', {'path': path, 'value': text}, lambda: t.write(path, text))
    if ctx.dry_run:
        return Result({'name': name, 'value': before, 'requested': text}, changed=True, previous={'value': before})
    try:
        after = (t.read(path) or '').rstrip('\n')
    except (Rtl8814auError, TransportError) as e:
        # the value is written: never lose `previous` to an error envelope
        return Result({'name': name, 'value': None, 'requested': text}, changed=None, previous={'value': before},
                      warnings=['%s could not be read back after the write (%s); params.read shows it'
                                % (name, e.message)])
    warnings = []
    if after != text:
        warnings.append('%s reads back %r after %r was written: the module stored its own form of the value'
                        % (name, after, text))
    return Result({'name': name, 'value': after, 'requested': text}, changed=after != before,
                  previous={'value': before}, warnings=warnings)
