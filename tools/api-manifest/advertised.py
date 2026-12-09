#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The nl80211 commands a wiphy dump can list in NL80211_ATTR_SUPPORTED_COMMANDS, from the kernel's nl80211.c,
for api/nl80211.map.json advertised_commands (and its advertised_source).

nl80211_send_wiphy writes them in one nest: nl80211_add_commands_unsplit (a list frozen upstream), then, in a
split dump (the one the SDK reads), the commands the nest adds after it. Both are read: each CMD(op, NAME) and
each nla_put_u32(msg, i, NL80211_CMD_NAME), in source order. A missing function or nest, or nothing found, is an
error: the extraction fails closed instead of guessing.

  advertised.py --tag v6.12 NL80211_C            the JSON for the map (advertised_commands, advertised_source)
  advertised.py --tag v6.12 --check api/nl80211.map.json NL80211_C
"""
import argparse
import hashlib
import json
import re
import sys

SOURCE_PATH = 'net/wireless/nl80211.c'
_ENTRY = re.compile(r'\bCMD\(\s*\w+\s*,\s*(\w+)\s*\)|nla_put_u32\(\s*msg\s*,\s*i\s*,\s*NL80211_CMD_(\w+)\s*\)')


class ParseError(Exception):
    pass


def _span(src, start_marker, end_marker, frm=0):
    a = src.find(start_marker, frm)
    if a < 0:
        raise ParseError('%s: not found' % start_marker.strip())
    b = src.find(end_marker, a)
    if b < 0:
        raise ParseError('%s: no end (%s)' % (start_marker.strip(), end_marker.strip()))
    return a, b


def commands(src):
    """The NL80211_CMD_* names of the SUPPORTED_COMMANDS nest, in source order, each once."""
    a, b = _span(src, 'static int nl80211_add_commands_unsplit(', '\n}\n')
    unsplit = src[a:b]
    s, e = _span(src, 'NL80211_ATTR_SUPPORTED_COMMANDS);', 'nla_nest_end(msg, nl_cmds);', b)
    nest = src[s:e]
    if 'nl80211_add_commands_unsplit(' not in nest:
        raise ParseError('the SUPPORTED_COMMANDS nest does not call nl80211_add_commands_unsplit')
    out = []
    for part in (unsplit, nest):
        for m in _ENTRY.finditer(part):
            n = 'NL80211_CMD_' + (m.group(1) or m.group(2))
            if n not in out:
                out.append(n)
    if not out:
        raise ParseError('no command found')
    return out


def document(raw, tag):
    return {'advertised_commands': commands(raw.decode('utf-8')),
            'advertised_source': {'file': SOURCE_PATH, 'tag': tag, 'sha256': hashlib.sha256(raw).hexdigest()}}


def check(doc, mp):
    """The differences between the map's advertised_commands/advertised_source and DOC (an extraction)."""
    errs = []
    if mp.get('advertised_source') != doc['advertised_source']:
        errs.append('advertised_source is %r, the source read is %r' % (mp.get('advertised_source'),
                                                                        doc['advertised_source']))
    if mp.get('advertised_commands') != doc['advertised_commands']:
        have, want = mp.get('advertised_commands') or [], doc['advertised_commands']
        errs.append('advertised_commands differ from %s: missing %s, extra %s'
                    % (SOURCE_PATH, [c for c in want if c not in have], [c for c in have if c not in want]))
    return errs


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--tag', required=True, help='the kernel tag the file is from')
    ap.add_argument('--check', metavar='MAP', help='compare with this nl80211.map.json instead of printing')
    ap.add_argument('source', help='net/wireless/nl80211.c of that tag')
    a = ap.parse_args(argv)
    with open(a.source, 'rb') as f:
        raw = f.read()
    try:
        doc = document(raw, a.tag)
    except ParseError as e:
        print('advertised: %s: %s' % (a.source, e), file=sys.stderr)
        return 1
    if a.check:
        with open(a.check, encoding='utf-8') as f:
            errs = check(doc, json.load(f))
        for e in errs:
            print('advertised: %s' % e, file=sys.stderr)
        if not errs:
            print('advertised: %s matches %s %s (%d commands)' % (a.check, SOURCE_PATH, a.tag,
                                                                   len(doc['advertised_commands'])))
        return 1 if errs else 0
    json.dump(doc, sys.stdout, indent=1)
    sys.stdout.write('\n')
    return 0


if __name__ == '__main__':
    sys.exit(main())
