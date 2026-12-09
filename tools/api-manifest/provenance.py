#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Provenance gate: text the generators copy into the MIT manifest comes from this fork's own commits.

api/ is MIT; the driver source it is generated from is GPL-2.0. The generators copy two kinds of prose into
api/: each parameter's documentation (its 8814au.conf line) and each ethtool counter's name and doc (its line in
the names initializer or in an include/ X-macro table). Every such line must have been last written by a commit
that is not the fork point and not one of its ancestors, so a line authored upstream can never reach the MIT
files silently.

  provenance.py --repo DIR --rev REV [--root TREE] [--fork SHA]

reads the generator inputs from TREE (default: DIR, the checkout; pass an export of REV to gate a commit), blames
those files at REV in DIR, and prints one line per copied line that fails. Needs git and history, so it runs in
the gate on a repository, not in `make check` on an export. Standard library only, Python 3.9-compatible.
"""
import argparse
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import facts_counters  # noqa: E402
import facts_params  # noqa: E402

# The last upstream commit this fork starts from (the parent of its first own commit).
FORK = '1840d7b2'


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


def main(argv=None):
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
