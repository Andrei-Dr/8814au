#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Generate the facts files of api/ from the driver source (standard library only).

  gen.py --write [--root DIR]   write every generated file
  gen.py --check [--root DIR]   exit 1 and name each generated file that differs
                                from what the source makes now (rule C1)

The source is read as text: no kernel tree, no build, no preprocessor. Each
fact carries the #if text it sits under, so the files describe every build the
source can make; what one loaded module has is read at run time by the SDK.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ctext  # noqa: E402
import facts_counters  # noqa: E402
import facts_nl80211  # noqa: E402
import facts_params  # noqa: E402
import facts_radiotap  # noqa: E402
import jsonout  # noqa: E402

NAMES = 'api/vendor/nl80211.names.json'
ERRORS = (facts_params.FactsError, facts_counters.FactsError, facts_nl80211.FactsError, facts_radiotap.FactsError,
          ctext.CError)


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


def outputs(root):
    return [(rel, jsonout.dumps(v)) for rel, v in facts(root).items()]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--write', action='store_true')
    g.add_argument('--check', action='store_true')
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    a = ap.parse_args(argv)
    root = os.path.abspath(a.root)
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
