# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Tool definitions for LLM harnesses, straight from the catalog: one tool per op, schemas inlined."""
import copy

from .ops import GUARDED, REGISTRY

FORMATS = ('anthropic', 'openai', 'mcp')
REF = '#/components/schemas/'


def inline(schema, components):
    """SCHEMA with every $ref to the catalog's components replaced by the component, recursively."""
    if isinstance(schema, dict):
        if '$ref' in schema and schema['$ref'].startswith(REF):
            rest = dict((k, v) for k, v in schema.items() if k != '$ref')
            out = inline(copy.deepcopy(components[schema['$ref'][len(REF):]]), components)
            out.update(inline(rest, components))
            return out
        return dict((k, inline(v, components)) for k, v in schema.items())
    if isinstance(schema, list):
        return [inline(v, components) for v in schema]
    return schema


def tool_name(op):
    return 'rtl8814au_' + op.replace('.', '_')


def description(m):
    safety = m['x-safety']
    text = '%s Safety: %s' % (m['summary'], safety)
    if safety in GUARDED:
        text += " (runs only with allow=['%s'], --allow %s; a dry run needs none)" % (safety, safety)
    text += '. Privilege: %s. Idempotent: %s.' % (m['x-privilege'], 'yes' if m['x-idempotent'] else 'no')
    for p in m.get('x-preconditions', []):
        if 'up_ifaces' in p:
            text += (' Needs at least one interface of the adapter up and every up one a monitor, else wrong_state '
                     'with nothing sent (fix it with %s).' % p['fixed_by'])
        else:
            text += (' Needs a %s interface now, else wrong_state with nothing sent (fix it with %s).'
                     % (p['iface_type'], p['fixed_by']))
    return text


def input_schema(m, components):
    props = {}
    for p in m['params']:
        s = inline(p['schema'], components)
        if p.get('description'):
            s = dict(s, description=p['description'])
        props[p['name']] = s
    return {'type': 'object', 'properties': props, 'required': [p['name'] for p in m['params'] if p['required']],
            'additionalProperties': False}


def tools(manifest, fmt, safety=None, registry=None):
    """One tool per catalog method this build implements (REGISTRY by default): a method still pending in the
    catalog is not offered."""
    if fmt not in FORMATS:
        raise ValueError('format %r: one of %s' % (fmt, ', '.join(FORMATS)))
    built = (registry if registry is not None else REGISTRY).ops
    comp = manifest.schemas
    out = []
    for m in manifest.catalog['methods']:
        if safety is not None and m['x-safety'] != safety:
            continue
        if m['name'] not in built:
            continue
        name, desc, schema = tool_name(m['name']), description(m), input_schema(m, comp)
        if fmt == 'anthropic':
            out.append({'name': name, 'description': desc, 'input_schema': schema})
        elif fmt == 'openai':
            out.append({'type': 'function', 'function': {'name': name, 'description': desc, 'parameters': schema}})
        else:
            out.append({'name': name, 'description': desc, 'inputSchema': schema})
    return out
