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
  harvest {op, args, opts}        -> as call, but no captured frame is decoded or written here: a sample
                                     (monitor.sample) answers the frames as the ring delivered them and the
                                     ring's numbers ({"$harvest": "sample"}, decoded by the relay:
                                     _capture.session.finish_sample); an exchange (monitor.exchange) answers
                                     its window's frames and times ({"$harvest": "exchange"}, told apart by the
                                     relay: op_monitor.finish_exchange); a capture's file and a pcap to send
                                     are the relay's, asked step by step with `file` requests to it inside
                                     the call (_capture.session.RemoteFiles)
Captured bytes cross the line as base64 (encode(), decode_answer()): [ts_ns, len, cap_len, base64] per frame.
A failure of the wire itself (not JSON, an unknown method, params of the wrong shape) is a JSON-RPC error
object; an op that fails answers an Envelope with ok false inside a result. A notification gets no answer.
The endpoint blocks on its stdin between calls (no polling) and exits 0 at its end, after the call in flight.
"""
import binascii
import json
import os
import select
import sys
import time

from . import __version__, _jsonline

PARSE_ERROR, INVALID_REQUEST, METHOD_NOT_FOUND, INVALID_PARAMS, INTERNAL_ERROR = -32700, -32600, -32601, -32602, -32603
# The keyword options of ops.Caller.call, by the names it takes them under.
CALL_OPTS = ('dry_run', 'strict', 'timeout_ms', 'allow')
# The seconds past an op's timeout_ms its last file steps and its answer get (the relay's own slack is the same:
# it waits that long for the answer). A request without a timeout_ms (hello, listdir) gets the default one's.
CLOSE_WAIT_SECONDS = 5
# The ops whose file is the relay's: their harvest asks it each step of the file (_capture.session.RemoteFiles).
FILE_OPS = ('monitor.capture', 'monitor.inject', 'monitor.exchange')


def encode(value):
    """json.dumps's default for the line: captured bytes (a harvest's frames, a file step's header and block, the
    frames of a pcap) cross as base64, without a newline. No other value that is not JSON is ever sent."""
    if isinstance(value, (bytes, bytearray, memoryview)):
        return binascii.b2a_base64(value, newline=False).decode('ascii')
    raise TypeError('%s is not sent on the line' % type(value).__name__)


def decode_answer(do, got):
    """The relay's answer GOT to the file step DO as it came off the line: a pcap step's frames back to bytes."""
    if do == 'pcap' and isinstance(got.get('frames'), list):
        got['frames'] = [binascii.a2b_base64(f) for f in got['frames']]
    return got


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


def _fileno(stream):
    """The file descriptor of STREAM, or None for a stream with none (one in memory, which never blocks)."""
    try:
        return stream.fileno()
    except (AttributeError, OSError, ValueError):
        return None


class Lines(object):
    """The lines of the binary stream INP. With a file descriptor (a pipe or a socket: the ssh channel) its bytes
    are read through select as they come, so a wait for a line can end at a deadline (the stream's own buffer,
    which select cannot see, is never used); a stream with none is read as it is."""

    def __init__(self, inp):
        self.inp, self.fd = inp, _fileno(inp)
        self._buf = bytearray()

    def readline(self, deadline=None):
        """The next line (b'' at the end, the last one without its newline), waiting at most until DEADLINE
        (time.monotonic()) when one is given: TimeoutError then."""
        if self.fd is None:
            return self.inp.readline()
        while True:
            at = self._buf.find(b'\n')
            if at >= 0:
                line = bytes(self._buf[:at + 1])
                del self._buf[:at + 1]
                return line
            left = None if deadline is None else deadline - time.monotonic()
            if left is not None and left <= 0:
                raise TimeoutError('no line in time')
            if not select.select([self.fd], [], [], left)[0]:
                continue
            try:
                chunk = os.read(self.fd, 1 << 16)
            except BlockingIOError:     # the descriptor is shared and was left non-blocking: wait in select
                continue
            if not chunk:
                line = bytes(self._buf)
                del self._buf[:]
                return line
            self._buf += chunk


class Endpoint(object):
    """Answers the lines of a binary stream on the binary stream OUT, over CALLER (an ops.Caller).

    Inside a request, its writes and its waits for a file step's answer end at the request's deadline (an op's
    timeout_ms / 1000 + CLOSE_WAIT_SECONDS from when the request was read; the relay gives up on the op no
    later): a relay that stops reading or answering without closing the link (it died half-open) makes the
    step raise BrokenPipeError, so the op unwinds as it does on a closed relay (its ring and interface freed),
    every later step fails at once, and the endpoint ends after the request."""

    def __init__(self, caller, out):
        self.caller = caller
        self.out = out
        self.inp = None             # the input serve() reads (Lines): a file step's answer is its next line
        self._mid = None            # the id of the request being answered
        self._deadline = None       # the time.monotonic() its writes and waits end by
        self.gone = False           # a write or a wait met the deadline: the link is no longer used
        self.methods = {'hello': self.hello, 'call': self.call, 'listdir': self.listdir, 'harvest': self.harvest}

    @staticmethod
    def _deadline_of(msg):
        """The deadline of the request MSG: its op's timeout_ms (the default one for any other request or a
        timeout_ms the op refuses, as the relay counts it) plus CLOSE_WAIT_SECONDS."""
        from .ops import DEFAULT_TIMEOUT_MS
        params = msg.get('params') if isinstance(msg, dict) else None
        opts = params.get('opts') if isinstance(params, dict) else None
        ms = opts.get('timeout_ms') if isinstance(opts, dict) else None
        own = ms if type(ms) is int and ms > 0 else DEFAULT_TIMEOUT_MS
        return time.monotonic() + own / 1000.0 + CLOSE_WAIT_SECONDS

    def _late(self, what):
        self.gone = True
        return BrokenPipeError('the relay %s within the op\'s timeout_ms + %s s: the link is taken as dropped'
                               % (what, CLOSE_WAIT_SECONDS))

    def _write(self, msg):
        data = json.dumps(msg, separators=(',', ':'), default=encode).encode('utf-8') + b'\n'
        fd = _fileno(self.out)
        if fd is None:
            self.out.write(data)
            self.out.flush()
            return
        if self.gone:
            raise self._late('took nothing more')
        line = memoryview(data)
        blocking = os.get_blocking(fd)
        os.set_blocking(fd, False)      # a write waits for room in select, never in the kernel
        try:
            while line:
                left = self._deadline - time.monotonic()
                if left <= 0:
                    raise self._late('took no more of a line')
                if not select.select([], [fd], [], left)[1]:
                    continue
                try:
                    line = line[os.write(fd, line):]
                except BlockingIOError:
                    continue
        finally:
            os.set_blocking(fd, blocking)   # the descriptor may be shared (a terminal): left as it was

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
                try:
                    line = self.inp.readline(self._deadline)
                except TimeoutError:
                    raise self._late('answered no file step %s' % do)
                if not line:
                    raise BrokenPipeError('the relay ended before it answered the file step %s' % do)
                try:
                    msg = _jsonline.loads(line.decode('utf-8'))     # its lines are UTF-8, as before the bound
                except (UnicodeDecodeError, ValueError):
                    continue
                # a line that is not this step's answer is passed over, not an error: when an interrupt ends the
                # op while it waits here, the answer to the step it was waiting for may still be on the input,
                # and passing it over is what lets the step its unwind asks next (the truncate) find its own
                if isinstance(msg, dict) and msg.get('id') == rid:
                    got = msg.get('result')
                    if not isinstance(got, dict):
                        return {'error': {'errno': None, 'strerror': 'no answer'}}
                    return decode_answer(do, got)
        return ask

    # JSON-RPC

    @staticmethod
    def _error(mid, code, message):
        return {'jsonrpc': '2.0', 'id': mid, 'error': {'code': code, 'message': message}}

    def handle(self, line):
        """The answer to one line, or None (a notification)."""
        self._deadline = self._deadline_of(None)
        try:
            msg = _jsonline.loads(line.decode('utf-8'))     # its lines are UTF-8, as before the bound
        except (UnicodeDecodeError, ValueError) as e:
            return self._error(None, PARSE_ERROR, 'parse error: %s' % e)
        if not isinstance(msg, dict):
            return self._error(None, INVALID_REQUEST, 'invalid request: one JSON object per line')
        self._deadline = self._deadline_of(msg)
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
        self.inp = Lines(inp)
        saved, sys.stdout = sys.stdout, sys.stderr
        try:
            while True:
                line = self.inp.readline()      # between requests the endpoint waits on the relay, unbounded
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
                if self.gone:
                    return 0  # the relay went silent inside the request: the link is not used again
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
