# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The meta-tools: rtl8814au_find, rtl8814au_describe and rtl8814au_do reach every op this build implements, from
any tool set a client was given.

find ranks the ops for a task (BM25 over each op's name, x-signature, text and parameters; lexical, the standard
library only) and answers each hit with its signature line and a passage on how to call it (PASSAGE, the one hook
the skill references take over). describe gives one op's input schema and error codes, or with no op the list of
ops. do runs an op by name through export.dispatch, exactly as the op's own tool does: the same validation, the same
envelope byte for byte, the same allow, dry_run and timeout_ms. find and describe read nothing of the kernel.

The three definitions are constant (no op name, count or value of this build or host in them), so a tool list that
holds them stays byte-stable as ops are added."""
import difflib
import json
import math
import re

from . import _jsonline, export
from .errors import Rtl8814auError
from .ops import DEFAULT_TIMEOUT_MS, GUARDED, NOT_BUILT, error_envelope

FIND, DESCRIBE, DO = 'rtl8814au_find', 'rtl8814au_describe', 'rtl8814au_do'
NAMES = (FIND, DESCRIBE, DO)
DEFAULT_LIMIT, MAX_LIMIT = 5, 20
PASSAGE_CHARS = 600  # the catalog text of a passage, before its call line

_READ_ONLY = {'readOnlyHint': True, 'destructiveHint': False, 'idempotentHint': True, 'openWorldHint': False}


def tools():
    """The three tool definitions, MCP shape. Constant."""
    return [
        {'name': FIND,
         'description': ('Find the ops that do a task, best match first. Searches every op by name, signature '
                         'and text; each hit is the op, its signature line, its safety class and how to call it '
                         'with rtl8814au_do.'),
         'inputSchema': {'type': 'object', 'properties': {
             'q': {'type': 'string', 'minLength': 1, 'description': 'The task in words, or an op name.'},
             'limit': {'type': 'integer', 'minimum': 1, 'maximum': MAX_LIMIT,
                       'description': 'The most hits to answer; %d when not given.' % DEFAULT_LIMIT}},
                         'required': ['q'], 'additionalProperties': False},
         'annotations': dict(_READ_ONLY)},
        {'name': DESCRIBE,
         'description': ('Describe one op, or list every op when none is given. For an op: its signature, '
                         'safety class and privilege, the input schema of the args rtl8814au_do takes for it, and '
                         'the error codes it answers with what to do on each.'),
         'inputSchema': {'type': 'object', 'properties': {
             'op': {'type': 'string', 'description': 'An op name, as rtl8814au_find and the list give it.'}},
                         'additionalProperties': False},
         'annotations': dict(_READ_ONLY)},
        {'name': DO,
         'description': ('Run any op by name with its args. args is the op\'s input (rtl8814au_describe gives its '
                         'schema), the call options allow, dry_run and timeout_ms included; the answer is the op\'s '
                         'envelope, as its own tool answers it.'),
         'inputSchema': {'type': 'object', 'properties': {
             'op': {'type': 'string', 'description': 'The op to run, such as iface.info.'},
             'args': {'type': 'object', 'description': 'The op\'s input, call options included; {} for none.'}},
                         'required': ['op'], 'additionalProperties': False},
         'annotations': {'readOnlyHint': False, 'destructiveHint': True, 'idempotentHint': False,
                         'openWorldHint': True}},
    ]


# the passage

def _placeholder(schema, components):
    s = export.inline(schema, components)
    if 'enum' in s:
        return '<%s>' % '|'.join(str(v) for v in s['enum'])
    items = s.get('items')
    if s.get('type') == 'array' and isinstance(items, dict) and 'enum' in items:
        return '[<%s>, ...]' % '|'.join(str(v) for v in items['enum'])
    t = s.get('type', 'value')
    return '<%s>' % ('|'.join(t) if isinstance(t, list) else t)


def call_line(manifest, op):
    """How to run OP through rtl8814au_do: its required args, and the call options its safety class asks for."""
    m = manifest.methods[op]
    args = ', '.join('"%s": %s' % (p['name'], _placeholder(p['schema'], manifest.schemas))
                     for p in m['params'] if p['required'])
    line = 'Run: %s {"op": "%s", "args": {%s}}.' % (DO, op, args)
    for group in m.get('x-params-any-of', []):
        line += ' args also needs at least one of %s.' % ', '.join(group)
    if m['x-safety'] in GUARDED:
        line += (' It runs only with "allow": ["%s"] in args; "dry_run": true in args answers what it would send '
                 'and sends nothing.' % m['x-safety'])
    elif m['x-safety'] != 'read' or m.get('x-effects'):
        line += ' "dry_run": true in args answers what it would send and sends nothing.'
    return line


def bounded(text):
    """TEXT, or when it is longer than PASSAGE_CHARS its sentences that fit and a pointer to describe for the rest."""
    if len(text) > PASSAGE_CHARS:
        cut = text.rfind('. ', 0, PASSAGE_CHARS)
        text = (text[:cut + 1] if cut > 0 else text[:PASSAGE_CHARS]) + ' (%s has the rest.)' % DESCRIBE
    return text


def catalog_passage(manifest, op):
    """How to use OP, from the catalog: its summary and description (bounded at a sentence: the same text its op
    reference, references/op-*.md, holds), then its call line."""
    m = manifest.methods[op]
    return bounded(m['summary'] + (' ' + m['description'] if m.get('description') else '')) + ' ' + \
        call_line(manifest, op)


# The "how to use" passage of a find hit: PASSAGE(manifest, op) -> text. The skill references take it over.
PASSAGE = catalog_passage


# the ranking

_WORD = re.compile(r'[a-z0-9]+')
_STOP = frozenset((
    'a about all an and any are as at be by can could do does for from give has have how i if in into is it its '
    'me my of on one or our please some that the their them then there these this those to use using via want was '
    'what when where which who why will with would you your').split())


def _stem(w):
    if len(w) > 4 and w.endswith('ies'):
        w = w[:-3] + 'y'
    elif len(w) > 2 and w.endswith('s') and not w.endswith('ss'):
        w = w[:-1]
    if len(w) > 5 and w.endswith('ing'):
        w = w[:-3]
    elif len(w) > 4 and w.endswith('ed'):
        w = w[:-2]
    if len(w) > 3 and w.endswith('e'):
        w = w[:-1]
    return w


_POSSESSIVE = re.compile(r"'s\b")


def terms(text):
    """The index terms of TEXT: lowercase words of two characters or more, stopwords out, stemmed."""
    return [_stem(w) for w in _WORD.findall(_POSSESSIVE.sub('', text.lower())) if len(w) > 1 and w not in _STOP]


# An agent's words for the catalog's: a query word also matches these (the index keeps the catalog's own words).
ALIASES = {
    'create': ('add',), 'make': ('add',),
    'remove': ('delete', 'del'), 'destroy': ('delete', 'del'), 'drop': ('delete', 'del'), 'delete': ('del',),
    'change': ('set',), 'switch': ('set',), 'modify': ('set',), 'configure': ('set',), 'put': ('set',),
    'mode': ('type',), 'operation': ('op',), 'transmit': ('tx',), 'statistics': ('counters',),
    'packet': ('frame',), 'sniff': ('capture', 'sample'), 'offline': ('down',), 'online': ('up',),
    'regdomain': ('regulatory', 'domain'), 'detail': ('info',), 'health': ('doctor',), 'diagnose': ('doctor',),
    'nearby': ('seen',),          # what is nearby is what a scan has seen, never the one BSS this station is on
}
_ALIASES = dict((_stem(k), tuple(_stem(w) for w in v)) for k, v in ALIASES.items())


def query_terms(text):
    """The terms of a query: each word's stem, then the stems of its aliases."""
    out = []
    for t in terms(text):
        out.append(t)
        out.extend(_ALIASES.get(t, ()))
    return out


class Index(object):
    """BM25 over the ops, each op a document of three weighted fields: its name (3), its signature (2), and its
    summary, description, parameter names and enum values (1). K1 is BM25's 1.2 scaled for weighted counts (a
    name word counts 3), so a word in the name or signature still outweighs one in the text."""
    WEIGHTS = (3.0, 2.0, 1.0)
    K1, B = 3.0, 0.75

    def __init__(self, manifest, names):
        self.names = list(names)
        self.docs = []
        for op in self.names:
            m = manifest.methods[op]
            body = [m['summary'], m.get('description', '')]
            for p in m['params']:
                s = export.inline(p['schema'], manifest.schemas)
                body.append(p['name'].replace('_', ' '))
                items = s.get('items') if isinstance(s.get('items'), dict) else {}
                body.extend(str(v) for v in list(s.get('enum', [])) + list(items.get('enum', [])))
            tf = {}
            for weight, field in zip(self.WEIGHTS, (op.replace('.', ' ').replace('_', ' '), m['x-signature'],
                                                    ' '.join(body))):
                for t in terms(field):
                    tf[t] = tf.get(t, 0.0) + weight
            self.docs.append(tf)
        self.length = [sum(d.values()) for d in self.docs]
        self.avg = sum(self.length) / float(len(self.length) or 1)
        n = len(self.docs)
        df = {}
        for d in self.docs:
            for t in d:
                df[t] = df.get(t, 0) + 1
        self.idf = dict((t, math.log(1.0 + (n - k + 0.5) / (k + 0.5))) for t, k in df.items())

    def rank(self, q):
        """The ops matching Q, best first (ties in catalog order): an op Q names outright comes first."""
        wanted = set(query_terms(q))
        named = set(op for op in self.names
                    if re.search(r'(^|[^a-z0-9_.])(%s|%s)($|[^a-z0-9_])'
                                 % (re.escape(op), re.escape(export.tool_name(op))), q.lower()))
        scored = []
        for i, (op, d) in enumerate(zip(self.names, self.docs)):
            score = 0.0
            norm = self.K1 * (1 - self.B + self.B * self.length[i] / self.avg)
            for t in wanted:
                f = d.get(t)
                if f:
                    score += self.idf[t] * f * (self.K1 + 1) / (f + norm)
            if op in named:
                score += 1000.0
            if score > 0:
                scored.append((-score, i, op))
        return [op for _, _, op in sorted(scored)]


# the tools

class Meta(object):
    """The meta-tools over CALLER (an ops.Caller); a do call that names no timeout_ms takes TIMEOUT_MS."""

    def __init__(self, caller, timeout_ms=DEFAULT_TIMEOUT_MS):
        self.caller = caller
        self.m = caller.m
        self.timeout_ms = timeout_ms
        self.names = [x['name'] for x in self.m.catalog['methods'] if x['name'] in caller.reg.ops]
        self._index = None
        self.handlers = {FIND: self.find, DESCRIBE: self.describe, DO: self.do}

    def call(self, tool, args):
        """The envelope of one meta-tool call (ARGS: the tool input object)."""
        return self.handlers[tool](args)

    def _refuse(self, tool, msg, hint, code='invalid_argument'):
        return error_envelope(self.m, tool, Rtl8814auError(code, msg, hint=hint))

    def _ok(self, tool, result):
        """The envelope of a find or describe answer: the catalog's ok envelope; nothing reached the module."""
        return {'ok': True, 'op': tool, 'api': {'sdk': self.m.rtw_api, 'driver': None, 'match': None},
                'result': result, 'warnings': []}

    def _unexpected(self, tool, args, takes):
        extra = sorted(set(args) - set(takes))
        if not extra:
            return None
        return self._refuse(tool, '%s takes %s only, not %s' % (tool, ' and '.join(takes), ', '.join(extra)),
                            'pass only %s' % ' and '.join(takes))

    def _resolve(self, tool, op):
        """(the op OP names, None), or (None, a refusal). A tool name (rtl8814au_iface_info) names its op."""
        hint = ('%s {"q": "<the task>"} finds the op for a task; %s with no op lists every op' % (FIND, DESCRIBE))
        if not isinstance(op, str) or not op.strip():
            return None, self._refuse(tool, 'op names the op, as text (such as iface.info)', hint)
        op = dict((export.tool_name(n), n) for n in self.m.methods).get(op, op)
        if op in self.names:
            return op, None
        if op in self.m.methods:
            return None, self._refuse(tool, '%s is %s' % (op, NOT_BUILT), 'ops.list shows which ops this build runs',
                                      code='unavailable')
        near = difflib.get_close_matches(op, self.names, n=3, cutoff=0.6)
        return None, self._refuse(tool, 'no op %s%s' % (json.dumps(op), '; the nearest: ' + ', '.join(near)
                                                        if near else ''), hint)

    # rtl8814au_find
    def find(self, args):
        bad = self._unexpected(FIND, args, ('q', 'limit'))
        if bad:
            return bad
        q, limit = args.get('q'), args.get('limit', DEFAULT_LIMIT)
        if not isinstance(q, str) or not q.strip():
            return self._refuse(FIND, 'q is the task in words, as non-empty text', 'pass {"q": "<the task>"}')
        if isinstance(limit, bool) or not isinstance(limit, int) or not 1 <= limit <= MAX_LIMIT:
            return self._refuse(FIND, 'limit must be an integer from 1 to %d' % MAX_LIMIT,
                                'leave limit out for %d hits' % DEFAULT_LIMIT)
        if self._index is None:
            self._index = Index(self.m, self.names)
        hits = [{'op': op, 'signature': self.m.methods[op]['x-signature'], 'safety': self.m.methods[op]['x-safety'],
                 'how': PASSAGE(self.m, op)} for op in self._index.rank(q)[:limit]]
        result = {'hits': hits, 'ranking': 'lexical'}
        if not hits:
            result['hint'] = 'No op matched these words: try other words, or %s with no op lists every op.' % DESCRIBE
        return self._ok(FIND, result)

    # rtl8814au_describe
    def describe(self, args):
        bad = self._unexpected(DESCRIBE, args, ('op',))
        if bad:
            return bad
        if args.get('op') is None:
            return self._ok(DESCRIBE, {'ops': [{'op': n, 'signature': self.m.methods[n]['x-signature'],
                                                'safety': self.m.methods[n]['x-safety']} for n in self.names]})
        op, refusal = self._resolve(DESCRIBE, args['op'])
        if refusal:
            return refusal
        m = self.m.methods[op]
        tool = export.mcp_tool(m, self.m.schemas)
        codes = self.m.catalog['x-error-codes']
        out = {'op': op, 'signature': m['x-signature'], 'safety': m['x-safety'], 'privilege': m['x-privilege'],
               'idempotent': bool(m['x-idempotent']), 'text': tool['description']}
        if m.get('description'):
            out['details'] = m['description']
        out.update(input_schema=tool['inputSchema'], call=call_line(self.m, op),
                   errors=[{'code': e['message'], 'meaning': codes[e['message']]['meaning'],
                            'hint': codes[e['message']]['hint']} for e in m['errors']])
        return self._ok(DESCRIBE, out)

    # rtl8814au_do
    def do(self, args):
        extra = sorted(set(args) - set(('op', 'args')))
        options = [k for k in extra if k in export.OPTION_TEXT]
        if options:
            return self._refuse(DO, '%s goes inside args, not beside op' % ', '.join(options),
                                'pass {"op": "<op>", "args": {..., "%s": ...}}' % options[0])
        bad = self._unexpected(DO, args, ('op', 'args'))
        if bad:
            return bad
        op, refusal = self._resolve(DO, args.get('op'))
        if refusal:
            return refusal
        a = args.get('args')
        if isinstance(a, (str, bytes)):
            try:
                a = _jsonline.loads(a)
            except ValueError as e:
                return self._refuse(DO, 'args is not JSON: %s' % e, 'pass args as an object of the op\'s input')
        if a is None:
            a = {}
        if not isinstance(a, dict):
            return self._refuse(DO, 'args must be an object (the op\'s input), not %s' % type(a).__name__,
                                'pass {"op": "%s", "args": {...}}; %s gives its schema' % (op, DESCRIBE))
        a = dict(a)
        a.setdefault('timeout_ms', self.timeout_ms)
        return export.dispatch(export.tool_name(op), a, self.caller)
