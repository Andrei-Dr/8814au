# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Where a catalog parameter's valid values come from, in words (standard library only, Python 3.9).

The catalog (api/openrpc.json) gives a value's shape and says, with an annotation, who decides which values are
valid: x-live (the live adapter, read at call time), x-uapi-enum (a kernel uAPI enum, vendored) or x-policy (a
bound the SDK sets itself). values_text() turns that into one phrase for docs/API.md and the object API's
docstrings, so both readers get the same words from one place.
"""
import json

REF = '#/components/schemas/'


class SchemaTextError(Exception):
    pass


def resolve(s, comp):
    """S with its $ref chain followed through COMP (the catalog's components.schemas)."""
    seen = 0
    while isinstance(s, dict) and '$ref' in s:
        ref = s['$ref']
        if not ref.startswith(REF) or ref[len(REF):] not in comp:
            raise SchemaTextError('$ref %r does not resolve' % ref)
        s = comp[ref[len(REF):]]
        seen += 1
        if seen > 32:
            raise SchemaTextError('$ref %r loops' % ref)
    return s


def _bound(s):
    if 'enum' in s:
        return 'one of ' + ', '.join(json.dumps(e) for e in s['enum'])
    lo, hi = s.get('minimum'), s.get('maximum')
    if lo is not None and hi is not None:
        return '%s..%s' % (lo, hi)
    if lo is not None:
        return '>= %s' % lo
    if hi is not None:
        return '<= %s' % hi
    return 'any'


def values_text(s, comp):
    """One phrase saying which values S admits and who decides them; '' when S has no such annotation."""
    s = resolve(s, comp)
    if s.get('type') == 'array' and 'items' in s:
        inner = values_text(s['items'], comp)
        return ('each ' + inner) if inner else ''
    if 'x-live' in s:
        return 'valid values: ' + s['x-live'].rstrip('. ')
    if 'x-uapi-enum' in s:
        return "one of %s's names: %s" % (s['x-uapi-enum'], ', '.join(str(e) for e in s.get('enum', [])))
    if 'x-policy' in s:
        return 'set by the SDK (%s): %s' % (s['x-policy'], _bound(s))
    return ''
