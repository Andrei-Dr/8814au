# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""api/counters.json: the ethtool -S names the source can build, in ethtool order.

Source today: the names initializer rtw_ethtool_stat_names[] of
os_dep/linux/os_intfs.c and the X-macro tables it expands (include/*.h). Each
name carries its #if guard and its trailing comment as doc. Kind (counter,
gauge, threshold), scope, unit and domain are null with source
"names-initializer": they come with the stat table the driver does not have yet
(include/rtw_ethtool_stats.h), which replaces this reader.

Fails closed: a line of the initializer that is not a string, a known table
expansion, a naming macro or a conditional; an unknown table; a name twice.
"""
import re

import ctext


class FactsError(Exception):
    pass


INTFS = 'os_dep/linux/os_intfs.c'
ARRAY = 'rtw_ethtool_stat_names'


def _tables(root):
    """{TABLE: (params, [(macro, args, doc, line)], file)} for every X-macro table #define in include/."""
    tables = {}
    for rel in ctext.source_files(root):
        if not rel.startswith('include/'):
            continue
        raw = ctext.read(root, rel)
        for m in re.finditer(r'^#define\s+(\w+)\(([\w\s,]+)\)\s*\\\n((?:.*\\\n)*.*\n)', raw, re.M):
            params = [p.strip() for p in m.group(2).split(',')]
            rows = []
            ok = True
            first = raw.count('\n', 0, m.start(3)) + 1
            for k, line in enumerate(m.group(3).split('\n')):
                line = line.rstrip('\\').strip()
                if not line:
                    continue
                r = re.fullmatch(r'(\w+)\(([^)]*)\)\s*(?:/\*(.*?)\*/)?', line)
                if not r or r.group(1) not in params:
                    ok = False
                    break
                rows.append((r.group(1), [a.strip() for a in r.group(2).split(',')], (r.group(3) or '').strip(),
                             first + k))
            if ok and rows:
                tables[m.group(1)] = (params, rows, rel)
    return tables


def _body(raw):
    m = re.search(r'\b%s\s*\[\s*\]\s*\[[^\]]*\]\s*=\s*\{' % ARRAY, raw)
    if not m:
        raise FactsError('%s: no %s[][] initializer' % (INTFS, ARRAY))
    end = raw.find('\n};', m.end())
    if end < 0:
        raise FactsError('%s: %s has no end' % (INTFS, ARRAY))
    return m.end(), end


def _collect(root):
    """[{name, guard, doc, src: (file, line)}] in ethtool order."""
    raw = ctext.read(root, INTFS)
    text = ctext.strip_comments(raw)
    guards = ctext.line_guards(text)
    tables = _tables(root)
    a, b = _body(raw)
    first = ctext.line_of(raw, a)
    raw_lines = raw[a:b].split('\n')
    txt_lines = text[a:b].split('\n')
    namers = {}  # naming macro -> None (expands to nothing) or (prefix, index of the stringized param)
    out = []
    for i, (rl, tl) in enumerate(zip(raw_lines, txt_lines)):
        ln = first + i
        s = tl.strip()
        if not s:
            continue
        doc_m = re.search(r'/\*(.*?)\*/\s*$', rl)
        doc = doc_m.group(1).strip() if doc_m else ''
        m = re.fullmatch(r'#\s*define\s+(\w+)\(([\w\s,]+)\)\s*(.*)', s)
        if m:
            params = [p.strip() for p in m.group(2).split(',')]
            exp = m.group(3).strip()
            if exp == '':
                namers[m.group(1)] = None
                continue
            e = re.fullmatch(r'"(\w*)"\s*#\s*(\w+)\s*,', exp)
            if not e or e.group(2) not in params:
                raise FactsError('%s:%d: naming macro %s expands to %r' % (INTFS, ln + 1, m.group(1), exp))
            namers[m.group(1)] = (e.group(1), params.index(e.group(2)))
            continue
        if re.fullmatch(r'#\s*(undef\s+\w+|ifdef\s+\w+|ifndef\s+\w+|if\b.*|elif\b.*|else|endif)', s):
            continue
        m = re.fullmatch(r'"(\w+)"\s*,', s)
        if m:
            out.append({'name': m.group(1), 'guard': guards[ln], 'doc': doc, 'src': (INTFS, ln + 1)})
            continue
        m = re.fullmatch(r'(\w+)\(([\w\s,]*)\)', s)
        if m:
            tname, args = m.group(1), [x.strip() for x in m.group(2).split(',')]
            if tname not in tables:
                raise FactsError('%s:%d: %s is not an X-macro table this reader found' % (INTFS, ln + 1, tname))
            params, rows, trel = tables[tname]
            if len(args) != len(params):
                raise FactsError('%s:%d: %s takes %d macros' % (INTFS, ln + 1, tname, len(params)))
            slot = dict(zip(params, args))
            for macro, rargs, rdoc, rline in rows:
                namer = slot[macro]
                if namer not in namers:
                    raise FactsError('%s:%d: %s is not a naming macro defined here' % (INTFS, ln + 1, namer))
                if namers[namer] is None:
                    continue
                prefix, idx = namers[namer]
                out.append({'name': prefix + rargs[idx], 'guard': guards[ln], 'doc': rdoc, 'src': (trel, rline)})
            continue
        raise FactsError('%s:%d: %r is not a line this reader knows' % (INTFS, ln + 1, s))
    names = [c['name'] for c in out]
    dup = sorted(set(n for n in names if names.count(n) > 1))
    if dup:
        raise FactsError('%s: names more than once: %s' % (ARRAY, ' '.join(dup)))
    for c in out:
        if len(c['name']) > 31:
            raise FactsError('%s: %s is longer than ETH_GSTRING_LEN - 1' % (ARRAY, c['name']))
    return out


def sources(root):
    """[(counter, file, line)] of the source line each counter's name and doc are copied from."""
    return [(c['name'], c['src'][0], c['src'][1]) for c in _collect(root)]


def generate(root):
    out = _collect(root)
    counters = [{'name': c['name'], 'guard': c['guard'], 'kind': None, 'scope': None, 'unit': None,
                 'domain': None, 'doc': c['doc']} for c in out]
    return {'source': 'names-initializer', 'count': len(counters), 'counters': counters}


STRUCTURAL = ('name', 'guard', 'kind', 'scope', 'unit', 'domain')


def structural(facts):
    """Everything but the doc text, in ethtool order (the order is part of the interface)."""
    return [{k: c[k] for k in STRUCTURAL} for c in facts['counters']]
