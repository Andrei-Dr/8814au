#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Rule C4: the SDK implements exactly the catalog, op for op and parameter for parameter.

An AST scan (no import) of python/src/rtl8814au for functions decorated @op("name"): their names must equal the
methods of api/openrpc.json, each once, and each function's parameters after `ctx` must equal the method's
params by name, a parameter with no default being exactly a required one. A method the SDK does not implement
yet is listed in api/pending.json as {"requires": {"op": NAME}}; it is printed on every run and fails once the
op exists (stale). Like C9, it parses the SDK (floor Python 3.11) and says so under an older Python.

  opset.py [ROOT]
"""
import ast
import json
import os
import sys

PKG = os.path.join('python', 'src', 'rtl8814au')
NOT_RUN = 3  # the exit status of a rule that did not run (check.sh prints NOT RUN, never ok)


def _ops(pkg_dir):
    """[(file:line, op name, [(param, required)])] of every @op function."""
    out = []
    for d, dirs, files in os.walk(pkg_dir):
        dirs[:] = sorted(x for x in dirs if x != '__pycache__')
        for f in sorted(files):
            if not f.endswith('.py'):
                continue
            path = os.path.join(d, f)
            with open(path, encoding='utf-8') as fh:
                tree = ast.parse(fh.read(), path)
            for n in ast.walk(tree):
                if not isinstance(n, ast.FunctionDef):
                    continue
                for dec in n.decorator_list:
                    if not (isinstance(dec, ast.Call) and len(dec.args) == 1 and isinstance(dec.args[0], ast.Constant)):
                        continue
                    fn = dec.func
                    if not ((isinstance(fn, ast.Name) and fn.id == 'op') or
                            (isinstance(fn, ast.Attribute) and fn.attr == 'op')):
                        continue
                    a = n.args
                    names = [x.arg for x in a.args][1:]
                    ndef = len(a.defaults)
                    req = [i < len(names) - ndef for i in range(len(names))]
                    names += [x.arg for x in a.kwonlyargs]
                    req += [d is None for d in a.kw_defaults]
                    out.append(('%s:%d' % (os.path.relpath(path, pkg_dir), n.lineno), dec.args[0].value,
                                list(zip(names, req))))
    return out


def check(pkg_dir, cat, pending):
    errs = []
    methods = dict((m['name'], m) for m in cat.get('methods', []))
    pend = [p['requires']['op'] for p in pending.get('pending', []) if 'op' in p['requires']]
    seen = {}
    for where, name, params in _ops(pkg_dir):
        if name in seen:
            errs.append('%s: @op %s is defined twice (also %s)' % (where, name, seen[name]))
            continue
        seen[name] = where
        m = methods.get(name)
        if m is None:
            errs.append('%s: @op %s is not a method of the catalog' % (where, name))
            continue
        want = [(p['name'], bool(p['required'])) for p in m.get('params', [])]
        if sorted(params) != sorted(want):
            errs.append('%s: @op %s takes %s; the catalog says %s' % (
                where, name, ', '.join('%s%s' % (n, '' if r else '=') for n, r in params) or 'nothing',
                ', '.join('%s (%s)' % (n, 'required' if r else 'optional') for n, r in want) or 'nothing'))
    for name in sorted(methods):
        if name in seen:
            if name in pend:
                errs.append('pending.json: op %s is stale: the SDK implements it now; remove the entry' % name)
        elif name not in pend:
            errs.append('openrpc.json: method %s has no @op in the SDK (implement it or list it in pending.json)'
                        % name)
    for name in pend:
        if name not in methods:
            errs.append('pending.json: op %s is not a method of the catalog' % name)
    return errs, [n for n in pend if n in methods and n not in seen]


def main(argv=None):
    root = (argv or sys.argv[1:] or ['.'])[0]
    if sys.version_info < (3, 11):
        print('api-manifest: C4 not run: it parses the SDK, which needs Python 3.11 or newer (this is %d.%d); '
              'the Mac and the Linux python gate run it' % sys.version_info[:2])
        return NOT_RUN
    pkg = os.path.join(root, PKG)
    if not os.path.isdir(pkg):
        print('api-manifest: C4: no package at %s' % PKG)
        return 1
    with open(os.path.join(root, 'api', 'openrpc.json'), encoding='utf-8') as f:
        cat = json.load(f)
    with open(os.path.join(root, 'api', 'pending.json'), encoding='utf-8') as f:
        pending = json.load(f)
    errs, listed = check(pkg, cat, pending)
    for e in errs:
        print('api-manifest: C4: %s' % e)
    if errs:
        return 1
    print('api-manifest: the SDK implements every catalog method with its parameters%s'
          % ('; pending: ' + ', '.join(listed) if listed else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main())
