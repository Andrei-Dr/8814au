#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The object API of the SDK, generated from the catalog: python/src/rtl8814au/_objects.py.

Every method of api/openrpc.json that the SDK implements becomes a typed Python method, bound by one rule (no
per-op table):

- Subject: an op with a parameter `ifname` belongs to Interface, or to Monitor when its group is `monitor`; an op
  with a parameter `adapter` (required or not) belongs to Adapter. The subject object supplies that parameter.
- An op of the subject's home group (Interface: iface, Monitor: monitor, Adapter: adapter) is a method named by
  the op's verb (iface.set_channel -> Interface.set_channel). An op of another group sits under an attribute named
  by its group (counters.read -> Interface.counters.read). Interface.monitor is the Monitor of that interface.
- Every op is also on Client under its group, taking every parameter (client.iface.set_channel(ifname, freq)).
- A verb that is a Python keyword gets a trailing underscore (iface.del -> del_).
- Required parameters are positional, in catalog order; optional ones are keyword-only with the catalog's default
  (None when it has none). Every method takes timeout_ms (None: the client's); a non-read op, or a read that has
  x-effects (a monitor.capture writes its file), takes dry_run; a disruptive, transmit or persistent op takes
  allow. These are the call options of call(), whose names rule C3 keeps off every param.
- A method listed in api/pending.json (catalog ahead of its code) is not generated, as the tool export does not
  offer it; it appears when its op lands and the entry goes.
- Each method only calls Namespace._run(op, args, ...) of rtl8814au.objects, which goes through Caller.call: the
  layer holds no op logic. One Rtl8814auError subclass per x-error-code, named CamelCase(code).

Anything the rule cannot map cleanly fails closed (ObjGenError): a parameter named like a call option, `self`, or
not a Python identifier; an optional parameter with no default that admits null (None means "not given"); a group
that is a Python keyword; one name used twice on a class or in the module (classes, error classes, imports); a
result that is not an object; an unresolved $ref; a precondition kind with no text; an example without a required
parameter; output that does not compile. Standard library only; Python 3.9-safe (the GNU gate). The output is
plain string assembly in catalog order, so it is byte-identical on every Python.

  objgen.py [--root ROOT] --write | --check
"""
import argparse
import json
import keyword
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from closure import CALL_OPTIONS as OPTIONS  # noqa: E402  (rule C3 keeps param names off them)
import schematext  # noqa: E402  (who decides a value: the same phrase as docs/API.md)

OUT = os.path.join('python', 'src', 'rtl8814au', '_objects.py')
CATALOG = os.path.join('api', 'openrpc.json')
PENDING = os.path.join('api', 'pending.json')
REF = schematext.REF
GUARDED = ('disruptive', 'transmit', 'persistent')
# subject class -> (subject parameter, home group); checked in this order
SUBJECTS = (('Monitor', 'ifname', 'monitor'), ('Interface', 'ifname', 'iface'), ('Adapter', 'adapter', 'adapter'))
# names a class has besides its generated members (rtl8814au.objects defines them)
FIXED = {
    'Client': ('call', 'caller', 'adapters', 'interfaces', 'options'),
    'Interface': ('ifname', 'client', 'monitor'),
    'Monitor': ('ifname', 'client', 'interface'),
    'Adapter': ('ref', 'client', 'interfaces'),
}
# the names the generated module imports or defines besides its classes
MODULE_NAMES = ('annotations', 'Any', 'Literal', 'Rtl8814auError', 'AdapterBase', 'ClientBase', 'InterfaceBase',
                'MonitorBase', 'Namespace', 'Reply', 'ERRORS', 'BINDINGS')
SUBJECT_DOC = {
    'Interface': 'A network interface of this driver, by name (Interface(\'wlan0\')): the ops that take an ifname.',
    'Monitor': 'The monitor-mode ops of one interface (Monitor(\'mon0\'), or Interface(\'mon0\').monitor).',
    'Adapter': 'An adapter (wiphy) of this driver, by its phy name or any of its interface names (Adapter(\'phy0\')).',
}
HEADER = ('# SPDX-License-Identifier: MIT\n'
          '# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors\n'
          '# Generated from api/openrpc.json by tools/api-manifest/objgen.py --write; rule C11 of make check compares '
          'it. Do not edit.\n')


class ObjGenError(Exception):
    pass


def camel(word):
    return ''.join(x[:1].upper() + x[1:] for x in word.split('_'))


def resolve(s, comp):
    try:
        return schematext.resolve(s, comp)
    except schematext.SchemaTextError as e:
        raise ObjGenError(str(e))


def admits_null(s, comp):
    s = resolve(s, comp)
    t = s.get('type')
    if t == 'null' or (isinstance(t, list) and 'null' in t):
        return True
    if None in s.get('enum', ()):
        return True
    return any(admits_null(a, comp) for a in s.get('anyOf', ()))


def lit(v):
    """V (a JSON value) as Python source; lists as tuples so that no default is mutable."""
    if v is None or isinstance(v, (bool, int, float, str)):
        return repr(v)
    if isinstance(v, list):
        if len(v) == 1:
            return '(%s,)' % lit(v[0])
        return '(' + ', '.join(lit(x) for x in v) + ')'
    if isinstance(v, dict):
        return '{' + ', '.join('%s: %s' % (lit(k), lit(x)) for k, x in v.items()) + '}'
    raise ObjGenError('no literal for %r' % (v,))


def pyval(v):
    """V as Python source for a call example (lists stay lists)."""
    if isinstance(v, list):
        return '[' + ', '.join(pyval(x) for x in v) + ']'
    if isinstance(v, dict):
        return '{' + ', '.join('%s: %s' % (pyval(k), pyval(x)) for k, x in v.items()) + '}'
    return lit(v)


ANN = {'string': 'str', 'integer': 'int', 'number': 'float', 'boolean': 'bool', 'null': 'None', 'object': 'dict'}


def annotation(s, comp):
    s = resolve(s, comp)
    if 'anyOf' in s:
        return _union([annotation(a, comp) for a in s['anyOf']])
    if 'enum' in s:
        return _union(['Literal[%s]' % ', '.join(lit(e) for e in s['enum'] if e is not None)] +
                      (['None'] if None in s['enum'] else []))
    t = s.get('type')
    if t is None:
        return 'Any'
    out = []
    for x in (t if isinstance(t, list) else [t]):
        if x == 'array':
            item = annotation(s['items'], comp) if 'items' in s else 'Any'
            out.append('list[%s] | tuple[%s, ...]' % (item, item))
        elif x in ANN:
            out.append(ANN[x])
        else:
            raise ObjGenError('no annotation for type %r' % x)
    return _union(out)


def _union(parts):
    out = []
    for x in parts:
        for y in x.split(' | '):
            if y not in out:
                out.append(y)
    if 'None' in out:
        out = [x for x in out if x != 'None'] + ['None']
    return ' | '.join(out)


def schema_text(s, comp):
    """A short reading of a parameter schema: its component name and description, then its shape."""
    words = []
    if '$ref' in s:
        name = s['$ref'][len(REF):]
        target = resolve(s, comp)
        words.append(name + (': ' + target['description'].rstrip('.') if target.get('description') else ''))
        s = target
    shape = []
    values = '' if s.get('type') == 'array' else schematext.values_text(s, comp)
    if values and 'x-live' not in s:  # an SDK bound or a uAPI enum: the phrase carries the values themselves
        if s.get('type'):
            shape.append('/'.join(s['type']) if isinstance(s['type'], list) else s['type'])
        shape.append(values)
    elif 'enum' in s:
        shape.append('one of ' + ', '.join(json.dumps(e) for e in s['enum']))
    else:
        t = s.get('type')
        if t:
            shape.append('/'.join(t) if isinstance(t, list) else t)
        lo, hi = s.get('minimum'), s.get('maximum')
        if lo is not None or hi is not None:
            rng = '%s..%s' % (lo, hi) if lo is not None and hi is not None else \
                ('>= %s' % lo if lo is not None else '<= %s' % hi)
            shape[-1:] = [(shape[-1] + ' ' if shape else '') + rng]
        if 'items' in s:
            shape.append('of ' + schema_text(s['items'], comp).rstrip('.'))
        if values:
            shape.append(values)
    if 'default' in s:
        shape.append('default %s' % json.dumps(s['default']))
    text = ', '.join(words + ['; '.join(shape)] if shape else words)
    return text + '.' if text else ''


def precondition_text(op, pre, error='WrongState'):
    """What a precondition of the catalog asks, in words; a kind with no text fails closed."""
    if 'iface_type' in pre:
        return ('Needs a %s interface now, else %s with nothing sent (fix it with %s).'
                % (pre['iface_type'], error, pre['fixed_by']))
    if pre.get('up_ifaces') == 'monitors_only':
        return ('Needs at least one interface of the adapter up and every up one a monitor, else %s with nothing '
                'sent (fix it with %s).' % (error, pre['fixed_by']))
    if pre.get('link') == 'up':
        return ('Needs the interface itself up, else %s with nothing sent (fix it with %s).'
                % (error, pre['fixed_by']))
    raise ObjGenError('%s: precondition %s has no text in objgen.py' % (op, json.dumps(pre, sort_keys=True)))


def pending_ops(pending):
    return [x['requires']['op'] for x in (pending or {}).get('pending', []) if 'op' in x.get('requires', {})]


def binding(cat):
    """One dict per catalog method, in catalog order: op, group, verb, subject (class name or None), subject_param,
    namespace (group attribute on the subject, or None for a direct method), method (Python name), params,
    positional and keyword (the subject's view), client_positional and client_keyword, options."""
    comp = cat['components']['schemas']
    out = []
    for meth in cat['methods']:
        op = meth['name']
        if op.count('.') != 1 or not all(x.isidentifier() for x in op.split('.')):
            raise ObjGenError('%s: an op name is <group>.<verb>' % op)
        group, verb = op.split('.')
        if keyword.iskeyword(group):
            raise ObjGenError('%s: the group %r is a Python keyword' % (op, group))
        names = [x['name'] for x in meth['params']]
        for x in meth['params']:
            n = x['name']
            if n in OPTIONS:
                raise ObjGenError('%s: param %r is a call option (%s)' % (op, n, ', '.join(OPTIONS)))
            if not n.isidentifier() or keyword.iskeyword(n) or n == 'self':
                raise ObjGenError('%s: param %r is not a Python identifier a method can take' % (op, n))
            resolve(x['schema'], comp)
            if not x.get('required') and 'default' not in x['schema'] and \
                    'default' not in resolve(x['schema'], comp) and admits_null(x['schema'], comp):
                raise ObjGenError('%s: optional param %r has no default and admits null' % (op, n))
        res = resolve(meth['result']['schema'], comp)
        if res.get('type') != 'object':
            raise ObjGenError('%s: the result is not an object' % op)
        for pre in meth.get('x-preconditions', []):
            precondition_text(op, pre)
        subject, sparam = None, None
        for cls, param, home in SUBJECTS:
            if param in names and (cls != 'Monitor' or group == home):
                subject, sparam = cls, param
                break
        home = dict((c, h) for c, _, h in SUBJECTS).get(subject)
        method = verb + '_' if keyword.iskeyword(verb) else verb
        params = meth['params']
        rest = [x for x in params if x['name'] != sparam]
        safety = meth['x-safety']
        out.append({
            'op': op, 'group': group, 'verb': verb, 'subject': subject, 'subject_param': sparam,
            'namespace': None if subject is None or group == home else group, 'method': method,
            'params': params,
            'positional': [x for x in rest if x.get('required')],
            'keyword': [x for x in rest if not x.get('required')],
            'client_positional': [x for x in params if x.get('required')],
            'client_keyword': [x for x in params if not x.get('required')],
            'options': (['dry_run'] if safety != 'read' or meth.get('x-effects') else []) +
                       (['allow'] if safety in GUARDED else []) + ['timeout_ms'],
            'meth': meth,
        })
    return out


def _check_names(binds, codes):
    """Each class: fixed names, direct methods and namespace attributes all distinct; the module: every class
    name (namespaces, subjects, error classes) distinct and none an imported or module-level name."""
    seen = {}

    def claim(cls, name, what):
        key = (cls, name)
        if key in seen and seen[key] != what:
            raise ObjGenError('%s: %r is both %s and %s' % (cls, name, seen[key], what))
        seen[key] = what

    for cls, names in FIXED.items():
        for n in names:
            claim(cls, n, 'a fixed member')
    for n in MODULE_NAMES:
        claim('the module', n, 'a name it imports or defines')
    for cls in ('Client',) + tuple(c for c, _, _ in SUBJECTS):
        claim('the module', cls, 'class %s' % cls)
    for code, cls, _ in codes:
        claim('the module', cls, 'the error class of %s' % code)
    for b in binds:
        claim('Client', b['group'], 'the namespace of group %s' % b['group'])
        claim('the module', 'Client' + camel(b['group']), 'class Client%s' % camel(b['group']))
        claim('Client' + camel(b['group']), b['method'], 'op %s' % b['op'])
        if b['subject'] is None:
            continue
        if b['namespace'] is None:
            claim(b['subject'], b['method'], 'op %s' % b['op'])
        else:
            claim(b['subject'], b['namespace'], 'the namespace of group %s' % b['namespace'])
            cname = b['subject'] + camel(b['namespace'])
            claim('the module', cname, 'class %s' % cname)
            claim(cname, b['method'], 'op %s' % b['op'])


def _codes(cat):
    out = []
    for code, v in cat.get('x-error-codes', {}).items():
        if not (code.isidentifier() and code == code.lower() and not code.startswith('_')):
            raise ObjGenError('error code %r is not a lowercase identifier word' % code)
        if isinstance(v, dict):
            doc = v.get('meaning', '').rstrip('.') + '.' + (' Hint: ' + v['hint'] if v.get('hint') else '')
        else:
            doc = str(v).rstrip('.') + '.'
        out.append((code, camel(code), doc))
    return out


def _doc_escape(text):
    return text.replace('\\', '\\\\').replace('"', '\\"')


def _signature(b, client, comp=None, typed=True):
    pos = b['client_positional'] if client else b['positional']
    kw = b['client_keyword'] if client else b['keyword']
    comp = b['comp'] if comp is None else comp
    parts = ['self'] if typed else []
    for x in pos:
        parts.append('%s: %s' % (x['name'], annotation(x['schema'], comp)) if typed else x['name'])
    star = []
    for x in kw:
        s = x['schema']
        d = s['default'] if 'default' in s else resolve(s, comp).get('default')
        has = 'default' in s or 'default' in resolve(s, comp)
        ann = annotation(s, comp)
        if not has and not ann.endswith('None'):
            ann += ' | None'
        star.append(('%s: %s = %s' % (x['name'], ann, lit(d) if has else 'None')) if typed else
                    '%s=%s' % (x['name'], lit(d) if has else 'None'))
    if 'dry_run' in b['options']:
        star.append('dry_run: bool = False' if typed else 'dry_run=False')
    if 'allow' in b['options']:
        star.append('allow: str | list[str] | tuple[str, ...] = ()' if typed else 'allow=()')
    if 'timeout_ms' in b['options']:
        star.append('timeout_ms: int | None = None' if typed else 'timeout_ms=None')
    if star:
        parts.append('*')
        parts.extend(star)
    return ', '.join(parts)


def call_form(b, comp, client=False):
    """How a person writes the call of binding B, untyped: Interface(ifname).set_channel(freq, *, width=20, ...),
    or for the client mirror (and an op with no subject) client().iface.set_channel(ifname, freq, *, ...)."""
    if client or b['subject'] is None:
        head = 'client().%s.%s' % (b['group'], b['method'])
        client = True
    else:
        head = '%s(%s)%s.%s' % (b['subject'], b['subject_param'], '.' + b['namespace'] if b['namespace'] else '',
                                b['method'])
    return '%s(%s)' % (head, _signature(b, client, comp, typed=False))


def _call(b, client):
    args = []
    for x in b['params']:
        n = x['name']
        if not client and n == b['subject_param']:
            args.append("'%s': self._subject" % n)
        else:
            args.append("'%s': %s" % (n, n))
    text = "return self._run('%s', {%s}" % (b['op'], ', '.join(args))
    for o in b['options']:
        text += ', %s=%s' % (o, o)
    return text + ')'


def _example(b, ex, client):
    vals = dict((x['name'], x['value']) for x in ex.get('params', []))
    for x in b['client_positional']:
        if x['name'] not in vals:
            raise ObjGenError('%s: example %r lacks the required param %r' % (b['op'], ex.get('name'), x['name']))
    if b['subject'] is None or b['subject_param'] not in vals:
        client = True
    pos = b['client_positional'] if client else b['positional']
    kw = b['client_keyword'] if client else b['keyword']
    args = [pyval(vals[x['name']]) for x in pos]
    args += ['%s=%s' % (x['name'], pyval(vals[x['name']])) for x in kw if x['name'] in vals]
    if client:
        head = 'rtl8814au.client().%s.%s' % (b['group'], b['method'])
    else:
        head = '%s(%s)' % (b['subject'], pyval(vals[b['subject_param']]))
        head += ('.%s' % b['namespace'] if b['namespace'] else '') + '.' + b['method']
    safety = b['meth']['x-safety']
    if safety in GUARDED:
        args.append('allow=%r' % safety)
    line = '%s: %s(%s)' % (ex.get('name', 'example'), head, ', '.join(args))
    if 'x-error' in ex:
        err = ex['x-error']
        res = 'raises %s' % camel(err['code']) + (' (hint: %s)' % err['hint'] if err.get('hint') else '')
    else:
        res = pyval(ex.get('result', {}).get('value'))
    return '            %s\n                -> %s\n' % (_doc_escape(line), _doc_escape(res))


def _raises(b, codes):
    """The error classes a call may raise: those the op declares, then those the call path adds to any op of its
    kind (an argument check for every op, a deadline for every op, the privilege check, strict mode for a write)."""
    meth = b['meth']
    meaning = dict((c, d.split(' Hint: ')[0].rstrip('.')) for c, _, d in codes)
    declared = [e['message'] for e in meth.get('errors', []) if e.get('message') in meaning]
    path = ['invalid_argument', 'timeout']
    if meth['x-privilege'] != 'none':
        path.append('permission')
    if meth['x-safety'] != 'read':
        path.append('drift')
    lines = ['    %s: %s' % (camel(c), _doc_escape(meaning[c])) for c in declared]
    lines += ['    %s: %s (any op of this kind)' % (camel(c), _doc_escape(meaning[c]))
              for c in path if c in meaning and c not in declared]
    return lines


def _docstring(b, codes, client):
    meth, comp = b['meth'], b['comp']
    lines = [_doc_escape(meth['summary'].strip()), '']
    head = 'Op %s. Safety: %s. Privilege: %s. Idempotent: %s.' % (
        b['op'], meth['x-safety'], meth['x-privilege'], 'yes' if meth['x-idempotent'] else 'no')
    for pre in meth.get('x-preconditions', []):
        head += ' ' + precondition_text(b['op'], pre)
    lines.append(_doc_escape(head))
    shown = (b['client_positional'] + b['client_keyword']) if client else (b['positional'] + b['keyword'])
    opts = b['options']
    lines += ['', 'Args:']
    for x in shown:
        text = ((x.get('description', '').rstrip('.') + '. ') if x.get('description') else '')
        lines.append('    %s: %s' % (x['name'], _doc_escape((text + schema_text(x['schema'], comp)).strip())))
    if 'dry_run' in opts:
        lines.append('    dry_run: return the requests it would send (Reply.would_send) and send none.')
    if 'allow' in opts:
        lines.append("    allow: %r, or the op refuses with InvalidArgument and sends nothing (a dry run needs "
                     "none)." % meth['x-safety'])
    lines.append('    timeout_ms: stop the op once it has run this long (None: the client\'s timeout_ms).')
    rname = meth['result']['schema'].get('$ref', '')[len(REF):] or meth['result']['name']
    lines += ['', 'Returns:', '    Reply: the result (schema %s; describe %s shows it)%s.' % (
        rname, b['op'], ', with .changed and .previous' if meth['x-safety'] != 'read' else '')]
    raises = _raises(b, codes)
    if raises:
        lines += ['', 'Raises:'] + raises
    body = '        """' + '\n'.join(('        ' + x) if x else '' for x in lines).lstrip()
    exs = meth.get('examples', [])
    if exs:
        body += '\n\n        Examples:\n' + ''.join(_example(b, ex, client) for ex in exs)
        return body + '        """\n'
    return body + '\n        """\n'


def _method(b, codes, client):
    return ('    def %s(%s) -> Reply:\n%s        %s\n' % (
        b['method'], _signature(b, client), _docstring(b, codes, client), _call(b, client)))


def render(cat, pending=None):
    """The text of _objects.py for catalog CAT; the ops PENDING (api/pending.json) lists are left out."""
    comp = cat['components']['schemas']
    held = pending_ops(pending)
    codes = _codes(cat)
    binds = [b for b in binding(cat) if b['op'] not in held]
    for b in binds:
        b['comp'] = comp
    _check_names(binds, codes)
    groups = []
    for b in binds:
        if b['group'] not in groups:
            groups.append(b['group'])
    out = [HEADER, '"""The object API of rtl8814au, generated from the catalog (see tools/api-manifest/objgen.py for the '
           'rule).\n\nClient mirrors every op under its group; Interface, Monitor and Adapter bind the ops that take '
           'their\nsubject. Every method goes through Caller.call (rtl8814au.objects); none holds op logic.\n"""\n',
           'from __future__ import annotations\n\n',
           'from typing import Any, Literal  # noqa: F401\n\n',
           'from .errors import Rtl8814auError\n',
           'from .objects import AdapterBase, ClientBase, InterfaceBase, MonitorBase, Namespace, Reply\n']
    for code, cls, doc in codes:
        out.append('\n\nclass %s(Rtl8814auError):\n    """%s"""\n\n    code = %r\n\n'
                   '    def __init__(self, message, **fields):\n'
                   '        Rtl8814auError.__init__(self, %r, message, **fields)\n' % (cls, _doc_escape(doc), code, code))
    out.append('\n\nERRORS = {%s}\n' % ', '.join('%r: %s' % (c, k) for c, k, _ in codes))

    def ns_class(name, doc, members, client):
        text = '\n\nclass %s(Namespace):\n    """%s"""\n' % (name, doc)
        for b in members:
            text += '\n' + _method(b, codes, client)
        return text

    for g in groups:
        out.append(ns_class('Client' + camel(g), 'The %s ops, every parameter explicit.' % g,
                            [b for b in binds if b['group'] == g], True))
    out.append('\n\nclass Client(ClientBase):\n    """Every op of the catalog under its group (client.iface.info(\'wlan0\')); '
               'call() for the envelope."""\n\n    def __init__(self, caller=None, *, timeout_ms=None, strict=True):\n'
               '        ClientBase.__init__(self, caller, timeout_ms=timeout_ms, strict=strict)\n')
    for g in groups:
        out.append('        self.%s = Client%s(self, None)\n' % (g, camel(g)))
    for cls, _, home in SUBJECTS:
        mine = [b for b in binds if b['subject'] == cls]
        spaces = []
        for b in mine:
            if b['namespace'] and b['namespace'] not in spaces:
                spaces.append(b['namespace'])
        for s in spaces:
            out.append(ns_class(cls + camel(s), 'The %s ops of one %s.' % (s, cls), [
                b for b in mine if b['namespace'] == s], False))
        arg = {'Adapter': 'ref'}.get(cls, 'ifname')
        text = '\n\nclass %s(%sBase):\n    """%s"""\n\n    def __init__(self, %s, *, client=None):\n' % (
            cls, cls, SUBJECT_DOC[cls], arg)
        text += '        %sBase.__init__(self, %s, client)\n' % (cls, arg)
        if cls == 'Interface':
            text += '        self.monitor = Monitor(self._subject, client=self._client)\n'
        for s in spaces:
            text += '        self.%s = %s%s(self._client, self._subject)\n' % (s, cls, camel(s))
        for b in mine:
            if b['namespace'] is None:
                text += '\n' + _method(b, codes, False)
        out.append(text)
    out.append('\n\n# op -> (subject class or None, namespace attribute or None, method name)\nBINDINGS = {\n')
    for b in binds:
        out.append('    %r: (%s, %s, %r),\n' % (b['op'], repr(b['subject']) if b['subject'] else 'None',
                                               repr(b['namespace']) if b['namespace'] else 'None', b['method']))
    out.append('}\n')
    text = ''.join(out)
    try:
        compile(text, OUT, 'exec')
    except SyntaxError as e:
        raise ObjGenError('the output does not compile: %s (line %s)' % (e.msg, e.lineno))
    return text


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--write', action='store_true')
    g.add_argument('--check', action='store_true')
    a = ap.parse_args(argv)
    with open(os.path.join(a.root, CATALOG), encoding='utf-8') as f:
        cat = json.load(f)
    pending = None
    if os.path.exists(os.path.join(a.root, PENDING)):
        with open(os.path.join(a.root, PENDING), encoding='utf-8') as f:
            pending = json.load(f)
    try:
        text = render(cat, pending)
    except ObjGenError as e:
        print('objgen: %s' % e)
        return 1
    held = pending_ops(pending)
    what = '%d of %d ops; pending: %s' % (len(cat['methods']) - len(held), len(cat['methods']), ', '.join(held) or 'none')
    path = os.path.join(a.root, OUT)
    if a.write:
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)
        print('wrote %s (%s)' % (OUT, what))
        return 0
    try:
        with open(path, encoding='utf-8') as f:
            have = f.read()
    except OSError:
        have = None
    if have != text:
        print('%s differs from the catalog: run python3 tools/api-manifest/objgen.py --write' % OUT)
        return 1
    print('%s matches the catalog (%s)' % (OUT, what))
    return 0


if __name__ == '__main__':
    sys.exit(main())
