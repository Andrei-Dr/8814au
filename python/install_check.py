#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Prove the install forms the docs print, against one commit of a checkout.

  install_check.py --repo DIR --rev REV --python PY [--only STEP ...]

Steps (each in a fresh venv made by PY with pip, cwd outside any checkout):
  build     wheel and sdist from a clone of REV: the wheel's version is the one __init__.py writes,
            it carries rtl8814au/_api and the two skills (rtl8814au/_skill and _skill_mcp, byte for byte the
            tree's skills/rtl8814au and skills/rtl8814au-mcp), and as license files python/LICENSE (MIT) and LICENSES/ISC.txt (api/vendor); the sdist carries no driver file; a wheel built from
            the sdist has the same members as the direct one.
            The two wheels of one tree: with RTL8814AU_BUILD_C=0 the pure one (py3-none-any, Root-Is-Purelib
            true, no compiled file, also when a stale helper lies in the source tree); with nothing set and
            a compiler there, the same members plus the C capture helper, tagged cp311-abi3-<platform>,
            Root-Is-Purelib false; without a compiler the pure one again; RTL8814AU_BUILD_C=require and no
            compiler fails the build
  git       pip install "git+file://DIR@REV": imports, the manifest comes from rtl8814au/_api, and the
            installed `rtl8814au` script and `python -m rtl8814au` start (--version, describe, tools),
            driver.doctor, `ops` and a dry-run op answer the envelope this host must answer (judge_answers),
            and the installed CLI and object API dry-run an op over the commit's recorded fake transport and
            send nothing; `rtl8814au skill --path` names the installed skill with every file its manifest
            lists, and `rtl8814au mcp` answers initialize and tools/list over stdio with the core tools; the
            capture engine reports the helper present where one can be built (and it passes
            the engine's own comparison with the Python implementation), absent elsewhere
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
                  "file": rtl8814au.__file__, "names": sorted(m.methods), "engine": _capture.engine_info(),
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
    # the MCP server's resources (mcp.SkillSource): the MCP entry, the skill tree that holds its references
    for doc in ('rtl8814au/_skill/manifest.json', 'rtl8814au/_skill/SKILL.md', 'rtl8814au/_skill/references/index.md',
                'rtl8814au/_skill_mcp/manifest.json', 'rtl8814au/_skill_mcp/SKILL.md'):
        if doc not in names:
            raise Failed('wheel has no %s' % doc)
    lic = [n for n in names if '.dist-info/licenses/' in n]
    if sorted(n.split('.dist-info/licenses/', 1)[1] for n in lic) != ['LICENSES/ISC.txt', 'python/LICENSE']:
        raise Failed('wheel license files are %s, not python/LICENSE (MIT) and LICENSES/ISC.txt' % lic)
    stray = [n for n in names if not (n.startswith('rtl8814au/') or '.dist-info/' in n)]
    if stray:
        raise Failed('wheel has files outside the package: %s' % stray[:5])
    meta = [n for n in names if n.endswith('.dist-info/METADATA')]
    return meta[0]


# the skill copies a wheel carries (pyproject.toml's force-include): wheel prefix -> the tree's directory
SKILL_COPIES = (('rtl8814au/_skill/', 'skills/rtl8814au/'), ('rtl8814au/_skill_mcp/', 'skills/rtl8814au-mcp/'))


def check_skill_bytes(members, src):
    """MEMBERS ({wheel name: bytes}) hold each skill copy byte for byte as the tree SRC has it: every file of
    skills/rtl8814au and skills/rtl8814au-mcp, nothing more, nothing else."""
    n = 0
    for prefix, tree in SKILL_COPIES:
        root = os.path.join(src, tree)
        want = {}
        for base, dirs, files in os.walk(root):
            dirs.sort()
            for f in sorted(files):
                p = os.path.join(base, f)
                with open(p, 'rb') as fh:
                    want[prefix + os.path.relpath(p, root).replace(os.sep, '/')] = fh.read()
        have = dict((k, v) for k, v in members.items() if k.startswith(prefix))
        for name in sorted(set(want) | set(have)):
            if name not in have:
                raise Failed('the wheel lacks %s (the tree has %s)' % (name, tree + name[len(prefix):]))
            if name not in want:
                raise Failed('the wheel has %s, which the tree does not (%s)' % (name, tree))
            if have[name] != want[name]:
                raise Failed('the wheel\'s %s differs from the tree\'s %s' % (name, tree + name[len(prefix):]))
        n += len(want)
    return 'its %d skill files are the tree\'s byte for byte' % n


def judge_skill_path(rc, doc):
    """`rtl8814au skill --path` of a fresh install: exit 0 and a directory holding SKILL.md, manifest.json and every
    file that manifest lists."""
    import json
    path = doc.get('path') if isinstance(doc, dict) else None
    if rc != 0 or not isinstance(path, str):
        raise Failed('rtl8814au skill --path: rc=%d, %s' % (rc, str(doc)[:160]))
    try:
        with open(os.path.join(path, 'manifest.json'), encoding='utf-8') as f:
            listed = sorted(json.load(f)['files'])
    except (OSError, ValueError, KeyError) as e:
        raise Failed('rtl8814au skill --path names %s, without a readable manifest.json: %s' % (path, e))
    for rel in ['SKILL.md'] + listed:
        if not os.path.isfile(os.path.join(path, rel)):
            raise Failed('rtl8814au skill --path names %s, which lacks %s' % (path, rel))
    return 'skill --path names %s with SKILL.md and its %d listed files' % (path, len(listed))


def judge_mcp(replies, core):
    """The replies of `rtl8814au mcp` to initialize (id 0) then tools/list (id 1): both answered, in order, by the
    rtl8814au server, the tools exactly CORE (the core profile's names)."""
    if [r.get('id') for r in replies] != [0, 1] or any('result' not in r for r in replies):
        raise Failed('rtl8814au mcp answered %s' % str(replies)[:200])
    if replies[0]['result'].get('serverInfo', {}).get('name') != 'rtl8814au':
        raise Failed('rtl8814au mcp initialize answered %s' % str(replies[0])[:200])
    names = [t.get('name') for t in replies[1]['result'].get('tools', [])]
    if names != list(core):
        raise Failed('rtl8814au mcp tools/list names %s, not the core tools %s' % (names, list(core)))
    return 'mcp over stdio initializes and lists the %d core tools' % len(names)


MCP_CORE = ('from rtl8814au import export, mcp, meta; import json; '
            'print(json.dumps([export.tool_name(o) for o in mcp.CORE_OPS] + list(meta.NAMES)))')


def mcp_over_stdio(script, vpy, cwd):
    """initialize and tools/list sent to the installed `rtl8814au mcp` on its stdin: (replies, core tool names)."""
    import json
    lines = [{'jsonrpc': '2.0', 'id': 0, 'method': 'initialize',
              'params': {'protocolVersion': '2025-06-18', 'capabilities': {},
                         'clientInfo': {'name': 'install-check', 'version': '0'}}},
             {'jsonrpc': '2.0', 'method': 'notifications/initialized'},
             {'jsonrpc': '2.0', 'id': 1, 'method': 'tools/list'}]
    p = subprocess.run([script, 'mcp'], cwd=cwd, input=''.join(json.dumps(x) + '\n' for x in lines),
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True, timeout=120)
    if p.returncode != 0:
        raise Failed('rtl8814au mcp: rc=%d: %s' % (p.returncode, p.stderr.strip()[-200:]))
    replies = [json.loads(x) for x in p.stdout.splitlines() if x.strip()]
    return replies, json.loads(run([vpy, '-I', '-c', MCP_CORE], cwd=cwd).strip().splitlines()[-1])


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
        skill_said = check_skill_bytes(dict((n, z.read(n)) for n in names if n.startswith(
            tuple(p for p, _ in SKILL_COPIES))), src)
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
    return '%s (%d members; %s), %s (%d members), wheel from sdist identical; %s; require without a compiler ' \
        'fails' % (whl[0], len(names), skill_said, sd[0], len(members),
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
    tests = os.path.join(work, 'tests-of-rev')
    os.mkdir(tests)
    arch = os.path.join(work, 'tests.tar')
    run(['git', '-C', a.repo, 'archive', '-o', arch, a.rev, 'python/tests'])
    with tarfile.open(arch) as t:
        if hasattr(tarfile, 'data_filter'):
            t.extractall(tests, filter='data')
        else:
            t.extractall(tests)
    return 'manifest %s, %d methods; capture helper %s; %s' % (
        p['root'].split('site-packages/')[1], p['methods'], engine,
        entry_points(vpy, work, p, os.path.join(tests, 'python', 'tests')))


def entry_points(vpy, cwd, p, tests):
    """The installed console script and `python -m rtl8814au` start and answer in JSON: --version, describe and
    tools from the catalog alone; `ops` and a dry-run op through the call path with this host's kernel (pinned per
    host by judge_answers); and, with the checkout's recorded fake transport (TESTS: python/tests of the same
    commit), a dry run through the installed CLI and object API that says what it would send and sends nothing."""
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
    kernel = judge_answers(sys.platform, v['rtw_api'], p['names'], answer([script, 'driver.doctor'], cwd),
                           answer([script, 'ops'], cwd), answer([script] + DRY_RUN, cwd))
    fake = judge_fake(json.loads(run([vpy, '-I', '-c', FAKE_PROBE, tests], cwd=cwd).strip().splitlines()[-1]))
    skill = judge_skill_path(*answer([script, 'skill', '--path'], cwd))
    served = judge_mcp(*mcp_over_stdio(script, vpy, cwd))
    return 'rtl8814au --version %s, describe and tools (%d) answer; %s; %s; %s; %s' % (
        v['package'], len(tools), kernel, fake, skill, served)


# a dry run on an interface no host has: it reaches the call path and sends nothing anywhere
NO_IFACE = 'rtl8814au-none'
DRY_RUN = ['iface.set_type', '--ifname', NO_IFACE, '--iftype', 'monitor', '--dry-run']


def answer(cmd, cwd):
    """(exit code, the one JSON document on stdout) of an entry point that may answer an op error (exit 1)."""
    import json
    p = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)
    lines = p.stdout.splitlines()
    if p.returncode not in (0, 1) or len(lines) != 1 or p.stderr.strip():
        raise Failed('%s: rc=%d, %d stdout lines, stderr %r' % (' '.join(cmd[1:3]), p.returncode, len(lines),
                                                                 p.stderr.strip()[-200:]))
    return p.returncode, json.loads(lines[0])


def _envelope(what, rc, doc, op, rtw_api):
    if doc.get('op') != op:
        raise Failed('%s answered op %r, not %s' % (what, doc.get('op'), op))
    if rc != (0 if doc.get('ok') else 1):
        raise Failed('%s: exit code %d with ok %r' % (what, rc, doc.get('ok')))
    if (doc.get('api') or {}).get('sdk') != rtw_api:
        raise Failed('%s: api.sdk %r is not the package\'s %s' % (what, (doc.get('api') or {}).get('sdk'), rtw_api))


def _code(doc):
    e = doc.get('error') or {}
    return e.get('code'), e.get('errno_name')


def judge_answers(platform, rtw_api, methods, doctor_ans, ops_ans, dry_ans):
    """What `rtl8814au driver.doctor`, `rtl8814au ops` and the dry run must answer on PLATFORM. Off Linux all three
    refuse with unsupported (EOPNOTSUPP: the SDK reaches the driver through Linux kernel interfaces). On Linux the
    doctor answers with the process's capabilities, ops lists every catalog method (available or with its
    reason), and the dry run of iface.set_type on an interface no host has answers not_found when the process
    holds CAP_NET_ADMIN, and permission when it does not (the privilege is checked first, dry run or not)."""
    _envelope('the doctor', doctor_ans[0], doctor_ans[1], 'driver.doctor', rtw_api)
    _envelope('ops', ops_ans[0], ops_ans[1], 'ops.list', rtw_api)
    _envelope('the dry run', dry_ans[0], dry_ans[1], 'iface.set_type', rtw_api)
    doc_doc, ops_doc, dry_doc = doctor_ans[1], ops_ans[1], dry_ans[1]
    if not platform.startswith('linux'):
        for what, doc in (('the doctor', doc_doc), ('ops', ops_doc), ('the dry run', dry_doc)):
            if doc.get('ok') or _code(doc) != ('unsupported', 'EOPNOTSUPP'):
                raise Failed('off Linux %s answered %s, not unsupported EOPNOTSUPP' % (what, str(doc)[:160]))
        return 'the doctor, ops and the dry run answer unsupported EOPNOTSUPP off Linux'
    if not doc_doc.get('ok'):
        raise Failed('on Linux the doctor answered %s' % str(doc_doc)[:160])
    if not ops_doc.get('ok'):
        raise Failed('on Linux ops answered %s' % str(ops_doc)[:160])
    listed = sorted(o['name'] for o in ops_doc['result']['ops'])
    if listed != sorted(methods):
        raise Failed('ops lists %d ops, the catalog has %d' % (len(listed), len(methods)))
    want = 'not_found' if doc_doc['result']['capabilities'].get('CAP_NET_ADMIN') else 'permission'
    if dry_doc.get('ok') or _code(dry_doc)[0] != want:
        raise Failed('on Linux the dry run answered %s, not %s' % (str(dry_doc)[:160], want))
    return 'ops lists %d ops and the dry run answers %s on Linux (CAP_NET_ADMIN %s)' % (
        len(listed), want, 'held' if want == 'not_found' else 'not held')


FAKE_PROBE = r'''
import io, json, sys
sys.path.insert(0, sys.argv[1])
import fake
import rtl8814au
from rtl8814au import cli, ops
from rtl8814au.manifest import load
t = fake.FakeTransport(fake.world(iftype="station"))
caller = ops.Caller(load(), ops.REGISTRY, t)
out = io.StringIO()
rc = cli.main(["iface.set_type", "--ifname", "wlan0", "--iftype", "monitor", "--dry-run"], caller=caller, stdout=out)
r = rtl8814au.Interface("wlan0", client=rtl8814au.Client(caller)).set_type("monitor", dry_run=True)
print(json.dumps({"rc": rc, "env": json.loads(out.getvalue()), "object_would_send": r.would_send, "sent": t.sent,
                  "file": rtl8814au.__file__}))
'''


def judge_fake(d):
    """The installed package (not the checkout) dry-runs iface.set_type over the recorded fake: the CLI and the
    object API both say what they would send, the same requests, and nothing reaches the transport."""
    if 'site-packages' not in d['file']:
        raise Failed('the fake half imported %s, not the installed package' % d['file'])
    env = d['env']
    if d['rc'] != 0 or not env.get('ok'):
        raise Failed('the fake dry run: exit code %d, %s' % (d['rc'], str(env)[:160]))
    if not env.get('dry_run') or not env.get('would_send'):
        raise Failed('the fake dry run says nothing it would send: %s' % str(env)[:160])
    if d['object_would_send'] != env['would_send']:
        raise Failed('the object API would send %r, the CLI %r' % (d['object_would_send'], env['would_send']))
    if d['sent']:
        raise Failed('the fake dry run sent %r' % d['sent'])
    return 'over the recorded fake the installed CLI and object API dry run would send %d request(s), sent none' % (
        len(env['would_send']))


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
