#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The structure rules of the rtl8814au skill (skills/rtl8814au), read from the tree on disk (standard library only).

  skill.py --rule C12 [--root DIR]   every reference file (references/**/*.md) holds at most CAP lines
  skill.py --rule C13 [--root DIR]   every op of api/openrpc.json heads exactly one op reference,
                                     references/op-*.md (an H1 `# <op>` or an H2 `## <op>`), and every
                                     heading there that is written like an op names one

They read the files, not docs.py's output, so a generated file edited by hand or a generator that renders
wrong fails here as well as in C6. Exit 0 with one summary line, or 1 with one line per problem.

Build tooling like docs.py: it stays Python 3.9-compatible for the GNU gate image.
"""
import argparse
import json
import os
import re
import sys

SKILL_DIR = 'skills/rtl8814au'
REFS = SKILL_DIR + '/references'
OPS = 'op-'   # the op references: references/op-*.md
CATALOG = 'api/openrpc.json'
CAP = 200
FENCE = re.compile(r'^(```|~~~)')
OP_HEADING = re.compile(r'^#{1,2} ([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+)$')


def lines(text):
    return text.count('\n') + (0 if text.endswith('\n') or not text else 1)


def markdown(root, rel):
    """[(rel, text)] of the Markdown files under rel, sorted, with /-separated paths."""
    out = []
    for d, dirs, files in os.walk(os.path.join(root, rel)):
        dirs.sort()
        for f in sorted(files):
            if f.endswith('.md'):
                with open(os.path.join(d, f), encoding='utf-8') as fh:
                    out.append((os.path.relpath(os.path.join(d, f), root).replace(os.sep, '/'), fh.read()))
    return out


def size(root):
    refs = markdown(root, REFS)
    if not refs:
        return ['%s: no reference files' % REFS], ''
    bad = ['%s: %d lines, over %d' % (rel, lines(text), CAP) for rel, text in refs if lines(text) > CAP]
    return bad, '%d reference files, each at most %d lines' % (len(refs), CAP)


def headings(text):
    """The op-like H1/H2 headings of text, outside fenced code."""
    out, fenced = [], False
    for line in text.split('\n'):
        if FENCE.match(line):
            fenced = not fenced
            continue
        g = None if fenced else OP_HEADING.match(line)
        if g:
            out.append(g.group(1))
    return out


def ops(root):
    with open(os.path.join(root, CATALOG), encoding='utf-8') as f:
        names = [m['name'] for m in json.load(f)['methods']]
    where = dict((n, []) for n in names)
    bad = []
    for rel, text in markdown(root, REFS):
        if not rel[len(REFS) + 1:].startswith(OPS):
            continue
        for h in headings(text):
            if h in where:
                where[h].append(rel)
            else:
                bad.append('%s: heading %s is no op of %s' % (rel, h, CATALOG))
    for n in names:
        if not where[n]:
            bad.append('%s: no %s*.md reference heads it' % (n, OPS))
        elif len(where[n]) > 1:
            bad.append('%s: heads %d files (%s)' % (n, len(where[n]), ', '.join(where[n])))
    return bad, '%d ops, each heading one %s*.md reference' % (len(names), OPS)


RULES = {'C12': size, 'C13': ops}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--rule', required=True, choices=sorted(RULES))
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    a = ap.parse_args(argv)
    try:
        bad, ok = RULES[a.rule](os.path.abspath(a.root))
    except (OSError, ValueError, KeyError) as e:
        print('skill: %s' % e)
        return 1
    for p in bad:
        print(p)
    if bad:
        return 1
    print(ok)
    return 0


if __name__ == '__main__':
    sys.exit(main())
