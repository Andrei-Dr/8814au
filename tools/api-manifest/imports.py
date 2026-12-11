#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Rule C9: the SDK's core depends on the standard library and pyroute2, nothing else.

The core is rtl8814au minus rtl8814au.conformance (the shipped conformance runner, whose readbacks keep their
own stdlib sockets on purpose) and minus ext/. An AST scan (no import) of every core module: each absolute import names a
module of tools/api-manifest/imports.json's stdlib list, the package itself, or pyroute2, and pyroute2 only from
the files that list names (the transport's three socket modules), and a scoped standard-library module only
from the files its scoped entry names (subprocess: the relay alone starts a process), function-level imports included. ext/ holds
the optional adapters (scapy, dpkt): they may import their library, but they are not ops, so none of them may
register an @op. Standard library only. It parses the SDK, whose floor is Python 3.11, so under an older Python
(the GNU gate image has 3.9) it says it did not run instead of failing on syntax it cannot read.

  imports.py [ROOT]     exit 1 and one line per problem
"""
import ast
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.join('python', 'src', 'rtl8814au')
NOT_RUN = 3  # the exit status of a rule that did not run (check.sh prints NOT RUN, never ok)


def _modules(tree):
    """(line, top-level module) of every absolute import in TREE."""
    for n in ast.walk(tree):
        if isinstance(n, ast.Import):
            for a in n.names:
                yield n.lineno, a.name.split('.')[0]
        elif isinstance(n, ast.ImportFrom) and n.level == 0 and n.module:
            yield n.lineno, n.module.split('.')[0]


def _registers_op(tree):
    for n in ast.walk(tree):
        if isinstance(n, (ast.FunctionDef, ast.AsyncFunctionDef)):
            for d in n.decorator_list:
                f = d.func if isinstance(d, ast.Call) else d
                if (isinstance(f, ast.Name) and f.id == 'op') or (isinstance(f, ast.Attribute) and f.attr == 'op'):
                    return n.lineno
    return None


def check(pkg_dir, policy):
    errs = []
    allowed = set(policy['stdlib']) | {policy['package']}
    for d, dirs, files in os.walk(pkg_dir):
        dirs[:] = sorted(x for x in dirs if x != '__pycache__')
        for f in sorted(files):
            if not f.endswith('.py'):
                continue
            path = os.path.join(d, f)
            rel = os.path.relpath(path, pkg_dir)
            try:
                with open(path, encoding='utf-8') as fh:
                    tree = ast.parse(fh.read(), rel)
            except (SyntaxError, ValueError) as e:
                errs.append('%s: does not parse: %s' % (rel, e))
                continue
            top = rel.split(os.sep)[0]
            if top == 'conformance':
                continue  # the shipped conformance runner is not core: its readbacks use their own stdlib sockets
            if top == 'ext':
                ln = _registers_op(tree)
                if ln:
                    errs.append('%s:%d: an adapter under ext/ registers an @op; adapters are not ops' % (rel, ln))
                continue
            for ln, mod in _modules(tree):
                if mod == 'pyroute2':
                    if rel not in policy['pyroute2_files']:
                        errs.append('%s:%d: imports pyroute2; only %s may' % (rel, ln, ', '.join(policy['pyroute2_files'])))
                elif mod in policy.get('scoped', {}):
                    if rel not in policy['scoped'][mod]:
                        errs.append('%s:%d: imports %s; only %s may' % (rel, ln, mod, ', '.join(policy['scoped'][mod])))
                elif mod not in allowed:
                    errs.append('%s:%d: imports %s, which is not in the standard-library list of '
                                'tools/api-manifest/imports.json' % (rel, ln, mod))
    return errs


def main(argv=None):
    root = (argv or sys.argv[1:] or ['.'])[0]
    with open(os.path.join(HERE, 'imports.json'), encoding='utf-8') as f:
        policy = json.load(f)
    if sys.version_info < (3, 11):
        # the SDK's floor is 3.11 and its code may use 3.11 syntax, which an older ast cannot parse
        print('api-manifest: C9 not run: it parses the SDK, which needs Python 3.11 or newer (this is %d.%d); '
              'the Mac and the Linux python gate run it' % sys.version_info[:2])
        return NOT_RUN
    pkg = os.path.join(root, PKG)
    if not os.path.isdir(pkg):
        print('api-manifest: C9: no package at %s' % PKG)
        return 1
    errs = check(pkg, policy)
    for e in errs:
        print('api-manifest: C9: %s' % e)
    if errs:
        return 1
    print('api-manifest: the core imports the standard library and pyroute2 only (pyroute2 from %s)'
          % ', '.join(policy['pyroute2_files']))
    return 0


if __name__ == '__main__':
    sys.exit(main())
