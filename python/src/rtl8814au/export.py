# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Tool definitions for LLM harnesses, straight from the catalog: one tool per op, schemas inlined."""
import copy

from . import _schema
from .errors import Rtl8814auError
from .ops import DEFAULT_TIMEOUT_MS, GUARDED, REGISTRY, error_envelope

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
        text += ' (runs only with "allow": ["%s"] in its arguments; "dry_run": true needs none)' % safety
    text += '. Privilege: %s. Idempotent: %s.' % (m['x-privilege'], 'yes' if m['x-idempotent'] else 'no')
    for p in m.get('x-preconditions', []):
        if 'up_ifaces' in p:
            text += (' Needs at least one interface of the adapter up and every up one a monitor, else wrong_state '
                     'with nothing sent (fix it with %s).' % p['fixed_by'])
        elif 'link' in p:
            text += (' Needs the interface up, else wrong_state with nothing sent (fix it with %s).' % p['fixed_by'])
        else:
            text += (' Needs a %s interface now, else wrong_state with nothing sent (fix it with %s).'
                     % (p['iface_type'], p['fixed_by']))
    return text


SECRET_TEXT = ('A secret: the SDK never echoes it (not in the answer, an error, a dry run or a log); pass it only '
               'here.')
TIMEOUT_TEXT = 'Stop the op (answer timeout, send nothing more) once it has run this long. Default %d.'
OPTION_TEXT = {
    'allow': 'The safety class this call may run in; without it the op is refused and nothing is sent.',
    'dry_run': 'Return the requests the op would send (would_send) and send none.',
    'timeout_ms': TIMEOUT_TEXT % DEFAULT_TIMEOUT_MS,
}


# The MCP server states its default timeout once, in its instructions: no tool text carries a value of the deploy.
MCP_TIMEOUT_TEXT = ('Stop the op (answer timeout, send nothing more) once it has run this long; without it the '
                    'caller\'s default applies (an MCP server states its own).')


def input_schema(m, components, timeout_ms=None, mcp=False):
    """The op's params, plus the call options that apply to it: timeout_ms always, dry_run for a write (or an op
    with x-effects, such as a capture into a file), allow
    (its one safety class) for an op that needs it. Rule C3 keeps param names off those three. TIMEOUT_MS is the
    default the caller of the tools applies when a call names none (ops.DEFAULT_TIMEOUT_MS unless given); an MCP
    schema (MCP) names no default."""
    props = {}
    for p in m['params']:
        s = inline(p['schema'], components)
        if p.get('description'):
            s = dict(s, description=p['description'])
        if p.get('x-secret'):
            s = dict(s, writeOnly=True, description=((s.get('description') or '') + ' ' + SECRET_TEXT).strip())
        props[p['name']] = s
    if m['x-safety'] in GUARDED:
        props['allow'] = {'type': 'array', 'items': {'enum': [m['x-safety']]}, 'description': OPTION_TEXT['allow']}
    if m['x-safety'] != 'read' or m.get('x-effects'):
        props['dry_run'] = {'type': 'boolean', 'description': OPTION_TEXT['dry_run']}
    props['timeout_ms'] = {'type': 'integer', 'minimum': 1, 'description': MCP_TIMEOUT_TEXT if mcp else
                           OPTION_TEXT['timeout_ms'] if timeout_ms is None else TIMEOUT_TEXT % timeout_ms}
    return {'type': 'object', 'properties': props, 'required': [p['name'] for p in m['params'] if p['required']],
            'additionalProperties': False}


def dispatch(tool, args, caller, safety=None, names=None):
    """Run one tool call through CALLER (an ops.Caller): the envelope call() returns, never an exception.

    Only a tool of the exported set runs: the set tools() made with the same SAFETY filter (and this build's
    registry), narrowed to NAMES when given. A tool outside it answers invalid_argument with nothing sent, so an
    agent given the read tools cannot reach a write op by naming its tool. ARGS is the tool input: an object, or
    its JSON text (OpenAI hands function.arguments over as a string). The tool name is looked up in the catalog,
    never reversed from its text; the call options leave the input before the rest goes to the op."""
    import json
    m = caller.m

    def refuse(msg, hint):
        return error_envelope(m, tool if isinstance(tool, str) else '', Rtl8814auError('invalid_argument', msg,
                                                                                         hint=hint))
    if not isinstance(tool, str):
        return refuse('the tool name must be text, not %s' % type(tool).__name__, 'tools --format ... lists the tools')
    exported = set(t['name'] for t in tools(m, 'anthropic', safety=safety, registry=caller.reg))
    if names is not None:
        exported &= set(names)
    by = dict((tool_name(n), n) for n in m.methods)
    if tool not in by:
        return refuse('no tool %r' % (tool,), 'tools --format ... lists the tools')
    if tool not in exported:
        return refuse('%s is not among the tools exported to this caller; nothing was sent' % tool,
                      'call only the tools you were given')
    if isinstance(args, (str, bytes)):
        try:
            args = json.loads(args)
        except ValueError as e:
            return refuse('the tool input is not JSON: %s' % e, 'pass an object of the tool\'s input schema')
    if args is None:
        args = {}
    if not isinstance(args, dict):
        return refuse('the tool input must be an object, not %s' % type(args).__name__,
                      'pass an object of the tool\'s input schema')
    args = dict(args)
    opts = dict((k, args.pop(k)) for k in OPTION_TEXT if k in args)
    # each option is held to the schema this tool was exported with: one the tool does not offer, or a value of
    # the wrong type, is refused here with nothing sent
    offered = input_schema(m.methods[by[tool]], m.schemas)['properties']
    for k in sorted(opts):
        if k not in offered:
            return refuse('%s is not an option of %s' % (k, tool),
                          'its input schema lists the options it takes: %s'
                          % ', '.join(o for o in OPTION_TEXT if o in offered))
        errs = _schema.validate(opts[k], offered[k], m.schemas, k)
        if errs:
            return refuse('; '.join(errs), OPTION_TEXT[k])
    try:
        return caller.call(by[tool], args, **opts)
    except TypeError as e:
        return refuse(str(e), 'pass the tool\'s input schema')


def mcp_tool(m, components):
    """The MCP tool of method M: its first sentence is its x-signature (at most 12 words), then the description
    the other formats carry; its schema names no value of the deploy; its annotations come from its safety
    class."""
    return {'name': tool_name(m['name']), 'description': '%s %s' % (m['x-signature'], description(m)),
            'inputSchema': input_schema(m, components, mcp=True), 'annotations': annotations(m)}


def tools(manifest, fmt, safety=None, registry=None, timeout_ms=None):
    """One tool per catalog method this build implements (REGISTRY by default): a method still pending in the
    catalog is not offered. TIMEOUT_MS: the default timeout the tools' caller applies, as the anthropic and openai
    timeout_ms descriptions state it; ops.DEFAULT_TIMEOUT_MS when not given. The mcp format states none (mcp_tool):
    the server's instructions do."""
    if fmt not in FORMATS:
        raise ValueError('format %r: one of %s' % (fmt, ', '.join(FORMATS)))
    classes = manifest.schemas['Safety']['enum']
    if safety is not None and safety not in classes:
        raise ValueError('safety %r: one of %s' % (safety, ', '.join(classes)))
    built = (registry if registry is not None else REGISTRY).ops
    comp = manifest.schemas
    out = []
    for m in manifest.catalog['methods']:
        if safety is not None and m['x-safety'] != safety:
            continue
        if m['name'] not in built:
            continue
        if fmt == 'mcp':
            out.append(mcp_tool(m, comp))
            continue
        name, desc, schema = tool_name(m['name']), description(m), input_schema(m, comp, timeout_ms)
        if fmt == 'anthropic':
            out.append({'name': name, 'description': desc, 'input_schema': schema})
        else:
            out.append({'type': 'function', 'function': {'name': name, 'description': desc, 'parameters': schema}})
    return out


def annotations(m):
    """The MCP tool annotations of method M, from its safety class: a read (that creates no file) is read-only;
    the classes that need allow are destructive (MCP's default for a tool that is not read-only, so a reversible
    write says it is not); a transmit op reaches beyond this host (the air); idempotent is the catalog's."""
    safety = m['x-safety']
    return {'readOnlyHint': safety == 'read' and not m.get('x-effects'), 'destructiveHint': safety in GUARDED,
            'idempotentHint': bool(m['x-idempotent']), 'openWorldHint': safety == 'transmit'}
