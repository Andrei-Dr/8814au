# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Argument and result checks against the catalog's JSON Schemas (the subset the catalog uses).

Keywords: type, enum, const, pattern, minimum, maximum, properties, required,
additionalProperties, items, minItems, anyOf and $ref to
"#/components/schemas/NAME"; annotations (description, default, title,
examples, $comment) are ignored. Any other keyword is a SchemaError, so a
catalog schema never means more than is checked.
"""
import re

# x-live: the values come from the live adapter, checked by the op; x-policy: an SDK bound, not a hardware fact;
# x-uapi-enum: the enum mirrors a uAPI enum of the vendored names (rule C3 compares them)
ANNOTATIONS = frozenset(('description', 'default', 'title', 'examples', '$comment', 'writeOnly', 'x-live', 'x-policy',
                         'x-uapi-enum'))
KEYWORDS = frozenset(('type', 'enum', 'const', 'pattern', 'minimum', 'maximum', 'properties', 'required',
                      'additionalProperties', 'items', 'minItems', 'anyOf', '$ref'))

_TYPES = {
    'object': lambda v: isinstance(v, dict),
    'array': lambda v: isinstance(v, list),
    'string': lambda v: isinstance(v, str),
    'integer': lambda v: isinstance(v, int) and not isinstance(v, bool),
    'number': lambda v: isinstance(v, (int, float)) and not isinstance(v, bool),
    'boolean': lambda v: isinstance(v, bool),
    'null': lambda v: v is None,
}


class SchemaError(Exception):
    pass


def _ecma_end(pattern):
    """PATTERN with a final unescaped $ as \\Z: in JSON Schema's ECMA-262 regexes $ is the end of the string, while
    Python's $ also matches before a final newline."""
    if pattern.endswith('$') and not pattern.endswith('\\$'):
        return pattern[:-1] + r'\Z'
    return pattern


def _eq(a, b):
    return type(a) is type(b) and a == b


def resolve(s, components):
    while isinstance(s, dict) and '$ref' in s:
        m = re.fullmatch(r'#/components/schemas/([\w.-]+)', s['$ref'])
        if not m or m.group(1) not in components:
            raise SchemaError('$ref %r does not resolve' % s.get('$ref'))
        s = components[m.group(1)]
    return s


def _check(v, s, comp, path, errs):
    if not isinstance(s, dict):
        raise SchemaError('%s: not a schema' % path)
    unknown = set(s) - KEYWORDS - ANNOTATIONS
    if unknown:
        raise SchemaError('%s: keywords not checked: %s' % (path, ', '.join(sorted(unknown))))
    if '$ref' in s:
        _check(v, resolve({'$ref': s['$ref']}, comp), comp, path, errs)
    if 'type' in s:
        ts = s['type'] if isinstance(s['type'], list) else [s['type']]
        if not any(_TYPES[t](v) for t in ts):
            errs.append('%s: %r is not of type %s' % (path, v, '/'.join(ts)))
            return
    if 'enum' in s and not any(_eq(v, e) for e in s['enum']):
        errs.append('%s: %r is not one of %r' % (path, v, s['enum']))
    if 'const' in s and not _eq(v, s['const']):
        errs.append('%s: %r is not %r' % (path, v, s['const']))
    if isinstance(v, str) and 'pattern' in s and not re.search(_ecma_end(s['pattern']), v):
        errs.append('%s: %r does not match %r' % (path, v, s['pattern']))
    if _TYPES['number'](v):
        if 'minimum' in s and v < s['minimum']:
            errs.append('%s: %r is below %r' % (path, v, s['minimum']))
        if 'maximum' in s and v > s['maximum']:
            errs.append('%s: %r is above %r' % (path, v, s['maximum']))
    if isinstance(v, dict):
        for k in s.get('required', []):
            if k not in v:
                errs.append("%s: '%s' is missing" % (path, k))
        props = s.get('properties', {})
        for k, x in v.items():
            if k in props:
                _check(x, props[k], comp, '%s.%s' % (path, k), errs)
            elif s.get('additionalProperties') is False:
                errs.append("%s: '%s' is not allowed" % (path, k))
            elif isinstance(s.get('additionalProperties'), dict):
                _check(x, s['additionalProperties'], comp, '%s.%s' % (path, k), errs)
    if isinstance(v, list):
        if 'minItems' in s and len(v) < s['minItems']:
            errs.append('%s: fewer than %d items' % (path, s['minItems']))
        if 'items' in s:
            for i, x in enumerate(v):
                _check(x, s['items'], comp, '%s[%d]' % (path, i), errs)
    if 'anyOf' in s:
        for alt in s['anyOf']:
            sub = []
            _check(v, alt, comp, path, sub)
            if not sub:
                break
        else:
            errs.append('%s: %r matches none of anyOf' % (path, v))


def validate(v, schema, components, path='$'):
    """The errors of V against SCHEMA, each starting with its path."""
    errs = []
    _check(v, schema, components, path, errs)
    return errs


def bind_params(method, args, components):
    """Check ARGS (a dict) against METHOD's params: unknown names, missing required ones, each
    schema, and at least one given param of every x-params-any-of group (a default does not count);
    defaults filled in. Returns (bound args, errors)."""
    if args is None:
        args = {}
    if not isinstance(args, dict):
        return {}, ['$: arguments must be an object']
    errs = []
    params = dict((p['name'], p) for p in method.get('params', []))
    for k in sorted(args):
        if k not in params:
            errs.append("$.%s: no such parameter (has: %s)" % (k, ', '.join(sorted(params)) or 'none'))
    out = {}
    for name, p in params.items():
        # a null for an optional param is the param left out (tool-calling models send them)
        given = name in args and not (args[name] is None and not p.get('required'))
        if given:
            bad = validate(args[name], p['schema'], components, '$.' + name)
            if bad and p.get('x-secret'):
                # a secret (x-secret) is never echoed: the message names the param and its schema, not the value
                bad = ['$.%s: the value (a secret, not shown) does not fit its schema%s' % (
                    name, ' (pattern %s)' % resolve(p['schema'], components)['pattern']
                    if 'pattern' in resolve(p['schema'], components) else '')]
            errs.extend(bad)
            out[name] = args[name]
        elif p.get('required'):
            errs.append('$.%s: required' % name)
        else:
            d = resolve(p['schema'], components)
            if 'default' in p['schema']:
                out[name] = p['schema']['default']
            elif isinstance(d, dict) and 'default' in d:
                out[name] = d['default']
            else:
                out[name] = None
    for group in method.get('x-params-any-of', []):
        if not any(args.get(name) is not None for name in group):
            errs.append('$: give at least one of %s' % ', '.join(group))
    return out, errs
