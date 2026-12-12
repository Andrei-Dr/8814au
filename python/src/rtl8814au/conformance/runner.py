# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Run the conformance cases against the loaded module: one JSON line per case.

Step zero: the loaded module must be the candidate under test. Its
srcversion (/sys/module/<the driver's module>/srcversion) is compared with --srcversion, or
with the srcversion in the .modinfo of --candidate-ko; on a mismatch, or with
no module loaded, nothing is run, nothing is printed on stdout, and the exit
code is 3. A row from another module would be evidence about the wrong build.

Each case then runs through the SDK's call() and is checked against the
kernel's own files. A row: op, case, verdict (pass, fail, skip, n/a, error),
detail, module_sha, srcversion, rtw_api, kernel, interpreter (sha256 of the
python binary that ran it), python (its version), duration_ms. Exit codes:
0 no case failed or erred, 1 a case failed or erred, 2 usage, 3 step
zero. No external binary is called.
"""
import argparse
import hashlib
import importlib
import json
import os
import pkgutil
import platform
import sys
import time

from .check import Ctx, Fail, NotApplicable, RealFS, Skip
from .kernel import MODULE as MODNAME, SYS_MOD, adapter_ifname

COLUMNS = ('op', 'case', 'verdict', 'detail', 'module_sha', 'srcversion', 'rtw_api', 'kernel', 'interpreter', 'python',
           'duration_ms')
ENGINES = ('present', 'present-but-disabled', 'absent')
MODULE = SYS_MOD


def parse_args(argv):
    ap = argparse.ArgumentParser(prog='python -m rtl8814au conformance', description=__doc__.split('\n')[0])
    ap.add_argument('--json', action='store_true', help='JSON lines on stdout (else one text line per case)')
    cand = ap.add_mutually_exclusive_group()
    cand.add_argument('--srcversion', help='the srcversion of the candidate module (step zero)')
    cand.add_argument('--candidate-ko', help='the candidate .ko: its srcversion (step zero) and sha256 (module_sha)')
    ap.add_argument('--module-sha', help='the module sha recorded in every row (default: sha256 of --candidate-ko)')
    ap.add_argument('--ifname', help="the adapter's interface (default: the first interface of an 8814au adapter)")
    ap.add_argument('--only', help='comma-separated ops to run')
    ap.add_argument('--expect-engine', choices=ENGINES,
                    help="the capture engine this pass must report (with RTL8814AU_FORCE_PY=1 and the helper "
                         "installed: present-but-disabled); unset, its case skips")
    ap.add_argument('--change-regulatory-domain', action='store_true',
                    help='let reg.set cases change the regulatory domain (every adapter of the machine, its uplink '
                         'too) and put it back; without it they only repeat the domain in force')
    ap.add_argument('--not-here', action='append', default=[], metavar='OP',
                    help="an op this host must not exercise (repeatable): its cases are rows n/a with that reason, "
                         "and none of them runs or sends anything")
    ap.add_argument('--sample-budget-ms', type=int,
                    help='the wall-time budget of a 100-frame monitor.sample on this box; unset, its case skips')
    return ap.parse_args(argv)


def interpreter():
    """(sha256 of the interpreter binary that runs this, its version): the row's interpreter columns."""
    try:
        with open(os.path.realpath(sys.executable), 'rb') as f:
            sha = hashlib.sha256(f.read()).hexdigest()
    except OSError:
        sha = None
    return sha, platform.python_version()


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
    """The method names of the catalog the SDK was installed with."""
    from ..manifest import load
    return sorted(load().methods)


def default_call():
    import rtl8814au
    return rtl8814au.call


def own_call():
    """The call of a Caller over a transport of its own: its own netlink sockets, for the second thread of a case
    (the default caller's are used by the case's other calls meanwhile). The callable carries close: the case's
    cleanup closes the transport, rather than leaving its sockets to the interpreter's collection of the case."""
    from ..manifest import load
    from ..ops import REGISTRY, Caller
    from ..transport_linux import LinuxTransport
    t = LinuxTransport()
    call = Caller(load(), REGISTRY, t).call

    def second(op, args=None, **kw):
        return call(op, args, **kw)

    second.close = t.close
    return second


ALLOW = ('disruptive', 'transmit')


def allowing(call):
    """The cases' call: running the conformance suite is the consent to the disruptive ops it exercises (link
    down and up, type and address changes, vif deletion; each one put back) and to the ops that transmit
    (monitor.inject sends frames out, and its case reads the interface's own counters back; the scan.run case runs
    a passive scan). Nothing persists. A case can still pass allow=() to check the refusal."""
    def wrapped(op, args=None, **kw):
        kw.setdefault('allow', ALLOW)
        return call(op, args, **kw)

    close = getattr(call, 'close', None)
    if close is not None:
        wrapped.close = close  # the closer of the call's own transport travels with the wrapped call
    return wrapped


def main(argv=None, call=None, root='/', modules=None, stdout=None, stderr=None, ops=False, fs=None):
    """`ops` is the catalog's method list (False: from the installed manifest); `fs` the kernel's files
    (default: the real ones under ROOT)."""
    out = stdout or sys.stdout
    err = stderr or sys.stderr
    try:
        a = parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    fs = fs or RealFS(root)
    ident = Ctx(None, fs, a)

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
        print('step zero: module %s is not loaded (no /%s/srcversion); no rows' % (MODNAME, MODULE), file=err)
        return 3
    if loaded != want:
        print('step zero: the loaded %s has srcversion %s, the candidate %s; no rows' % (MODNAME, loaded, want),
              file=err)
        return 3

    if modules is None:
        modules = discover()
    if ops is False:
        ops = catalog_ops()
    if ops is not None:
        stray = sorted(m.OP for m in modules if m.OP not in ops)
        if stray:
            print('case modules for ops the catalog does not have: %s' % ', '.join(stray), file=err)
            return 2
    only = set(a.only.split(',')) if a.only else None
    unknown = sorted((only or set()) - set(m.OP for m in modules))
    if unknown:
        print('--only names ops without cases: %s' % ', '.join(unknown), file=err)
        return 2
    unknown = sorted(set(a.not_here) - set(m.OP for m in modules))
    if unknown:
        print('--not-here names ops without cases: %s' % ', '.join(unknown), file=err)
        return 2
    # a case's second thread: with the default call, a caller of its own (the default one's netlink socket is the
    # case's); with a call the run was given (a test over a fake transport), that same call
    second = (lambda: allowing(own_call())) if call is None else None
    if call is None:
        call = default_call()
    call = allowing(call)
    if not a.ifname:
        a.ifname = adapter_ifname(ident)

    isha, pyver = interpreter()
    common = {'module_sha': module_sha, 'srcversion': loaded,
              'rtw_api': ident.read(MODULE + '/parameters/rtw_api'),
              'kernel': ident.read('proc/sys/kernel/osrelease'), 'interpreter': isha, 'python': pyver}
    bad = 0
    for mod in modules:
        if only is not None and mod.OP not in only:
            continue
        for name, fn in case_functions(mod):
            ctx = Ctx(call, fs, a, mod.OP, second=second)
            t0 = time.monotonic()
            stop = None
            try:
                try:
                    if mod.OP in a.not_here:
                        raise NotApplicable('%s is not exercised on this host (--not-here)' % mod.OP)
                    said = fn(ctx)
                    # a case may return a text: what it saw, recorded with its pass (it judges nothing by it)
                    verdict, detail = 'pass', said if isinstance(said, str) else ''
                except Fail as e:
                    verdict, detail = 'fail', str(e)
                except NotApplicable as e:
                    verdict, detail = 'n/a', str(e)
                except Skip as e:
                    verdict, detail = 'skip', str(e)
                except Exception as e:  # noqa: BLE001 - a crashing case is a row, not a crashed run
                    verdict, detail = 'error', '%s: %s' % (type(e).__name__, e)
                except BaseException as e:
                    # an interrupt (Ctrl-C, SystemExit) stops the run, but only after the case's restores ran and
                    # its row is written: the adapter is never left as the case made it
                    stop = e
                    verdict, detail = 'error', '%s: the run was stopped during this case' % type(e).__name__
            finally:
                # in a finally: an interrupt that lands in a handler above still restores
                cleanup = ctx.run_cleanups()
            if cleanup:
                detail = (detail + '; ' if detail else '') + 'cleanup failed: ' + '; '.join(cleanup)
                verdict = 'error' if verdict in ('pass', 'skip', 'n/a') else verdict
            row = dict(common, op=mod.OP, case=name, verdict=verdict, detail=detail,
                       duration_ms=round((time.monotonic() - t0) * 1000.0, 3))
            bad += verdict in ('fail', 'error')
            if a.json:
                out.write(json.dumps(row, sort_keys=True) + '\n')
            else:
                out.write('%-5s %s %s%s\n' % (verdict.upper(), mod.OP, name, ' - ' + detail if detail else ''))
            out.flush()
            if stop is not None:
                raise stop
    return 1 if bad else 0
