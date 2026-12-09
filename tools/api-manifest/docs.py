#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Generate docs/API.md and the generated blocks of AGENTS.md from api/openrpc.json (standard library only).

  docs.py --write [--root DIR]   write docs/API.md and every generated block of AGENTS.md
  docs.py --check [--root DIR]   exit 1 and name each generated text that differs from
                                 what the catalog makes now (rule C6)

A generated block of AGENTS.md sits between `<!-- NAME:begin -->` and `<!-- NAME:end -->`;
the prose around the blocks is hand-written and never touched, but every op call
written in it (a `python -m rtl8814au <op> --args '<json>'` line or an
`rtl8814au.call("<op>", {...})`), in AGENTS.md, README.md, python/README.md and
docs/sdk/*.md, must name an op of the catalog with parameters that its schemas
accept; both modes fail on one that does not. The catalog is read
strictly: a method key, safety class, privilege, error name or $ref this generator does
not know is an error, so a catalog change cannot reach the docs half-rendered.
Every `pip install` of the package in those files must be one of the supported
install forms (INSTALL_FORMS).

This is build tooling, not the SDK: it runs in `make check` on the GNU gate image,
whose Python is 3.9, so it stays 3.9-compatible (no match, no `X | Y` types); the
SDK's own 3.11 floor does not apply to it.
"""
import argparse
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import schema  # noqa: E402

CATALOG = 'api/openrpc.json'
API_MD = 'docs/API.md'
AGENTS_MD = 'AGENTS.md'
X_REQUIRED = ('x-transport', 'x-privilege', 'x-safety', 'x-idempotent', 'x-requires', 'x-since', 'x-conformance')
METHOD_KEYS = frozenset(('name', 'summary', 'description', 'params', 'result', 'errors', 'examples', 'x-preconditions',
                         'x-params-any-of', 'x-effects', 'x-previous') + X_REQUIRED)
SAFETY = ('read', 'reversible', 'disruptive', 'transmit', 'persistent')
PRIVILEGE = ('none', 'CAP_NET_ADMIN', 'CAP_NET_RAW', 'root')
ERROR_KEYS = ('meaning', 'hint', 'retryable')
NEEDS_ALLOW = ('disruptive', 'transmit', 'persistent')
EXAMPLE_KEYS = frozenset(('name', 'summary', 'description', 'params', 'result', 'x-error'))
# The ops whose examples AGENTS.md shows as its worked examples, in this order.
WORKED = ('driver.identity', 'ops.list', 'iface.info', 'counters.read', 'monitor.profile', 'iface.set_type',
          'iface.set_channel', 'iface.set_monitor_flags', 'monitor.sample', 'iface.del')
# Decisions 30 and 31: an op whose x-preconditions do not hold refuses with wrong_state, nothing sent, and its hint
# names the op that fixes it (the precondition's fixed_by). Each such op documents that refusal as an example.
REFUSAL = 'wrong_state'
REF = '#/components/schemas/'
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


def schema_text(s):
    ref = s.get('$ref') if isinstance(s, dict) else None
    if ref and len(s) == 1:
        n = ref[len(REF):]
        return '[%s](#%s)' % (n, anchor(n))
    return '`%s`' % cell(compact(s))


def cli_line(op, params, safety='read'):
    args = {p['name']: p['value'] for p in params}
    line = '%s %s' % (CLI, op)
    if safety in NEEDS_ALLOW:
        line += ' --allow %s' % safety
    if args:
        line += " --args '%s'" % compact(args)
    return line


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


def op_table(cat):
    validate(cat)
    out = ['| Op | Safety | Privilege | Idempotent | Since | Summary |', '|:---|:---|:---|:---|:---|:---|']
    for m in cat['methods']:
        out.append('| `%s` | %s | %s | %s | %s | %s |' % (
            m['name'], m['x-safety'], m['x-privilege'], 'yes' if m['x-idempotent'] else 'no', m['x-since'],
            cell(m['summary'])))
    return '\n'.join(out) + '\n'


def error_table(cat):
    validate(cat)
    out = ['| Code | Meaning | What to do | Usually retryable |', '|:---|:---|:---|:---|']
    for name, v in cat['x-error-codes'].items():
        out.append('| `%s` | %s | %s | %s |' % (name, cell(v['meaning']), cell(v['hint']),
                                                  'yes' if v['retryable'] else 'no'))
    return '\n'.join(out) + '\n'


def method_md(m):
    out = ['### %s' % m['name'], '', m['summary'], ''] + ([m['description'], ''] if m.get('description') else []) + [
           '| | |', '|:---|:---|',
           '| Safety | %s |' % m['x-safety'],
           '| Privilege | %s |' % m['x-privilege'],
           '| Idempotent | %s |' % ('yes' if m['x-idempotent'] else 'no'),
           '| Since | %s |' % m['x-since'],
           '| Conformance case | `%s` |' % m['x-conformance']]
    for t in m['x-transport']:
        rest = dict((k, v) for k, v in t.items() if k != 'kind')
        out.append('| Transport | %s%s |' % (t.get('kind'), (' `%s`' % cell(compact(rest))) if rest else ''))
    for r in m['x-requires']:
        out.append('| Requires | %s |' % cell(requires_text(r)))
    for r in m.get('x-preconditions', []):
        out.append('| Precondition | `%s` |' % cell(compact(r)))
    for e in m.get('x-effects', []):
        out.append('| Effects | `%s` |' % e)
    out.append('| Errors | %s |' % (', '.join('`%s`' % e['message'] for e in m['errors']) or 'none declared'))
    out.append('')
    if m['params']:
        out += ['Parameters:', '', '| Name | Required | Schema |', '|:---|:---|:---|']
        for p in m['params']:
            out.append('| `%s` | %s | %s |' % (p['name'], 'yes' if p.get('required') else 'no',
                                              schema_text(p.get('schema', {}))))
        out.append('')
        for g in m.get('x-params-any-of', []):
            out += ['Give at least one of %s.' % ', '.join('`%s`' % n for n in g), '']
    else:
        out += ['Parameters: none.', '']
    out += ['Result `%s`: %s' % (m['result'].get('name', 'result'), schema_text(m['result'].get('schema', {}))), '']
    if 'x-previous' in m:
        out += ['What it replaced (`previous`): %s' % schema_text(m['x-previous']), '']
    for ex in m.get('examples', []):
        out += example_md(m, ex, 'Example: %s' % ex['name'])
    return out


def example_md(m, ex, title):
    out = [title, '', '```sh', cli_line(m['name'], ex.get('params', []), m['x-safety']), '```', '']
    if 'result' in ex:
        out += ['Its `result`:', '', '```json', pretty(ex['result']['value']), '```', '']
    else:
        out += ['Refused, nothing sent; the error envelope (abridged):', '', '```json',
                pretty({'ok': False, 'op': m['name'], 'error': ex['x-error']}), '```', '']
    return out


def examples_block(cat):
    validate(cat)
    by = dict((m['name'], m) for m in cat['methods'])
    out = []
    for op in WORKED:
        m = by.get(op)
        if m is None or not m.get('examples'):
            raise DocsError('worked example %s: no such op with examples in the catalog' % op)
        for ex in m['examples']:
            out += example_md(m, ex, '**`%s`**: %s' % (op, ex['name']))
    return '\n'.join(out).rstrip('\n') + '\n'


def api_md(cat):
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
    out += ['', '## Error codes', '', error_table(cat), '## Operations', '', op_table(cat)]
    for m in cat['methods']:
        out += method_md(m)
    out += ['## Schemas', '']
    for name in sorted(cat.get('components', {}).get('schemas', {})):
        out += ['### %s' % name, '', '```json', pretty(cat['components']['schemas'][name]), '```', '']
    text = '\n'.join(out)
    return re.sub(r'\n{3,}', '\n\n', text).rstrip('\n') + '\n'


BLOCKS = (('ops', op_table), ('errors', error_table), ('examples', examples_block))
CLI_CALL = re.compile(r"python -m rtl8814au (\w+\.[\w.]+)((?: --(?!args )[a-z-]+(?: (?!--)[^\s']+)?)*)"
                      r"(?: --args '([^']*)')?")
PY_CALL = re.compile(r'rtl8814au\.call\("([^"]+)"(?:, (\{[^{}]*\}))?([^)]*)\)?')
GUIDES = (AGENTS_MD, 'README.md', 'python/README.md', 'docs/sdk')


def param_problems(cat, op, args):
    """What is wrong with calling OP with ARGS (a dict), by the catalog's params."""
    m = dict((x['name'], x) for x in cat['methods']).get(op)
    if m is None:
        return ['%s is not an op of the catalog' % op]
    params = dict((p['name'], p) for p in m['params'])
    out = ['%s: unknown parameter %s' % (op, k) for k in sorted(set(args) - set(params))]
    out += ['%s: required parameter %s missing' % (op, p['name'])
            for p in m['params'] if p.get('required') and p['name'] not in args]
    out += ['%s: give at least one of %s' % (op, ', '.join(g))
            for g in m.get('x-params-any-of', []) if not set(g) & set(args)]
    for k in sorted(set(args) & set(params)):
        out += ['%s: %s' % (op, e.replace('$', k, 1)) for e in schema_problems(cat, args[k], params[k].get('schema', {}))]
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


def call_problems(cat, rel, text):
    """Every op call written in TEXT (CLI lines and rtl8814au.call) checked against the catalog."""
    out = []
    for n, line in enumerate(text.splitlines(), 1):
        found = []
        for m in CLI_CALL.finditer(line):
            flags = m.group(2)
            found.append((m.group(1), m.group(3), re.findall(r'--allow (\w+)', flags), '--dry-run' in flags,
                          '--allow %s (or --dry-run)'))
        for m in PY_CALL.finditer(line):
            kw = m.group(3) or ''
            al = re.search(r'allow=[\[(]([^\])]*)', kw)
            found.append((m.group(1), m.group(2), re.findall(r'\w+', al.group(1)) if al else [],
                          'dry_run=True' in kw, "allow=['%s'] (or dry_run=True)"))
        for op, raw, allowed, dry, how in found:
            try:
                args = json.loads(raw) if raw else {}
            except ValueError as e:
                out.append('%s:%d: %s: the arguments are not JSON (%s)' % (rel, n, op, e))
                continue
            out += ['%s:%d: %s' % (rel, n, p)
                    for p in param_problems(cat, op, args) + allow_problem(cat, op, allowed, dry, how)]
    return out


VERSION = r'v(?:<version>|[0-9][\w.+-]*)'
INSTALL_FORMS = (
    re.compile(r'pip install "git\+https://github\.com/Andrei-Dr/8814au\.git(?:@%s)?"$' % VERSION),
    re.compile(r'pip install rtl8814au --find-links https://github\.com/Andrei-Dr/8814au/releases/expanded_assets/%s$'
               % VERSION),
    re.compile(r'pip install -e \.$'),
)
PIP = re.compile(r'pip install [^`\n]*')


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


def guide_texts(root):
    """(relative path, text) of every hand-written file whose calls are checked."""
    out = []
    for rel in GUIDES:
        path = os.path.join(root, rel)
        names = [os.path.join(rel, f) for f in sorted(os.listdir(path)) if f.endswith('.md')] \
            if os.path.isdir(path) else ([rel] if os.path.isfile(path) else [])
        for r in names:
            with open(os.path.join(root, r), encoding='utf-8') as f:
                out.append((r, f.read()))
    return out


def splice(text, name, body):
    begin, end = '<!-- %s:begin -->\n' % name, '<!-- %s:end -->' % name
    if text.count(begin) != 1 or text.count(end) != 1:
        raise DocsError('%s: the block %s needs one %s and one %s' % (AGENTS_MD, name, begin.strip(), end))
    a = text.index(begin) + len(begin)
    b = text.index(end)
    if b < a:
        raise DocsError('%s: %s comes before %s' % (AGENTS_MD, end, begin.strip()))
    return text[:a] + body + text[b:]


def outputs(root):
    with open(os.path.join(root, CATALOG), encoding='utf-8') as f:
        cat = json.load(f)
    with open(os.path.join(root, AGENTS_MD), encoding='utf-8') as f:
        agents = f.read()
    for name, render in BLOCKS:
        agents = splice(agents, name, NOTE + '\n\n' + render(cat))
    problems = []
    for rel, text in guide_texts(root):
        problems += call_problems(cat, rel, text) + install_problems(rel, text)
    return [(API_MD, api_md(cat)), (AGENTS_MD, agents)], problems


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--write', action='store_true')
    g.add_argument('--check', action='store_true')
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    a = ap.parse_args(argv)
    root = os.path.abspath(a.root)
    try:
        outs, problems = outputs(root)
    except (OSError, ValueError, DocsError) as e:
        print('api-docs: %s' % e)
        return 1
    bad = 0
    for p in problems:
        print('docs: %s' % p)
        bad = 1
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
