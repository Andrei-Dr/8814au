#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The SDK's files are MIT with visible credit, by the REUSE standard (the driver around them is GPL-2.0).

  license_check.py --root TREE --reuse PATH/TO/reuse

Every file of the SDK (SDK_PATHS, as found in TREE) must pass `reuse lint-file` (licensing and copyright
information present, every license it names in LICENSES/), and `reuse spdx` must report for it exactly the
license MIT and a copyright text that holds CREDIT: from its SPDX header, or from REUSE.toml for files that
cannot carry one (api/*.json); vendored data (VENDORED) carries its source's license instead. reuse is a dev tool from its own venv, never a dependency of the package.
"""
import argparse
import os
import subprocess
import sys

CREDIT = 'Andrei (https://github.com/Andrei-Dr) and contributors'
SDK_PATHS = ('python', 'api', 'tools/api-manifest', 'skills/rtl8814au', 'skills/rtl8814au-mcp', 'docs/API.md',
             'AGENTS.md', 'pyproject.toml', '.github/workflows/release.yml', 'plugin')
SKIP_DIRS = ('__pycache__', '.pytest_cache', 'build', 'dist')
SKIP_NAMES = ('LICENSE',)
BUILT = ('.pyc', '.abi3.so')       # what a run or a build leaves in the tree: bytecode, the compiled capture helper


def sdk_files(root):
    out = []
    for rel in SDK_PATHS:
        p = os.path.join(root, rel)
        if os.path.isfile(p):
            out.append(rel)
            continue
        for d, dirs, files in os.walk(p):
            dirs[:] = sorted(x for x in dirs if x not in SKIP_DIRS and not x.startswith('.venv')
                             and not x.endswith('.egg-info'))
            for f in sorted(files):
                if f in SKIP_NAMES or f.endswith(BUILT):
                    continue
                out.append(os.path.relpath(os.path.join(d, f), root))
    return out


def parse_spdx(text):
    """{file: (licenses, copyright text)} from a `reuse spdx` tag-value document."""
    out = {}
    name = None
    lic = []
    cr = ''
    for line in text.splitlines():
        if line.startswith('FileName: '):
            if name:
                out[name] = (lic, cr)
            name, lic, cr = line[len('FileName: '):], [], ''
            if name.startswith('./'):
                name = name[2:]
        elif name and line.startswith('LicenseInfoInFile: '):
            lic.append(line[len('LicenseInfoInFile: '):].strip())
        elif name and line.startswith('FileCopyrightText: '):
            cr = line[len('FileCopyrightText: '):]
        elif name and cr and not line.startswith(('File', 'Relationship', 'SPDXID', 'LicenseConcluded')) and \
                cr.startswith('<text>') and not cr.endswith('</text>'):
            cr += '\n' + line
    if name:
        out[name] = (lic, cr)
    return out


# third-party data the SDK carries, under its source's license (REUSE.toml names its copyright holders)
VENDORED = {'api/vendor/': 'ISC'}


def problems(files, spdx):
    errs = []
    for f in files:
        if f not in spdx:
            errs.append('%s: not in the SPDX document' % f)
            continue
        lic, cr = spdx[f]
        want = [v for k, v in VENDORED.items() if f.startswith(k)]
        if want:
            if lic != want:
                errs.append('%s: license %s, not %s (vendored)' % (f, ' '.join(lic) or 'none', want[0]))
            continue
        if lic != ['MIT']:
            errs.append('%s: license %s, not MIT' % (f, ' '.join(lic) or 'none'))
        if CREDIT not in cr:
            errs.append('%s: no credit line ("%s")' % (f, CREDIT))
    return errs


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', required=True)
    ap.add_argument('--reuse', required=True)
    a = ap.parse_args(argv)
    root = os.path.abspath(a.root)
    files = sdk_files(root)
    lint = subprocess.run([a.reuse, '--root', root, 'lint-file'] + files, cwd=root, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, universal_newlines=True)
    errs = [x for x in lint.stdout.splitlines() if x.strip()] if lint.returncode else []
    spdx = subprocess.run([a.reuse, '--root', root, 'spdx'], cwd=root, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, universal_newlines=True)
    if spdx.returncode != 0:
        errs.append('reuse spdx failed: %s' % spdx.stderr.strip()[-300:])
    else:
        errs += problems(files, parse_spdx(spdx.stdout))
    for e in errs:
        print(e)
    if errs:
        print('license check: FAILED: %d problems in %d SDK files' % (len(errs), len(files)))
        return 1
    print('license check ok: %d SDK files are MIT with the credit line (reuse lint-file, reuse spdx)' % len(files))
    return 0


if __name__ == '__main__':
    sys.exit(main())
