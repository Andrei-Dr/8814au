# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The radio-host endpoint of the MCP relay: python -m rtl8814au serve.

The relay (mcp_relay.py, `python -m rtl8814au mcp --remote TARGET` on a more capable host) runs the MCP server
itself and sends each op here over one ssh session. This endpoint runs the op on this host's kernel and answers
the envelope; it serves no tools, resources or prompts, and it decodes no captured frame.

The wire: JSON-RPC 2.0 over stdin and stdout, one compact UTF-8 object per line, answered in order.
  hello {}                        -> {"sdk_version", "api_id", "rtw_api", "python"}: this SDK's version, the
                                     catalog identity it carries (its rtw_api), the loaded module's rtw_api
                                     (null when no module of this tree reports one) and this Python's version
  call {op, args, opts}           -> the op's Envelope, exactly what the local caller answers (args of any
                                     shape included: the caller judges them); opts are the caller's keyword
                                     options by name (dry_run, strict, timeout_ms, allow)
  listdir {path}                  -> {"names": [...] or null} or {"error": {"errno", "message"}}: a directory
                                     listing through the transport (the session prime reads who controls an
                                     interface from it)
  harvest {op, args, opts}        -> as call, but a sample (monitor.sample) is not decoded here: its result is
                                     the frames as the ring delivered them and the ring's numbers, which the
                                     relay decodes into the result itself (_capture.session.finish_sample)
A failure of the wire itself (not JSON, an unknown method, params of the wrong shape) is a JSON-RPC error
object; an op that fails answers an Envelope with ok false inside a result. A notification gets no answer.
The endpoint blocks on its stdin between calls (no polling) and exits 0 at its end, after the call in flight.
"""
import json
import os
import sys

from . import __version__

PARSE_ERROR, INVALID_REQUEST, METHOD_NOT_FOUND, INVALID_PARAMS, INTERNAL_ERROR = -32700, -32600, -32601, -32602, -32603
# The keyword options of ops.Caller.call, by the names it takes them under.
CALL_OPTS = ('dry_run', 'strict', 'timeout_ms', 'allow')
# The ops whose file is the relay's: their harvest asks it each step of the file (_capture.session.RemoteFiles).
FILE_OPS = ('monitor.capture', 'monitor.inject', 'monitor.exchange')


class WireError(Exception):
    def __init__(self, code, message):
        Exception.__init__(self, message)
        self.code = code
        self.message = message


def call_params(params):
    """(op, args, opts) of a call's params, or a WireError naming what is wrong. The op's arguments are the
    caller's to judge, whatever they are: arguments that are not an object answer the caller's own envelope,
    exactly as a local call of them does."""
    op, args, opts = params.get('op'), params.get('args', {}), params.get('opts', {})
    if not isinstance(op, str):
        raise WireError(INVALID_PARAMS, 'params.op must be the op name (text)')
    if opts is None:
        opts = {}
    if not isinstance(opts, dict):
        raise WireError(INVALID_PARAMS, 'params.opts must be an object')
    unknown = sorted(k for k in opts if k not in CALL_OPTS)
    if unknown:
        raise WireError(INVALID_PARAMS, 'params.opts takes %s, not %s' % (', '.join(CALL_OPTS), ', '.join(unknown)))
    return op, args, opts


class Endpoint(object):
    """Answers the lines of a binary stream on the binary stream OUT, over CALLER (an ops.Caller)."""

    def __init__(self, caller, out):
        self.caller = caller
        self.out = out
        self.inp = None             # the input serve() reads: a file step's answer is its next line
        self._mid = None            # the id of the request being answered
        self.methods = {'hello': self.hello, 'call': self.call, 'listdir': self.listdir, 'harvest': self.harvest}

    def _write(self, msg):
        self.out.write(json.dumps(msg, separators=(',', ':')).encode('utf-8') + b'\n')
        self.out.flush()

    # methods

    def hello(self, params):
        from .discovery import _strip, sys_module
        rtw_api = _strip(self.caller.t.read(sys_module(self.caller.m) + '/parameters/rtw_api'))
        return {'sdk_version': __version__, 'api_id': self.caller.m.rtw_api, 'rtw_api': rtw_api,
                'python': '%d.%d.%d' % sys.version_info[:3]}

    def call(self, params):
        op, args, opts = call_params(params)
        return self.caller.call(op, args, **opts)

    def listdir(self, params):
        from .transport import TransportError
        path = params.get('path')
        if not isinstance(path, str):
            raise WireError(INVALID_PARAMS, 'params.path must be text')
        try:
            return {'names': self.caller.t.listdir(path)}
        except TransportError as e:
            return {'error': {'errno': e.errno, 'message': str(e)}}

    def harvest(self, params):
        from ._capture import session
        op, args, opts = call_params(params)
        files = session.RemoteFiles(self._asker(self._mid)) if op in FILE_OPS else None
        with session.harvesting(files):
            return self.caller.call(op, args, **opts)

    def _asker(self, mid):
        """ask(do, params) for the call MID: a `file` request to the relay (params.call names the call), and
        the relay's answer to it, the next line of the input."""
        sent = [0]

        def ask(do, params):
            sent[0] += 1
            rid = 'file-%s-%d' % (mid, sent[0])
            self._write({'jsonrpc': '2.0', 'id': rid, 'method': 'file', 'params': dict(params, do=do, call=mid)})
            while True:
                line = self.inp.readline()
                if not line:
                    raise BrokenPipeError('the relay ended before it answered the file step %s' % do)
                try:
                    msg = json.loads(line.decode('utf-8'))
                except (UnicodeDecodeError, ValueError):
                    continue
                if isinstance(msg, dict) and msg.get('id') == rid:
                    got = msg.get('result')
                    return got if isinstance(got, dict) else {'error': {'errno': None, 'strerror': 'no answer'}}
        return ask

    # JSON-RPC

    @staticmethod
    def _error(mid, code, message):
        return {'jsonrpc': '2.0', 'id': mid, 'error': {'code': code, 'message': message}}

    def handle(self, line):
        """The answer to one line, or None (a notification)."""
        try:
            msg = json.loads(line.decode('utf-8'))
        except (UnicodeDecodeError, ValueError) as e:
            return self._error(None, PARSE_ERROR, 'parse error: %s' % e)
        if not isinstance(msg, dict):
            return self._error(None, INVALID_REQUEST, 'invalid request: one JSON object per line')
        mid = msg.get('id')
        id_ok = isinstance(mid, (str, int)) and not isinstance(mid, bool)
        method, params = msg.get('method'), msg.get('params', {})
        if msg.get('jsonrpc') != '2.0' or not isinstance(method, str):
            return self._error(mid if id_ok else None, INVALID_REQUEST,
                               'invalid request: jsonrpc must be "2.0" and method text')
        if 'id' not in msg:
            return None
        if not id_ok:
            return self._error(None, INVALID_REQUEST, 'invalid request: id must be text or an integer')
        if params is None:
            params = {}
        if not isinstance(params, dict):
            return self._error(mid, INVALID_PARAMS, 'params must be an object')
        fn = self.methods.get(method)
        self._mid = mid
        if fn is None:
            return self._error(mid, METHOD_NOT_FOUND, 'no method %s; the methods: %s'
                               % (method, ', '.join(sorted(self.methods))))
        try:
            result = fn(params)
        except WireError as e:
            return self._error(mid, e.code, e.message)
        except Exception as e:  # a bug of the endpoint or the SDK: the session goes on
            return self._error(mid, INTERNAL_ERROR, '%s: %s' % (type(e).__name__, e))
        return {'jsonrpc': '2.0', 'id': mid, 'result': result}

    def serve(self, inp):
        """Answer the lines of INP until it ends or OUT closes; 0. sys.stdout is sys.stderr while it runs, so
        text printed inside an op never reaches OUT."""
        self.inp = inp
        saved, sys.stdout = sys.stdout, sys.stderr
        try:
            while True:
                line = inp.readline()
                if not line:
                    return 0
                if not line.strip():
                    continue
                reply = self.handle(line)
                if reply is None:
                    continue
                try:
                    self._write(reply)
                except (BrokenPipeError, ConnectionResetError):
                    return 0  # the relay is gone: nothing to answer to
        finally:
            sys.stdout = saved


def run(caller):
    """Serve this process's stdin and stdout over CALLER. File descriptor 1 is the wire's alone: anything else
    that writes there (print, a C extension) goes to stderr."""
    out = os.fdopen(os.dup(sys.stdout.fileno()), 'wb')
    sys.stdout.flush()
    os.dup2(sys.stderr.fileno(), sys.stdout.fileno())
    try:
        return Endpoint(caller, out).serve(sys.stdin.buffer)
    except KeyboardInterrupt:
        return 0
    finally:
        try:
            out.close()
        except OSError:
            pass
