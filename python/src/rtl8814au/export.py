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


OPTION_TEXT = {
    'allow': 'The safety class this call may run in; without it the op is refused and nothing is sent.',
    'dry_run': 'Return the requests the op would send (would_send) and send none.',
    'timeout_ms': 'Stop the op (answer timeout, send nothing more) once it has run this long. Default 5000.',
}


def input_schema(m, components):
    """The op's params, plus the call options that apply to it: timeout_ms always, dry_run for a write, allow
    (its one safety class) for an op that needs it. Rule C3 keeps param names off those three."""
    props = {}
    for p in m['params']:
        s = inline(p['schema'], components)
        if p.get('description'):
            s = dict(s, description=p['description'])
        props[p['name']] = s
    if m['x-safety'] in GUARDED:
        props['allow'] = {'type': 'array', 'items': {'enum': [m['x-safety']]}, 'description': OPTION_TEXT['allow']}
    if m['x-safety'] != 'read':
        props['dry_run'] = {'type': 'boolean', 'description': OPTION_TEXT['dry_run']}
    props['timeout_ms'] = {'type': 'integer', 'minimum': 1, 'description': OPTION_TEXT['timeout_ms']}
    return {'type': 'object', 'properties': props, 'required': [p['name'] for p in m['params'] if p['required']],
            'additionalProperties': False}


def dispatch(tool, args, caller):
    """Run one tool call of an exported tool through CALLER (an ops.Caller): the envelope call() returns. The tool
    name is looked up in the catalog (never reversed from its text); the call options leave the input before the
    rest goes to the op as its arguments."""
    m = caller.m
    by = dict((tool_name(n), n) for n in m.methods)
    op = by.get(tool)
    if op is None:
        return {'ok': False, 'op': tool, 'api': {'sdk': m.rtw_api, 'driver': None, 'match': None},
                'error': {'code': 'invalid_argument', 'errno': None, 'errno_name': None, 'extack': None,
                          'message': 'no tool %r' % tool, 'hint': 'tools --format ... lists the tools',
                          'retryable': False, 'transport': None}}
    args = dict(args or {})
    opts = dict((k, args.pop(k)) for k in ('allow', 'dry_run', 'timeout_ms') if k in args)
    return caller.call(op, args, **opts)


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
