# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Run the conformance cases against the loaded module: one JSON line per case.

Step zero: the loaded module must be the candidate under test. Its
srcversion (/sys/module/8814au/srcversion) is compared with --srcversion, or
with the srcversion in the .modinfo of --candidate-ko; on a mismatch, or with
no module loaded, nothing is run, nothing is printed on stdout, and the exit
code is 3. A row from another module would be evidence about the wrong build.

Each case then runs through the SDK's call() and is checked against the
kernel's own files. A row: op, case, verdict (pass, fail, skip, error),
detail, module_sha, srcversion, rtw_api, kernel, duration_ms. Exit codes:
0 every case passed or was skipped, 1 a case failed or erred, 2 usage, 3 step
zero. No external binary is called.
"""
import argparse
import hashlib
import importlib
import json
import os
import pkgutil
import sys
import time

from .check import Ctx, Fail, Skip

COLUMNS = ('op', 'case', 'verdict', 'detail', 'module_sha', 'srcversion', 'rtw_api', 'kernel', 'duration_ms')
MODULE = 'sys/module/8814au'


def parse_args(argv):
    ap = argparse.ArgumentParser(prog='python -m rtl8814au conformance', description=__doc__.split('\n')[0])
    ap.add_argument('--json', action='store_true', help='JSON lines on stdout (else one text line per case)')
    cand = ap.add_mutually_exclusive_group()
    cand.add_argument('--srcversion', help='the srcversion of the candidate module (step zero)')
    cand.add_argument('--candidate-ko', help='the candidate .ko: its srcversion (step zero) and sha256 (module_sha)')
    ap.add_argument('--module-sha', help='the module sha recorded in every row (default: sha256 of --candidate-ko)')
    ap.add_argument('--ifname', help="the adapter's interface (default: the first interface of an 8814au adapter)")
    ap.add_argument('--only', help='comma-separated ops to run')
    return ap.parse_args(argv)


def modinfo_srcversion(data):
    """The srcversion= value of a module's .modinfo strings, or None."""
    i = data.find(b'\0srcversion=')
    if i < 0:
        return None
    j = data.find(b'\0', i + 1)
    return data[i + len(b'\0srcversion='):j if j >= 0 else len(data)].decode('ascii', 'replace')


def discover():
    """The case modules shipped in conformance/cases, in name order."""
    from . import cases
    mods = []
    for info in sorted(pkgutil.iter_modules(cases.__path__), key=lambda i: i.name):
        if not info.name.startswith('_'):
            mods.append(importlib.import_module('%s.%s' % (cases.__name__, info.name)))
    return mods


def case_functions(mod):
    return [(name[len('case_'):], fn) for name, fn in vars(mod).items()
            if name.startswith('case_') and callable(fn)]


def catalog_ops():
    """The method names of the catalog the SDK was installed with, or None when it cannot be found."""
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    for p in (os.path.join(here, '_api', 'openrpc.json'),
              os.path.join(here, '..', '..', '..', 'api', 'openrpc.json')):
        if os.path.exists(p):
            with open(p, encoding='utf-8') as f:
                return [m['name'] for m in json.load(f).get('methods', [])]
    return None


def default_call():
    import rtl8814au
    return rtl8814au.call


def first_ifname(root):
    net = os.path.join(root, 'sys/class/net')
    for name in sorted(os.listdir(net)) if os.path.isdir(net) else ():
        mod = os.path.join(net, name, 'device', 'driver', 'module')
        if os.path.basename(os.path.realpath(mod)) == '8814au':
            return name
    return None


def main(argv=None, call=None, root='/', modules=None, stdout=None, stderr=None, ops=False):
    """`ops` is the catalog's method list; False loads it from the installed manifest."""
    out = stdout or sys.stdout
    err = stderr or sys.stderr
    try:
        a = parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    ident = Ctx(None, root, a)

    # step zero
    module_sha = a.module_sha
    want = a.srcversion
    if a.candidate_ko:
        try:
            with open(a.candidate_ko, 'rb') as f:
                data = f.read()
        except OSError as e:
            print('step zero: cannot read the candidate: %s' % e, file=err)
            return 2
        want = modinfo_srcversion(data)
        if not want:
            print('step zero: %s has no srcversion in its .modinfo' % a.candidate_ko, file=err)
            return 2
        module_sha = module_sha or hashlib.sha256(data).hexdigest()
    if not want:
        print('step zero needs the candidate: --srcversion or --candidate-ko', file=err)
        return 2
    loaded = ident.read(MODULE + '/srcversion')
    if loaded is None:
        print('step zero: module 8814au is not loaded (no /%s/srcversion); no rows' % MODULE, file=err)
        return 3
    if loaded != want:
        print('step zero: the loaded 8814au has srcversion %s, the candidate %s; no rows' % (loaded, want), file=err)
        return 3

    if modules is None:
        modules = discover()
    if ops is False:
        ops = catalog_ops()
        if ops is None:
            print('warning: no catalog found; case modules are not checked against it', file=err)
    if ops is not None:
        stray = sorted(m.OP for m in modules if m.OP not in ops)
        if stray:
            print('case modules for ops the catalog does not have: %s' % ', '.join(stray), file=err)
            return 2
    only = set(a.only.split(',')) if a.only else None
    if call is None:
        call = default_call()
    if not a.ifname:
        a.ifname = first_ifname(root)

    common = {'module_sha': module_sha, 'srcversion': loaded,
              'rtw_api': ident.read(MODULE + '/parameters/rtw_api'),
              'kernel': ident.read('proc/sys/kernel/osrelease')}
    bad = 0
    for mod in modules:
        if only is not None and mod.OP not in only:
            continue
        for name, fn in case_functions(mod):
            ctx = Ctx(call, root, a, mod.OP)
            t0 = time.monotonic()
            try:
                fn(ctx)
                verdict, detail = 'pass', ''
            except Fail as e:
                verdict, detail = 'fail', str(e)
            except Skip as e:
                verdict, detail = 'skip', str(e)
            except Exception as e:  # noqa: BLE001 - a crashing case is a row, not a crashed run
                verdict, detail = 'error', '%s: %s' % (type(e).__name__, e)
            cleanup = ctx.run_cleanups()
            if cleanup:
                detail = (detail + '; ' if detail else '') + 'cleanup failed: ' + '; '.join(cleanup)
                verdict = 'error' if verdict in ('pass', 'skip') else verdict
            row = dict(common, op=mod.OP, case=name, verdict=verdict, detail=detail,
                       duration_ms=round((time.monotonic() - t0) * 1000.0, 3))
            bad += verdict in ('fail', 'error')
            if a.json:
                out.write(json.dumps(row, sort_keys=True) + '\n')
            else:
                out.write('%-5s %s %s%s\n' % (verdict.upper(), mod.OP, name, ' - ' + detail if detail else ''))
            out.flush()
    return 1 if bad else 0
