#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Generate docs/API.md, the skill's generated references and manifest, the generated blocks of AGENTS.md and
of the skill's references from api/openrpc.json, and the surfaces table and rules of both entries from
tools/api-manifest/entries.json (standard library only).

  docs.py --write [--root DIR]   write docs/API.md, every generated block, the generated files of
                                 skills/rtl8814au/references (op-*.md, schema-*.md, index.md),
                                 both manifest.json and the copies of entries.json; delete an op-*.md or schema-*.md that
                                 the catalog no longer makes; then plugin/skills, the plugin's copy of both
                                 entries (a link or a file there that is none of theirs is deleted)
  docs.py --check [--root DIR]   exit 1 and name each generated text that differs from
                                 what the catalog makes now, and each op-*.md or schema-*.md
                                 that it does not make (rule C6); the same for plugin/skills, and for a
                                 symbolic link anywhere in plugin/
  docs.py --released TAG         write tools/api-manifest/released-refs.json: the reference names each entry's
                                 manifest.json lists at release TAG (git show; run it after each release)

The skill's references are flat, references/<name>.md (REF_NAME), at most CAP lines each. The
ops of a namespace share one file, op-<namespace>.md, when it fits; else each op has its own,
op-<op>.md, except that a released op-<namespace>.md keeps the ops it served (KEPT_REFS names
them) and only the namespace's other ops get their own; an op still over the cap moves its examples to op-<op>-examples.md; a file still
over the cap prints its JSON folded (values deeper than some level on one line, the deepest
level that fits). A file that cannot fit is an error. Each schema is schema-<Name>.md, and the
op files link there. index.md lists every reference file both entries share (SDK_ONLY aside),
generated or hand-written, with its one-line description. A Markdown file in a subdirectory of references/, or one whose name is not
a REF_NAME, is an error in both modes (never deleted: it may be hand-written).

skills/rtl8814au/manifest.json lists every file of the skill but itself (SKILL.md and each
references/<name>.md, hand-written or generated) with its version (the first 16 hex digits of the
SHA-256 of its bytes) and updated_at, carried from the committed manifest while the version holds,
so a check of an unchanged tree is deterministic; the skill's version hashes every path with its
version. skills/rtl8814au-mcp/manifest.json lists the MCP entry's SKILL.md and the shared
references the same way; the MCP server serves exactly the files it lists. Any other file in
either entry is an error. A reference name an entry served at the last release (RELEASED_REFS) that it no longer
serves is an error in both modes, whatever --write did to the files: a client reads a reference by its name.

entries.json is the one source of what both entries say alike: the surfaces table (written into
both SKILL.md, AGENTS.md and README.md: its lead-in line, a "| Surface |" header row and the
rows) and the rules, each shared ("both") or spelled per surface ("sdk", "mcp"; never one
only), written as each SKILL.md's ## Rules section and, as the SDK spells them, AGENTS.md's
rules block. A copy edited by hand fails the check.

A generated block sits between `<!-- NAME:begin -->` and `<!-- NAME:end -->` (BLOCKS: the op
table in references/operations.md, the error table in references/error-codes.md; AGENTS.md's
rules block is the SDK's rules from entries.json); the prose around the
blocks is hand-written and never touched, but every op call written in it (a
`python -m rtl8814au <op> --args '<json>'` line or an `rtl8814au.call("<op>", {...})`), in
AGENTS.md, README.md, docs/ (API.md aside), python/README.md and the skill's hand-written files (GUIDES), must name an
op of the catalog with parameters that its schemas accept; both modes fail on one that does
not. The catalog is read
strictly: a method key, safety class, privilege, error name or $ref this generator does
not know is an error, so a catalog change cannot reach the docs half-rendered.
Every `pip install` of the package in those files must be one of the supported
install forms (INSTALL_FORMS). The option table of docs/options.md (OPTIONS) gives
each module parameter the default api/params.json holds.

This is build tooling, not the SDK: it runs in `make check` on the GNU gate image,
whose Python is 3.9, so it stays 3.9-compatible (no match, no `X | Y` types); the
SDK's own 3.11 floor does not apply to it.
"""
import argparse
import ast
import datetime
import hashlib
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import schema  # noqa: E402
import schematext  # noqa: E402

CATALOG = 'api/openrpc.json'
API_MD = 'docs/API.md'
AGENTS_MD = 'AGENTS.md'
SKILL = 'rtl8814au'
SKILL_DIR = 'skills/%s' % SKILL
SKILL_MD = SKILL_DIR + '/SKILL.md'
REFS = SKILL_DIR + '/references'
INDEX = REFS + '/index.md'
MANIFEST_NAME = 'manifest.json'
MANIFEST = SKILL_DIR + '/' + MANIFEST_NAME
# The MCP entry: its own SKILL.md and manifest.json; its references are the SDK skill's shared ones (REFS), one copy.
MCP_SKILL = SKILL + '-mcp'
MCP_DIR = 'skills/%s' % MCP_SKILL
MCP_SKILL_MD = MCP_DIR + '/SKILL.md'
MCP_MANIFEST = MCP_DIR + '/' + MANIFEST_NAME
# The agent-host plugin (plugin/): its skills/ is a copy of both entries, file for file. A host installs a plugin by
# copying its directory, so it holds files, never links.
PLUGIN = 'plugin'
PLUGIN_SKILLS = PLUGIN + '/skills'
# The references of the SDK alone (the library and the CLI): the MCP entry never lists or serves them, and index.md,
# which both entries share, does not link them (the SDK's SKILL.md names them).
SDK_ONLY = ('install', 'cli', 'object-api', 'llm-harness', 'mcp')
README_MD = 'README.md'
# The one source of what both entries say alike: the surfaces table (in both SKILL.md, AGENTS.md and README.md) and
# the rules (each entry's rules section, the SDK's also AGENTS.md's rules block), a rule shared or spelled per surface.
ENTRIES = 'tools/api-manifest/entries.json'
SURFACES = (('sdk', SKILL_MD), ('mcp', MCP_SKILL_MD))
TABLE_FILES = (SKILL_MD, MCP_SKILL_MD, AGENTS_MD, README_MD)
TABLE_HEAD = '| Surface |'
WRAP = 116   # the widest line of a generated rule
ISO_Z =re.compile(r'^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z$')
GENERATED_PREFIXES = ('op-', 'schema-')   # a reference whose name starts so is generated
# A reference's name (its file stem), as the skill's consumers address it (rtl8814au://skill/references/<name>).
REF_NAME = re.compile(r'^[A-Za-z0-9][A-Za-z0-9._-]*$')
CAP = 200                              # the most lines a reference file holds
# the ops each released op-<namespace>.md served, kept there when the namespace outgrows its file (a served name
# never goes away in an additive bump)
KEPT_REFS = 'tools/api-manifest/kept-refs.json'
# the reference names each entry served at the last release (from that tag's manifests: docs.py --released TAG);
# every one must still be made, so no name a client reads goes away unseen
RELEASED_REFS = 'tools/api-manifest/released-refs.json'
PARENT = 'Parent skill: %s' % SKILL
X_REQUIRED = ('x-transport', 'x-privilege', 'x-safety', 'x-idempotent', 'x-requires', 'x-since', 'x-conformance')
METHOD_KEYS = frozenset(('name', 'summary', 'x-signature', 'description', 'params', 'result', 'errors', 'examples',
                         'x-preconditions', 'x-params-any-of', 'x-effects', 'x-previous') + X_REQUIRED)
SAFETY = ('read', 'reversible', 'disruptive', 'transmit', 'persistent')
PRIVILEGE = ('none', 'CAP_NET_ADMIN', 'CAP_NET_RAW', 'root')
ERROR_KEYS = ('meaning', 'hint', 'retryable')
NEEDS_ALLOW = ('disruptive', 'transmit', 'persistent')
EXAMPLE_KEYS = frozenset(('name', 'summary', 'description', 'params', 'result', 'x-error'))
# Decisions 30 and 31: an op whose x-preconditions do not hold refuses with wrong_state, nothing sent, and its hint
# names the op that fixes it (the precondition's fixed_by). Each such op documents that refusal as an example.
REFUSAL = 'wrong_state'
# A catalog example is a run over the recorded adapter, written by python/tests/catalog_examples.py with the
# description source_text() makes and SOURCE reads back; an op listed in api/pending.json keeps hand-written
# examples until it lands.
GENERATED = 'Generated by python/tests/catalog_examples.py'
WRITTEN = 'Written by hand while %s is pending (api/pending.json)'
FIXTURES = 'python/tests/fixtures/nl80211'
OWED = 'python/tests/owed.json'
PENDING = 'api/pending.json'
SOURCE = re.compile(r"^%s from (?:the recordings (?P<rec>[\w./-]+(?:, [\w./-]+)*) \(%s\)|no kernel answer)"
                    r"(?:; modeled, not yet recorded: (?P<mod>\w+(?:, \w+)*) \(%s\))?"
                    r"\. One adapter's answer: yours reports its own\.$"
                    % (re.escape(GENERATED), re.escape(FIXTURES), re.escape(OWED)))
REF = schematext.REF
CLI = 'python -m rtl8814au'
NOTE = '<!-- Generated from %s by tools/api-manifest/docs.py --write; rule C6 of make check compares it. -->' % CATALOG
HEADER = ('<!-- SPDX-License-Identifier: MIT -->\n'
          '<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->\n')


class DocsError(Exception):
    pass


def compact(v):
    return json.dumps(v, sort_keys=True, separators=(', ', ': '))


def pretty(v):
    return json.dumps(v, sort_keys=True, indent=2)


def cell(text):
    return ' '.join(str(text).split()).replace('|', '\\|')


def anchor(name):
    return re.sub(r'[^a-z0-9_-]', '', name.lower().replace(' ', '-'))


def validate(cat):
    """Fail closed on anything the renderer would have to guess about."""
    schemas = cat.get('components', {}).get('schemas', {})
    codes = cat.get('x-error-codes')
    if not isinstance(codes, dict) or not codes:
        raise DocsError('x-error-codes: missing or empty')
    for name, v in codes.items():
        if not isinstance(v, dict):
            raise DocsError('x-error-codes.%s: expected {%s}, found %s' % (name, ', '.join(ERROR_KEYS), compact(v)))
        for k in ERROR_KEYS:
            if k not in v:
                raise DocsError('x-error-codes.%s: no %s' % (name, k))
        extra = sorted(set(v) - set(ERROR_KEYS))
        if extra:
            raise DocsError('x-error-codes.%s: unknown key %s' % (name, ', '.join(extra)))
    for k in ('ok', 'error'):
        if k not in cat.get('x-envelope', {}):
            raise DocsError('x-envelope: no %s' % k)
    numbers = {}
    seen = set()
    for m in cat.get('methods', []):
        name = m.get('name')
        if not name or name in seen:
            raise DocsError('method without a name, or named twice: %s' % name)
        seen.add(name)
        unknown = sorted(set(m) - METHOD_KEYS)
        if unknown:
            raise DocsError('%s: unknown key %s' % (name, ', '.join(unknown)))
        for k in ('summary', 'params', 'result', 'errors') + X_REQUIRED:
            if k not in m:
                raise DocsError('%s: no %s' % (name, k))
        if m['x-safety'] not in SAFETY:
            raise DocsError('%s: x-safety %s is not one of %s' % (name, m['x-safety'], ', '.join(SAFETY)))
        if m['x-privilege'] not in PRIVILEGE:
            raise DocsError('%s: x-privilege %s is not one of %s' % (name, m['x-privilege'], ', '.join(PRIVILEGE)))
        for e in m['errors']:
            en = e.get('message')
            if en not in codes:
                raise DocsError('%s: error %s is not in x-error-codes' % (name, en))
            if numbers.setdefault(en, e.get('code')) != e.get('code'):
                raise DocsError('%s: error %s has code %s here and %s elsewhere' % (name, en, e.get('code'), numbers[en]))
    for ref in sorted(set(re.findall(r'"\$ref": "([^"]*)"', json.dumps(cat)))):
        if not ref.startswith(REF) or ref[len(REF):] not in schemas:
            raise DocsError('$ref %s names no schema in components.schemas' % ref)
    for m in cat.get('methods', []):
        declared = set(e['message'] for e in m['errors'])
        for ex in m.get('examples', []):
            where = '%s: example %r' % (m['name'], ex.get('name'))
            unknown = sorted(set(ex) - EXAMPLE_KEYS)
            if unknown:
                raise DocsError('%s: unknown key %s' % (where, ', '.join(unknown)))
            if ('result' in ex) == ('x-error' in ex):
                raise DocsError('%s: needs exactly one of result and x-error' % where)
            args = dict((p['name'], p['value']) for p in ex.get('params', []))
            bad = [p.split(': ', 1)[1] for p in param_problems(cat, m['name'], args)]
            if 'result' in ex:
                bad += ['result: %s' % e for e in schema_problems(cat, ex['result'].get('value'), m['result'].get('schema', {}))]
            else:
                code = ex['x-error'].get('code')
                if code not in declared:
                    bad.append('x-error: the method does not declare %s' % code)
                if not ex['x-error'].get('hint'):
                    bad.append('x-error: no hint')
            if bad:
                raise DocsError('%s: %s' % (where, '; '.join(bad)))
        names = set(x.get('name') for x in cat.get('methods', []))
        optional = set(p['name'] for p in m['params'] if not p.get('required'))
        for group in m.get('x-params-any-of', []):
            stray = sorted(set(group) - optional)
            if not group or stray:
                raise DocsError('%s: x-params-any-of group %s names no optional parameter of the op: %s'
                                % (m['name'], compact(group), ', '.join(stray) or 'empty group'))
        for pre in m.get('x-preconditions', []):
            fixer = pre.get('fixed_by')
            if fixer not in names:
                raise DocsError('%s: precondition %s: fixed_by must name an op of the catalog' % (m['name'], compact(pre)))
            if REFUSAL not in declared:
                raise DocsError('%s: has x-preconditions but does not declare the error %s' % (m['name'], REFUSAL))
            if not any(ex.get('x-error', {}).get('code') == REFUSAL and fixer in ex['x-error'].get('hint', '')
                       for ex in m.get('examples', [])):
                raise DocsError('%s: precondition %s needs an example of its refusal (%s, nothing sent) whose hint '
                                'names %s (decision 30)' % (m['name'], compact(pre), REFUSAL, fixer))


def fold(v, depth, level=0):
    """v as pretty() prints it down to depth levels of nesting, a value deeper than that on one line (compact).
    depth None is pretty() itself."""
    if depth is None:
        return pretty(v)
    if depth <= 0 or not isinstance(v, (dict, list)) or not v:
        return compact(v)
    pad = '  ' * (level + 1)
    if isinstance(v, dict):
        rows = ['%s%s: %s' % (pad, json.dumps(k), fold(v[k], depth - 1, level + 1)) for k in sorted(v)]
        return '{\n%s\n%s}' % (',\n'.join(rows), '  ' * level)
    rows = [pad + fold(x, depth - 1, level + 1) for x in v]
    return '[\n%s\n%s]' % (',\n'.join(rows), '  ' * level)


def schema_link(n):
    """Where docs/API.md links a schema: its own section."""
    return '#%s' % anchor(n)


def schema_text(s, link=schema_link):
    ref = s.get('$ref') if isinstance(s, dict) else None
    if ref and len(s) == 1:
        n = ref[len(REF):]
        return '[%s](%s)' % (n, link(n))
    return '`%s`' % cell(compact(s))


def cli_line(op, params, safety='read', secret=()):
    """An example's call spelled as a CLI line. A secret (x-secret) never goes on the command line, where every
    process of the host reads it: the CLI takes it only as --<secret>-env NAME, so the line names the parameter's
    upper-cased name as the variable (the CLI refuses the secret elsewhere; python/tests/test_catalog_examples.py
    reads every published line through that parser)."""
    args = {p['name']: p['value'] for p in params}
    line = '%s %s' % (CLI, op)
    if safety in NEEDS_ALLOW:
        line += ' --allow %s' % safety
    for name in sorted(set(secret) & set(args)):
        line += ' --%s-env %s' % (name.replace('_', '-'), name.upper())
        del args[name]
    if args:
        line += " --args '%s'" % compact(args)
    return line


def call_text(op, params, safety='read'):
    """An example's call, surface-neutral: the op, its args and the allow its class needs."""
    args = {pr['name']: pr['value'] for pr in params}
    return 'Op `%s`, args `%s`%s.' % (op, compact(args), ', allow `%s`' % safety if safety in NEEDS_ALLOW else '')


def requires_text(r):
    """An x-requires entry as text: the requirement, then its condition (the target's role, or a parameter test)."""
    base = '`%s`' % compact(dict((k, v) for k, v in r.items() if k != 'when'))
    when = r.get('when')
    if not when:
        return base
    if when == {'iface_role': 'vif'}:
        return base + ' when the target is the monitor vif'
    if when == {'iface_role': 'adapter'}:
        return base + " when the target is the adapter's own interface"
    return base + ' when `%s`' % compact(when)


def _binds(cat):
    import objgen
    return dict((b['op'], b) for b in objgen.binding(cat))


def python_name(b):
    """The short Python name of an op: Interface.set_channel, Interface.counters.read, client().driver.identity."""
    if b['subject'] is None:
        return 'client().%s.%s' % (b['group'], b['method'])
    return '%s.%s%s' % (b['subject'], b['namespace'] + '.' if b['namespace'] else '', b['method'])


def op_table(cat, held=()):
    validate(cat)
    binds = _binds(cat)
    out = ['| Op | Python | Safety | Privilege | Idempotent | Since | Summary |',
           '|:---|:---|:---|:---|:---|:---|:---|']
    for m in cat['methods']:
        out.append('| `%s` | %s | %s | %s | %s | %s | %s |' % (
            m['name'], 'pending' if m['name'] in held else '`%s`' % python_name(binds[m['name']]), m['x-safety'], m['x-privilege'], 'yes' if m['x-idempotent'] else 'no', m['x-since'],
            cell(m['summary'])))
    return '\n'.join(out) + '\n'


def error_table(cat, held=()):
    validate(cat)
    out = ['| Code | Meaning | What to do | Usually retryable |', '|:---|:---|:---|:---|']
    for name, v in cat['x-error-codes'].items():
        out.append('| `%s` | %s | %s | %s |' % (name, cell(v['meaning']), cell(v['hint']),
                                                  'yes' if v['retryable'] else 'no'))
    return '\n'.join(out) + '\n'


def method_md(m, b=None, comp=None, held=(), link=schema_link, title='###', examples=None, depth=None):
    """An op as Markdown: under a `title` heading and its summary (title None: neither, the file's H1 and description
    line hold them), its schemas linked by link(name), its examples inline (JSON folded to depth) or, given the file
    that holds them, a line pointing there."""
    out = (['%s %s' % (title, m['name']), '', m['summary'], ''] if title else []) + \
        ([m['description'], ''] if m.get('description') else []) + [
           '| | |', '|:---|:---|',
           '| Safety | %s |' % m['x-safety'],
           '| Privilege | %s |' % m['x-privilege'],
           '| Idempotent | %s |' % ('yes' if m['x-idempotent'] else 'no'),
           '| Since | %s |' % m['x-since'],
           '| Conformance case | `%s` |' % m['x-conformance']]
    if b is not None and m['name'] in held:
        out.append('| Python, Tool | none yet: the op is pending in this build (api/pending.json) |')
    elif b is not None:
        import objgen
        out.append('| Python | `%s` |' % cell(objgen.call_form(b, comp)))
        if b['subject'] is not None:
            out.append('| Python, client | `%s` |' % cell(objgen.call_form(b, comp, client=True)))
        out.append('| Tool | `rtl8814au_%s`%s |' % (m['name'].replace('.', '_'),
                                                    '; options: ' + ', '.join(b['options']) if b['options'] else ''))
    for t in m['x-transport']:
        rest = dict((k, v) for k, v in t.items() if k != 'kind')
        out.append('| Transport | %s%s |' % (t.get('kind'), (' `%s`' % cell(compact(rest))) if rest else ''))
    for r in m['x-requires']:
        out.append('| Requires | %s |' % cell(requires_text(r)))
    for r in m.get('x-preconditions', []):
        out.append('| Precondition | `%s` |' % cell(compact(r)))
    for e in m.get('x-effects', []):
        out.append('| Effects | `%s` |' % cell(e))
    out.append('| Errors | %s |' % (', '.join('`%s`' % e['message'] for e in m['errors']) or 'none declared'))
    out.append('')
    if m['params']:
        out += ['Parameters:', '', '| Name | Required | Schema | Values |', '|:---|:---|:---|:---|']
        for p in m['params']:
            s = p.get('schema', {})
            out.append('| `%s` | %s | %s | %s |' % (p['name'], 'yes' if p.get('required') else 'no', schema_text(s, link),
                                                   cell(schematext.values_text(s, comp)) or '-'))
        out.append('')
        for g in m.get('x-params-any-of', []):
            out += ['Give at least one of %s.' % ', '.join('`%s`' % n for n in g), '']
    else:
        out += ['Parameters: none.', '']
    out += ['Result `%s`: %s' % (m['result'].get('name', 'result'), schema_text(m['result'].get('schema', {}), link)),
            '']
    if 'x-previous' in m:
        out += ['What it replaced (`previous`): %s' % schema_text(m['x-previous'], link), '']
    if examples and m.get('examples'):
        return out + ['Examples: [%s](%s).' % (examples, examples), '']
    for ex in m.get('examples', []):
        out += example_md(m, ex, 'Example: %s' % ex['name'], depth)
    return out


def example_md(m, ex, title, depth=None):
    """An example: its call (the op, args, allow), the CLI spelling of it on a line labeled CLI, its answer."""
    params = ex.get('params', [])
    secret = [p['name'] for p in m['params'] if p.get('x-secret')]
    out = [title, ''] + ([ex['description'], ''] if ex.get('description') else []) + [
        call_text(m['name'], params, m['x-safety']), '',
        'CLI: `%s`' % cli_line(m['name'], params, m['x-safety'], secret), '']
    if 'result' in ex:
        out += ['Its `result`:', '', '```json', fold(ex['result']['value'], depth), '```', '']
    else:
        out += ['Refused, nothing sent; the error envelope (abridged):', '', '```json',
                fold({'ok': False, 'op': m['name'], 'error': ex['x-error']}, depth), '```', '']
    return out


def api_md(cat, held=()):
    validate(cat)
    info = cat.get('info', {})
    out = [HEADER + NOTE, '', '# %s %s' % (info.get('title', ''), info.get('version', '')), '',
           info.get('description', ''), '',
           'Every op is reached the same way: `rtl8814au.call(op, args)` in Python, `%s <op>` on the command line,'
           % CLI,
           'or a tool exported for an LLM harness. AGENTS.md says how to use them; this file is the reference.', '',
           '## Envelope', '']
    for k in ('ok', 'error'):
        v = cat['x-envelope'][k]
        out.append('- %s: `%s`' % (k, v if isinstance(v, str) else compact(v)))
    out += ['', '## Error codes', '', error_table(cat), '## Operations', '', op_table(cat, held)]
    binds = _binds(cat)
    for m in cat['methods']:
        out += method_md(m, binds[m['name']], cat.get('components', {}).get('schemas', {}), held)
    out += ['## Schemas', '']
    for name in sorted(cat.get('components', {}).get('schemas', {})):
        out += ['### %s' % name, '', '```json', pretty(cat['components']['schemas'][name]), '```', '']
    text = '\n'.join(out)
    return re.sub(r'\n{3,}', '\n\n', text).rstrip('\n') + '\n'


FOLDS = [None] + list(range(16, -1, -1))   # the JSON depths a reference file tries, roomiest first


def lines(text):
    return text.count('\n') + (0 if text.endswith('\n') or not text else 1)


def reference(h1, line, body):
    """A generated reference file: the license header and NOTE, then H1, its one-line description, the parent."""
    text = '\n'.join([HEADER + NOTE, '# %s' % h1, '', cell(line), '', PARENT, ''] + body)
    return re.sub(r'\n{3,}', '\n\n', text).rstrip('\n') + '\n'


def fitted(rel, h1, line, body, cap):
    """The file rel as reference(h1, line, body(depth)) at the roomiest JSON depth that fits cap lines."""
    for depth in FOLDS:
        text = reference(h1, line, body(depth))
        if lines(text) <= cap:
            return text
    raise DocsError('%s: %d lines even with its JSON folded to one line per value, over %d; split it in docs.py'
                    % (rel, lines(text), cap))


def ops_link(n):
    """Where an op file links a schema: its schema-<Name>.md beside it."""
    return 'schema-%s.md' % n


def ops_files(cat, held, cap, kept=None):
    """{rel: text} of the op-*.md files: one per namespace while it fits, else per op, else per op plus its
    examples. KEPT ({namespace: [op, ...]}, KEPT_REFS) names the ops a released op-<namespace>.md served: a
    namespace that outgrows its file keeps that file with those ops, and only its other ops get their own."""
    binds = _binds(cat)
    comp = cat.get('components', {}).get('schemas', {})
    spaces = {}
    for m in cat['methods']:
        spaces.setdefault(m['name'].split('.')[0], []).append(m)
    kept = kept or {}
    for ns, names in sorted(kept.items()):
        unknown = sorted(set(names) - set(m['name'] for m in spaces.get(ns, [])))
        if unknown:
            raise DocsError('%s: op-%s.md keeps %s, which the catalog has not in that namespace'
                            % (KEPT_REFS, ns, ', '.join(unknown)))

    def ns_file(ns, ms):
        return reference('%s ops' % ns, 'The ops of the `%s` namespace: %s.' % (ns, ', '.join('`%s`' % m['name']
                                                                                                for m in ms)),
                         sum((method_md(m, binds[m['name']], comp, held, ops_link, '##') for m in ms), []))
    out = {}
    for ns, ms in spaces.items():
        rel = '%s/op-%s.md' % (REFS, ns)
        text = ns_file(ns, ms)
        if lines(text) <= cap:
            out[rel] = text
            continue
        if ns in kept:
            # a served name stays: the released namespace file keeps its ops, the ops added since get their own
            held_here = [m for m in ms if m['name'] in kept[ns]]
            text = ns_file(ns, held_here)
            if lines(text) > cap:
                raise DocsError('%s: %d lines, over the cap of %d, with the ops %s keeps in it'
                                % (rel, lines(text), cap, KEPT_REFS))
            out[rel] = text
            ms = [m for m in ms if m['name'] not in kept[ns]]
        for m in ms:
            rel = '%s/op-%s.md' % (REFS, m['name'])
            text = reference(m['name'], m['summary'], method_md(m, binds[m['name']], comp, held, ops_link, None))
            if lines(text) <= cap:
                out[rel] = text
                continue
            exs = 'op-%s-examples.md' % m['name']
            out[rel] = fitted(rel, m['name'], m['summary'],
                              lambda d: method_md(m, binds[m['name']], comp, held, ops_link, None, exs, d), cap)
            rel = '%s/%s' % (REFS, exs)
            out[rel] = fitted(rel, '%s examples' % m['name'],
                              "The catalog's examples of `%s`: each call and its answer." % m['name'],
                              lambda d: sum((example_md(m, ex, 'Example: %s' % ex['name'], d)
                                             for ex in m['examples']), []), cap)
    return out


def schema_files(cat, cap):
    """{rel: text} of the schema-*.md files: one per schema of the catalog."""
    out = {}
    for name, s in sorted(cat.get('components', {}).get('schemas', {}).items()):
        rel = '%s/schema-%s.md' % (REFS, name)
        desc = s.get('description') if isinstance(s.get('description'), str) else ''
        out[rel] = fitted(rel, name, desc or 'The `%s` schema of the catalog.' % name,
                          lambda d: ['```json', fold(s, d), '```'], cap)
    return out


def head_line(rel, text):
    """The one-line description of a reference file: the line after its H1 (leading comments skipped)."""
    ls = [x for x in text.split('\n') if not x.startswith('<!--')]
    if len(ls) < 3 or not ls[0].startswith('# ') or ls[1] or not ls[2].strip() or ls[2].startswith('#'):
        raise DocsError('%s: no H1 followed by a blank line and a one-line description' % rel)
    return ls[2].strip()


INDEX_GROUPS = {'Topics': None, 'Ops': 'op-', 'Schemas': 'schema-'}   # in this order (dicts keep it)


def index_md(refs, cap):
    """index.md: every reference file of refs ({rel: text}) both entries share (SDK_ONLY aside) with its
    description, grouped: the hand-written topics, then the op files, then the schema files."""
    groups = dict((g, []) for g in INDEX_GROUPS)
    for rel in sorted(refs):
        name = rel[len(REFS) + 1:]
        if name[:-3] in SDK_ONLY:
            continue
        g = next((t for t, prefix in INDEX_GROUPS.items() if prefix and name.startswith(prefix)), 'Topics')
        groups[g].append('- [%s](%s): %s' % (name, name, head_line(rel, refs[rel])))
    body = []
    for g in INDEX_GROUPS:
        if groups[g]:
            body += ['## %s' % g, ''] + groups[g] + ['']
    text = reference('%s references' % SKILL, 'Every reference the %s skill and its MCP entry share, with its '
                     'one-line description.' % SKILL, body)
    if lines(text) > cap:
        raise DocsError('%s: %d lines, over %d; split it by directory in docs.py' % (INDEX, lines(text), cap))
    return text


def kept_refs(root):
    """{namespace: [op, ...]} of KEPT_REFS under ROOT ({} when the tree has none)."""
    path = os.path.join(root, KEPT_REFS)
    if not os.path.isfile(path):
        return {}
    with open(path, encoding='utf-8') as f:
        return json.load(f)['kept']


def released_problems(root, served):
    """A problem for each reference name RELEASED_REFS says an entry served at the last release that the entry
    does not serve now (SERVED: {skill: set of paths inside it}); none when the tree has no RELEASED_REFS. A name
    only still on disk counts as gone: --write would delete it."""
    path = os.path.join(root, RELEASED_REFS)
    if not os.path.isfile(path):
        return []
    with open(path, encoding='utf-8') as f:
        base = json.load(f)
    out = []
    for skill, names in sorted(base['names'].items()):
        for name in sorted(set(names) - served.get(skill, set())):
            out.append('skills/%s/%s: served by release %s and made no more; a client reads it by that name, so it '
                       'stays (a namespace file over the cap keeps its released ops: %s), or a major bump retires it '
                       'from %s' % (skill, name, base['release'], KEPT_REFS, RELEASED_REFS))
    return out


def released_json(root, tag):
    """RELEASED_REFS's text for release TAG: the references/*.md names each entry's manifest.json lists at TAG."""
    def at(rel):
        return subprocess.run(['git', '-C', root, 'show', '%s:%s' % (tag, rel)], check=True, capture_output=True,
                              text=True).stdout
    commit = subprocess.run(['git', '-C', root, 'rev-parse', '%s^{commit}' % tag], check=True, capture_output=True,
                            text=True).stdout.strip()
    names = {}
    for skill, rel in ((SKILL, MANIFEST), (MCP_SKILL, MCP_MANIFEST)):
        names[skill] = sorted(p for p in json.loads(at(rel))['files'] if p.startswith('references/'))
    about = ('The reference names each entry of the skill served at release %s (commit %s): the references/*.md '
             'files its manifest.json lists there. A client reads a reference by its name, so docs.py fails while one '
             'of them is made no more. Regenerate after each release: tools/api-manifest/docs.py --released <tag>. '
             'Only a major bump of the catalog retires a name, by taking it out here.' % (tag, commit))
    return json.dumps({'about': about, 'release': tag, 'commit': commit,
                       'catalog': json.loads(at(CATALOG))['info']['version'], 'names': names},
                      indent=2, sort_keys=True) + '\n'


def skill_outputs(cat, held, cap=CAP, hand=(), kept=None):
    """[(rel, text)] of the skill's generated references: op-*.md, schema-*.md, then index.md over those and hand
    (the hand-written reference files, [(rel, text)]). KEPT: the ops each released namespace file keeps."""
    validate(cat)
    gen = ops_files(cat, held, cap, kept)
    gen.update(schema_files(cat, cap))
    refs = dict(gen)
    refs.update(hand)
    return sorted(gen.items()) + [(INDEX, index_md(refs, cap))]


def reference_files(root):
    """[(rel, text)] of every Markdown file under REFS, sorted."""
    out = []
    for d, dirs, files in os.walk(os.path.join(root, REFS)):
        dirs.sort()
        for f in sorted(files):
            if f.endswith('.md'):
                rel = os.path.relpath(os.path.join(d, f), root).replace(os.sep, '/')
                with open(os.path.join(d, f), encoding='utf-8') as fh:
                    out.append((rel, fh.read()))
    return out


def flat(rel):
    """Whether rel is a reference file the contract allows: references/<name>.md, name a REF_NAME."""
    d, _, f = rel.rpartition('/')
    return d == REFS and f.endswith('.md') and bool(REF_NAME.match(f[:-3]))


def generated(rel):
    return rel == INDEX or (flat(rel) and rel[len(REFS) + 1:].startswith(GENERATED_PREFIXES))


def layout_problems(root):
    """Each Markdown file under references/ that is not a flat references/<name>.md."""
    return ['%s: not a flat references/<name>.md (name %s); move or rename it' % (rel, REF_NAME.pattern)
            for rel, _ in reference_files(root) if not flat(rel)]


# The generated blocks of hand-written references: (file, ((block, renderer), ...)). A file that is not there
# is skipped (C16 holds SKILL.md's references to existing files); one that is there needs each block's markers.
BLOCKS = ((REFS + '/operations.md', (('ops', op_table),)), (REFS + '/error-codes.md', (('errors', error_table),)))
# AGENTS.md's one generated block: the rules of SKILL.md, verbatim (one source).
RULES_BLOCK = 'rules'
RULES_HEADING = '## Rules'
RULES_NOTE = ('<!-- Generated from %s (the rules as the SDK spells them) by tools/api-manifest/docs.py --write; '
              'rule C6 of make check compares it. -->' % ENTRIES)
# A flag value as a shell passes it: double- or single-quoted, or a bare word (inline code's backtick ends it).
_FLAG = r"--(?!args )[a-z-]+(?: (?!--)(?:\"[^\"]*\"|'[^']*'|[^\s'\"`]+))?"
CLI_CALL = re.compile(r"python -m rtl8814au (\w+\.[\w.]+)((?: %s)*)(?: --args '([^']*)')?((?: %s)*)" % (_FLAG, _FLAG))
CLI_FLAG = re.compile(r'--([a-z-]+)(?: ((?!--)(?:"[^"]*"|\'[^\']*\'|[^\s\'"`]+)))?')
CLI_OPTIONS = ('dry-run', 'no-strict', 'timeout-ms', 'allow')
# A value the reader takes from the adapter at run time (decision 44): a shell variable ("$FREQ") or a Python name.
# Its parameter's name is checked; the value is the reader's.
VARIABLE = object()
# A call written surface-neutrally: op `<op>`, args `{...}` (JSON; a bare UPPER_CASE value is the reader's, like a
# shell variable), allow `<class>`; checked when it gives args. A dry run is a dry run named after it.
NEUTRAL_CALL = re.compile(r'\b[Oo]p `(?P<op>[a-z][a-z0-9_]*\.[a-z0-9_.]+)`,\s+args\s+`(?P<args>\{[^`]*\})`'
                          r'(?:,\s+allow\s+`(?P<allow>[a-z]+)`)?(?P<after>[^.;]*)')
NEUTRAL_VARIABLE = re.compile(r'"(\w+)":\s*([A-Z][A-Z0-9_]*)\b')
PY_CALL = re.compile(r'rtl8814au\.call\((?P<q>["\'])(?P<op>[^"\']+)(?P=q)(?:, (?P<args>\{[^{}]*\}))?(?P<kw>[^)]*)\)?')
# The hand-written files whose op calls are checked; a directory: every .md under it, generated references aside.
GUIDES = (AGENTS_MD, 'README.md', 'docs', 'python/README.md', SKILL_DIR, MCP_DIR)
# The driver's option table (one row per module parameter), its Default column checked against PARAMS.
OPTIONS = 'docs/options.md'


def param_problems(cat, op, args, present=()):
    """What is wrong with calling OP with ARGS (a dict), by the catalog's params. PRESENT names params that are
    given with a value the text does not spell out (a variable): they count as given, unchecked."""
    m = dict((x['name'], x) for x in cat['methods']).get(op)
    if m is None:
        return ['%s is not an op of the catalog' % op]
    params = dict((p['name'], p) for p in m['params'])
    given = set(args) | set(present)
    out = ['%s: unknown parameter %s' % (op, k) for k in sorted(given - set(params))]
    out += ['%s: required parameter %s missing' % (op, p['name'])
            for p in m['params'] if p.get('required') and p['name'] not in given]
    out += ['%s: give at least one of %s' % (op, ', '.join(g))
            for g in m.get('x-params-any-of', []) if not set(g) & given]
    for k in sorted(set(args) & set(params)):
        if args[k] is not VARIABLE:
            out += ['%s: %s' % (op, e.replace('$', k, 1))
                    for e in schema_problems(cat, args[k], params[k].get('schema', {}))]
    return out


def resolved(cat, s):
    try:
        return schematext.resolve(s, cat.get('components', {}).get('schemas', {}))
    except schematext.SchemaTextError as e:
        raise DocsError(str(e))


def flag_value(cat, s, text):
    """TEXT of a `--<param> VALUE` flag as the command line reads it for schema S (cli.py's _value): a comma list
    for an array, true/false for a boolean (or an enum of booleans), a number for an integer (or an enum of
    integers), else the text; a shell variable is VARIABLE."""
    if text.startswith('$'):
        return VARIABLE
    s = resolved(cat, s)
    t, enum = s.get('type'), s.get('enum')
    if t == 'array':
        return [flag_value(cat, s.get('items', {}), x) for x in text.split(',') if x != '']
    if t == 'boolean' or (t is None and enum and all(isinstance(e, bool) for e in enum)):
        return text == 'true' if text in ('true', 'false') else text
    if t == 'integer' or (t is None and enum and all(isinstance(e, int) for e in enum)):
        try:
            return int(text)
        except ValueError:
            return text
    return text


def cli_flags(cat, op, flags):
    """The parameters given as flags in FLAGS (the text after the op name), the --allow classes and --dry-run."""
    m = dict((x['name'], x) for x in cat['methods']).get(op)
    params = dict((p['name'], p) for p in (m['params'] if m else []))
    args, allowed, dry = {}, [], False
    for name, value in CLI_FLAG.findall(flags):
        if len(value) > 1 and value[0] == value[-1] and value[0] in '"\'':
            value = value[1:-1]
        if name == 'dry-run':
            dry = True
        elif name == 'allow':
            allowed.append(value)
        elif name not in CLI_OPTIONS:
            p = name.replace('-', '_')
            v = flag_value(cat, params[p].get('schema', {}), value) if p in params else value
            args[p] = args[p] + v if isinstance(v, list) and isinstance(args.get(p), list) else v
    return args, allowed, dry


def python_args(raw):
    """The dict literal RAW of an rtl8814au.call, its names (variables) read as VARIABLE."""
    try:
        return json.loads(raw)
    except ValueError as first:
        try:
            node = ast.parse(raw, mode='eval').body
        except SyntaxError:
            raise first
        if not isinstance(node, ast.Dict) or not all(isinstance(k, ast.Constant) and isinstance(k.value, str)
                                                      for k in node.keys):
            raise first
        out = {}
        for k, v in zip(node.keys, node.values):
            try:
                out[k.value] = ast.literal_eval(v)
            except ValueError:
                out[k.value] = VARIABLE  # an expression: the reader's value at run time
        return out


def schema_problems(cat, value, s):
    """VALUE against the catalog schema S (its $refs resolved in components.schemas), by the C2 validator."""
    defs = json.loads(json.dumps(cat.get('components', {}).get('schemas', {})).replace(REF, '#/definitions/'))
    s = json.loads(json.dumps(s).replace(REF, '#/definitions/'))
    s['definitions'] = defs
    try:
        return schema.validate(value, s)
    except schema.SchemaError as e:
        return ['the schema cannot be checked: %s' % e]


def allow_problem(cat, op, allowed, dry_run, how):
    """An op of a class in NEEDS_ALLOW runs only with that class allowed (or as a dry run)."""
    m = dict((x['name'], x) for x in cat['methods']).get(op)
    if m is None or m['x-safety'] not in NEEDS_ALLOW or dry_run or m['x-safety'] in allowed:
        return []
    c = m['x-safety']
    return ['%s is %s: it needs %s' % (op, c, how % c)]


def neutral_problems(cat, rel, text):
    """Every surface-neutral call in TEXT that gives args, checked against the catalog like a CLI line."""
    out = []
    for m in NEUTRAL_CALL.finditer(text):
        n = text.count('\n', 0, m.start()) + 1
        op, raw = m.group('op'), m.group('args')
        present = [k for k, _ in NEUTRAL_VARIABLE.findall(raw)]
        try:
            args = json.loads(NEUTRAL_VARIABLE.sub(lambda v: '"%s": null' % v.group(1), raw))
        except ValueError as e:
            out.append('%s:%d: %s: the args are not JSON (%s)' % (rel, n, op, e))
            continue
        for k in present:
            args[k] = VARIABLE
        dry = 'dry run' in m.group('after') or '"dry_run": true' in m.group('after')
        out += ['%s:%d: %s' % (rel, n, x) for x in param_problems(cat, op, args) +
                allow_problem(cat, op, [m.group('allow')] if m.group('allow') else [], dry, 'allow `%s` (or a dry run)')]
    return out


def call_problems(cat, rel, text):
    """Every op call written in TEXT (CLI lines, rtl8814au.call, surface-neutral calls) checked against the
    catalog."""
    out = neutral_problems(cat, rel, text)
    for n, line in enumerate(text.splitlines(), 1):
        found = []
        for m in CLI_CALL.finditer(line):
            flag_args, allowed, dry = cli_flags(cat, m.group(1), m.group(2) + m.group(4))
            if flag_args and m.group(3) is not None:
                out.append('%s:%d: %s: give the parameters either as --args JSON or as flags, not both'
                           % (rel, n, m.group(1)))
                continue
            found.append((m.group(1), m.group(3) if m.group(3) is not None else flag_args, json.loads, allowed, dry,
                          '--allow %s (or --dry-run)'))
        for m in PY_CALL.finditer(line):
            kw = m.group('kw') or ''
            al = re.search(r'allow=[\[(]([^\])]*)', kw)
            given = re.search(r'allow=(?![\[(\'"])', kw)  # allow from a variable: the reader's choice
            found.append((m.group('op'), m.group('args'), python_args,
                          re.findall(r'\w+', al.group(1)) if al else [], 'dry_run=True' in kw or bool(given),
                          "allow=['%s'] (or dry_run=True)"))
        for op, raw, parse, allowed, dry, how in found:
            try:
                args = raw if isinstance(raw, dict) else (parse(raw) if raw else {})
            except ValueError as e:
                out.append('%s:%d: %s: the arguments are not JSON (%s)' % (rel, n, op, e))
                continue
            out += ['%s:%d: %s' % (rel, n, p)
                    for p in param_problems(cat, op, args) + allow_problem(cat, op, allowed, dry, how)]
    return out


PY_BLOCK = re.compile(r'^```python\n(.*?)^```', re.M | re.S)
INLINE_CODE = re.compile(r'`([^`\n]*\b(?:Interface|Monitor|Adapter|Client|client|call)\([^`\n]*\))`')
SUBJECTS = ('Interface', 'Monitor', 'Adapter')
UNKNOWN = object()
SIGNATURE = re.compile(r'[(,]\s*\*\s*,')
# the members of the runtime bases that are methods, with (positional names, keyword names); the other members
# objgen.FIXED reserves are properties
FIXED_METHODS = {
    ('Client', 'adapters'): ([], []),
    ('Client', 'interfaces'): (['adapter'], ['adapter']),
    ('Adapter', 'interfaces'): ([], []),
}


def _literal(node):
    try:
        return ast.literal_eval(node)
    except ValueError:
        return UNKNOWN


class _Objects(object):
    """Resolve the receiver of each call in a guide's Python to the object API. A receiver is ('subject', cls, ns,
    subject value), ('client', None, group or None, None) or ('module', ...) for rtl8814au itself. Imports (with
    aliases), assignments, for loops and indexing over discovery bind names; names live for the whole file."""

    def __init__(self, binds, inline=False):
        self.binds = binds
        self.names = {'rtl8814au': ('module', None, None, None)}
        if inline:  # prose writes the package's names bare: `Interface('wlan0').info()`
            for n in SUBJECTS + ('Client', 'client', 'call', 'interfaces', 'adapters'):
                self.names[n] = ('export', n, None, None)

    def root(self, func):
        """What a called name stands for: 'Interface', 'client', 'call', 'interfaces', ... or None."""
        if isinstance(func, ast.Name):
            v = self.names.get(func.id)
            if v is not None and v[0] == 'export':
                return v[1]
            return None
        if isinstance(func, ast.Attribute) and isinstance(func.value, ast.Name):
            v = self.names.get(func.value.id)
            if v is not None and v[0] == 'module':
                return func.attr
        return None

    def resolve(self, e):
        if isinstance(e, ast.Name):
            v = self.names.get(e.id)
            return v if v is not None and v[0] in ('subject', 'client') else None
        if isinstance(e, ast.Subscript):
            return self.element(e.value)
        if isinstance(e, ast.Call):
            root = self.root(e.func)
            if root in SUBJECTS:
                return ('subject', root, None, _literal(e.args[0]) if e.args else UNKNOWN)
            if root in ('client', 'Client'):
                return ('client', None, None, None)
            return None
        if isinstance(e, ast.Attribute):
            base = self.resolve(e.value)
            if base is None:
                return None
            kind, cls, ns, subj = base
            if kind == 'client' and ns is None and any(b['group'] == e.attr for b in self.binds):
                return ('client', None, e.attr, None)
            if kind == 'subject' and ns is None:
                if cls == 'Interface' and e.attr == 'monitor':
                    return ('subject', 'Monitor', None, subj)
                if cls == 'Monitor' and e.attr == 'interface':
                    return ('subject', 'Interface', None, subj)
                if any(b['subject'] == cls and b['namespace'] == e.attr for b in self.binds):
                    return ('subject', cls, e.attr, subj)
        return None

    def element(self, it):
        """What one element of IT is when IT is a discovery call: interfaces() -> Interface, adapters() -> Adapter."""
        if not isinstance(it, ast.Call):
            return None
        if isinstance(it.func, ast.Attribute):
            attr = it.func.attr
            if not (self.root(it.func) == attr or self.resolve(it.func.value)):
                return None
        else:
            attr = self.root(it.func)
        cls = {'interfaces': 'Interface', 'adapters': 'Adapter'}.get(attr)
        return ('subject', cls, None, UNKNOWN) if cls else None

    def bind_import(self, node):
        if isinstance(node, ast.Import):
            for a in node.names:
                if a.name == 'rtl8814au':
                    self.names[a.asname or a.name] = ('module', None, None, None)
        elif isinstance(node, ast.ImportFrom) and node.module == 'rtl8814au':
            for a in node.names:
                self.names[a.asname or a.name] = ('export', a.name, None, None)


def _allowed(value):
    """(class names, written as a string) of an allow= value; (None, False) when the text does not spell it out."""
    if value is UNKNOWN:
        return None, False
    if isinstance(value, str):
        return [value], True
    return list(value or ()), False


def _call_call(cat, call, how, string_ok):
    """rtl8814au.call(op, args, ...) or Client.call(op, args, ...): the op, its args and its allow."""
    op = _literal(call.args[0]) if call.args else UNKNOWN
    args = _literal(call.args[1]) if len(call.args) > 1 else {}
    if op is UNKNOWN or args is UNKNOWN or not isinstance(args, dict):
        return []
    kw = dict((k.arg, _literal(k.value)) for k in call.keywords)
    allowed, as_string = _allowed(kw.get('allow', ()))
    out = []
    if as_string and not string_ok:
        out.append('rtl8814au.call takes allow as a list of class names, not a string')
    out += param_problems(cat, op, args)
    if allowed is not None:
        out += allow_problem(cat, op, allowed, kw.get('dry_run') is True, how)
    return out


def _fixed_problem(cls, meth, call, objgen_mod):
    """A call of a member the runtime base defines: only its methods can be called, with their arguments."""
    if meth not in objgen_mod.FIXED[cls]:
        return ['%s has no method %s' % (cls, meth)]
    sig = FIXED_METHODS.get((cls, meth))
    if sig is None:
        return ['%s.%s is not a method' % (cls, meth)]
    pos, kws = sig
    out = []
    if len(call.args) > len(pos):
        out.append('%s.%s takes at most %d positional argument%s, not %d' % (
            cls, meth, len(pos), '' if len(pos) == 1 else 's', len(call.args)))
    out += ['%s.%s takes no keyword %s' % (cls, meth, k.arg) for k in call.keywords if k.arg not in kws]
    return out


def _call_problem(cat, objgen_mod, binds, base, call):
    """The problems of CALL (an ast.Call on an object API receiver BASE)."""
    kind, cls, ns, subj = base
    meth = call.func.attr
    if kind == 'client':
        if ns is None:
            if meth == 'call':
                return _call_call(cat, call, "allow='%s' (or dry_run=True)", True)
            return _fixed_problem('Client', meth, call, objgen_mod)
        label = 'client().%s.%s' % (ns, meth)
        b = [x for x in binds if x['group'] == ns and x['method'] == meth]
        if not b:
            return ['client().%s has no method %s' % (ns, meth)]
        pos, kw = b[0]['client_positional'], b[0]['client_keyword']
    else:
        where = cls + ('.' + ns if ns else '')
        b = [x for x in binds if x['subject'] == cls and x['namespace'] == ns and x['method'] == meth]
        if not b:
            if ns is None:
                return _fixed_problem(cls, meth, call, objgen_mod)
            return ['%s has no method %s' % (where, meth)]
        label = '%s.%s' % (where, meth)
        pos, kw = b[0]['positional'], b[0]['keyword']
    b = b[0]
    op = b['op']
    out = []
    if len(call.args) > len(pos):
        n = len(pos)
        out.append('%s: %s takes %d positional argument%s, not %d' % (op, label, n, '' if n == 1 else 's',
                                                                     len(call.args)))
    args, present = {}, set()

    def put(name, node):
        v = _literal(node)
        if v is UNKNOWN:
            present.add(name)
        else:
            args[name] = list(v) if isinstance(v, tuple) else v

    if kind == 'subject':
        if subj is UNKNOWN:
            present.add(b['subject_param'])
        else:
            args[b['subject_param']] = subj
    for p, node in zip(pos, call.args):
        put(p['name'], node)
    opts = {}
    names = set(p['name'] for p in pos + kw)
    for k in call.keywords:
        if k.arg in objgen_mod.OPTIONS:
            if k.arg not in b['options']:
                out.append('%s: %s takes no %s' % (op, label, k.arg))
            opts[k.arg] = _literal(k.value)
        elif k.arg in names:
            put(k.arg, k.value)
        else:
            args[k.arg] = None
    out += param_problems(cat, op, args, present)
    allowed, _ = _allowed(opts.get('allow', ()))
    if allowed is not None:
        out += allow_problem(cat, op, allowed, opts.get('dry_run') is True, "allow='%s' (or dry_run=True)")
    return out


def _bound_op(binds, base, call):
    """The op a method call on BASE runs ([] when it names none)."""
    kind, cls, ns, _ = base
    meth = call.func.attr
    if kind == 'client':
        return [b['op'] for b in binds if ns is not None and b['group'] == ns and b['method'] == meth]
    return [b['op'] for b in binds if b['subject'] == cls and b['namespace'] == ns and b['method'] == meth]


def _walk_calls(tree, objs):
    """(receiver, call) of every call in TREE in source order, binding names on the way; the receiver of a module
    call (rtl8814au.call, or call imported from it) is ('module-call', ...)."""
    out = []

    def bind(target, value):
        if isinstance(target, ast.Name) and value is not None:
            objs.names[target.id] = value

    def visit(node):
        if isinstance(node, (ast.Import, ast.ImportFrom)):
            objs.bind_import(node)
            return
        if isinstance(node, ast.Assign) and len(node.targets) == 1:
            visit(node.value)
            bind(node.targets[0], objs.resolve(node.value))
            return
        if isinstance(node, ast.For):
            visit(node.iter)
            bind(node.target, objs.element(node.iter))
            for x in node.body + node.orelse:
                visit(x)
            return
        if isinstance(node, ast.Call):
            for x in [node.func] + node.args + [k.value for k in node.keywords]:
                visit(x)
            if objs.root(node.func) == 'call':
                out.append((('module-call', None, None, None), node))
            elif isinstance(node.func, ast.Attribute):
                base = objs.resolve(node.func.value)
                if base is not None:
                    out.append((base, node))
            return
        for x in ast.iter_child_nodes(node):
            visit(x)

    visit(tree)
    return out


def object_call_problems(cat, rel, text, held=()):
    """Every object-API call written in TEXT (```python blocks, and inline code that calls Interface, Monitor,
    Adapter, Client, client() or call) against the binding of tools/api-manifest/objgen.py and the catalog's
    params; rtl8814au.call in any quoting and under any import name too. A python block must parse; the names a
    block binds hold for the rest of the file. A method of an op HELD (api/pending.json) does not exist in this
    build, so a guide that calls it fails."""
    import objgen
    binds = objgen.binding(cat)
    out = []
    pieces = []
    for m in PY_BLOCK.finditer(text):
        pieces.append((text.count('\n', 0, m.start(1)) + 1, m.group(1), 'exec'))
    for n, line in enumerate(text.splitlines(), 1):
        for m in INLINE_CODE.finditer(line):
            pieces.append((n, m.group(1), 'eval'))
    pieces.sort(key=lambda x: x[0])
    objs = _Objects(binds)
    for first, src, mode in pieces:
        try:
            tree = ast.parse(src, mode=mode)
        except SyntaxError as e:
            if mode == 'eval' and SIGNATURE.search(src):
                continue  # inline code that writes a signature (a bare * marker), not a call
            out.append('%s:%d: the python %s does not parse: %s' % (
                rel, first + (e.lineno or 1) - 1, 'block' if mode == 'exec' else 'code', e.msg))
            continue
        for base, call in _walk_calls(tree, objs if mode == 'exec' else _Objects(binds, inline=True)):
            line = first + call.lineno - 1
            if base[0] == 'module-call':
                ps = _call_call(cat, call, "allow=['%s'] (or dry_run=True)", False)
            else:
                ps = _call_problem(cat, objgen, binds, base, call)
                ps += ['%s: the op is pending in this build (api/pending.json): it has no method yet' % op
                       for op in _bound_op(binds, base, call) if op in held]
            out += ['%s:%d: %s' % (rel, line, p) for p in ps]
    return out


VERSION = r'v(?:<version>|[0-9][\w.+-]*)'
INSTALL_FORMS = (
    re.compile(r'pip install "git\+https://github\.com/Andrei-Dr/8814au\.git(?:@%s)?"$' % VERSION),
    re.compile(r'pip install rtl8814au --find-links https://github\.com/Andrei-Dr/8814au/releases/expanded_assets/%s$'
               % VERSION),
    re.compile(r'pip install -e \.$'),
    # the adapters' extras (rtl8814au.ext): the same two sources, the extra named on the requirement
    re.compile(r'pip install "rtl8814au\[(?:scapy|dpkt)\] @ git\+https://github\.com/Andrei-Dr/8814au\.git(?:@%s)?"$'
               % VERSION),
    re.compile(r'pip install "rtl8814au\[(?:scapy|dpkt)\]" --find-links '
               r'https://github\.com/Andrei-Dr/8814au/releases/expanded_assets/%s$' % VERSION),
)
PIP = re.compile(r'pip install [^`\n]*')


OPTION_ROW = re.compile(r'^\| `(rtw_\w+)` \| ([^|]*) \|', re.M)
PARAMS = 'api/params.json'


def option_default_problems(params, rel, text):
    """Each option-table row of a module parameter in TEXT starts its Default cell with the default PARAMS (the
    generated api/params.json) gives that parameter."""
    defaults = dict((p['name'], p['default']) for p in params['params'])
    out = []
    for m in OPTION_ROW.finditer(text):
        n = text.count('\n', 0, m.start()) + 1
        name, cell_text = m.group(1), m.group(2).strip()
        if name not in defaults:
            out.append('%s:%d: %s is not a module parameter of %s' % (rel, n, name, PARAMS))
        elif cell_text.split(' ')[0] != defaults[name]:
            out.append('%s:%d: %s: the default column says %r, %s says %s' % (rel, n, name, cell_text,
                                                                             PARAMS, defaults[name]))
    return out


def install_problems(rel, text):
    """Every `pip install` of this package written in TEXT must be one of INSTALL_FORMS: from the repository
    (optionally pinned to a release tag), from a release's assets, or editable from a checkout. PyPI is not
    one of them until the package is published there; until then `pip install rtl8814au` may only appear on a
    line that says it is "not yet published"."""
    out = []
    for n, line in enumerate(text.splitlines(), 1):
        for m in PIP.finditer(line):
            cmd = m.group(0).split(' #')[0].strip()
            if '8814au' not in cmd:
                continue
            if cmd == 'pip install rtl8814au' and 'not yet published' in line:
                continue
            if not any(f.match(cmd) for f in INSTALL_FORMS):
                out.append('%s:%d: install line is not a supported form: %s' % (rel, n, cmd))
    return out


def source_text(used, modeled):
    """The description of a generated example: the recordings its run replayed (file names under FIXTURES) and
    the answers the fake still models (ids of OWED)."""
    src = ('the recordings %s (%s)' % (', '.join(used), FIXTURES)) if used else 'no kernel answer'
    text = '%s from %s' % (GENERATED, src)
    if modeled:
        text += '; modeled, not yet recorded: %s (%s)' % (', '.join(modeled), OWED)
    return text + ". One adapter's answer: yours reports its own."


def fixture_files(directory):
    """The recordings under DIRECTORY, by their path relative to it ('/'-separated): a recording of one world
    state may sit in a subdirectory named by the state (fixtures/nl80211/<state>/)."""
    out = set()
    for d, _, files in os.walk(directory):
        rel = os.path.relpath(d, directory)
        for f in files:
            if f.endswith('.json'):
                out.add(f if rel == '.' else '/'.join(rel.split(os.sep) + [f]))
    return out


def pending_ops(root):
    """The ops api/pending.json lists (the catalog names them ahead of the SDK's code): no object-API method, no
    tool, and hand-written examples only."""
    path = os.path.join(root, PENDING)
    if not os.path.isfile(path):
        return []
    with open(path, encoding='utf-8') as f:
        return [x['requires']['op'] for x in json.load(f).get('pending', []) if 'op' in x.get('requires', {})]


def source_problems(cat, pending, fixtures, owed):
    """Every example of CAT is generated (its description is exactly a source_text() whose recordings are files
    of FIXTURES and whose modeled answers are ids of OWED), or belongs to an op in PENDING and says it is written
    by hand while the op is pending."""
    out = []
    for m in cat['methods']:
        for ex in m.get('examples', []):
            d = ex.get('description', '')
            where = '%s: example %r' % (m['name'], ex.get('name'))
            if m['name'] in pending:
                if not d.startswith(WRITTEN % m['name']):
                    out.append('%s: %s is pending, so its description must start "%s"'
                               % (where, m['name'], WRITTEN % m['name']))
            elif d.startswith(WRITTEN % m['name']):
                out.append('%s: %s is no longer in %s; generate its examples with python/tests/catalog_examples.py '
                           '--write' % (where, m['name'], PENDING))
            elif not SOURCE.match(d):
                out.append('%s: typed by hand; every example is a run over the recorded adapter: '
                           'python/tests/catalog_examples.py --write' % where)
            else:
                g = SOURCE.match(d)
                for name in (g.group('rec').split(', ') if g.group('rec') else []):
                    if name not in fixtures:
                        out.append('%s: names the recording %s, which %s does not have' % (where, name, FIXTURES))
                for name in (g.group('mod').split(', ') if g.group('mod') else []):
                    if name not in owed:
                        out.append('%s: names the modeled answer %s, which %s does not list' % (where, name, OWED))
    return out


def guide_texts(root):
    """(relative path, text) of every hand-written file whose calls are checked."""
    out = []
    for rel in GUIDES:
        path = os.path.join(root, rel)
        if os.path.isdir(path):
            names = []
            for d, dirs, files in os.walk(path):
                dirs.sort()
                names += [os.path.relpath(os.path.join(d, f), root).replace(os.sep, '/') for f in sorted(files)
                          if f.endswith('.md')]
            names = [r for r in names if not generated(r) and r != API_MD]
        else:
            names = [rel] if os.path.isfile(path) else []
        for r in names:
            with open(os.path.join(root, r), encoding='utf-8') as f:
                out.append((r, f.read()))
    return out


def splice(text, name, body, rel=AGENTS_MD):
    begin, end = '<!-- %s:begin -->\n' % name, '<!-- %s:end -->' % name
    if text.count(begin) != 1 or text.count(end) != 1:
        raise DocsError('%s: the block %s needs one %s and one %s' % (rel, name, begin.strip(), end))
    a = text.index(begin) + len(begin)
    b = text.index(end)
    if b < a:
        raise DocsError('%s: %s comes before %s' % (rel, end, begin.strip()))
    return text[:a] + body + text[b:]


def version_of(data):
    """A file's version: the first 16 hex digits of the SHA-256 of its bytes."""
    return hashlib.sha256(data).hexdigest()[:16]


def manifest_json(files, previous, now, skill=SKILL):
    """manifest.json of skill over files ({path inside the skill: bytes}; manifest.json itself is never listed):
    each file's version and updated_at, carried from previous (the committed manifest) while the version holds, else
    now; the skill's version hashes every listed path with its version."""
    prev = previous.get('files') if isinstance(previous, dict) else None
    prev = prev if isinstance(prev, dict) else {}
    entries = {}
    for path in sorted(files):
        if path == MANIFEST_NAME:
            continue
        v = version_of(files[path])
        old = prev.get(path)
        kept = old.get('updated_at') if isinstance(old, dict) and old.get('version') == v else None
        entries[path] = {'version': v, 'updated_at': kept if isinstance(kept, str) and ISO_Z.match(kept) else now}
    whole = ''.join('%s\0%s\n' % (p, entries[p]['version']) for p in sorted(entries))
    return json.dumps({'skill': skill, 'version': version_of(whole.encode('utf-8')), 'files': entries},
                      indent=2, sort_keys=True) + '\n'


def skill_files(root, outs):
    """({path inside the skill: bytes}, problems): every file the skill will hold once outs are written (outs over
    the disk), and a problem for each file of the skill the manifest cannot list. A reference that is not flat is
    layout_problems'; a generated file that outs do not make is a stray (main); dot files are ignored."""
    made = dict((rel, text.encode('utf-8')) for rel, text in outs if rel.startswith(SKILL_DIR + '/'))
    files, problems = {}, []
    for d, dirs, names in os.walk(os.path.join(root, SKILL_DIR)):
        dirs[:] = sorted(x for x in dirs if not x.startswith('.'))
        for f in sorted(names):
            rel = os.path.relpath(os.path.join(d, f), root).replace(os.sep, '/')
            if f.startswith('.') or rel == MANIFEST or rel in made:
                continue
            if rel == SKILL_MD or (flat(rel) and not generated(rel)):
                with open(os.path.join(d, f), 'rb') as fh:
                    files[rel[len(SKILL_DIR) + 1:]] = fh.read()
            elif not (rel.startswith(REFS + '/') and f.endswith('.md')):
                problems.append('%s: the skill holds only SKILL.md, references/<name>.md and %s; move it out'
                                % (rel, MANIFEST_NAME))
    for rel, data in made.items():
        files[rel[len(SKILL_DIR) + 1:]] = data
    return files, problems


def committed_manifest(root, rel=MANIFEST):
    """The manifest rel on disk, or None when it is missing or not JSON (then every date is new and C6 shows
    drift)."""
    try:
        with open(os.path.join(root, rel), encoding='utf-8') as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def mcp_served(path):
    """Whether a file of the SDK skill (its path inside the skill) is one the MCP entry serves: a shared reference."""
    return path.startswith('references/') and path.endswith('.md') and path[len('references/'):-3] not in SDK_ONLY


def mcp_outputs(root, files, now, skill_md=None):
    """([(rel, text)], problems): the MCP entry's manifest.json over its SKILL.md (skill_md, the text docs.py
    writes, else the file) and the shared references of files (the SDK skill's {path inside the skill: bytes}); a
    problem for anything else in its directory."""
    d = os.path.join(root, MCP_DIR)
    if not os.path.isdir(d):
        return [], []
    problems = ['%s/%s: the MCP entry holds only SKILL.md and %s; move it out' % (MCP_DIR, f, MANIFEST_NAME)
                for f in sorted(os.listdir(d)) if f not in ('SKILL.md', MANIFEST_NAME) and not f.startswith('.')]
    if not os.path.isfile(os.path.join(root, MCP_SKILL_MD)):
        return [], problems + ['%s: missing; the MCP entry needs it' % MCP_SKILL_MD]
    if skill_md is not None:
        served = {'SKILL.md': skill_md.encode('utf-8')}
    else:
        with open(os.path.join(root, MCP_SKILL_MD), 'rb') as f:
            served = {'SKILL.md': f.read()}
    served.update((p, data) for p, data in files.items() if mcp_served(p))
    # a file's date: the MCP manifest's while its version holds, else the SDK manifest's (the same bytes), else now
    previous = {}
    for rel in (MANIFEST, MCP_MANIFEST):
        m = committed_manifest(root, rel)
        if isinstance(m, dict) and isinstance(m.get('files'), dict):
            previous.update(m['files'])
    return [(MCP_MANIFEST, manifest_json(served, {'files': previous}, now, MCP_SKILL))], problems


def utc_now():
    return datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')


def entries_source(root):
    """The entries' source (ENTRIES), checked: {'surfaces': {'intro', 'rows'}, 'rules': [rule]}, a rule
    {'both': text} or {'sdk': text, 'mcp': text}; None when it is missing and no entry's SKILL.md is there."""
    path = os.path.join(root, ENTRIES)
    if not os.path.isfile(path):
        if any(os.path.isfile(os.path.join(root, rel)) for _, rel in SURFACES):
            raise DocsError('%s: missing; it holds the surfaces table and the rules of both entries' % ENTRIES)
        return None
    with open(path, encoding='utf-8') as f:
        src = json.load(f)
    s = src.get('surfaces') if isinstance(src, dict) else None
    if set(src) != {'surfaces', 'rules'} or not isinstance(s, dict) or set(s) != {'intro', 'rows'}:
        raise DocsError('%s: holds {"surfaces": {"intro", "rows"}, "rules"} and nothing else' % ENTRIES)
    if not (isinstance(s['intro'], str) and s['intro'].endswith(':') and isinstance(s['rows'], list) and s['rows']
            and all(isinstance(r, list) and len(r) == 2 and all(isinstance(c, str) and c and '|' not in c
                                                                     for c in r) for r in s['rows'])):
        raise DocsError('%s: surfaces: an intro ending ":" and rows of [surface, run] without "|"' % ENTRIES)
    if not isinstance(src['rules'], list) or not src['rules']:
        raise DocsError('%s: rules: a list of rules' % ENTRIES)
    for n, r in enumerate(src['rules'], 1):
        if not (isinstance(r, dict) and set(r) in ({'both'}, set(s for s, _ in SURFACES))
                and all(isinstance(t, str) and t.strip() and '\n' not in t for t in r.values())):
            raise DocsError('%s: rule %d is shared ("both") or spelled for each surface (%s), one line of text each'
                            % (ENTRIES, n, ', '.join(s for s, _ in SURFACES)))
    return src


def surfaces_md(src):
    """The surfaces table with its lead-in line, as every copy shows it."""
    s = src['surfaces']
    return '\n'.join([s['intro'], '', '| Surface | Run |', '|:-|:-|'] + ['| %s | %s |' % tuple(r) for r in s['rows']])


def rules_md(src, surface):
    """The rules as SURFACE spells them, a numbered list wrapped at WRAP between words, never inside a code span."""
    out = []
    for n, r in enumerate(src['rules'], 1):
        line, fresh = '%d.' % n, True
        for word in re.findall(r'(?:[^\s`]|`[^`]*`)+', r.get('both', r.get(surface))):
            if len(line) + 1 + len(word) > WRAP and not fresh:
                out.append(line)
                line = '  '
            line, fresh = line + ' ' + word, False
        out.append(line)
    return '\n'.join(out) + '\n'


def with_section(text, heading, body, rel):
    """Text with the body of its one section HEADING (up to the next H2) replaced by body."""
    ls = text.split('\n')
    if ls.count(heading) != 1:
        raise DocsError('%s: needs one %s section, generated from %s' % (rel, heading, ENTRIES))
    i = ls.index(heading) + 1
    j = next((k for k in range(i, len(ls)) if ls[k].startswith('## ')), len(ls))
    return '\n'.join(ls[:i] + [''] + body.rstrip('\n').split('\n') + [''] + ls[j:])


def with_table(text, table, rel):
    """Text with its one surfaces table (a TABLE_HEAD row, the rows after it, its lead-in line ending ":" and one
    blank line above) replaced by table."""
    ls = text.split('\n')
    heads = [k for k, x in enumerate(ls) if x.startswith(TABLE_HEAD)]
    if len(heads) != 1:
        raise DocsError('%s: needs one surfaces table (a "%s" header row), generated from %s; it has %d'
                        % (rel, TABLE_HEAD, ENTRIES, len(heads)))
    k = heads[0]
    if k < 2 or ls[k - 1] or not ls[k - 2].endswith(':') or ls[k - 2].startswith(('|', '#')):
        raise DocsError('%s: the surfaces table needs its lead-in line, ending ":", a blank line above it' % rel)
    end = k
    while end + 1 < len(ls) and ls[end + 1].startswith('|'):
        end += 1
    return '\n'.join(ls[:k - 2] + table.split('\n') + ls[end + 1:])


def entry_outputs(root, agents):
    """([(rel, text)] of both SKILL.md and README.md, AGENTS.md's text): the copies of ENTRIES written in; none when
    the tree has no source and no entry."""
    src = entries_source(root)
    if src is None:
        return [], agents
    table, out = surfaces_md(src), []
    for surface, rel in SURFACES:
        if os.path.isfile(os.path.join(root, rel)):
            with open(os.path.join(root, rel), encoding='utf-8') as f:
                text = with_table(f.read(), table, rel)
            out.append((rel, with_section(text, RULES_HEADING, rules_md(src, surface), rel)))
    agents = with_table(splice(agents, RULES_BLOCK, RULES_NOTE + '\n\n' + rules_md(src, 'sdk')), table, AGENTS_MD)
    if os.path.isfile(os.path.join(root, README_MD)):
        with open(os.path.join(root, README_MD), encoding='utf-8') as f:
            out.append((README_MD, with_table(f.read(), table, README_MD)))
    return out, agents


def block_outputs(root, cat, held):
    """[(rel, text)] of the hand-written references that hold generated blocks, their blocks rendered now."""
    out = []
    for rel, blocks in BLOCKS:
        path = os.path.join(root, rel)
        if not os.path.isfile(path):
            continue
        with open(path, encoding='utf-8') as f:
            text = f.read()
        for name, render in blocks:
            text = splice(text, name, NOTE + '\n\n' + render(cat, held), rel)
        out.append((rel, text))
    return out


def outputs(root, now=None):
    with open(os.path.join(root, CATALOG), encoding='utf-8') as f:
        cat = json.load(f)
    with open(os.path.join(root, AGENTS_MD), encoding='utf-8') as f:
        agents = f.read()
    held = pending_ops(root)
    entry_texts, agents = entry_outputs(root, agents)
    fx, owed = os.path.join(root, FIXTURES), set()
    if os.path.isfile(os.path.join(root, OWED)):
        with open(os.path.join(root, OWED), encoding='utf-8') as f:
            owed = set(x['id'] for x in json.load(f)['owed'])
    problems = source_problems(cat, list(held), fixture_files(fx) if os.path.isdir(fx) else set(), owed)
    if os.path.isfile(os.path.join(root, PARAMS)):
        with open(os.path.join(root, PARAMS), encoding='utf-8') as f:
            params = json.load(f)
        if os.path.isfile(os.path.join(root, OPTIONS)):
            with open(os.path.join(root, OPTIONS), encoding='utf-8') as f:
                text = f.read()
            problems += option_default_problems(params, OPTIONS, text) or (
                [] if OPTION_ROW.search(text) else ['%s: no option table row of a module parameter' % OPTIONS])
        else:
            problems.append('%s: missing; it holds the option table checked against %s' % (OPTIONS, PARAMS))
    for rel, text in guide_texts(root):
        problems += call_problems(cat, rel, text) + object_call_problems(cat, rel, text, held) + \
            install_problems(rel, text)
    problems = list(dict.fromkeys(problems))  # a double-quoted rtl8814au.call is read by both checks
    problems += layout_problems(root)
    hand = [(rel, text) for rel, text in reference_files(root) if flat(rel) and not generated(rel)]
    outs = [(API_MD, api_md(cat, held)), (AGENTS_MD, agents)] + entry_texts + block_outputs(root, cat, held) + \
        skill_outputs(cat, held, hand=hand, kept=kept_refs(root))
    files, unlisted = skill_files(root, outs)
    now = now or utc_now()
    mcp, misplaced = mcp_outputs(root, files, now, dict(entry_texts).get(MCP_SKILL_MD))
    served = {SKILL: set(files), MCP_SKILL: set(json.loads(mcp[0][1])['files']) if mcp else set()}
    return outs + [(MANIFEST, manifest_json(files, committed_manifest(root), now))] + mcp, \
        problems + unlisted + misplaced + released_problems(root, served)


def strays(root, outs):
    """The files of the generated directories that outs does not make."""
    made = set(rel for rel, _ in outs)
    return [rel for rel, _ in reference_files(root) if generated(rel) and rel not in made]


def plugin_outputs(root, outs, gone=()):
    """[(rel, text)] of plugin/skills: every file of both entries (skills/rtl8814au, skills/rtl8814au-mcp) under
    the same path inside it, as OUTS make it, else as the tree holds it (GONE, the strays --write deletes, aside;
    dot files ignored). None in a tree without plugin/ (an sdist, a scratch tree of the rules' tests)."""
    if not os.path.isdir(os.path.join(root, PLUGIN)):
        return []
    made, out = dict(outs), {}
    for entry in (SKILL_DIR, MCP_DIR):
        for d, dirs, names in os.walk(os.path.join(root, entry)):
            dirs[:] = sorted(x for x in dirs if not x.startswith('.'))
            for f in sorted(names):
                rel = os.path.relpath(os.path.join(d, f), root).replace(os.sep, '/')
                if f.startswith('.') or rel in gone or rel in made:
                    continue
                with open(os.path.join(d, f), encoding='utf-8', newline='') as fh:
                    out[rel] = fh.read()
        out.update((rel, text) for rel, text in outs if rel.startswith(entry + '/'))
    return [(PLUGIN + '/' + rel, out[rel]) for rel in sorted(out)]


def plugin_strays(root, copy):
    """What plugin/ holds that it must not, sorted: a symbolic link anywhere in it (also where a copied file
    belongs: a write would go through it into what it points at), and a file under plugin/skills that COPY
    (plugin_outputs) does not make (dot files ignored)."""
    made, out = set(rel for rel, _ in copy), []
    for d, dirs, names in os.walk(os.path.join(root, PLUGIN)):
        for n in dirs + names:
            p = os.path.join(d, n)
            rel = os.path.relpath(p, root).replace(os.sep, '/')
            if os.path.islink(p):
                out.append(rel)
            elif n in names and rel.startswith(PLUGIN_SKILLS + '/') and rel not in made and not n.startswith('.'):
                out.append(rel)
    return sorted(out)


def _remove_plugin_stray(root, rel):
    """Delete REL (a file or a link, never what a link points at) and each directory under plugin/skills that
    this empties."""
    os.remove(os.path.join(root, rel))
    d = os.path.dirname(rel)
    while d.startswith(PLUGIN_SKILLS + '/') and not os.listdir(os.path.join(root, d)):
        os.rmdir(os.path.join(root, d))
        d = os.path.dirname(d)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--write', action='store_true')
    g.add_argument('--check', action='store_true')
    g.add_argument('--released', metavar='TAG')
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    a = ap.parse_args(argv)
    root = os.path.abspath(a.root)
    if a.released:
        try:
            text = released_json(root, a.released)
        except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as e:
            print('api-docs: %s: %s' % (a.released, getattr(e, 'stderr', None) or e))
            return 1
        with open(os.path.join(root, RELEASED_REFS), 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        print('api-docs: %s holds the reference names of %s' % (RELEASED_REFS, a.released))
        return 0
    try:
        outs, problems = outputs(root)
        gone = strays(root, outs)
        copy = plugin_outputs(root, outs, gone)
        plugin_gone = plugin_strays(root, copy)
    except (OSError, ValueError, DocsError) as e:
        print('api-docs: %s' % e)
        return 1
    bad = 0
    for p in problems:
        print('docs: %s' % p)
        bad = 1
    for rel in gone:
        if a.write:
            os.remove(os.path.join(root, rel))
            continue
        print('drift: %s is not generated from %s; run tools/api-manifest/docs.py --write' % (rel, CATALOG))
        bad = 1
    for rel in plugin_gone:
        link = os.path.islink(os.path.join(root, rel))
        if link and not rel.startswith(PLUGIN_SKILLS + '/'):
            # not a place this generator writes: never deleted for the author
            print('docs: %s is a symbolic link; the plugin holds files (a host installs it by copying)' % rel)
            bad = 1
        elif a.write:
            _remove_plugin_stray(root, rel)
        else:
            print('drift: %s is %s; run tools/api-manifest/docs.py --write' % (
                rel, 'a symbolic link; the plugin holds files (a host installs it by copying)' if link
                else 'not a file of skills/, which %s copies' % PLUGIN_SKILLS))
            bad = 1
    outs = outs + copy
    for rel, text in outs:
        path = os.path.join(root, rel)
        if a.write:
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'w', encoding='utf-8', newline='\n') as f:
                f.write(text)
            continue
        try:
            with open(path, encoding='utf-8') as f:
                have = f.read()
        except OSError:
            have = None
        if have != text:
            print('drift: %s differs from %s; run tools/api-manifest/docs.py --write' % (rel, CATALOG))
            bad = 1
    if a.check and not bad:
        print('api-docs: %d generated texts match %s' % (len(outs), CATALOG))
    return bad


if __name__ == '__main__':
    sys.exit(main())
