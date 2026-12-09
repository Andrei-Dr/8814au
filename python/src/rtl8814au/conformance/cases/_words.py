# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The closed uAPI enum values of a result (each position the catalog types by a result twin XResult): a word of
the enum X, or unknown:<N> for a kernel value the vendored names lack, which a warning of the call names. A value
the SDK dropped, nulled or renamed fails here; a kernel newer than the vendored names is how a rig meets one."""
import re

from ... import _schema
from ...manifest import load

_REF = '#/components/schemas/'


def _positions(value, schema, comps, path, out):
    """Append (path, value, words of X) for every position of VALUE that SCHEMA types by a result twin XResult."""
    if not isinstance(schema, dict):
        return
    ref = schema.get('$ref', '')
    if ref.startswith(_REF):
        key = ref[len(_REF):]
        base = comps.get(key[:-len('Result')]) if key.endswith('Result') else None
        if isinstance(base, dict) and 'x-uapi-enum' in base:
            out.append((path, value, base['enum']))
            return
        _positions(value, comps.get(key), comps, path, out)
        return
    alts = schema.get('anyOf')
    if alts:
        # the alternative the value is: an integer width is MHz, not a word
        for alt in alts:
            if not _schema.validate(value, alt, comps):
                _positions(value, alt, comps, path, out)
                return
        # no alternative holds the value: where one is a result twin, it is a renamed or mangled enum value
        for alt in alts:
            if isinstance(alt, dict) and alt.get('$ref', '').endswith('Result'):
                _positions(value, alt, comps, path, out)
        return
    if isinstance(value, dict):
        props = schema.get('properties') or {}
        more = schema.get('additionalProperties')
        for k, v in value.items():
            _positions(v, props.get(k, more), comps, '%s.%s' % (path, k), out)
    elif isinstance(value, list):
        for i, v in enumerate(value):
            _positions(v, schema.get('items'), comps, '%s[%d]' % (path, i), out)


def expect_uapi_words(ctx, op, env):
    """Fail unless every closed uAPI enum value of ENV (a successful OP) is a word of its enum, or unknown:<N> that
    one of ENV's warnings names. Returns the positions checked."""
    m = load()
    out = []
    _positions(env['result'], m.methods[op]['result']['schema'], m.schemas, '$', out)
    for path, v, words in out:
        if isinstance(v, str) and re.fullmatch(r'unknown:[0-9]+', v):
            named = [w for w in env.get('warnings') or [] if re.search(re.escape(v) + r'(?![0-9])', w)]
            ctx.expect(named, '%s %s is %s, and no warning names it' % (op, path, v))
        else:
            ctx.expect(v in words, '%s %s is %r: neither a word of its uAPI enum (%s) nor unknown:<N>'
                       % (op, path, v, ', '.join(words)))
    return out
