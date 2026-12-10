#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Provenance gate: text the generators copy into the MIT manifest comes from this fork's own commits.

api/ is MIT; the driver source it is generated from is GPL-2.0. The generators copy two kinds of prose into
api/: each parameter's documentation (its 8814au.conf line) and each ethtool counter's name and doc (its line in
the names initializer or in an include/ X-macro table). Every such line must have been last written by a commit
that is not the fork point and not one of its ancestors, so a line authored upstream can never reach the MIT
files silently.

Exempt: code facts. The generators also copy #if guard expressions (params.json, counters.json, nl80211.json)
and the C conditions under which a radiotap field is written (radiotap.json "when"). Those are identifiers,
version comparisons and short C conditions: facts about the interface, not expression, and many come from
upstream lines unchanged. They are exempt only while they are code: prose_in_code_fields() (rule C10 of make
check, no git needed) fails any such field that reads as prose, so prose cannot pass through the exemption.

  provenance.py --repo DIR --rev REV [--root TREE] [--fork SHA]

reads the generator inputs from TREE (default: DIR, the checkout; pass an export of REV to gate a commit), blames
those files at REV in DIR, and prints one line per copied line that fails. Needs git and history, so it runs in
the gate on a repository, not in `make check` on an export. Standard library only, Python 3.9-compatible.
"""
import argparse
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import facts_counters  # noqa: E402
import facts_params  # noqa: E402

# The last upstream commit this fork starts from (the parent of its first own commit).
FORK = '1840d7b2'


def code_fact(text):
    """Is TEXT a C or preprocessor expression (identifiers, numbers, operators, calls), not prose? Two words in
    a row with no operator between them never occur in C except after `defined`. The driver's guards and
    conditions are stricter than C, and prose hides in the difference, so these fail too: a comma outside a
    call's parentheses, any '.' (its conditions reach members with ->), and '-' between two identifiers
    ("all-rights-reserved")."""
    toks = [t for t in re.findall(r'0[xX][0-9A-Fa-f]+|\d+|[A-Za-z_]\w*|->|&&|\|\||[=!<>]=|<<|>>|'
                                  r'[-+*/%&|^~!<>?:.,()\[\]]|\s+|.', text) if not t.isspace()]
    ident = re.compile(r'[A-Za-z_]\w*')
    depth = 0
    prev = None
    for i, tok in enumerate(toks):
        if not re.fullmatch(r'0[xX][0-9A-Fa-f]+|\d+|[A-Za-z_]\w*|->|&&|\|\||[=!<>]=|<<|>>|[-+*/%&|^~!<>?:.,()\[\]]',
                            tok):
            return False
        word = ident.fullmatch(tok) is not None
        if word and prev is not None and prev != 'defined' and re.fullmatch(r'[A-Za-z_]\w*|\d+', prev):
            return False
        depth += {'(': 1, ')': -1}.get(tok, 0)
        if tok == '.' or (tok == ',' and depth < 1):
            return False
        if tok == '-' and prev is not None and ident.fullmatch(prev) and i + 1 < len(toks) and \
                ident.fullmatch(toks[i + 1]):
            return False
        prev = tok
    return prev is not None


# the fields generators fill with code copied from C: (file, how to reach the texts)
CODE_FIELDS = (
    ('api/params.json', lambda d: [g for p in d.get('params', []) for g in p.get('guard') or []]),
    ('api/counters.json', lambda d: [g for c in d.get('counters', []) for g in c.get('guard') or []]),
    ('api/nl80211.json', lambda d: [g for k, v in d.items() if isinstance(v, list)
                                    for x in v if isinstance(x, dict) for g in x.get('guard') or []]),
    ('api/radiotap.json', lambda d: [x['when'] for x in d.get('rx', {}).get('fields', []) + d.get('rx', {}).get('flags', [])
                                     if 'when' in x]),
)


def prose_in_code_fields(facts):
    """Problems: a guard or condition field in FACTS ({file: document}) that holds prose, not code."""
    errs = []
    for f, get in CODE_FIELDS:
        if f not in facts:
            continue
        for text in get(facts[f]):
            if not code_fact(text):
                errs.append('%s: %r is prose in a field for code (guards, conditions); prose copied into the MIT '
                            'manifest must come through the provenance gate, not a code field' % (f, text))
    return errs


def collect(root):
    """[(kind, name, file, line)] of every line the generators copy prose from."""
    out = [('params', n, p, ln) for n, p, ln in facts_params.sources(root)]
    out += [('counters', n, p, ln) for n, p, ln in facts_counters.sources(root)]
    return out


def parse_blame(text):
    """{line: commit} from `git blame -l -s` output ("<40 hex> <line>) <text>")."""
    out = {}
    for raw in text.splitlines():
        sha, rest = raw.split(' ', 1)
        out[int(rest.split(')', 1)[0].strip())] = sha.lstrip('^')
    return out


def check(sources, blame, upstream):
    """Problems for SOURCES; BLAME(path) -> {line: commit}; UPSTREAM(commit) -> at or before the fork point."""
    errs = []
    cache = {}
    for kind, name, path, line in sources:
        if path not in cache:
            cache[path] = blame(path)
        commit = cache[path].get(line)
        if commit is None:
            errs.append('%s:%d: %s %s: no blame for the line it is copied from' % (path, line, kind, name))
        elif upstream(commit):
            errs.append('%s:%d: %s %s is copied from a line last written upstream (%s, at or before the fork '
                        'point %s); rewrite it in this fork before it reaches api/' % (path, line, kind, name,
                                                                                        commit[:12], FORK))
    return errs


def main_code_fields(root):
    """Rule C10: no prose in the manifest's code fields (no git needed: runs in make check)."""
    facts = {}
    for f, _ in CODE_FIELDS:
        with open(os.path.join(root, f), encoding='utf-8') as fh:
            facts[f] = json.load(fh)
    errs = prose_in_code_fields(facts)
    for e in errs:
        print('api-manifest: C10: %s' % e)
    if errs:
        return 1
    print('api-manifest: the guard and condition fields hold code facts only (exempt from the provenance gate)')
    return 0


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv and argv[0] == '--code-fields':
        return main_code_fields(argv[1] if len(argv) > 1 else '.')
    ap = argparse.ArgumentParser()
    ap.add_argument('--repo', required=True)
    ap.add_argument('--rev', default='HEAD')
    ap.add_argument('--root')
    ap.add_argument('--fork', default=FORK)
    a = ap.parse_args(argv)

    def git(*args, **kw):
        return subprocess.run(('git', '-C', a.repo) + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              universal_newlines=True, **kw)

    def blame(path):
        p = git('blame', '-l', '-s', '--root', a.rev, '--', path)
        if p.returncode != 0:
            raise SystemExit('provenance: git blame %s %s: %s' % (a.rev, path, p.stderr.strip()))
        return parse_blame(p.stdout)

    seen = {}

    def upstream(commit):
        if commit not in seen:
            seen[commit] = git('merge-base', '--is-ancestor', commit, a.fork).returncode == 0
        return seen[commit]

    src = collect(a.root or a.repo)
    errs = check(src, blame, upstream)
    for e in errs:
        print(e)
    if errs:
        print('provenance: %d of %d copied lines come from upstream' % (len(errs), len(src)))
        return 1
    print('provenance ok: %d copied lines, all written after the fork point %s' % (len(src), a.fork))
    return 0


if __name__ == '__main__':
    sys.exit(main())
