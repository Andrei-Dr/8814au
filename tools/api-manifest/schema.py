# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""A JSON Schema validator for the subset the manifest's schemas use (no pip dependency).

The keywords are the common subset of draft-07 (OpenRPC 1.3's dialect) and
2020-12: type, enum, const, pattern, minimum, maximum, properties, required,
additionalProperties, items, minItems, anyOf, $ref to "#/definitions/NAME",
plus the annotations $schema, $id, $comment, title, description, default,
examples and definitions, and the catalog's x-live, x-policy and x-uapi-enum
(where a value's bounds come from; the SDK's own validator reads the same
three). Any other keyword in a schema is an error: a schema must never mean
more than this validator checks.
"""
import json
import os
import re
import sys


class SchemaError(Exception):
    pass


ANNOTATIONS = frozenset(('$schema', '$id', '$comment', 'title', 'description', 'default', 'examples',
                         'definitions', 'x-live', 'x-policy', 'x-uapi-enum'))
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


def _eq(a, b):
    return type(a) is type(b) and a == b


def _check(v, s, root, path, errs):
    if not isinstance(s, dict):
        raise SchemaError('%s: a schema must be an object' % path)
    unknown = set(s) - KEYWORDS - ANNOTATIONS
    if unknown:
        raise SchemaError('%s: keywords this validator does not check: %s' % (path, ', '.join(sorted(unknown))))
    if '$ref' in s:
        m = re.fullmatch(r'#/definitions/([\w.-]+)', s['$ref'])
        defs = root.get('definitions', {})
        if not m or m.group(1) not in defs:
            raise SchemaError('%s: $ref %r does not resolve' % (path, s['$ref']))
        _check(v, defs[m.group(1)], root, path, errs)
    if 'type' in s:
        ts = s['type'] if isinstance(s['type'], list) else [s['type']]
        for t in ts:
            if t not in _TYPES:
                raise SchemaError('%s: type %r unknown' % (path, t))
        if not any(_TYPES[t](v) for t in ts):
            errs.append('%s: %r is not of type %s' % (path, v, '/'.join(ts)))
            return
    if 'enum' in s and not any(_eq(v, e) for e in s['enum']):
        errs.append('%s: %r not in enum %r' % (path, v, s['enum']))
    if 'const' in s and not _eq(v, s['const']):
        errs.append('%s: %r is not the const %r' % (path, v, s['const']))
    if isinstance(v, str) and 'pattern' in s and not re.search(s['pattern'], v):
        errs.append('%s: %r does not match pattern %r' % (path, v, s['pattern']))
    if _TYPES['number'](v):
        if 'minimum' in s and v < s['minimum']:
            errs.append('%s: %r below minimum %r' % (path, v, s['minimum']))
        if 'maximum' in s and v > s['maximum']:
            errs.append('%s: %r above maximum %r' % (path, v, s['maximum']))
    if isinstance(v, dict):
        for k in s.get('required', []):
            if k not in v:
                errs.append("%s: missing '%s'" % (path, k))
        props = s.get('properties', {})
        for k, x in v.items():
            if k in props:
                _check(x, props[k], root, '%s.%s' % (path, k), errs)
            elif 'additionalProperties' in s:
                ap = s['additionalProperties']
                if ap is False:
                    errs.append("%s: '%s' not allowed" % (path, k))
                elif ap is not True:
                    _check(x, ap, root, '%s.%s' % (path, k), errs)
    if isinstance(v, list):
        if 'minItems' in s and len(v) < s['minItems']:
            errs.append('%s: %d items, minItems %d' % (path, len(v), s['minItems']))
        if 'items' in s:
            for i, x in enumerate(v):
                _check(x, s['items'], root, '%s[%d]' % (path, i), errs)
    if 'anyOf' in s:
        for alt in s['anyOf']:
            sub = []
            _check(v, alt, root, path, sub)
            if not sub:
                break
        else:
            errs.append('%s: %r matches no schema of anyOf' % (path, v))


def validate(doc, schema):
    """The list of errors of DOC against SCHEMA, each starting with its JSON path ($...)."""
    errs = []
    _check(doc, schema, schema, '$', errs)
    return errs


def _load(path, rel, errs):
    try:
        with open(path, encoding='utf-8') as f:
            return json.load(f), True
    except ValueError as e:
        errs.append('%s: not JSON: %s' % (rel, e))
    except OSError as e:
        errs.append('%s: %s' % (rel, e))
    return None, False


def validate_tree(root):
    """Rule C2: every file of api/ (*.json and api.lock, outside api/schema/) against
    api/schema/<its name without .json>.schema.json; a file without a schema, a schema without
    a file and a schema with a keyword this validator does not check are errors."""
    api = os.path.join(root, 'api')
    sdir = os.path.join(api, 'schema')
    errs = []
    files = {}
    for d, dirs, names in os.walk(api):
        dirs.sort()
        if os.path.abspath(d) == os.path.abspath(sdir):
            dirs[:] = []
            continue
        for n in sorted(names):
            if n.endswith('.json') or n == 'api.lock':
                rel = os.path.relpath(os.path.join(d, n), root).replace(os.sep, '/')
                key = n[:-len('.json')] if n.endswith('.json') else n
                if key in files:
                    errs.append('%s: same name as %s: one schema cannot tell them apart' % (rel, files[key]))
                files[key] = rel
    schemas = {}
    if os.path.isdir(sdir):
        for n in sorted(os.listdir(sdir)):
            if n.endswith('.schema.json'):
                schemas[n[:-len('.schema.json')]] = 'api/schema/' + n
    for key in sorted(set(schemas) - set(files)):
        errs.append('%s describes no file of api/' % schemas[key])
    for key, rel in sorted(files.items()):
        if key not in schemas:
            errs.append('%s: no schema (api/schema/%s.schema.json)' % (rel, key))
            continue
        s, ok = _load(os.path.join(root, schemas[key]), schemas[key], errs)
        doc, ok2 = _load(os.path.join(root, rel), rel, errs)
        if not (ok and ok2):
            continue
        try:
            errs.extend('%s: %s' % (rel, e) for e in validate(doc, s))
        except SchemaError as e:
            errs.append('%s: %s' % (schemas[key], e))
    return errs


def main(argv=None):
    root = (argv or sys.argv[1:] or ['.'])[0]
    errs = validate_tree(root)
    for e in errs:
        print(e)
    if errs:
        return 1
    print('api-manifest: every file of api/ matches its schema')
    return 0


if __name__ == '__main__':
    sys.exit(main())
