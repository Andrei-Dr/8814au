#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Rule C19: the agent docs lost nothing when they became the skill (standard library only).

  preserve.py --check [--root DIR] [--report]   C19: every unit of BASE (a sentence, a table row or a line of
                                                code of the hand-written agent docs at the base commit) appears,
                                                normalized, in a file of NEW_PATHS, or DROPS names it with a
                                                one-line reason; no DROPS entry names a unit that is still there
                                                or one BASE does not hold; every op and error code the old docs
                                                named is named in NEW_PATHS. --report prints each unit's
                                                disposition (kept: in the file it came from; moved: in another).
  preserve.py --baseline REV [--root DIR]       writes BASE from `git show REV:<file>` for each of BASE_FILES
                                                (the generated blocks of AGENTS.md left out: their generator
                                                still renders them) and REV's catalog

Normalization (both sides): Markdown links keep their text, emphasis and code marks go, quotes and dashes fold
to ASCII, case folds, whitespace collapses, and a unit loses its list marker and trailing punctuation. A unit
matches when it is a substring of a file normalized the same way.

Build tooling like docs.py: it stays Python 3.9-compatible for the GNU gate image.
"""
import argparse
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BASE = 'tools/api-manifest/preserve-base.json'   # under --root
DROPS = 'tools/api-manifest/preserve-drops.json'
BASE_FILES = ('AGENTS.md', 'docs/sdk/monitor.md', 'docs/sdk/privileges.md', 'docs/sdk/quickstart.md')
# Where the content went (a directory: every .md under it).
NEW_PATHS = ('AGENTS.md', 'README.md', 'FAQ.md', 'python/README.md', 'docs', 'skills/rtl8814au')
CATALOG = 'api/openrpc.json'
RESTATED_WORDS = 3   # a restatement holds at least this many words over its phrases
FENCE = re.compile(r'^\s*(```|~~~)')
BLOCK = re.compile(r'^<!-- ([a-z]+):begin -->$')
COMMENT = re.compile(r'<!--.*?-->', re.S)
ITEM = re.compile(r'^\s*(?:[-*+]|\d+[.)])\s+')
SEPARATOR = re.compile(r'^\|?[\s:|-]+\|?$')
SENTENCE = re.compile(r'(?<=[.!?])\s+(?=[A-Z`(\["\'])')
LINK = re.compile(r'!?\[((?:[^\[\]]|\[[^\[\]]*\])*)\]\([^)]*\)')
FOLD = {'‘': "'", '’': "'", '“': '"', '”': '"', '–': '-', '—': '-', ' ': ' '}


def norm(text):
    text = LINK.sub(r'\1', text)
    for k, v in FOLD.items():
        text = text.replace(k, v)
    text = re.sub(r'[`*_]', '', text)
    text = re.sub(r'\s*\|\s*', ' | ', text)
    return re.sub(r'\s+', ' ', text).strip().lower()


def unit(text):
    """The normalized unit of one sentence, row or code line, or '' when nothing is left to keep."""
    u = norm(ITEM.sub('', text, count=1)).strip(' |').rstrip('.,;:')
    return u if re.search(r'[a-z0-9]', u) else ''


def without_blocks(text):
    """text with its generated blocks (<!-- X:begin --> .. <!-- X:end -->) left out, lines kept in place as blank."""
    out, block = [], None
    for line in text.split('\n'):
        m = BLOCK.match(line)
        if block is None and m:
            block = '<!-- %s:end -->' % m.group(1)
        out.append('' if block else line)
        if block and line == block:
            block = None
    return '\n'.join(out)


def units(rel, text):
    """[(at, kind, unit)] of one hand-written Markdown file: sentences of its paragraphs and list items, its table
    rows, and its lines of code; headings and comments are structure, not content."""
    out, para, start, fenced = [], [], 0, False
    text = COMMENT.sub(lambda m: '\n' * m.group(0).count('\n'), text)

    def flush():
        if para:
            for s in SENTENCE.split(re.sub(r'\*+', '', ' '.join(para))):
                u = unit(s)
                if u:
                    out.append(('%s:%d' % (rel, start), 'prose', u))
            del para[:]

    for n, line in enumerate(text.split('\n'), 1):
        if FENCE.match(line):
            flush()
            fenced = not fenced
            continue
        if fenced:
            u = unit(line) if line.strip() else ''
            if u:
                out.append(('%s:%d' % (rel, n), 'code', u))
            continue
        s = line.strip()
        if not s or s.startswith('#'):
            flush()
            continue
        if s.startswith('|'):
            flush()
            u = '' if SEPARATOR.match(s) else unit(s)
            if u:
                out.append(('%s:%d' % (rel, n), 'row', u))
            continue
        if ITEM.match(line) or s.startswith('>'):
            flush()
        if not para:
            start = n
        para.append(s.lstrip('> ') if s.startswith('>') else s)
    flush()
    return out


def corpus(root):
    """{rel: (normalized text, raw text)} of the Markdown files of NEW_PATHS."""
    out = {}
    for p in NEW_PATHS:
        full = os.path.join(root, p)
        if os.path.isfile(full):
            files = [p]
        else:
            files = []
            for d, dirs, names in os.walk(full):
                dirs.sort()
                files += [os.path.relpath(os.path.join(d, f), root).replace(os.sep, '/')
                          for f in sorted(names) if f.endswith('.md')]
        for rel in files:
            with open(os.path.join(root, rel), encoding='utf-8') as f:
                raw = f.read()
            text = COMMENT.sub(' ', raw)
            out[rel] = (' ' + norm(' '.join(ITEM.sub('', l) for l in text.split('\n'))) + ' ', raw)
    return out


def names(text, catalog):
    """The ops and error codes of catalog that text names (as a whole word)."""
    def named(n):
        return re.search(r'(?<![\w.])%s(?![\w])' % re.escape(n), text) is not None
    ops = sorted(m['name'] for m in catalog['methods'] if named(m['name']))
    errors = sorted(c for c in catalog['x-error-codes'] if named(c))
    return ops, errors


def baseline(root, rev):
    def show(rel):
        return subprocess.check_output(['git', '-C', root, 'show', '%s:%s' % (rev, rel)]).decode('utf-8')
    seen, us, old = set(), [], ''
    for rel in BASE_FILES:
        text = show(rel)
        old += text
        for at, kind, u in units(rel, without_blocks(text)):
            if u not in seen:
                seen.add(u)
                us.append({'at': at, 'kind': kind, 'text': u})
    ops, errors = names(old, json.loads(show(CATALOG)))
    return {'base': rev, 'files': list(BASE_FILES), 'units': us, 'ops': ops, 'errors': errors}


def load(path):
    with open(path, encoding='utf-8') as f:
        return json.load(f)


def where(u, files):
    return [rel for rel, (text, raw) in files.items() if u in text]


def disposition(at, u, entry, files):
    """(kind or None, problems) of one DROPS entry: {"dropped": reason} or {"restated": [[file, phrase], ...]}."""
    shape = '%s: a drop is {"dropped": reason} or {"restated": [[file, phrase], ...]}: %s' % (at, u)
    if not isinstance(entry, dict) or len(entry) != 1:
        return None, [shape]
    kind, v = list(entry.items())[0]
    if kind == 'dropped':
        ok = isinstance(v, str) and v.strip() and '\n' not in v
        return kind, [] if ok else ['%s: its drop needs a one-line reason: %s' % (at, u)]
    if kind != 'restated' or not isinstance(v, list) or not v or not all(
            isinstance(p, list) and len(p) == 2 for p in v):
        return None, [shape]
    bad = []
    if sum(len(unit(ph).split(' ')) for f, ph in v) < RESTATED_WORDS:
        bad.append('%s: its restatement holds fewer than %d words: %s' % (at, RESTATED_WORDS, u))
    for f, ph in v:
        if f not in files:
            bad.append('%s: restated in %s, which is no file of the new tree' % (at, f))
        elif not unit(ph) or unit(ph) not in files[f][0]:
            bad.append('%s: restated in %s as "%s", which it does not say' % (at, f, ph))
    return kind, bad


def check(root, base, drops):
    """(problems, summary, [(at, disposition, unit)])."""
    files = corpus(root)
    bad, rows = [], []
    count = {'kept': 0, 'moved': 0, 'restated': 0, 'dropped': 0}
    held = set(x['text'] for x in base['units'])
    for x in base['units']:
        u, at = x['text'], x['at']
        found = where(u, files)
        if found:
            d = 'kept' if at.rsplit(':', 1)[0] in found else 'moved'
            if u in drops:
                bad.append('%s: in the drops, yet still in %s: %s' % (at, found[0], u))
            rows.append((at, d if d == 'kept' else 'moved to ' + found[0], u))
        elif u in drops:
            d, problems = disposition(at, u, drops[u], files)
            bad += problems
            if d is None:
                continue
            rows.append((at, d, u))
        else:
            bad.append('%s: lost (in no file of the new tree, no drop names it): %s' % (at, u))
            continue
        count[d] += 1
    for u in sorted(set(drops) - held):
        bad.append('%s: a drop names a unit the base does not hold: %s' % (DROPS, u))
    new_ops, new_errors = names('\n'.join(raw for text, raw in files.values()), load(os.path.join(root, CATALOG)))
    for kind, now in (('ops', new_ops), ('errors', new_errors)):
        for n in base[kind]:
            if n not in now:
                bad.append('%s %s: the old docs named it, the new tree does not' % (kind[:-1], n))
    summary = ('%d units of %s at %s: %d kept, %d moved, %d restated, %d dropped; %d ops and %d error codes '
               'still named') % (len(base['units']), ', '.join(base['files']), base['base'], count['kept'],
                                  count['moved'], count['restated'], count['dropped'], len(base['ops']),
                                  len(base['errors']))
    return bad, summary, rows


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--root', default=os.path.join(HERE, '..', '..'))
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--check', action='store_true')
    g.add_argument('--baseline', metavar='REV')
    ap.add_argument('--report', action='store_true')
    a = ap.parse_args(argv)
    if a.baseline:
        with open(os.path.join(a.root, BASE), 'w', encoding='utf-8') as f:
            json.dump(baseline(a.root, a.baseline), f, indent=1, ensure_ascii=False)
            f.write('\n')
        return 0
    bad, summary, rows = check(a.root, load(os.path.join(a.root, BASE)), load(os.path.join(a.root, DROPS)))
    if a.report:
        for r in rows:
            print('%s\t%s\t%s' % r)
    for b in bad:
        print('C19: ' + b)
    if bad:
        return 1
    print(summary)
    return 0


if __name__ == '__main__':
    sys.exit(main())
