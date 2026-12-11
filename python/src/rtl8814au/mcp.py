# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MCP server: python -m rtl8814au mcp [--timeout-ms N].

A Model Context Protocol server over stdio, run on the host of the adapter: JSON-RPC 2.0, one message per line,
protocol version 2025-06-18 (2025-03-26 and 2024-11-05 when a client asks for them). Remote use is the same
process over ssh: `ssh root@<host> <venv>/bin/python -m rtl8814au mcp`. The standard library only.

Tools: every op this build implements, exactly as `tools --format mcp` exports them (one per op, in catalog
order); every tools/call goes through export.dispatch, so allow, dry_run and timeout_ms are the SDK's own and the
answer is the SDK's envelope, as the text content (the CLI's serialization), isError when it is not ok. A call
that names no timeout_ms takes the server's (--timeout-ms, ops.DEFAULT_TIMEOUT_MS by default). Resources: the
SDK's docs (SOURCE). The server answers one request at a time, in order.
"""
import hashlib
import json
import os
import re
import sys

from . import __version__, export
from .ops import DEFAULT_TIMEOUT_MS

PROTOCOL_VERSIONS = ('2025-06-18', '2025-03-26', '2024-11-05')  # the newest first: the answer to any other
PARSE_ERROR, INVALID_REQUEST, METHOD_NOT_FOUND, INVALID_PARAMS, INTERNAL_ERROR = -32700, -32600, -32601, -32602, -32603
RESOURCE_NOT_FOUND = -32002
MARKDOWN = 'text/markdown'
_HERE = os.path.dirname(os.path.abspath(__file__))
_CHECKOUT = os.path.normpath(os.path.join(_HERE, '..', '..', '..'))  # the repository root of a source checkout


class RpcError(Exception):
    def __init__(self, code, message, data=None):
        Exception.__init__(self, message)
        self.code = code
        self.message = message
        self.data = data


def _version(data):
    return hashlib.sha256(data).hexdigest()[:16]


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
        for uri, name, path, meta in self._entries:
            with open(path, 'rb') as f:
                data = f.read()
            r = {'uri': uri, 'name': name}
            title = _title(data)
            if title:
                r['title'] = title
            r.update(mimeType=MARKDOWN, size=len(data), _meta=meta(data))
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


class DocsSource(_Files):
    """The SDK's docs: AGENTS.md as rtl8814au://docs/AGENTS, then docs/sdk/<name>.md as rtl8814au://docs/<name>.
    _meta.version: the first 16 hex digits of the file's SHA-256."""

    def __init__(self, agents, sdk_dir):
        entries = [('rtl8814au://docs/AGENTS', 'AGENTS', agents, lambda d: {'version': _version(d)})]
        for n in sorted(os.listdir(sdk_dir)):
            if n.endswith('.md'):
                entries.append(('rtl8814au://docs/' + n[:-3], n[:-3], os.path.join(sdk_dir, n),
                                lambda d: {'version': _version(d)}))
        _Files.__init__(self, entries)

    @classmethod
    def default(cls):
        """The docs a wheel carries (rtl8814au/_docs), else a checkout's."""
        packaged = os.path.join(_HERE, '_docs')
        if os.path.isfile(os.path.join(packaged, 'AGENTS.md')):
            return cls(os.path.join(packaged, 'AGENTS.md'), os.path.join(packaged, 'sdk'))
        return cls(os.path.join(_CHECKOUT, 'AGENTS.md'), os.path.join(_CHECKOUT, 'docs', 'sdk'))

    def templates(self):
        return []

    def instructions(self):
        return ('rtl8814au: the control API of the RTL8814AU Wi-Fi driver on this host, one tool per op.\n'
                'Read the resource %s before the first call: the safety classes, the error codes and what to '
                'do on each.\n'
                'Every tool answers the SDK envelope (JSON): when ok is false, error.code and error.hint say what '
                'happened and what to do next.\n'
                'A disruptive, transmit or persistent tool runs only with allow=[its class]; dry_run=true returns '
                'what a write would send and sends nothing.' % self.first_uri())


SKILL_NAME = re.compile(r'^[A-Za-z0-9][A-Za-z0-9._-]*$')


class SkillSource(_Files):
    """The skill tree (SKILL.md, flat references/<name>.md, manifest.json listing them):
    SKILL.md as rtl8814au://skill, references/<name>.md as rtl8814au://skill/references/<name>, exactly the files
    manifest.json lists, each with its manifest entry ({version, updated_at}) as _meta."""

    def __init__(self, root):
        with open(os.path.join(root, 'manifest.json'), encoding='utf-8') as f:
            files = json.load(f)['files']
        if 'SKILL.md' not in files:
            raise ValueError('skill manifest: no SKILL.md')
        entries = [('rtl8814au://skill', 'SKILL', os.path.join(root, 'SKILL.md'), self._meta(files['SKILL.md']))]
        for rel in sorted(files):
            if rel == 'SKILL.md':
                continue
            m = re.fullmatch(r'references/([^/]+)\.md', rel)
            if not m or not SKILL_NAME.match(m.group(1)):
                raise ValueError('skill manifest: %s is not SKILL.md or references/<name>.md' % rel)
            entries.append(('rtl8814au://skill/references/' + m.group(1), m.group(1), os.path.join(root, rel),
                            self._meta(files[rel])))
        _Files.__init__(self, entries)

    @staticmethod
    def _meta(entry):
        meta = dict((k, entry[k]) for k in ('version', 'updated_at') if k in entry)
        return lambda d: dict(meta)

    @classmethod
    def default(cls):
        """The skill a wheel carries (rtl8814au/_skill), else a checkout's (skills/rtl8814au)."""
        packaged = os.path.join(_HERE, '_skill')
        if os.path.isfile(os.path.join(packaged, 'manifest.json')):
            return cls(packaged)
        return cls(os.path.join(_CHECKOUT, 'skills', 'rtl8814au'))

    def templates(self):
        return [{'uriTemplate': 'rtl8814au://skill/references/{name}', 'name': 'reference', 'mimeType': MARKDOWN,
                 'description': 'A reference of the skill by name; rtl8814au://skill/references/index lists them'}]

    def instructions(self):
        return ('rtl8814au: the control API of the RTL8814AU Wi-Fi driver on this host, one tool per op.\n'
                'Read the skill %s before the first call; its references are rtl8814au://skill/references/<name> '
                '(index lists them).\n'
                'Every tool answers the SDK envelope (JSON): when ok is false, error.code and error.hint say what '
                'happened and what to do next.\n'
                'A disruptive, transmit or persistent tool runs only with allow=[its class]; dry_run=true returns '
                'what a write would send and sends nothing.' % self.first_uri())


# The resources this server serves. When the skill tree is packaged (rtl8814au/_skill), this becomes SkillSource.
SOURCE = DocsSource


class Server(object):
    def __init__(self, caller, source=None, timeout_ms=DEFAULT_TIMEOUT_MS):
        self.caller = caller
        self.source = source if source is not None else SOURCE.default()
        self.timeout_ms = timeout_ms
        self.tools = export.tools(caller.m, 'mcp', registry=caller.reg, timeout_ms=timeout_ms)
        self._names = set(t['name'] for t in self.tools)
        self.methods = {
            'initialize': self.initialize, 'ping': lambda p: {},
            'tools/list': lambda p: {'tools': self.tools}, 'tools/call': self.tools_call,
            'resources/list': lambda p: {'resources': self.source.resources()},
            'resources/templates/list': lambda p: {'resourceTemplates': self.source.templates()},
            'resources/read': self.resources_read,
        }

    # methods
    def initialize(self, params):
        asked = params.get('protocolVersion')
        if not isinstance(asked, str):
            raise RpcError(INVALID_PARAMS, 'initialize needs params.protocolVersion (text)')
        return {'protocolVersion': asked if asked in PROTOCOL_VERSIONS else PROTOCOL_VERSIONS[0],
                'capabilities': {'tools': {'listChanged': False},
                                 'resources': {'subscribe': False, 'listChanged': False}},
                'serverInfo': {'name': 'rtl8814au', 'version': __version__},
                'instructions': self.source.instructions()}

    def tools_call(self, params):
        name, args = params.get('name'), params.get('arguments', {})
        if not isinstance(name, str) or name not in self._names:
            raise RpcError(INVALID_PARAMS, 'no tool %s; tools/list names them' % json.dumps(name),
                           {'name': name} if isinstance(name, str) else None)
        if args is None:
            args = {}
        if not isinstance(args, dict):
            raise RpcError(INVALID_PARAMS, 'params.arguments must be an object (the tool\'s input schema)')
        args = dict(args)
        args.setdefault('timeout_ms', self.timeout_ms)
        env = export.dispatch(name, args, self.caller)
        return {'content': [{'type': 'text', 'text': json.dumps(env, sort_keys=True)}], 'isError': not env['ok']}

    def resources_read(self, params):
        uri = params.get('uri')
        if not isinstance(uri, str):
            raise RpcError(INVALID_PARAMS, 'resources/read needs params.uri (text)')
        return {'contents': self.source.read(uri)}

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
                    msg = json.loads(line.decode('utf-8'))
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


def run(caller, timeout_ms=DEFAULT_TIMEOUT_MS):
    """Serve on this process's stdin and stdout. The protocol keeps file descriptor 1 to itself: anything else
    that writes there (print, a C extension) goes to stderr."""
    out = os.fdopen(os.dup(sys.stdout.fileno()), 'wb')
    sys.stdout.flush()
    os.dup2(sys.stderr.fileno(), sys.stdout.fileno())
    try:
        return Server(caller, timeout_ms=timeout_ms).serve(sys.stdin.buffer, out)
    except KeyboardInterrupt:
        return 0
    finally:
        try:
            out.close()
        except OSError:
            pass
