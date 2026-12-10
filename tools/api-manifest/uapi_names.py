#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Enum names and values of a kernel uAPI header, for api/vendor/nl80211.names.json.

The nl80211 uAPI is append-only, so the names and numbers of one pinned kernel
tag are good for every older kernel that has the name. Nothing in api/ types a
number by hand: every command, attribute and nested enum value the manifest or
the SDK uses comes from this file.

Every enum of the header is extracted, in header order, with its value. Values
are the C rules: an entry without "=" is the one before plus one; "= EXPR"
takes INT (decimal or hex, optional U suffix), NAME (an entry seen before),
INT << INT, NAME - INT and NAME + INT. Anything else, a preprocessor line
inside an enum, or a name defined twice is an error: the extraction fails
closed instead of guessing.

  uapi_names.py --tag v6.12 HEADER > api/vendor/nl80211.names.json
  uapi_names.py --tag v6.12 --check HEADER api/vendor/nl80211.names.json
"""
import argparse
import hashlib
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import jsonout  # noqa: E402

HEADER_PATH = 'include/uapi/linux/nl80211.h'


class ParseError(Exception):
    pass


_INT = r'(?:0[xX][0-9a-fA-F]+|\d+)[uU]?'
_NAME = r'[A-Za-z_][A-Za-z0-9_]*'


def _int(tok):
    tok = tok.rstrip('uU')
    return int(tok, 16) if tok[:2] in ('0x', '0X') else int(tok)


def _strip_comments(text):
    text = re.sub(r'/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m.group(0)), text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def _value(expr, known, enum):
    e = expr.strip()
    m = re.fullmatch(_INT, e)
    if m:
        return _int(e)
    m = re.fullmatch(r'(%s)\s*<<\s*(%s)' % (_INT, _INT), e)
    if m:
        return _int(m.group(1)) << _int(m.group(2))
    m = re.fullmatch(r'(%s)(?:\s*([-+])\s*(%s))?' % (_NAME, _INT), e)
    if m:
        if m.group(1) not in known:
            raise ParseError('enum %s: %r names nothing defined before it' % (enum, e))
        v = known[m.group(1)]
        if m.group(2):
            v = v - _int(m.group(3)) if m.group(2) == '-' else v + _int(m.group(3))
        return v
    raise ParseError('enum %s: expression %r is not one this extractor knows' % (enum, e))


def parse(text):
    """{enum name: [[entry name, value], ...]} in header order."""
    src = _strip_comments(text)
    enums = {}
    known = {}
    for m in re.finditer(r'\benum\s+(%s)\s*\{(.*?)\}\s*;' % _NAME, src, re.S):
        name, body = m.group(1), m.group(2)
        if re.search(r'^\s*#', body, re.M):
            raise ParseError('enum %s: preprocessor line inside the enum' % name)
        if name in enums:
            raise ParseError('enum %s defined twice' % name)
        entries = []
        nxt = 0
        for raw in body.split(','):
            ent = raw.strip()
            if not ent:
                continue
            if '=' in ent:
                ename, expr = ent.split('=', 1)
                ename = ename.strip()
                val = _value(expr, known, name)
            else:
                ename, val = ent, nxt
            if not re.fullmatch(_NAME, ename):
                raise ParseError('enum %s: %r is not an entry' % (name, ent))
            if ename in known:
                raise ParseError('enum %s: %s defined twice' % (name, ename))
            known[ename] = val
            entries.append([ename, val])
            nxt = val + 1
        enums[name] = entries
    if re.search(r'\benum\s*\{', src):
        raise ParseError('anonymous enum: no name to file it under')
    return enums


def document(text, tag):
    return {
        'source': {
            'file': HEADER_PATH,
            'tag': tag,
            'sha256': hashlib.sha256(text.encode('utf-8')).hexdigest(),
        },
        'enums': parse(text),
    }


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--tag', required=True, help='the kernel tag the header was taken from')
    ap.add_argument('--check', metavar='JSON', help='compare with this file instead of printing')
    ap.add_argument('header')
    a = ap.parse_args(argv)
    with open(a.header, encoding='utf-8') as f:
        text = f.read()
    try:
        out = jsonout.dumps(document(text, a.tag))
    except ParseError as e:
        print('uapi-names: %s' % e, file=sys.stderr)
        return 1
    if a.check:
        with open(a.check, encoding='utf-8') as f:
            if f.read() != out:
                print('uapi-names: %s differs from %s at %s' % (a.check, a.header, a.tag), file=sys.stderr)
                return 1
        return 0
    sys.stdout.write(out)
    return 0


if __name__ == '__main__':
    sys.exit(main())
