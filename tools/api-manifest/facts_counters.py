# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""api/counters.json: the ethtool -S names the source can build, in ethtool order.

Source: the driver's stat table include/rtw_ethtool_stats.h when the tree has it
(every column of every row, the legend's words as the vocabulary; source
"stat-table"); before it, the names initializer rtw_ethtool_stat_names[] of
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


TABLE = 'include/rtw_ethtool_stats.h'
COLUMNS = ('kind', 'scope', 'unit', 'domain')
# the typed row forms: name prefix, the kind they fix, the scope they fix (None: the row gives it), the arguments
# after the name (the table's own #defines say the same; a row of another form fails)
TYPED = {'RTW_STAT_RX_DROP': ('rx_drop_', 'counter', None, ('id', 'name', 'scope', 'unit', 'domain')),
         'RTW_STAT_RX_SKIP': ('rx_skip_', 'counter', None, ('id', 'name', 'scope', 'unit', 'domain')),
         'RTW_STAT_RX_URB': ('rx_urb_', 'counter', 'device', ('name', 'unit', 'domain'))}


def _args(text):
    """The top-level comma-separated arguments of TEXT (the inside of a call's parentheses)."""
    out, depth, cur = [], 0, ''
    for ch in text:
        if ch == ',' and depth == 0:
            out.append(cur.strip())
            cur = ''
            continue
        depth += {'(': 1, ')': -1}.get(ch, 0)
        cur += ch
    out.append(cur.strip())
    return out


def _collect_table(root):
    """[{name, kind, scope, unit, domain, guard, doc, src}] and the legend's words, from the stat table."""
    raw = ctext.read(root, TABLE)
    text = ctext.strip_comments(raw)
    guards = ctext.line_guards(text)
    vocab = dict((c, []) for c in COLUMNS)
    rows = []
    for ln, (rl, tl) in enumerate(zip(raw.split('\n'), text.split('\n'))):
        s = tl.strip()
        if not s:
            continue
        m = re.fullmatch(r'#\s*define\s+RTW_STAT_(KIND|SCOPE|UNIT|DOMAIN)_(\w+)\s+1', s)
        if m:
            vocab[m.group(1).lower()].append(m.group(2))
            continue
        if re.fullmatch(r'#\s*(ifn?def\s+\w+|endif|undef\s+\w+|error\b.*|define\s+RTW_STAT_RX_(DROP|SKIP|URB)\(.*)', s):
            continue
        if re.fullmatch(r'#\s*(ifn?def\s+\w+|endif|undef\s+\w+|error\b.*|define\s+RTW_STAT_(?:RX_(?:DROP|SKIP|URB)|SIGNED)\(.*)', s):
            continue
        m = re.fullmatch(r'(RTW_STAT(?:_RX_DROP|_RX_SKIP|_RX_URB|_SIGNED)?)\((.*)\)', s)
        if not m:
            raise FactsError('%s:%d: %r is not a line this reader knows' % (TABLE, ln + 1, s))
        form, args = m.group(1), _args(m.group(2))
        if form in ('RTW_STAT', 'RTW_STAT_SIGNED'):
            if len(args) < 6:
                raise FactsError('%s:%d: RTW_STAT takes name, kind, scope, unit, domain, value' % (TABLE, ln + 1))
            row = dict(zip(('name',) + COLUMNS, args[:5]))
            if form == 'RTW_STAT_SIGNED':
                row['signed'] = True
        else:
            prefix, kind, scope, cols = TYPED[form]
            if len(args) != len(cols):
                raise FactsError('%s:%d: %s takes %s' % (TABLE, ln + 1, form, ', '.join(cols)))
            a = dict(zip(cols, args))
            row = {'name': prefix + a['name'], 'kind': kind, 'scope': a.get('scope', scope), 'unit': a['unit'],
                   'domain': a['domain']}
        doc_m = re.search(r'/\*(.*?)\*/\s*$', rl)
        row.update(guard=guards[ln], doc=doc_m.group(1).strip() if doc_m else '', src=(TABLE, ln + 1))
        rows.append(row)
    for row in rows:
        for c in COLUMNS:
            if row[c] not in vocab[c]:
                raise FactsError('%s:%d: %s %s of %s is not a word of the table\'s legend (%s)'
                                 % (TABLE, row['src'][1], c, row[c], row['name'], ', '.join(vocab[c])))
        if not re.fullmatch(r'[a-z0-9_]{1,31}', row['name']):
            raise FactsError('%s:%d: %s is not an ethtool name of at most 31 characters' % (TABLE, row['src'][1],
                                                                                           row['name']))
    names = [r['name'] for r in rows]
    dup = sorted(set(n for n in names if names.count(n) > 1))
    if dup:
        raise FactsError('%s: names more than once: %s' % (TABLE, ' '.join(dup)))
    return rows, vocab


def _has_table(root):
    import os
    return os.path.exists(os.path.join(root, TABLE))


def sources(root):
    """[(counter, file, line)] of the source line each counter's name and doc are copied from."""
    rows = _collect_table(root)[0] if _has_table(root) else _collect(root)
    return [(c['name'], c['src'][0], c['src'][1]) for c in rows]


def generate(root):
    if _has_table(root):
        rows, vocab = _collect_table(root)
        counters = [dict((k, r[k]) for k in ('name', 'guard', 'kind', 'scope', 'unit', 'domain', 'doc'))
                    | ({'signed': True} if r.get('signed') else {})
                    for r in rows]
        return {'source': 'stat-table', 'count': len(counters), 'vocabulary': vocab, 'counters': counters}
    out = _collect(root)
    counters = [{'name': c['name'], 'guard': c['guard'], 'kind': None, 'scope': None, 'unit': None,
                 'domain': None, 'doc': c['doc']} for c in out]
    return {'source': 'names-initializer', 'count': len(counters), 'counters': counters}


STRUCTURAL = ('name', 'guard', 'kind', 'scope', 'unit', 'domain', 'signed')


def structural(facts):
    """Everything but the doc text, in ethtool order (the order is part of the interface), and the stat table's
    vocabulary when there is one."""
    rows = [{k: c.get(k, False) for k in STRUCTURAL} for c in facts['counters']]
    if 'vocabulary' in facts:
        return {'vocabulary': facts['vocabulary'], 'counters': rows}
    return rows
