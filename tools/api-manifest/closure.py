# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Rule C3: the hand-written files of api/ name only what exists.

- api/nl80211.map.json has one row per cfg80211_ops member of api/nl80211.json
  and no other; every command it names, every attribute set (keyed by its
  uAPI enum) and every attribute is in api/vendor/nl80211.names.json; every
  type is one of the map's grammar and every set it refers to exists; every
  cipher suite the driver offers has its IEEE suite selector in `ciphers`.
- api/openrpc.json: every method has every x- field; an nl80211 x-transport
  names a uAPI command and attributes the map types; x-since is not past
  api/api.lock; every x-requires predicate names something the generated
  facts have (a command some cfg80211 op is reached by, an interface type the
  driver sets, a monitor flag the driver reads, a counter, a parameter), or is
  listed in api/pending.json. A pending entry the facts now carry is stale and
  fails, so that file empties as the driver work lands.
- an x-requires cmd is one the kernel can advertise in a wiphy dump's
  SUPPORTED_COMMANDS (nl80211.map.json advertised_commands, the kernel's
  frozen list): the run-time check reads that list, so any other command
  would refuse on every adapter.
- api/openrpc.json's x-gauges and x-regplan name counters and a parameter the
  ops read by name: each is in the facts or listed in api/pending.json (the
  pending entry is then in use); x-regplan names its three roles, each of its
  kind, and its user_hint is a sysfs parameter path some x-transport reads.
- x-preconditions (live per-interface state, checked at call time): the
  method takes an ifname, the iface_type is one the driver sets, and fixed_by
  is a method of the catalog whose iftype parameter can set it.
- a method's errors declare every code the call path can answer for it
  (returnable(): from its privilege, safety, params, preconditions,
  requirements and x-transport), each with its number.
- rule C12: a param bounds its values (minimum, maximum, enum) only as SDK
  policy (x-policy) or as a uAPI enum (x-uapi-enum, equal to the vendored
  names): hardware and regulatory values come from the live adapter.
- no param takes the name of a call option (allow, dry_run, timeout_ms,
  strict): an exported tool carries both in one input object.
- x-params-any-of (a call gives at least one param of each group): every group
  has two or more params, each one an optional param of the method with no
  default.
- api/openrpc.json's x-rtap names, for every key of the Rtap schema, the field
  of api/radiotap.json it is read from ("header" for it_len, "per_chain" for
  the per-chain words), and every field the driver writes is read by a key:
  a new radiotap field in the facts fails until the catalog says where it goes.

Returns (errors, pending entries in use) so the caller can print the latter.
"""
import json
import os
import re
import sys

X_FIELDS = ('x-transport', 'x-privilege', 'x-safety', 'x-idempotent', 'x-requires', 'x-since', 'x-conformance')
SCALARS = ('u8', 'u16', 'u32', 'u64', 's8', 's32', 'flag', 'string', 'binary', 'mac', 'u32-list', 'u32-items',
           'binary-items', 's8-indexed')
REQ_KEYS = ('cmd', 'iftype', 'monitor_flag', 'counter', 'param', 'api')
# the requirements a method with no ifname or adapter param can have: facts of the loaded module itself
MODULE_REQ_KEYS = ('api', 'param')
# the twelve error codes (a frozen set), in the order of their numbers (api/openrpc.json x-error-codes)
CODES = ('not_found', 'not_our_driver', 'permission', 'unsupported', 'invalid_argument', 'busy', 'no_device', 'timeout',
         'drift', 'kernel', 'wrong_state', 'unavailable')
CAPS = ('CAP_NET_ADMIN', 'CAP_NET_RAW')


def returnable(m):
    """The codes the call path itself can answer for method M, from its own fields: every call checks its
    arguments and its deadline; a capability is checked; a write meets strict mode; an interface or adapter
    argument is resolved; a precondition is checked; a module requirement can be unsupported; any read of the
    kernel (a socket, /proc or /sys) on a host that is not Linux is unavailable; any kernel call can fail, and one
    over a socket can find the device gone."""
    kinds = set(t.get('kind') for t in m.get('x-transport', []))
    params = set(p['name'] for p in m.get('params', []))
    out = {'invalid_argument', 'timeout'}
    if m.get('x-privilege') in CAPS + ('root',):
        out.add('permission')
    if m.get('x-safety', 'read') != 'read':
        out.add('drift')
    if params & {'ifname', 'adapter'}:
        out |= {'not_found', 'not_our_driver'}
    if m.get('x-preconditions'):
        out.add('wrong_state')
    if m.get('x-requires'):
        out.add('unsupported')  # only Live.evaluate answers it: a requirement of the loaded module
    if kinds & {'nl80211', 'rtnetlink', 'ethtool', 'packet', 'procfs', 'sysfs'}:
        out.add('unavailable')  # off Linux a socket, procfs or sysfs read cannot run (and an op not built here)
    if 'wpa_ctrl' in kinds:
        out.add('unavailable')  # no daemon listens on the control socket the op names
    if kinds - {'local'}:
        out.add('kernel')
    if kinds & {'nl80211', 'rtnetlink', 'ethtool', 'packet'}:
        out.add('no_device')
    return out


# the options of call(), the CLI and an exported tool's input, beside an op's own params
CALL_OPTIONS = ('allow', 'dry_run', 'timeout_ms', 'strict')


def _names(names, enum):
    return set(n for n, _ in names.get(enum, []))


def _check_map(mp, facts, names, errs):
    members = [o['member'] for o in facts['nl80211']['ops']]
    cmds = _names(names, 'nl80211_commands')
    for m in members:
        if m not in mp.get('ops', {}):
            errs.append('nl80211.map.json: cfg80211 op %s: no row' % m)
    for m, rows in sorted(mp.get('ops', {}).items()):
        if m not in members:
            errs.append('nl80211.map.json: %s is not a member of rtw_cfg80211_ops (api/nl80211.json)' % m)
        for c in rows:
            if c not in cmds:
                errs.append('nl80211.map.json: ops.%s: %s is not a uAPI command' % (m, c))
    sets = mp.get('sets', {})
    for sname, attrs in sorted(sets.items()):
        if sname not in names:
            errs.append('nl80211.map.json: set %s is not a uAPI enum' % sname)
            continue
        known = _names(names, sname)
        for a, t in sorted(attrs.items()):
            if a not in known:
                errs.append('nl80211.map.json: %s: %s is not in enum %s' % (sname, a, sname))
            if t in SCALARS:
                continue
            m = re.fullmatch(r'(nested|list|indexed):(\w+)', t)
            if m:
                if m.group(2) not in sets:
                    errs.append('nl80211.map.json: %s.%s: type %s names set %s, which the map does not type'
                                % (sname, a, t, m.group(2)))
                continue
            m = re.fullmatch(r'(flags|bitmask):(\w+)', t)
            if m:
                if m.group(2) not in names:
                    errs.append('nl80211.map.json: %s.%s: type %s names no uAPI enum' % (sname, a, t))
                continue
            errs.append('nl80211.map.json: %s.%s: type %r is not one of the map grammar' % (sname, a, t))


def _present(kind, value, facts, names, mp):
    """Does the predicate kind=value hold in the facts? (None: the name is not even in the uAPI)."""
    if kind == 'cmd':
        if value not in _names(names, 'nl80211_commands'):
            return None
        return any(value in rows for m, rows in mp.get('ops', {}).items()
                   if m in [o['member'] for o in facts['nl80211']['ops']])
    if kind == 'iftype':
        n = 'NL80211_IFTYPE_' + value.upper()
        if n not in _names(names, 'nl80211_iftype'):
            return None
        sets = [x['name'] for x in facts['nl80211']['interface_modes'] + facts['nl80211']['software_iftypes']
                if x['op'] == 'set']
        return n in sets
    if kind == 'monitor_flag':
        if 'NL80211_MNTR_FLAG_' + value not in _names(names, 'nl80211_mntr_flags'):
            return None
        return value in facts['nl80211']['monitor_flags_read']
    if kind == 'counter':
        return value in [c['name'] for c in facts['counters']['counters']]
    if kind == 'param':
        return value in [p['name'] for p in facts['params']['params']]
    raise KeyError(kind)


# x-regplan: role -> the kind of fact it names (reg.get and reg.set read the driver's channel plan rows and the
# parameter that lets a user's country select the plan under these names)
REGPLAN_ROLES = {'chplan': 'counter', 'country': 'counter', 'user_hint': 'param'}
SYSFS_PARAM = re.compile(r'/parameters/([A-Za-z0-9_]+)')


def _check_regplan(cat, facts, names, mp, pend, errs):
    """x-regplan names each role's counter or parameter once, of the role's kind, in the facts or api/pending.json
    (a pending entry it names is in use); the user_hint parameter is a sysfs path some method's x-transport reads."""
    rp = cat.get('x-regplan')
    if rp is None:
        return
    if not isinstance(rp, dict) or set(rp) != set(REGPLAN_ROLES):
        errs.append('openrpc.json: x-regplan names the roles %s, nothing else (it has %s)'
                    % (', '.join(sorted(REGPLAN_ROLES)), ', '.join(sorted(rp)) if isinstance(rp, dict) else rp))
        return
    for role, kind in sorted(REGPLAN_ROLES.items()):
        e = rp[role]
        if not isinstance(e, dict) or len(e) != 1:
            errs.append('openrpc.json: x-regplan %s is one {"%s": NAME}, not %r' % (role, kind, e))
            continue
        (k, v), = e.items()
        if k != kind:
            errs.append('openrpc.json: x-regplan %s names a %s; the role is a %s' % (role, k, kind))
            continue
        if _present(k, v, facts, names, mp):
            continue
        if (k, v) in pend:
            pend[(k, v)] = True
            continue
        errs.append('openrpc.json: x-regplan %s names %s %s, which is not in the facts and not in api/pending.json'
                    % (role, k, v))
    hint = rp['user_hint'].get('param') if isinstance(rp['user_hint'], dict) else None
    read = set(n for m in cat.get('methods', []) for t in m.get('x-transport', []) if t.get('kind') == 'sysfs'
               for p in t.get('paths', []) for n in SYSFS_PARAM.findall(p))
    if hint is not None and hint not in read:
        errs.append('openrpc.json: x-regplan user_hint %s is no sysfs parameter path of any x-transport (they read %s)'
                    % (hint, ', '.join(sorted(read)) or 'none'))


def _ver(s):
    return tuple(int(x) for x in s.split('.'))


def check(cat, mp, facts, names, pending, lock):
    errs = []
    _check_map(mp, facts, names, errs)
    for c in facts['nl80211'].get('ciphers', []):
        if c['name'] not in mp.get('ciphers', {}):
            errs.append('nl80211.map.json: the driver offers %s and ciphers has no suite selector for it' % c['name'])
        elif c.get('selector') and mp['ciphers'][c['name']] != c['selector']:
            errs.append('nl80211.map.json: ciphers says %s is %s; the driver source defines it as %s'
                        % (c['name'], mp['ciphers'][c['name']], c['selector']))
    pend = {}
    for p in pending.get('pending', []):
        (k, v), = [(k, v) for k, v in p['requires'].items()]
        if k == 'op':
            continue  # rule C4's (an op the SDK does not implement yet)
        pend[(k, v)] = False
    attrs = set(mp.get('sets', {}).get('nl80211_attrs', {}))
    cmds = _names(names, 'nl80211_commands')
    advertised = set(mp.get('advertised_commands', []))
    for c in sorted(advertised - cmds):
        errs.append('nl80211.map.json: advertised_commands names %s, which is not a uAPI command' % c)
    seen = set()
    if not str(cat.get('openrpc', '')).startswith('1.3.'):
        errs.append('openrpc.json: openrpc must be 1.3.x')
    for m in cat.get('methods', []):
        name = m.get('name')
        where = 'openrpc.json: %s' % name
        if name in seen:
            errs.append('%s: defined twice' % where)
        seen.add(name)
        for x in X_FIELDS:
            if x not in m:
                errs.append('%s: no %s' % (where, x))
        for t in m.get('x-transport', []):
            if t.get('kind') != 'nl80211':
                continue
            if t.get('cmd') not in cmds:
                errs.append('%s: x-transport %s is not a uAPI command' % (where, t.get('cmd')))
            for a in t.get('attrs', []):
                if a not in attrs:
                    errs.append('%s: x-transport attribute %s is not typed in nl80211.map.json' % (where, a))
        if 'x-since' in m and _ver(m['x-since']) > _ver(lock):
            errs.append('%s: x-since %s is past api.lock %s' % (where, m['x-since'], lock))
        params = {p['name']: p for p in m.get('params', [])}
        for n in sorted(set(params) & set(CALL_OPTIONS)):
            errs.append('%s: param %s is a call option of call(), the CLI and the tool export; name it otherwise'
                        % (where, n))
        if m.get('x-preconditions') and 'ifname' not in params:
            errs.append('%s: x-preconditions need an ifname parameter (the interface whose state is checked)' % where)
        for pre in m.get('x-preconditions', []):
            _check_precondition(where, pre, cat, facts, names, mp, errs)
        declared = set(e.get('message') for e in m.get('errors', []))
        for code in sorted(returnable(m) - declared):
            errs.append('%s: errors does not declare %s, which the call path can answer for it' % (where, code))
        for e in m.get('errors', []):
            if e.get('message') in CODES and e.get('code') != CODES.index(e['message']) + 1:
                errs.append('%s: error %s is numbered %s, not %d' % (where, e['message'], e.get('code'),
                                                                     CODES.index(e['message']) + 1))
        if m.get('x-safety', 'read') != 'read' and 'x-previous' not in m:
            errs.append('%s: a write op needs x-previous (the shape of the state it replaced)' % where)
        if m.get('x-safety') == 'read' and 'x-previous' in m:
            errs.append('%s: x-previous on a read op' % where)
        if 'file' in m.get('x-effects', []) and 'path' not in params:
            errs.append('%s: x-effects file needs a path param (the file it creates)' % where)
        for pname, p in params.items():
            _bounds(where, pname, p.get('schema', {}), cat.get('components', {}).get('schemas', {}), errs)
        for group in m.get('x-params-any-of', []):
            _check_any_of(where, group, params, errs)
        for r in m.get('x-requires', []):
            keys = [k for k in r if k != 'when']
            if len(keys) != 1 or keys[0] not in REQ_KEYS:
                errs.append('%s: x-requires %r: one of %s (and an optional when)' % (where, r, ', '.join(REQ_KEYS)))
                continue
            kind, value = keys[0], r[keys[0]]
            if 'when' in r:
                w = r['when']
                if 'iface_role' in w:
                    if set(w) != {'iface_role'} or w['iface_role'] not in ('adapter', 'vif') or 'ifname' not in params:
                        errs.append("%s: x-requires when %r: iface_role is adapter or vif, alone, on a method that "
                                    "takes an ifname" % (where, w))
                elif w.get('param') not in params:
                    errs.append("%s: x-requires when names param %r, which the method does not have" % (where, w.get('param')))
                elif set(w) != {'param', 'contains'}:
                    # discovery applies a param `when` through its contains alone (Live.evaluate); without one the
                    # requirement would never be judged
                    errs.append("%s: x-requires when %r: a param when is param and contains, nothing else"
                                % (where, w))
            if kind not in MODULE_REQ_KEYS and not set(params) & {'ifname', 'adapter'}:
                # ops.on_module: such an op is judged with no wiphy, where only the module's own facts can be read
                errs.append("%s: x-requires %s: the method acts on no interface or adapter, so only %s requirements "
                            "can be judged for it" % (where, kind, ' and '.join(MODULE_REQ_KEYS)))
            if kind == 'api':
                if not re.fullmatch(r'>=\d+\.\d+', value):
                    errs.append('%s: x-requires api %r is not >=MAJOR.MINOR' % (where, value))
                continue
            values = [value]
            if isinstance(value, str) and value.startswith('$param:'):
                # the value a call gives is judged against the live module at call time (x-requires is read by
                # discovery), so C3 checks only that the param exists
                if value[len('$param:'):] not in params:
                    errs.append('%s: x-requires %s %s: no such param' % (where, kind, value))
                continue
            if kind == 'cmd' and value not in advertised:
                errs.append("%s: x-requires cmd %s is not advertised in a wiphy dump (nl80211.map.json "
                            "advertised_commands), so no module can be proven to have it" % (where, value))
                continue
            for v in values:
                have = _present(kind, v, facts, names, mp)
                if have:
                    continue
                if (kind, v) in pend:
                    pend[(kind, v)] = True
                    continue
                if have is None:
                    errs.append("%s: x-requires %s %r is not a uAPI name" % (where, kind, v))
                elif kind == 'cmd':
                    errs.append("%s: x-requires cmd %s reaches no cfg80211 op of the driver" % (where, v))
                else:
                    errs.append("%s: x-requires %s %r: not in the facts and not in api/pending.json" % (where, kind, v))
    for role, counter in sorted((cat.get('x-gauges') or {}).items()):
        if _present('counter', counter, facts, names, mp):
            continue
        if ('counter', counter) in pend:
            pend[('counter', counter)] = True
            continue
        errs.append('openrpc.json: x-gauges %s names counter %s, which is not in the facts and not in api/pending.json'
                    % (role, counter))
    _check_regplan(cat, facts, names, mp, pend, errs)
    for key, sch in sorted(cat.get('components', {}).get('schemas', {}).items()):
        enum = sch.get('x-uapi-enum') if isinstance(sch, dict) else None
        if enum is None:
            continue
        if enum not in names:
            errs.append('openrpc.json: %s names x-uapi-enum %s, which the vendored names do not have' % (key, enum))
        elif sch.get('enum') != uapi_words(names, enum):
            errs.append('openrpc.json: %s is not the vendored %s (%s)' % (key, enum, ', '.join(uapi_words(names, enum))))
    errs.extend(_result_twins(cat))
    for (k, v), used in sorted(pend.items()):
        if _present(k, v, facts, names, mp):
            errs.append('pending.json: %s %s is stale: the facts carry it now; remove the entry' % (k, v))
        elif not used:
            errs.append('pending.json: %s %s is pending but no method requires it' % (k, v))
    listed = ['%s %s' % kv for kv, used in sorted(pend.items()) if used]
    return errs, listed


UNKNOWN_WORD = {'type': 'string', 'pattern': '^unknown:[0-9]+$'}
_REF = '#/components/schemas/'


def _refs(schema, comps, seen, inline):
    """Collect into SEEN the component names SCHEMA reaches through $ref (transitively, each once) and into INLINE
    the uAPI enums written inline (not as a component's own body) by SCHEMA or by a component it reaches."""
    if isinstance(schema, dict):
        ref = schema.get('$ref', '')
        if ref.startswith(_REF) and ref[len(_REF):] not in seen:
            key = ref[len(_REF):]
            seen.add(key)
            body = comps.get(key)
            if isinstance(body, dict):
                for v in body.values():
                    _refs(v, comps, seen, inline)
        if 'x-uapi-enum' in schema:
            inline.add(schema['x-uapi-enum'])
        for k, v in schema.items():
            if k != '$ref':
                _refs(v, comps, seen, inline)
    elif isinstance(schema, list):
        for v in schema:
            _refs(v, comps, seen, inline)


def _result_twins(cat):
    """Rule C3, the result side of a closed uAPI enum: the kernel may send a value newer than the vendored names, so
    every x-uapi-enum component X has a twin XResult = anyOf [X, unknown:<N>], a result (and x-previous) reaches X
    only through that twin, and no param takes a twin (a caller names only the words the enum has)."""
    comps = cat.get('components', {}).get('schemas', {})
    enums = sorted(k for k, v in comps.items() if isinstance(v, dict) and 'x-uapi-enum' in v)
    twins = dict(('%sResult' % k, k) for k in enums)
    errs = []
    for x in enums:
        t = comps.get(x + 'Result')
        if t is None:
            errs.append('openrpc.json: %s has no result twin %sResult (anyOf [%s, unknown:<N>])' % (x, x, x))
        elif not isinstance(t, dict) or t.get('anyOf') != [{'$ref': _REF + x}, UNKNOWN_WORD] or \
                set(t) - {'anyOf', 'description'}:
            errs.append('openrpc.json: %sResult is not the result twin of %s: anyOf [{"$ref": %s}, %s] (and a '
                        'description) only' % (x, x, x, UNKNOWN_WORD))
    # what a twin itself reaches is the closed enum, by design: walk through twins without entering them
    walk = dict((k, v) for k, v in comps.items() if k not in twins)
    for m in cat.get('methods', []):
        name = m.get('name')
        for where, sch in (('the result', (m.get('result') or {}).get('schema')), ('x-previous', m.get('x-previous'))):
            if sch is None:
                continue
            seen, inline = set(), set()
            _refs(sch, walk, seen, inline)
            of = dict((comps[k]['x-uapi-enum'], k) for k in enums)
            for d in sorted((seen & set(enums)) | set(of[e] for e in inline if e in of)):
                errs.append('%s: %s reads the uAPI enum %s directly: reference %sResult, so a value newer than the '
                            'vendored names reads unknown:<N>' % (name, where, d, d))
            for e in sorted(inline - set(of)):
                errs.append('%s: %s writes the uAPI enum %s inline: make it a component with its Result twin'
                            % (name, where, e))
        for p in m.get('params', []):
            seen = set()
            _refs(p.get('schema'), comps, seen, set())
            for t in sorted(seen & set(twins)):
                errs.append('%s: param %s takes %s: a param names a word of %s, never unknown:<N>'
                            % (name, p.get('name'), t, twins[t]))
    return errs


def advertised_source(mp, names_source):
    """advertised_commands is read from the kernel's nl80211.c by advertised.py, of the tag the vendored uAPI names
    are from (NAMES_SOURCE, api/vendor/nl80211.names.json source); advertised_source says which file."""
    src = mp.get('advertised_source')
    if not isinstance(src, dict) or set(src) != {'file', 'tag', 'sha256'} or src['file'] != 'net/wireless/nl80211.c' \
            or not re.fullmatch(r'[0-9a-f]{64}', str(src['sha256'])):
        return ['nl80211.map.json: advertised_commands has no advertised_source {file: net/wireless/nl80211.c, tag, '
                'sha256}: write both with tools/api-manifest/advertised.py']
    if src['tag'] != names_source.get('tag'):
        return ['nl80211.map.json: advertised_source is %s, the vendored uAPI names are %s: read both from one kernel'
                % (src['tag'], names_source.get('tag'))]
    return []


def uapi_words(names, enum):
    """The values of uAPI ENUM as the catalog writes them: lowercase, the enum's common prefix stripped, its
    sentinels (__*, NUM_*, *_MAX, *_AFTER_LAST) left out."""
    vals = [n for n, _ in names.get(enum, []) if not n.startswith(('__', 'NUM_'))
            and not n.endswith(('_MAX', '_AFTER_LAST'))]
    if not vals:
        return []
    pre = vals[0]
    for v in vals[1:]:
        while not v.startswith(pre):
            pre = pre[:-1]
    pre = pre[:pre.rfind('_') + 1]
    return [v[len(pre):].lower() for v in vals]


def _bounds(where, pname, schema, comps, errs, seen=()):
    """Rule C12: a param schema bounds its values (minimum, maximum, enum) only as SDK policy (x-policy) or as a
    uAPI enum (x-uapi-enum); any other bound is a hand copy of what the live adapter or the facts report."""
    if not isinstance(schema, dict):
        return
    ref = schema.get('$ref', '')
    if ref.startswith('#/components/schemas/'):
        key = ref.split('/')[-1]
        if key in seen:
            return
        _bounds(where, pname, comps.get(key, {}), comps, errs, seen + (key,))
    allowed = 'x-policy' in schema or ('x-uapi-enum' in schema and not ({'minimum', 'maximum'} & set(schema)))
    if not allowed and {'minimum', 'maximum', 'enum'} & set(schema):
        errs.append('%s: param %s bounds its values by hand (%s): take them from the live adapter or the facts, '
                    'or mark an SDK limit x-policy' % (where, pname, ', '.join(sorted({'minimum', 'maximum', 'enum'}
                                                                                    & set(schema)))))
    if 'items' in schema:
        _bounds(where, pname, schema['items'], comps, errs, seen)
    for v in (schema.get('properties') or {}).values():
        _bounds(where, pname, v, comps, errs, seen)
    for v in schema.get('anyOf') or []:
        _bounds(where, pname, v, comps, errs, seen)


def _check_any_of(where, group, params, errs):
    """An x-params-any-of group: two or more optional params of the method; a call gives at least one of them."""
    if len(group) < 2:
        errs.append('%s: x-params-any-of group [%s] needs two or more params' % (where, ', '.join(group)))
    for name in group:
        if name not in params:
            errs.append('%s: x-params-any-of names %s, which the method does not have' % (where, name))
        elif params[name].get('required'):
            errs.append('%s: x-params-any-of names %s, which is required anyway' % (where, name))
        elif 'default' in params[name].get('schema', {}):
            errs.append('%s: x-params-any-of names %s, which has a default (a default never satisfies a group)'
                        % (where, name))


def _check_precondition(where, pre, cat, facts, names, mp, errs):
    """An x-preconditions entry: an interface type the driver sets, fixed by a method that takes that iftype; or
    up_ifaces monitors_only, or link up (the interface itself is up), each fixed by link.set_state (a link up or
    down is what changes it). Only the values the call path (ops.py) checks are accepted."""
    kinds = [k for k in ('iface_type', 'up_ifaces', 'link') if k in pre]
    if len(kinds) != 1:
        errs.append('%s: an x-preconditions entry names exactly one of iface_type, up_ifaces, link' % where)
        return
    for kind, value in (('up_ifaces', 'monitors_only'), ('link', 'up')):
        if kinds != [kind]:
            continue
        if pre[kind] != value:
            errs.append('%s: x-preconditions %s %s: the call path checks %s only' % (where, kind, pre[kind], value))
        if not any(x.get('name') == pre.get('fixed_by') == 'link.set_state' for x in cat.get('methods', [])):
            errs.append('%s: x-preconditions %s is fixed_by link.set_state, a method of the catalog'
                        % (where, kind if kind == 'up_ifaces' else 'link up'))
        return
    want = pre.get('iface_type')
    if not _present('iftype', want, facts, names, mp):
        errs.append('%s: x-preconditions iface_type %s is not a type the driver sets' % (where, want))
    fix = [x for x in cat.get('methods', []) if x.get('name') == pre.get('fixed_by')]
    if not fix:
        errs.append('%s: x-preconditions fixed_by %s is not a method of the catalog' % (where, pre.get('fixed_by')))
        return
    p = [x for x in fix[0].get('params', []) if x['name'] == 'iftype']
    sch = p[0].get('schema', {}) if p else {}
    ref = sch.get('$ref', '')
    if ref.startswith('#/components/schemas/'):
        sch = cat.get('components', {}).get('schemas', {}).get(ref.split('/')[-1], {})
    if not p or want not in sch.get('enum', []):
        errs.append('%s: x-preconditions fixed_by %s cannot set iftype %s' % (where, fix[0]['name'], want))


# Bits that say what the next presence word is, not fields. The vendor namespace (the quality block a user can ask
# the driver for, radiotap.json rx.vendor) is among them for now: the SDK's parser refuses a header that has one
# and names the frame with rtap_error vendor_namespace, so no Rtap key reads it. A key that reads the block takes
# it off this list.
RTAP_SKIP = ('ext', 'namespace', 'vendor_namespace')


def check_rtap(cat, radiotap):
    """x-rtap against the Rtap schema's keys and the RX fields of api/radiotap.json, both ways."""
    errs = []
    xr = cat.get('x-rtap')
    if not isinstance(xr, dict):
        return ['openrpc.json: no x-rtap (Rtap key -> radiotap field)']
    keys = set(cat.get('components', {}).get('schemas', {}).get('Rtap', {}).get('properties', {}))
    fields = radiotap.get('rx', {}).get('fields', [])
    common = set(f['field'] for f in fields if f.get('word') == 'common' and f['field'] not in RTAP_SKIP)
    per_chain = any(f.get('word') == 'per_chain' for f in fields)
    for k in sorted(keys - set(xr)):
        errs.append('openrpc.json: Rtap key %s has no x-rtap field' % k)
    for k in sorted(set(xr) - keys):
        errs.append('openrpc.json: x-rtap %s is not a key of the Rtap schema' % k)
    for k, f in sorted(xr.items()):
        if f == 'header' or f in common or (f == 'per_chain' and per_chain):
            continue
        errs.append('openrpc.json: x-rtap %s reads %r, which api/radiotap.json does not write' % (k, f))
    read = set(xr.values())
    for f in sorted(common - read):
        errs.append('api/radiotap.json: the driver writes %s and no Rtap key reads it (x-rtap)' % f)
    if per_chain and 'per_chain' not in read:
        errs.append('api/radiotap.json: the driver writes per_chain words and no Rtap key reads them (x-rtap)')
    return errs


def _load(root, rel):
    with open(os.path.join(root, rel), encoding='utf-8') as f:
        return json.load(f)


def main(argv=None):
    root = (argv or sys.argv[1:] or ['.'])[0]
    facts = {'nl80211': _load(root, 'api/nl80211.json'), 'counters': _load(root, 'api/counters.json'),
             'params': _load(root, 'api/params.json')}
    cat = _load(root, 'api/openrpc.json')
    mp, names = _load(root, 'api/nl80211.map.json'), _load(root, 'api/vendor/nl80211.names.json')
    errs, listed = check(cat, mp, facts, names['enums'], _load(root, 'api/pending.json'),
                         _load(root, 'api/api.lock')['api'])
    errs += advertised_source(mp, names['source'])
    errs += check_rtap(cat, _load(root, 'api/radiotap.json'))
    for e in errs:
        print(e)
    if errs:
        return 1
    print('api-manifest: catalog and map closed over the facts%s'
          % ('; pending: ' + ', '.join(listed) if listed else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main())
