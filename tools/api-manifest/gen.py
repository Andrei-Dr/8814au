#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Generate the facts files of api/ from the driver source (standard library only).

  gen.py --write [--root DIR]   write every generated file: the four facts files
                                and include/rtw_api_id.h
  gen.py --check [--root DIR]   exit 1 and name each generated file that differs
                                from what the source makes now (rule C1)
  gen.py --check-bump REF [--root DIR]
                                at landing: exit 1 when the structure of the facts
                                changed since git REF and api/api.lock did not, or
                                the catalog's and its info.version did not (rule
                                C8); a REF with no api/ is the first landing

The source is read as text: no kernel tree, no build, no preprocessor. Each
fact carries the #if text it sits under, so the files describe every build the
source can make; what one loaded module has is read at run time by the SDK.
"""
import argparse
import json
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import api_id  # noqa: E402
import ctext  # noqa: E402
import facts_counters  # noqa: E402
import facts_nl80211  # noqa: E402
import facts_params  # noqa: E402
import facts_radiotap  # noqa: E402
import jsonout  # noqa: E402

NAMES = 'api/vendor/nl80211.names.json'
CATALOG = 'api/openrpc.json'
ERRORS = (facts_params.FactsError, facts_counters.FactsError, facts_nl80211.FactsError, facts_radiotap.FactsError,
          ctext.CError, api_id.IdError)


def vendored_names(root):
    with open(os.path.join(root, NAMES), encoding='utf-8') as f:
        return json.load(f)['enums']


def facts(root):
    """{facts file: its content} for the four facts files, from the source under ROOT."""
    return {
        'api/params.json': facts_params.generate(root),
        'api/counters.json': facts_counters.generate(root),
        'api/nl80211.json': facts_nl80211.generate(root, vendored_names(root)),
        'api/radiotap.json': facts_radiotap.generate(root),
    }


def api_id_of(root, f):
    try:
        with open(os.path.join(root, api_id.LOCK), encoding='utf-8') as fp:
            lock = json.load(fp)
    except (OSError, ValueError) as e:
        raise api_id.IdError('%s: %s' % (api_id.LOCK, e))
    return api_id.compute(f, api_id.version(lock))


def outputs(root):
    f = facts(root)
    out = [(rel, jsonout.dumps(v)) for rel, v in f.items()]
    i = api_id_of(root, f)
    out.append((api_id.ID_FILE, jsonout.dumps(api_id.id_document(i))))
    out.append((api_id.HEADER, api_id.header(i)))
    return out


class BumpError(Exception):
    pass


def _git(root, *args):
    p = subprocess.run(['git', '-C', root] + list(args), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       universal_newlines=True)
    if p.returncode != 0:
        raise BumpError('git %s failed (%d): %s' % (' '.join(args), p.returncode, p.stderr.strip()))
    return p.stdout


def at_ref(root, ref, rel):
    """REL as it is at git REF, parsed; None when REF has no such file (its first landing). Any git failure (no
    repository, no such commit, a damaged object) is a BumpError, never read as an absent file."""
    _git(root, 'rev-parse', '--verify', '--quiet', ref + '^{commit}')
    if not _git(root, 'ls-tree', '--name-only', ref, '--', rel).strip():
        return None
    return json.loads(_git(root, 'show', '%s:%s' % (ref, rel)))


def check_bump(root, ref):
    """Rule C8 against git REF: api/id.json there and here (C1 keeps this one current)."""
    q = subprocess.run(['git', '-C', root, 'rev-parse', '--verify', '--quiet', ref + '^{commit}'],
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if q.returncode != 0:
        print('api-manifest: C8: %s is not a commit' % ref)
        return 2

    def here(rel):
        with open(os.path.join(root, rel), encoding='utf-8') as f:
            return json.load(f)
    try:
        base = at_ref(root, ref, api_id.ID_FILE)
        base_catalog = at_ref(root, ref, CATALOG)
    except (BumpError, ValueError) as e:
        print('api-manifest: C8: cannot read the base %s: %s' % (ref, e))
        return 2
    now = here(api_id.ID_FILE)
    errs = api_id.bump_errors(base, now)
    errs += api_id.catalog_bump_errors(base_catalog, here(CATALOG))
    for e in errs:
        print('api-manifest: %s' % e)
    if not errs:
        print('api-manifest: C8 ok against %s: %s' % (ref, 'the manifest lands for the first time' if base is None
                                                      else 'facts %s -> %s, catalog %s' % (
                                                          base['rtw_api'], now['rtw_api'],
                                                          here(CATALOG)['info']['version'])))
    return 1 if errs else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--write', action='store_true')
    g.add_argument('--check', action='store_true')
    g.add_argument('--check-bump', metavar='REF')
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    a = ap.parse_args(argv)
    root = os.path.abspath(a.root)
    if a.check_bump:
        return check_bump(root, a.check_bump)
    try:
        outs = outputs(root)
    except ERRORS as e:
        print('api-manifest: %s' % e)
        return 1
    bad = 0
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
            print('drift: %s differs from the source; run tools/api-manifest/gen.py --write' % rel)
            bad = 1
    if a.check and not bad:
        print('api-manifest: %d generated files match the source' % len(outs))
    return bad


if __name__ == '__main__':
    sys.exit(main())
