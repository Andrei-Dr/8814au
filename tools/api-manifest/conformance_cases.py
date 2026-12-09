# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Rule C5: every op of the catalog has its conformance cases, and every case module belongs to an op.

For each method of api/openrpc.json, x-conformance names a module of
python/src/rtl8814au/conformance/cases/ (the op name with "." as "_"); that
module must declare OP = "<the method>" and define at least one case_
function. A case module (one not starting with "_") that no method names, or
whose OP is not a method, fails as well. The modules are read with ast, never
imported. Standard library only.
"""
import ast
import json
import os
import sys

CASES = 'python/src/rtl8814au/conformance/cases'


def module_facts(path):
    """(OP or None, [case function names]) of a case module."""
    with open(path, encoding='utf-8') as f:
        tree = ast.parse(f.read(), path)
    op, cases = None, []
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'OP' for t in node.targets):
            if isinstance(node.value, ast.Constant) and isinstance(node.value.value, str):
                op = node.value.value
            elif isinstance(node.value, getattr(ast, 'Str', ())):  # Python 3.7 and older
                op = node.value.s
        elif isinstance(node, ast.FunctionDef) and node.name.startswith('case_'):
            cases.append(node.name)
    return op, cases


def check(root):
    with open(os.path.join(root, 'api/openrpc.json'), encoding='utf-8') as f:
        methods = json.load(f)['methods']
    d = os.path.join(root, CASES)
    have = sorted(n[:-3] for n in (os.listdir(d) if os.path.isdir(d) else []) if n.endswith('.py')
                  and not n.startswith('_'))
    out, named, total = [], set(), 0
    for m in methods:
        stem = m.get('x-conformance')
        if stem != m['name'].replace('.', '_'):
            out.append('%s: x-conformance %r is not %r' % (m['name'], stem, m['name'].replace('.', '_')))
            continue
        named.add(stem)
        path = os.path.join(d, stem + '.py')
        if not os.path.isfile(path):
            out.append('%s: no case module %s/%s.py' % (m['name'], CASES, stem))
            continue
        op, cases = module_facts(path)
        if op != m['name']:
            out.append('%s: %s/%s.py declares OP %r' % (m['name'], CASES, stem, op))
        if not cases:
            out.append('%s: %s/%s.py has no case_ function' % (m['name'], CASES, stem))
        total += len(cases)
    for stem in have:
        if stem not in named:
            out.append('%s/%s.py: no catalog method names it (x-conformance)' % (CASES, stem))
    return out, '%d methods, %d case modules, %d cases' % (len(methods), len(have), total)


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    root = argv[0] if argv else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
    try:
        out, summary = check(root)
    except (OSError, ValueError, KeyError, SyntaxError) as e:
        print('conformance cases: %s' % e)
        return 1
    for line in out:
        print(line)
    if out:
        return 1
    print('conformance cases: ' + summary)
    return 0


if __name__ == '__main__':
    sys.exit(main())
