# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MCP server: python -m rtl8814au mcp [--profile core|full] [--timeout-ms N].

A Model Context Protocol server over stdio, run on the host of the adapter: JSON-RPC 2.0, one message per line,
protocol version 2025-06-18 (2025-03-26 and 2024-11-05 when a client asks for them). Remote use is the same
process over ssh: `ssh root@<host> <venv>/bin/python -m rtl8814au mcp`. The standard library only.

Tools, by profile. core (the default): the frozen discovery ops CORE_OPS plus the meta-tools rtl8814au_find,
rtl8814au_describe and rtl8814au_do (meta.py), which reach every op; its tool list is constant, byte for byte (a
new op, the server's timeout or the host change nothing in it), so a client's prompt cache outlives every release
that adds ops. full: every op this build implements, as `tools --format mcp` exports them (catalog order), then
the three meta-tools. An op tool's call and rtl8814au_do both go through export.dispatch, so allow, dry_run and
timeout_ms are the SDK's own and the answer is the SDK's envelope, as the text content (the CLI's serialization),
isError when it is not ok. A call that names no timeout_ms takes the server's (--timeout-ms,
ops.DEFAULT_TIMEOUT_MS by default), which the instructions state: no tool text does. The instructions are the MCP
entry (skills/rtl8814au-mcp/SKILL.md, its frontmatter aside) and one line on this server. Resources (SOURCE): that
entry as rtl8814au://skill and the shared references its manifest.json lists (read from skills/rtl8814au/references,
the one copy the SDK skill holds too; never the SDK-only ones), then the op list (OPS_URI). Resource templates
(resources/templates/list): the source's reference template and the search template: reading
rtl8814au://skill/search?q=<words> answers the hits of rtl8814au_find for the same q, the same envelope the tool
returns. Prompts (PROMPTS):
start-session, the session prime (prime.py) of the discovery ops, and handoff, which asks for a handoff on top of it.
The server answers one request at a time, in order.
"""
import hashlib
import json
import os
import re
import sys
from urllib.parse import unquote_plus

from . import __version__, _jsonline, export, meta, skill
from .ops import DEFAULT_TIMEOUT_MS

PROFILES = ('core', 'full')
# The discovery ops of the core profile, frozen: a new op never joins them (rtl8814au_do reaches it).
CORE_OPS = ('driver.identity', 'driver.doctor', 'ops.list', 'iface.list', 'adapter.capabilities')
OPS_URI = 'rtl8814au://ops'
# The resource form of rtl8814au_find: read rtl8814au://skill/search?q=<words> for the hits that tool answers.
SEARCH_URI = 'rtl8814au://skill/search'
SEARCH_TEMPLATE = {'uriTemplate': SEARCH_URI + '{?q}', 'name': 'skill-search', 'mimeType': 'application/json',
                   'description': 'Find the ops that do a task, best match first: q is the task in words or an op '
                                  'name; the answer is the hits of rtl8814au_find for the same q: each op, its '
                                  'signature line, its safety class and how to call it.'}

PROTOCOL_VERSIONS = ('2025-06-18', '2025-03-26', '2024-11-05')  # the newest first: the answer to any other
PARSE_ERROR, INVALID_REQUEST, METHOD_NOT_FOUND, INVALID_PARAMS, INTERNAL_ERROR = -32700, -32600, -32601, -32602, -32603
RESOURCE_NOT_FOUND = -32002
MARKDOWN = 'text/markdown'
# A query of a search URI is a sequence of %XX escapes or plain bytes: a stray % is a broken encoding, not text.
_PCT = re.compile(r'%(?![0-9A-Fa-f]{2})')


class RpcError(Exception):
    def __init__(self, code, message, data=None):
        Exception.__init__(self, message)
        self.code = code
        self.message = message
        self.data = data


def _version(data):
    return hashlib.sha256(data).hexdigest()[:16]


def _envelope_text(env):
    """ENVELOPE as the server writes it: the text content of a tool answer and of the search resource, so the
    bytes each answers with are one serialization, not two."""
    return json.dumps(env, sort_keys=True)


def _title(data):
    for line in data.decode('utf-8').splitlines():
        if line.startswith('# '):
            return line[2:].strip()
    return None


class _Files(object):
    """Resources backed by files: [(uri, name, path, meta)], read whole on every request (the bytes on disk)."""

    def __init__(self, entries):
        self._entries = entries
        self._by_uri = dict((e[0], e) for e in entries)

    def first_uri(self):
        return self._entries[0][0]

    def resources(self):
        out = []
        for uri, name, path, meta_of in self._entries:
            with open(path, 'rb') as f:
                data = f.read()
            r = {'uri': uri, 'name': name}
            title = _title(data)
            if title:
                r['title'] = title
            r.update(mimeType=MARKDOWN, size=len(data), _meta=meta_of(data))
            out.append(r)
        return out

    def read(self, uri):
        e = self._by_uri.get(uri)
        if e is None:
            raise RpcError(RESOURCE_NOT_FOUND, 'no resource %s; the resources: %s'
                           % (uri, ', '.join(x[0] for x in self._entries)), {'uri': uri})
        with open(e[2], 'rb') as f:
            data = f.read()
        return [{'uri': uri, 'mimeType': MARKDOWN, 'text': data.decode('utf-8'), '_meta': e[3](data)}]


class SkillSource(_Files):
    """A skill entry (ROOT: SKILL.md and manifest.json listing it and flat references/<name>.md, read under
    REFS_ROOT, ROOT by default): SKILL.md as rtl8814au://skill, references/<name>.md as
    rtl8814au://skill/references/<name>, exactly the files manifest.json lists, each with its manifest entry
    ({version, updated_at}) as _meta."""

    def __init__(self, root, refs_root=None):
        with open(os.path.join(root, 'manifest.json'), encoding='utf-8') as f:
            files = json.load(f)['files']
        if 'SKILL.md' not in files:
            raise ValueError('skill manifest: no SKILL.md')
        self._skill_md = os.path.join(root, 'SKILL.md')
        refs_root = root if refs_root is None else refs_root
        entries = [('rtl8814au://skill', 'SKILL', self._skill_md, self._meta(files['SKILL.md']))]
        for rel in sorted(files):
            if rel == 'SKILL.md':
                continue
            if not skill.is_skill_file(rel):
                raise ValueError('skill manifest: %s is not SKILL.md or references/<name>.md' % rel)
            name = rel[len('references/'):-len('.md')]
            entries.append(('rtl8814au://skill/references/' + name, name, os.path.join(refs_root, rel),
                            self._meta(files[rel])))
        _Files.__init__(self, entries)

    @staticmethod
    def _meta(entry):
        keep = dict((k, entry[k]) for k in ('version', 'updated_at') if k in entry)
        return lambda d: dict(keep)

    @classmethod
    def default(cls):
        """The MCP entry a wheel carries (rtl8814au/_skill_mcp, its references in rtl8814au/_skill), else a
        checkout's (skills/rtl8814au-mcp, its references in skills/rtl8814au)."""
        return cls(skill.skill_dir('rtl8814au-mcp'), skill.skill_dir('rtl8814au'))

    def templates(self):
        return [{'uriTemplate': 'rtl8814au://skill/references/{name}', 'name': 'reference', 'mimeType': MARKDOWN,
                 'description': 'A reference of the skill by name; rtl8814au://skill/references/index lists them'}]

    def instructions(self):
        """The entry's SKILL.md without its frontmatter: the server's instructions, from the one source."""
        with open(self._skill_md, encoding='utf-8') as f:
            text = f.read()
        if text.startswith('---\n') and '\n---\n' in text[4:]:
            text = text[4:].split('\n---\n', 1)[1]
        return text.strip('\n')


# The resources this server serves: the MCP entry and the shared references (a wheel: rtl8814au/_skill_mcp and
# rtl8814au/_skill).
SOURCE = SkillSource


def head_bytes(tools):
    """The tools/list result as the server writes it: the bytes a client's prompt holds (the pinned head)."""
    return json.dumps({'tools': tools}, separators=(',', ':')).encode('utf-8')


def ops_text(manifest, names):
    """The op list resource: every op NAMES holds, in catalog order, with its safety class and signature."""
    lines = ['# rtl8814au ops', '',
             'Every op this server runs, in catalog order: the op (its safety class): its signature. %s {"op": ...} '
             'gives one op\'s args and errors; %s {"op": ..., "args": {...}} runs it.' % (meta.DESCRIBE, meta.DO), '']
    for n in names:
        m = manifest.methods[n]
        lines.append('- `%s` (%s): %s' % (n, m['x-safety'], m['x-signature']))
    return '\n'.join(lines) + '\n'


# The prompts (prompts/list): the session prime (prime.py) to start or resume a session, and a handoff for the next
# agent built on it. Neither is a tool: the tools list and its pins stay as they are.
START_SESSION_LINE = "Discover first, as the server's instructions say."
HANDOFF_ASK = ('Write a handoff for the next agent: what you changed on which interface, what you left running, and '
               'what to restore.')
PROMPTS = [
    {'name': 'start-session',
     'description': 'Start or resume a session: what the discovery ops answer now (the module, this process\'s '
                    'privileges, the ops by safety class, the adapters, each interface and who controls it).'},
    {'name': 'handoff',
     'description': 'Hand the session to the next agent: what you changed, what you left running and what to '
                    'restore, with the current session prime.',
     'arguments': [{'name': 'note', 'description': 'what the next agent must know', 'required': False}]},
]


class Server(object):
    def __init__(self, caller, source=None, timeout_ms=DEFAULT_TIMEOUT_MS, profile='core'):
        if profile not in PROFILES:
            raise ValueError('profile %r: one of %s' % (profile, ', '.join(PROFILES)))
        self.caller = caller
        self.source = source if source is not None else SOURCE.default()
        self.timeout_ms = timeout_ms
        self.profile = profile
        op_tools = export.tools(caller.m, 'mcp', registry=caller.reg)
        if profile == 'core':
            by_name = dict((t['name'], t) for t in op_tools)
            missing = [op for op in CORE_OPS if export.tool_name(op) not in by_name]
            if missing:
                raise ValueError('the core profile needs %s, which this build does not implement' % ', '.join(missing))
            op_tools = [by_name[export.tool_name(op)] for op in CORE_OPS]
        self._direct = set(t['name'] for t in op_tools)
        self.tools = op_tools + meta.tools()
        self.meta = meta.Meta(caller, timeout_ms)
        self.methods = {
            'initialize': self.initialize, 'ping': lambda p: {},
            'tools/list': lambda p: {'tools': self.tools}, 'tools/call': self.tools_call,
            'resources/list': self.resources_list,
            'resources/templates/list': self.resource_templates,
            'resources/read': self.resources_read,
            'prompts/list': lambda p: {'prompts': PROMPTS}, 'prompts/get': self.prompts_get,
        }

    def instructions(self):
        """The source's instructions (the MCP entry), then this server: its profile and its default timeout_ms."""
        return '%s\n\nThis server: the %s profile; a call that names no timeout_ms runs for at most the server ' \
            'default %d ms.' % (self.source.instructions(), self.profile, self.timeout_ms)

    # methods
    def initialize(self, params):
        asked = params.get('protocolVersion')
        if not isinstance(asked, str):
            raise RpcError(INVALID_PARAMS, 'initialize needs params.protocolVersion (text)')
        return {'protocolVersion': asked if asked in PROTOCOL_VERSIONS else PROTOCOL_VERSIONS[0],
                'capabilities': {'tools': {'listChanged': False},
                                 'resources': {'subscribe': False, 'listChanged': False},
                                 'prompts': {'listChanged': False}},
                'serverInfo': {'name': 'rtl8814au', 'version': __version__},
                'instructions': self.instructions()}

    def tools_call(self, params):
        name, args = params.get('name'), params.get('arguments', {})
        if not isinstance(name, str) or (name not in self._direct and name not in meta.NAMES):
            raise RpcError(INVALID_PARAMS, 'no tool %s in the %s profile; tools/list names them, and %s {"op": ..., '
                           '"args": {...}} runs every op' % (json.dumps(name), self.profile, meta.DO),
                           {'name': name} if isinstance(name, str) else None)
        if args is None:
            args = {}
        if not isinstance(args, dict):
            raise RpcError(INVALID_PARAMS, 'params.arguments must be an object (the tool\'s input schema)')
        if name in meta.NAMES:
            env = self.meta.call(name, args)
        else:
            args = dict(args)
            args.setdefault('timeout_ms', self.timeout_ms)
            env = export.dispatch(name, args, self.caller)
        return {'content': [{'type': 'text', 'text': _envelope_text(env)}], 'isError': not env['ok']}

    def _ops_doc(self):
        return ops_text(self.caller.m, self.meta.names).encode('utf-8')

    def resources_list(self, params):
        data = self._ops_doc()
        return {'resources': self.source.resources() + [
            {'uri': OPS_URI, 'name': 'ops', 'title': 'rtl8814au ops', 'mimeType': MARKDOWN, 'size': len(data),
             '_meta': {'version': _version(data)}}]}

    def resource_templates(self, params):
        return {'resourceTemplates': self.source.templates() + [SEARCH_TEMPLATE]}

    def _search_q(self, uri):
        """The q of a search URI, percent-decoded (a plus and %20 are spaces); a fragment or a broken query is
        refused naming the fix."""
        rest = uri[len(SEARCH_URI):]
        query = rest[1:] if rest.startswith('?') else rest
        if '#' in query:
            raise RpcError(INVALID_PARAMS, '%s takes no fragment: read %s?q=<the task> (a # and what follows it '
                           'are not part of the query; a # inside q is %%23)' % (SEARCH_URI, SEARCH_URI),
                           {'uri': uri})
        if _PCT.search(query):
            raise RpcError(INVALID_PARAMS, '%s: a broken percent-encoding: every %% must be followed by two hex '
                           'digits (%%20 is a space, + is a space too)' % SEARCH_URI, {'uri': uri})
        pairs = []
        for raw in query.split('&'):
            if not raw:
                continue
            key, _, value = raw.partition('=')
            try:
                pairs.append((unquote_plus(key, errors='strict'), unquote_plus(value, errors='strict')))
            except UnicodeDecodeError:
                raise RpcError(INVALID_PARAMS, '%s: q is not valid UTF-8 once decoded: escape the UTF-8 bytes of '
                               'the words (%%20 is a space)' % SEARCH_URI, {'uri': uri})
        unknown = sorted(set(k for k, _ in pairs if k != 'q'))
        if unknown:
            raise RpcError(INVALID_PARAMS, '%s takes q (the task in words) only, not %s: pass %s?q=<the task>'
                           % (SEARCH_URI, ', '.join(unknown), SEARCH_URI), {'uri': uri})
        qs = [v for k, v in pairs if k == 'q']
        if len(qs) > 1:
            raise RpcError(INVALID_PARAMS, '%s takes q once, not %d times: pass one q=<the task>'
                           % (SEARCH_URI, len(qs)), {'uri': uri})
        if not qs or not qs[0].strip():
            raise RpcError(INVALID_PARAMS, '%s needs q: the task in words, as in %s?q=scan' % (SEARCH_URI, SEARCH_URI),
                           {'uri': uri})
        return qs[0]

    def _search_read(self, uri):
        env = self.meta.call(meta.FIND, {'q': self._search_q(uri)})
        text = _envelope_text(env)
        return {'contents': [{'uri': uri, 'mimeType': SEARCH_TEMPLATE['mimeType'], 'text': text,
                              '_meta': {'version': _version(text.encode('utf-8'))}}]}

    def resources_read(self, params):
        uri = params.get('uri')
        if not isinstance(uri, str):
            raise RpcError(INVALID_PARAMS, 'resources/read needs params.uri (text)')
        if uri == OPS_URI:
            data = self._ops_doc()
            return {'contents': [{'uri': uri, 'mimeType': MARKDOWN, 'text': data.decode('utf-8'),
                                  '_meta': {'version': _version(data)}}]}
        if uri == SEARCH_URI or uri.startswith((SEARCH_URI + '?', SEARCH_URI + '#')):
            return self._search_read(uri)
        return {'contents': self.source.read(uri)}

    def prompts_get(self, params):
        name, args = params.get('name'), params.get('arguments', {})
        known = dict((p['name'], p) for p in PROMPTS)
        if not isinstance(name, str):
            raise RpcError(INVALID_PARAMS, 'prompts/get needs params.name (text): one of %s' % ', '.join(known))
        if name not in known:
            raise RpcError(INVALID_PARAMS, 'no prompt %s; prompts/list names them: %s'
                           % (json.dumps(name), ', '.join(known)), {'name': name})
        if args is None:
            args = {}
        if not isinstance(args, dict):
            raise RpcError(INVALID_PARAMS, 'params.arguments must be an object (the prompt\'s arguments)')
        takes = [a['name'] for a in known[name].get('arguments', [])]
        for k in sorted(args):
            if k not in takes:
                raise RpcError(INVALID_PARAMS, 'prompt %s takes no argument %s%s' % (
                    name, json.dumps(k), ' (it takes %s)' % ', '.join(takes) if takes else ''))
            if not isinstance(args[k], str):
                raise RpcError(INVALID_PARAMS, 'prompt %s: the argument %s is text' % (name, k))
        from . import prime
        block = prime.prime(self.caller)
        if name == 'start-session':
            text = block + START_SESSION_LINE + '\n'
        else:
            text = HANDOFF_ASK + '\n\n' + block + ('note: %s\n' % args['note'] if 'note' in args else '')
        return {'description': known[name]['description'],
                'messages': [{'role': 'user', 'content': {'type': 'text', 'text': text}}]}

    # JSON-RPC
    @staticmethod
    def _error(mid, code, message, data=None):
        e = {'code': code, 'message': message}
        if data is not None:
            e['data'] = data
        return {'jsonrpc': '2.0', 'id': mid, 'error': e}

    def handle(self, msg):
        """The reply to one parsed message, or None (a notification, a response)."""
        if not isinstance(msg, dict):
            why = ('a batch: MCP sends one message per line' if isinstance(msg, list)
                   else 'a message is a JSON object')
            return self._error(None, INVALID_REQUEST, 'invalid request: ' + why)
        mid = msg.get('id')
        id_ok = 'id' in msg and isinstance(mid, (str, int)) and not isinstance(mid, bool)
        if msg.get('jsonrpc') != '2.0':
            return self._error(mid if id_ok else None, INVALID_REQUEST, 'invalid request: jsonrpc must be "2.0"')
        if 'method' not in msg and ('result' in msg or 'error' in msg):
            return None  # a response: this server sends no requests, so there is nothing to match it to
        method = msg.get('method')
        if not isinstance(method, str):
            return self._error(mid if id_ok else None, INVALID_REQUEST, 'invalid request: method must be text')
        if 'id' not in msg:
            return None  # a notification (notifications/initialized, notifications/progress, ...): no reply
        if not id_ok:
            return self._error(None, INVALID_REQUEST, 'invalid request: id must be text or an integer')
        params = msg.get('params', {})
        if params is None:
            params = {}
        if not isinstance(params, dict):
            return self._error(mid, INVALID_PARAMS, 'params must be an object')
        fn = self.methods.get(method)
        if fn is None:
            return self._error(mid, METHOD_NOT_FOUND, 'no method %s' % method)
        try:
            return {'jsonrpc': '2.0', 'id': mid, 'result': fn(params)}
        except RpcError as e:
            return self._error(mid, e.code, e.message, e.data)
        except Exception as e:  # a bug of the server or the SDK: the session goes on
            return self._error(mid, INTERNAL_ERROR, '%s: %s' % (type(e).__name__, e))

    def serve(self, inp, out):
        """Answer the messages of the binary stream INP, one per line, on the binary stream OUT until INP ends or
        OUT closes; 0. While it runs, sys.stdout is sys.stderr, so text printed inside an op never reaches OUT."""
        saved, sys.stdout = sys.stdout, sys.stderr
        try:
            while True:
                line = inp.readline()
                if not line:
                    return 0
                if not line.strip():
                    continue
                try:
                    msg = _jsonline.loads(line.decode('utf-8'))     # its lines are UTF-8, as before the bound
                except (UnicodeDecodeError, ValueError) as e:
                    reply = self._error(None, PARSE_ERROR, 'parse error: %s' % e)
                else:
                    reply = self.handle(msg)
                if reply is None:
                    continue
                try:
                    out.write(json.dumps(reply, separators=(',', ':')).encode('utf-8') + b'\n')
                    out.flush()
                except (BrokenPipeError, ConnectionResetError):
                    return 0  # the client is gone (a closed ssh session): nothing to answer to
        finally:
            sys.stdout = saved


def run(caller, timeout_ms=DEFAULT_TIMEOUT_MS, profile='core'):
    """Serve PROFILE on this process's stdin and stdout. The protocol keeps file descriptor 1 to itself: anything
    else that writes there (print, a C extension) goes to stderr."""
    server = Server(caller, timeout_ms=timeout_ms, profile=profile)
    out = os.fdopen(os.dup(sys.stdout.fileno()), 'wb')
    sys.stdout.flush()
    os.dup2(sys.stderr.fileno(), sys.stdout.fileno())
    try:
        return server.serve(sys.stdin.buffer, out)
    except KeyboardInterrupt:
        return 0
    finally:
        try:
            out.close()
        except OSError:
            pass
