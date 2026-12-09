#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Prove the install forms the docs print, against one commit of a checkout.

  install_check.py --repo DIR --rev REV --python PY [--only STEP ...]

Steps (each in a fresh venv made by PY with pip, cwd outside any checkout):
  build     wheel and sdist from a clone of REV: the wheel's version is the one __init__.py writes,
            it carries rtl8814au/_api, and as license files python/LICENSE (MIT) and LICENSES/ISC.txt (api/vendor); the sdist carries no driver file; a wheel built from
            the sdist has the same members as the direct one.
            The two wheels of one tree: with RTL8814AU_BUILD_C=0 the pure one (py3-none-any, Root-Is-Purelib
            true, no compiled file, also when a stale helper lies in the source tree); with nothing set and
            a compiler there, the same members plus the C capture helper, tagged cp311-abi3-<platform>,
            Root-Is-Purelib false; without a compiler the pure one again; RTL8814AU_BUILD_C=require and no
            compiler fails the build
  git       pip install "git+file://DIR@REV": imports, the manifest comes from rtl8814au/_api, and the
            installed `rtl8814au` script and `python -m rtl8814au` start (--version, describe, tools); the
            capture engine reports the helper present where one can be built (and it passes the engine's own
            comparison with the Python implementation), absent elsewhere
  editable  pip install -e <clone>: the manifest comes from <clone>/api

Needs network (pip fetches hatchling and pyroute2). One line per step, "install-check: N of M
steps passed" at the end, exit 1 on any failure. Standard library only.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

DRIVER_TOPS = ('core/', 'hal/', 'os_dep/', 'include/', 'platform/', 'tools/')
DRIVER_FILES = ('LICENSE', 'README.md', 'Makefile', 'Kconfig', '8814au.conf', 'dkms.conf')

PROBE = r'''
import json, sys
import rtl8814au
from rtl8814au import manifest
m = manifest.load()
from rtl8814au import _capture
print(json.dumps({"root": manifest.api_dir(), "methods": len(m.methods), "version": rtl8814au.__version__,
                  "file": rtl8814au.__file__, "engine": _capture.engine_info(),
                  "equivalence": _capture.equivalence(rounds=300)}))
'''
HELPER = 'rtl8814au/_capture/_fast.abi3.so'
HELPER_SRC = os.path.join('python', 'src', 'rtl8814au', '_capture', '_fast.abi3.so')


class Failed(Exception):
    pass


def run(cmd, cwd=None, env=None):
    p = subprocess.run(cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       universal_newlines=True)
    if p.returncode != 0:
        tail = p.stdout.strip().splitlines()[-6:]
        raise Failed('%s: rc=%d: %s' % (' '.join(cmd[:4]), p.returncode, ' | '.join(tail)))
    return p.stdout


def venv(py, where):
    run([py, '-m', 'venv', where])
    bin_ = os.path.join(where, 'bin')
    run([os.path.join(bin_, 'python'), '-m', 'pip', 'install', '-q', '--upgrade', 'pip'])
    return os.path.join(bin_, 'python')


def probe(vpy, cwd):
    out = run([vpy, '-I', '-c', PROBE], cwd=cwd)
    import json
    return json.loads(out.strip().splitlines()[-1])


def source_version(src):
    """The version python/src/rtl8814au/__init__.py writes: the one place it is written."""
    with open(os.path.join(src, 'python', 'src', 'rtl8814au', '__init__.py'), encoding='utf-8') as f:
        m = re.search(r"^__version__ = '([^']+)'$", f.read(), re.M)
    if not m:
        raise Failed('python/src/rtl8814au/__init__.py writes no __version__')
    return m.group(1)


def wheel_members(path):
    with zipfile.ZipFile(path) as z:
        return sorted(z.namelist())


def wheel_facts(path):
    """(the WHEEL file's Tag lines, its Root-Is-Purelib value, the compiled members) of a wheel."""
    with zipfile.ZipFile(path) as z:
        names = z.namelist()
        text = z.read([n for n in names if n.endswith('.dist-info/WHEEL')][0]).decode()
    lines = dict((k, [v for kk, v in (line.split(': ', 1) for line in text.splitlines() if ': ' in line) if kk == k])
                 for k in ('Tag', 'Root-Is-Purelib'))
    return lines['Tag'], lines['Root-Is-Purelib'], sorted(n for n in names if n.endswith(('.so', '.pyd', '.dylib')))


def must_be_pure(path, why):
    tags, purelib, compiled = wheel_facts(path)
    if not path.endswith('-py3-none-any.whl') or tags != ['py3-none-any'] or purelib != ['true'] or compiled:
        raise Failed('%s: the wheel must be the pure one, and is %s, Tag %s, Root-Is-Purelib %s, compiled %s'
                     % (why, os.path.basename(path), tags, purelib, compiled))


def helper_can_be_built(vpy, src, work):
    """Can this interpreter build the C helper from the clone? (a compiler and Python.h are all it needs)"""
    p = subprocess.run([vpy, os.path.join(src, 'python', 'hatch_build.py'), os.path.join(work, 'helper-probe')],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return p.returncode == 0


def one_wheel(directory):
    whl = [f for f in os.listdir(directory) if f.endswith('.whl')]
    if len(whl) != 1:
        raise Failed('expected one wheel in %s, found %s' % (directory, sorted(os.listdir(directory))))
    return os.path.join(directory, whl[0])


def check_wheel(names):
    if 'rtl8814au/_api/openrpc.json' not in names:
        raise Failed('wheel has no rtl8814au/_api/openrpc.json')
    if 'rtl8814au/__init__.py' not in names:
        raise Failed('wheel has no rtl8814au/__init__.py')
    lic = [n for n in names if '.dist-info/licenses/' in n]
    if sorted(n.split('.dist-info/licenses/', 1)[1] for n in lic) != ['LICENSES/ISC.txt', 'python/LICENSE']:
        raise Failed('wheel license files are %s, not python/LICENSE (MIT) and LICENSES/ISC.txt' % lic)
    stray = [n for n in names if not (n.startswith('rtl8814au/') or '.dist-info/' in n)]
    if stray:
        raise Failed('wheel has files outside the package: %s' % stray[:5])
    meta = [n for n in names if n.endswith('.dist-info/METADATA')]
    return meta[0]


def step_build(a, work):
    src = os.path.join(work, 'clone')
    run(['git', 'clone', '-q', a.repo, src])
    run(['git', '-C', src, 'checkout', '-q', a.rev])
    vpy = venv(a.python, os.path.join(work, 'venv-build'))
    run([vpy, '-m', 'pip', 'install', '-q', 'build'])
    can = helper_can_be_built(vpy, src, work)
    # a helper somebody compiled into the source tree earlier: no build may pack it
    with open(os.path.join(src, HELPER_SRC), 'wb') as f:
        f.write(b'stale')
    dist = os.path.join(work, 'dist')
    pure_env = dict(os.environ, RTL8814AU_BUILD_C='0')
    run([vpy, '-m', 'build', '-q', '--outdir', dist, src], env=pure_env)
    whl = [f for f in os.listdir(dist) if f.endswith('.whl')]
    sd = [f for f in os.listdir(dist) if f.endswith('.tar.gz')]
    if len(whl) != 1 or len(sd) != 1:
        raise Failed('build made %s' % sorted(os.listdir(dist)))
    must_be_pure(os.path.join(dist, whl[0]), 'RTL8814AU_BUILD_C=0')
    names = wheel_members(os.path.join(dist, whl[0]))
    metaname = check_wheel(names)
    with zipfile.ZipFile(os.path.join(dist, whl[0])) as z:
        meta = z.read(metaname).decode()
    if 'License-Expression: MIT AND ISC' not in meta:
        raise Failed('METADATA has no "License-Expression: MIT AND ISC"')
    want = source_version(src)
    if 'Version: %s\n' % want not in meta:
        raise Failed('METADATA does not carry the version __init__.py writes (%s)' % want)
    with tarfile.open(os.path.join(dist, sd[0])) as t:
        members = [m.name.split('/', 1)[1] for m in t.getmembers() if '/' in m.name]
    bad = [m for m in members if m.startswith(DRIVER_TOPS) or m in DRIVER_FILES]
    if bad:
        raise Failed('sdist carries driver files: %s' % bad[:5])
    compiled = [m for m in members if m.endswith(('.so', '.pyd', '.dylib', '.o'))]
    if compiled:
        raise Failed('sdist carries compiled files: %s' % compiled[:5])
    for needed in ('python/hatch_build.py', 'python/src/rtl8814au/_capture/_cfast/core.c',
                   'python/src/rtl8814au/_capture/_cfast/core.h', 'python/src/rtl8814au/_capture/_cfast/module.c'):
        if needed not in members:
            raise Failed('sdist lacks %s: a wheel built from it could never have the helper' % needed)
    sdist = os.path.join(dist, sd[0])
    again = os.path.join(work, 'dist2')
    run([vpy, '-m', 'pip', 'wheel', '-q', '--no-deps', '-w', again, sdist], env=pure_env)
    must_be_pure(one_wheel(again), 'RTL8814AU_BUILD_C=0, from the sdist')
    names2 = wheel_members(one_wheel(again))
    if names2 != names:
        raise Failed('wheel from the sdist differs: %s' % sorted(set(names) ^ set(names2))[:5])
    # nothing set: the helper where it can be built, from the tree and from the sdist alike
    env = dict(os.environ)
    env.pop('RTL8814AU_BUILD_C', None)
    said = []
    for label, source in (('tree', src), ('sdist', sdist)):
        out = os.path.join(work, 'dist-c-' + label)
        run([vpy, '-m', 'pip', 'wheel', '-q', '--no-deps', '-w', out, source], env=env)
        built = one_wheel(out)
        if not can:
            must_be_pure(built, 'no compiler, from the %s' % label)
            continue
        tags, purelib, compiled = wheel_facts(built)
        name = os.path.basename(built)
        if (compiled != [HELPER] or purelib != ['false'] or len(tags) != 1 or not tags[0].startswith('cp311-abi3-')
                or tags[0].endswith('-any') or not name.endswith('-%s.whl' % tags[0])):
            raise Failed('wheel with the helper, from the %s: %s, Tag %s, Root-Is-Purelib %s, compiled %s'
                         % (label, name, tags, purelib, compiled))
        with zipfile.ZipFile(built) as z:
            if z.read(HELPER) == b'stale':
                raise Failed('the wheel from the %s packs the stale helper of the source tree' % label)
        if sorted(set(wheel_members(built)) - set([HELPER])) != [n for n in names]:
            diff = sorted(set(wheel_members(built)) ^ set(names) ^ set([HELPER]))
            raise Failed('the wheel with the helper differs from the pure one in more than the helper: %s' % diff[:5])
        said.append(name)
    # require: no helper is an error, not a pure wheel
    require = dict(env, RTL8814AU_BUILD_C='require', CC='no-such-compiler-for-install-check')
    p = subprocess.run([vpy, '-m', 'pip', 'wheel', '-q', '--no-deps', '-w', os.path.join(work, 'dist-req'), src],
                       env=require, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if p.returncode == 0:
        raise Failed('RTL8814AU_BUILD_C=require without a compiler built %s' % os.listdir(os.path.join(work, 'dist-req')))
    return '%s (%d members), %s (%d members), wheel from sdist identical; %s; require without a compiler fails' % (
        whl[0], len(names), sd[0], len(members),
        'with the helper %s (tree and sdist)' % said[0] if can else 'NO COMPILER HERE: the helper wheel was not built')


def step_git(a, work):
    vpy = venv(a.python, os.path.join(work, 'venv-git'))
    run([vpy, '-m', 'pip', 'install', '-q', 'git+file://%s@%s' % (os.path.abspath(a.repo), a.rev)])
    p = probe(vpy, work)
    if not p['root'].endswith(os.path.join('rtl8814au', '_api')) or 'site-packages' not in p['root']:
        raise Failed('manifest not from the installed package: %s' % p['root'])
    engine = p['engine']['c_extension']
    # pip built this install from source: with a compiler and Python.h here, it must have built the helper
    toolchain = run([vpy, '-I', '-c', 'import os, shutil, sysconfig; print(int(bool(shutil.which((os.environ.get("CC") '
                     'or "cc").split()[0])) and os.path.exists(os.path.join(sysconfig.get_paths()["include"], '
                     '"Python.h"))))'], cwd=work).strip() == '1'
    if toolchain and engine != 'present':
        raise Failed('a compiler and Python.h are here, and the install has no C capture helper: %s' % p['engine'])
    if engine == 'present':
        if p['engine']['harvest'] != 'c' or p['equivalence']['status'] != 'pass':
            raise Failed('the installed helper: engine %s, equivalence %s' % (p['engine'], p['equivalence']['verdict']))
    elif engine != 'absent' or p['equivalence']['status'] != 'absent':
        raise Failed('the capture engine of a fresh install says %s, %s' % (p['engine'], p['equivalence']))
    return 'manifest %s, %d methods; capture helper %s; %s' % (
        p['root'].split('site-packages/')[1], p['methods'], engine, entry_points(vpy, work, p))


def entry_points(vpy, cwd, p):
    """The installed console script and `python -m rtl8814au` start and answer in JSON, from the catalog alone."""
    import json
    script = os.path.join(os.path.dirname(vpy), 'rtl8814au')
    v = json.loads(run([script, '--version'], cwd=cwd))
    if v.get('package') != p['version']:
        raise Failed('rtl8814au --version says %r, the package is %s' % (v.get('package'), p['version']))
    d = json.loads(run([vpy, '-I', '-m', 'rtl8814au', 'describe', 'monitor.sample'], cwd=cwd))
    if d.get('name') != 'monitor.sample':
        raise Failed('python -m rtl8814au describe monitor.sample answered %s' % str(d)[:120])
    tools = json.loads(run([script, 'tools', '--format', 'anthropic'], cwd=cwd))
    if not tools:
        raise Failed('rtl8814au tools --format anthropic exported no tool')
    return 'rtl8814au --version %s, describe and tools (%d) answer' % (v['package'], len(tools))


def step_editable(a, work):
    src = os.path.join(work, 'clone-e')
    run(['git', 'clone', '-q', a.repo, src])
    run(['git', '-C', src, 'checkout', '-q', a.rev])
    vpy = venv(a.python, os.path.join(work, 'venv-e'))
    run([vpy, '-m', 'pip', 'install', '-q', '-e', src])
    p = probe(vpy, work)
    if os.path.realpath(p['root']) != os.path.realpath(os.path.join(src, 'api')):
        raise Failed('editable manifest is %s, not the checkout api/' % p['root'])
    if not os.path.realpath(p['file']).startswith(os.path.realpath(src)):
        raise Failed('editable import is %s, not the checkout' % p['file'])
    return 'manifest <clone>/api, %d methods' % p['methods']


STEPS = (('build', step_build), ('git', step_git), ('editable', step_editable))


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--repo', required=True)
    ap.add_argument('--rev', required=True)
    ap.add_argument('--python', required=True)
    ap.add_argument('--only', nargs='*')
    a = ap.parse_args(argv)
    a.rev = run(['git', '-C', a.repo, 'rev-parse', a.rev]).strip()
    print('install-check: rev %s python %s' % (a.rev[:12], run([a.python, '-c', 'import sys; print(sys.version.split()[0])']).strip()))
    ok = n = 0
    for name, fn in STEPS:
        if a.only and name not in a.only:
            continue
        n += 1
        work = tempfile.mkdtemp(prefix='rtl8814au-install-')
        try:
            print('install-check: %s ok: %s' % (name, fn(a, work)))
            ok += 1
        except Failed as e:
            print('install-check: %s FAILED: %s' % (name, e))
        finally:
            shutil.rmtree(work, ignore_errors=True)
        sys.stdout.flush()
    print('install-check: %d of %d steps passed' % (ok, n))
    return 0 if ok == n else 1


if __name__ == '__main__':
    sys.exit(main())
