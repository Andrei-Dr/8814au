# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The grammar api/params.json carries for rtw_phydm_hold, put through the corpus the C parser is tested on.

tools/phydm-hold-test/corpus.h is one list read twice: the C test runs every
string through the parser and through the grammar define compiled with regcomp,
this test runs it through Python's re.fullmatch against the pattern the manifest
carries. The pattern column is what both must agree on: a grammar the SDK checks
with that is not the grammar the driver enforces is worse than none.
"""
import os
import re

from rtl8814au.manifest import load

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.normpath(os.path.join(HERE, '..', '..', 'tools', 'phydm-hold-test', 'corpus.h'))

M = load()


def facts(name):
    return [p for p in M.params['params'] if p['name'] == name][0]


def unquote(literal):
    """The C string literal as text: \\\\, \\", \\n, \\t and \\xNN of exactly two hex digits, per corpus.h."""
    out = []
    i = 0
    while i < len(literal):
        c = literal[i]
        if c != '\\':
            out.append(c)
            i += 1
            continue
        e = literal[i + 1]
        if e == 'x':
            out.append(chr(int(literal[i + 2:i + 4], 16)))  # exactly two: the byte after is never a hex digit
            i += 4
        elif e in '"nt\\':
            out.append({'"': '"', 'n': '\n', 't': '\t', '\\': '\\'}[e])
            i += 2
        else:
            raise AssertionError('corpus.h: escape \\%s is not one of \\\\, \\", \\n, \\t, \\xNN' % e)
    return ''.join(out)


def corpus():
    """[(the write, parser_ok, pattern_ok)] of corpus.h, HOLD_LONG_* macros expanded."""
    with open(CORPUS, encoding='utf-8') as f:
        lines = f.read().splitlines()
    macros = {}
    cases = []
    in_table = False
    for line in lines:
        s = line.strip()
        if s.startswith('#define HOLD_LONG_'):
            name, rest = s[len('#define '):].split(None, 1)
            macros[name] = unquote(rest.strip()[1:-1])  # a plain literal, no escapes
        elif s.startswith('static const struct grammar_case'):
            in_table = True
        elif in_table:
            if s.startswith('};'):
                in_table = False
            elif s.startswith('{'):
                body, parser_ok, pattern_ok = s[1:s.rindex('}')].rsplit(',', 2)
                body = body.strip()
                if body.startswith('"'):
                    assert body.endswith('"') and body.count('"') == 2, s
                    text = unquote(body[1:-1])
                else:
                    assert body in macros, s  # a named string too long to read in a row
                    text = macros[body]
                cases.append((text, int(parser_ok), int(pattern_ok)))
    assert len(cases) >= 100, 'corpus.h: the table read as empty'
    return cases


def test_the_manifest_carries_a_pattern_for_the_hold():
    p = facts('rtw_phydm_hold')
    assert p['type'] == 'charp'
    assert isinstance(p['pattern'], str) and p['pattern'].startswith('^') and p['pattern'].endswith('$')
    assert p['max_len'] == 128


def test_fullmatch_on_the_manifest_pattern_agrees_with_the_pattern_column_on_every_string():
    pattern = facts('rtw_phydm_hold')['pattern']
    for text, parser_ok, pattern_ok in corpus():
        assert (re.fullmatch(pattern, text) is not None) == bool(pattern_ok), (
            'python re.fullmatch says %r for %r, corpus.h says pattern_ok=%d'
            % (not (re.fullmatch(pattern, text) is None), text, pattern_ok))


def test_the_corpus_itself_holds_the_inclusion_the_c_test_proves():
    """Every write the parser takes the pattern must match: the C test's first requirement, readable off the table."""
    for text, parser_ok, pattern_ok in corpus():
        assert not parser_ok or pattern_ok, 'corpus.h: parser_ok without pattern_ok for %r' % text
