#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The structure rules of the rtl8814au skill (skills/rtl8814au), read from the tree on disk (standard library only).

  skill.py --rule C12 [--root DIR]   every reference file (references/**/*.md) holds at most CAP lines
  skill.py --rule C13 [--root DIR]   every op of api/openrpc.json heads exactly one op reference,
                                     references/op-*.md (an H1 `# <op>` or an H2 `## <op>`), and every
                                     heading there that is written like an op names one
  skill.py --rule C14 [--root DIR]   SKILL.md holds at most SKILL_BYTES bytes and opens with frontmatter whose
                                     name is the skill's directory and whose description is one line of at
                                     most DESCRIPTION_CHARS characters
  skill.py --rule C15 [--root DIR]   every reference opens (after its comment lines) with an H1, a blank line,
                                     a one-line description, a blank line and "Parent skill: rtl8814au"
  skill.py --rule C16 [--root DIR]   SKILL.md names index and every hand-written reference (a list item
                                     "- `<name>`"), each name it lists is a reference, and index.md links
                                     every reference
  skill.py --rule C17 [--root DIR]   every relative link in LINK_PATHS resolves: the file exists, and an
                                     anchor is a heading's GitHub slug or an explicit id/name in its target
  skill.py --rule C18 [--root DIR]   every op name in backticks in SKILL.md, the hand-written references and
                                     AGENTS.md (a `<namespace>.<verb>` of a catalog namespace, file names
                                     aside) is an op of the catalog or one api/pending.json lists

They read the files, not docs.py's output, so a generated file edited by hand or a generator that renders
wrong fails here as well as in C6. Exit 0 with one summary line, or 1 with one line per problem.

Build tooling like docs.py: it stays Python 3.9-compatible for the GNU gate image.
"""
import argparse
import json
import os
import re
import sys

SKILL = 'rtl8814au'
SKILL_DIR = 'skills/' + SKILL
SKILL_MD = SKILL_DIR + '/SKILL.md'
REFS = SKILL_DIR + '/references'
INDEX = 'index'
OPS = 'op-'   # the op references: references/op-*.md
GENERATED = ('op-', 'schema-')   # the prefixes of the generated references (docs.py)
CATALOG = 'api/openrpc.json'
PENDING = 'api/pending.json'
CAP = 200
SKILL_BYTES = 2048
DESCRIPTION_CHARS = 200
PARENT = 'Parent skill: ' + SKILL
# The Markdown files whose links C17 follows (a directory: every .md under it).
LINK_PATHS = ('AGENTS.md', 'README.md', 'FAQ.md', 'python/README.md', 'docs', SKILL_DIR)
FENCE = re.compile(r'^(```|~~~)')
OP_HEADING = re.compile(r'^#{1,2} ([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+)$')
NAMED = re.compile(r'^- `([^`]+)`', re.M)
LINK = re.compile(r'!?\[(?:[^\[\]]|\[[^\[\]]*\])*\]\(\s*<?([^)\s>]+)>?(?:\s+"[^"]*")?\s*\)')
CODE_SPAN = re.compile(r'(`+)(?:(?!\1).)+?\1')
EXPLICIT_ANCHOR = re.compile(r'<a\s[^>]*?\b(?:id|name)\s*=\s*"([^"]+)"', re.I)
OP_NAME = re.compile(r'`([a-z][a-z0-9_]*)\.([a-z][a-z0-9_]*)`')
FILE_SUFFIX = ('json', 'md', 'py', 'h', 'c', 'so', 'sh', 'toml', 'txt', 'yml', 'yaml', 'conf', 'service')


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


def read(root, rel):
    with open(os.path.join(root, rel), encoding='utf-8') as f:
        return f.read()


def frontmatter(text):
    """({key: value} of the frontmatter's top-level lines, the body), or (None, text) without frontmatter."""
    ls = text.split('\n')
    if not ls or ls[0] != '---' or '---' not in ls[1:]:
        return None, text
    end = ls.index('---', 1)
    keys = {}
    for line in ls[1:end]:
        g = re.match(r'^([A-Za-z_][\w-]*):(?:\s(.*))?$', line)
        if g:
            keys[g.group(1)] = (g.group(2) or '').strip()
    return keys, '\n'.join(ls[end + 1:])


def skill_md(root):
    with open(os.path.join(root, SKILL_MD), 'rb') as f:
        data = f.read()
    bad = []
    if len(data) > SKILL_BYTES:
        bad.append('%s: %d bytes, over %d' % (SKILL_MD, len(data), SKILL_BYTES))
    keys, _ = frontmatter(data.decode('utf-8'))
    if keys is None:
        return bad + ['%s: no frontmatter (--- name, description ---) on line 1' % SKILL_MD], ''
    if keys.get('name') != SKILL:
        bad.append('%s: frontmatter name %r is not the skill directory, %s' % (SKILL_MD, keys.get('name'), SKILL))
    desc = keys.get('description', '')
    if not desc:
        bad.append('%s: frontmatter has no description' % SKILL_MD)
    elif len(desc) > DESCRIPTION_CHARS:
        bad.append('%s: frontmatter description: %d characters, over %d' % (SKILL_MD, len(desc), DESCRIPTION_CHARS))
    return bad, '%s: %d bytes, name %s, description %d characters' % (SKILL_MD, len(data), SKILL, len(desc))


def header_problem(text):
    """Why text does not open with the context header, or None."""
    ls = text.split('\n')
    while ls and ls[0].startswith('<!--'):
        ls.pop(0)
    if len(ls) < 5 or not ls[0].startswith('# '):
        return 'the first line after the comments is not an H1'
    if ls[1] or ls[3]:
        return 'the H1 and the description are not each followed by a blank line'
    if not ls[2].strip() or ls[2].startswith('#'):
        return 'no one-line description after the H1'
    if ls[4] != PARENT:
        return 'no "%s" line after the description' % PARENT
    return None


def headers(root):
    refs = markdown(root, REFS)
    bad = []
    for rel, text in refs:
        why = header_problem(text)
        if why:
            bad.append('%s: %s' % (rel, why))
    return bad, '%d references, each with its context header' % len(refs)


def ref_names(root):
    """{name: rel} of the flat references/<name>.md."""
    return dict((rel[len(REFS) + 1:-3], rel) for rel, _ in markdown(root, REFS) if '/' not in rel[len(REFS) + 1:])


def reach(root):
    refs = ref_names(root)
    _, body = frontmatter(read(root, SKILL_MD))
    named = NAMED.findall(body)
    bad = []
    if INDEX not in named:
        bad.append('%s: SKILL.md does not name %s' % (SKILL_MD, INDEX))
    bad += ['%s: SKILL.md names %s, which is no reference' % (SKILL_MD, n) for n in named if n not in refs]
    for name, rel in sorted(refs.items()):
        if name != INDEX and not name.startswith(GENERATED) and name not in named:
            bad.append('%s: SKILL.md does not name it; add "- `%s`: ..." to its references' % (rel, name))
    index = read(root, refs[INDEX]) if INDEX in refs else ''
    for name, rel in sorted(refs.items()):
        if name != INDEX and '](%s.md)' % name not in index:
            bad.append('%s: index.md does not list it' % rel)
    return bad, '%d references, each reachable from SKILL.md' % len(refs)


def slug(heading):
    """The GitHub anchor of a heading's text."""
    text = re.sub(r'!?\[([^\]]*)\]\([^)]*\)', r'\1', heading)
    text = re.sub(r'<[^>]+>', '', text).replace('`', '').replace('*', '').strip().lower()
    return re.sub(r'[^\w\- ]', '', text).replace(' ', '-')


def prose_lines(text):
    """(line number, line) of text outside fenced code."""
    fenced = False
    for i, line in enumerate(text.split('\n'), 1):
        if FENCE.match(line.lstrip()):
            fenced = not fenced
            continue
        if not fenced:
            yield i, line


def anchors(text):
    out, seen = set(), {}
    for _, line in prose_lines(text):
        g = re.match(r'^#{1,6}\s+(.*?)\s*#*\s*$', line)
        if g:
            s = slug(g.group(1))
            n = seen.get(s, 0)
            seen[s] = n + 1
            out.add(s if n == 0 else '%s-%d' % (s, n))
        out.update(EXPLICIT_ANCHOR.findall(line))
    return out


def link_files(root):
    out = []
    for rel in LINK_PATHS:
        p = os.path.join(root, rel)
        if os.path.isfile(p):
            out.append(rel)
        elif os.path.isdir(p):
            out += [r for r, _ in markdown(root, rel)]
    return out


def links(root):
    files = link_files(root)
    cache = {}
    bad, count = [], 0
    for rel in files:
        text = read(root, rel)
        for _, line in prose_lines(text):
            for target in LINK.findall(CODE_SPAN.sub('', line)):
                if re.match(r'^[a-z][a-z0-9+.-]*:', target, re.I):
                    continue
                count += 1
                path, _, frag = target.partition('#')
                dest = os.path.normpath(os.path.join(os.path.dirname(rel), path)).replace(os.sep, '/') if path \
                    else rel
                if not os.path.exists(os.path.join(root, dest)):
                    bad.append('%s: link %s: no such file' % (rel, target))
                    continue
                if frag and dest.endswith('.md'):
                    if dest not in cache:
                        cache[dest] = anchors(read(root, dest))
                    if frag not in cache[dest]:
                        bad.append('%s: link %s: no such anchor%s' % (rel, target,
                                                                     '' if dest == rel else ' in %s' % dest))
    return bad, '%d relative links in %d files, each resolving' % (count, len(files))


def op_names(root):
    with open(os.path.join(root, CATALOG), encoding='utf-8') as f:
        ops = set(m['name'] for m in json.load(f)['methods'])
    if os.path.isfile(os.path.join(root, PENDING)):
        with open(os.path.join(root, PENDING), encoding='utf-8') as f:
            ops |= set(x['requires']['op'] for x in json.load(f).get('pending', []) if 'op' in x.get('requires', {}))
    spaces = set(n.split('.')[0] for n in ops)
    files = [SKILL_MD, 'AGENTS.md'] + [rel for name, rel in sorted(ref_names(root).items())
                                       if not name.startswith(GENERATED)]
    bad = []
    for rel in files:
        if not os.path.isfile(os.path.join(root, rel)):
            continue
        for ns, verb in OP_NAME.findall(read(root, rel)):
            name = '%s.%s' % (ns, verb)
            if ns in spaces and verb not in FILE_SUFFIX and name not in ops:
                bad.append('%s: %s is no op of %s and %s does not list it' % (rel, name, CATALOG, PENDING))
    return list(dict.fromkeys(bad)), '%d files name only ops of the catalog' % len(files)


RULES = {'C12': size, 'C13': ops, 'C14': skill_md, 'C15': headers, 'C16': reach, 'C17': links, 'C18': op_names}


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
