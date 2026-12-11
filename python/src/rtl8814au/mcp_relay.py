# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MCP relay: python -m rtl8814au mcp --remote TARGET [--remote-python PATH] [--profile core|full] [--timeout-ms N].

A plain forwarder between this process's stdin and stdout and ONE long-lived `python -m rtl8814au mcp` server on
a radio host, spawned lazily over ssh: `ssh -T -o BatchMode=yes -o ServerAliveInterval=15 -o
ServerAliveCountMax=4 TARGET PATH -m rtl8814au mcp --profile P --timeout-ms N`. Every client line goes to the
child unchanged, every child line comes back unchanged, in order: the relay looks in a message only to track
which ids are in flight, and never rewrites an id or a payload. The child's stderr goes to the relay's stderr.

When the child dies (an ssh drop, the server exiting), every request still in flight gets a JSON-RPC error with
its own id (-32000, retryable false): a tools/call is never resent, because running an op that may already have
run is the caller's call. The next client request starts a new child: the relay replays ONLY the client's own
initialize and notifications/initialized to it (swallowing the replayed initialize's answer, which the client
already has), then forwards that request. A child that cannot start answers that request with the same error
shape, "the radio host is unreachable". When the client's stdin closes, the child's stdin closes, the child is
given timeout_ms / 1000 + 5 s to end (the server's own bound on any op it may still be answering, with a 5 s
floor), and it is terminated if it does not; whatever answers the child already produced are still
forwarded, every request still in flight gets its -32000 error, and the relay exits 0: a request the client
sent never leaves this relay unanswered.

The environment variable RTL8814AU_RELAY_COMMAND (a JSON list) replaces the whole ssh command line: the test
seam that lets the child be the same server, or a recorder, with no network. Standard library only.
"""
import json
import os
import shlex
import subprocess
import sys
import threading

from .ops import DEFAULT_TIMEOUT_MS

COMMAND_ENV = 'RTL8814AU_RELAY_COMMAND'
DEFAULT_REMOTE_PYTHON = 'python3'
GONE = 'the radio host connection ended; the request may or may not have run'
UNREACHABLE = 'the radio host is unreachable'
CLOSE_WAIT_SECONDS = 5  # the floor of the close grace, and what the shutdown of a relay without ops waits


def close_grace(timeout_ms):
    """The seconds _shutdown gives the child to end before it terminates it. The server bounds every op by
    timeout_ms, so a request in flight when the client's stdin closes can still be answered within
    timeout_ms / 1000 + CLOSE_WAIT_SECONDS; never less than CLOSE_WAIT_SECONDS."""
    return max(CLOSE_WAIT_SECONDS, timeout_ms / 1000.0 + CLOSE_WAIT_SECONDS)


def child_command(target, remote_python, profile, timeout_ms):
    """The child's command line: one ssh session running the server with the same options. --profile and
    --timeout-ms pass through unchanged (their effective values, the defaults included). ssh joins the remote
    words into one string its shell parses, so every remote word is quoted: a path with a space or a shell
    character reaches the server literally. The target is not quoted: ssh parses it itself."""
    remote = [remote_python, '-m', 'rtl8814au', 'mcp', '--profile', profile, '--timeout-ms', str(timeout_ms)]
    return ['ssh', '-T', '-o', 'BatchMode=yes', '-o', 'ServerAliveInterval=15', '-o', 'ServerAliveCountMax=4',
            target] + [shlex.quote(word) for word in remote]


def _request_ids(msg):
    """The ids of the requests in a client message: a request has a method and an id (a notification has no id,
    so a dead child owes it nothing). A batch contributes every request id it holds."""
    out = []
    for m in (msg if isinstance(msg, list) else [msg]):
        if (isinstance(m, dict) and 'method' in m and 'id' in m
                and isinstance(m['id'], (str, int)) and not isinstance(m['id'], bool)):
            out.append(m['id'])
    return out


def _response_ids(msg):
    """The ids a child message answers: a response holds result or error and an id; an array answers each of
    its elements."""
    out = []
    for m in (msg if isinstance(msg, list) else [msg]):
        if isinstance(m, dict) and ('result' in m or 'error' in m) and 'id' in m:
            out.append(m['id'])
    return out


def _error_line(mid, message):
    return json.dumps({'jsonrpc': '2.0', 'id': mid,
                       'error': {'code': -32000, 'message': message, 'data': {'retryable': False}}},
                      separators=(',', ':')).encode('utf-8') + b'\n'


class Relay(object):
    """Forwards the client's stdin to the child and the child's stdout to the client; see the module docstring.
    The client loop runs in this thread; the child's stdout is read in another, so a slow call never blocks a
    client line."""

    def __init__(self, command, out, grace_seconds=CLOSE_WAIT_SECONDS):
        self.command = list(command)
        self.out = out                    # the binary stream to the client (fd 1's copy, as in mcp.run)
        self.grace = grace_seconds        # what _shutdown waits for the child, from run()'s timeout_ms
        self._out_lock = threading.Lock()
        self._lock = threading.Lock()     # guards: child, _inflight, _swallow, _replay, the two saved lines
        self.child = None
        self._inflight = []               # ids forwarded and not yet answered, in arrival order
        self._init_line = None            # the client's initialize line, replayed to every new child
        self._inited_line = None          # the client's notifications/initialized line, likewise
        self._replay = False              # the child that starts next is a respawn: replay the handshake to it
        self._swallow = None              # the id whose next answer is the replayed initialize's: not forwarded
        self._reader = None               # the thread reading the current child's stdout

    # to the client

    def _to_client(self, line):
        with self._out_lock:
            try:
                self.out.write(line)
                self.out.flush()
            except (BrokenPipeError, ConnectionResetError, OSError):
                pass  # the client is gone: the read loop ends on its own

    # the child (only this thread writes its stdin; the reader thread only reads)

    @staticmethod
    def _to_child(child, line):
        try:
            child.stdin.write(line)
            child.stdin.flush()
            return True
        except (BrokenPipeError, ConnectionResetError, OSError):
            return False

    def _start_child(self):
        """With _lock held: spawn the child; False if it cannot start. A respawn replays the handshake and
        arms the swallowing of the replayed initialize's answer."""
        argv = os.environ.get(COMMAND_ENV)
        cmd = self.command
        if argv:
            try:
                seam = json.loads(argv)
            except ValueError:
                seam = None
            if isinstance(seam, list) and seam and all(isinstance(x, str) for x in seam):
                cmd = seam
        try:
            child = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     start_new_session=True)
        except OSError:
            return False
        self.child = child
        self._swallow = None
        self._reader = threading.Thread(target=self._read_child, args=(child,), daemon=True)
        self._reader.start()
        if self._replay:
            self._replay = False
            if self._init_line is not None:
                self._swallow = json.loads(self._init_line).get('id')
                self._to_child(child, self._init_line)
            if self._inited_line is not None:
                self._to_child(child, self._inited_line)
        return True

    def _read_child(self, child):
        """The child's stdout, line by line, until it ends: answer the client, then settle the in-flight."""
        try:
            for line in child.stdout:
                self._from_child(line)
        except (OSError, ValueError):
            pass
        self._child_gone(child)

    def _from_child(self, line):
        try:
            msg = json.loads(line.decode('utf-8'))
        except (UnicodeDecodeError, ValueError):
            self._to_client(line)  # not JSON: forward it anyway, the relay does not judge the child
            return
        forward = True
        with self._lock:
            if (self._swallow is not None and isinstance(msg, dict) and ('result' in msg or 'error' in msg)
                    and msg.get('id') == self._swallow):
                self._swallow = None  # the answer to the replayed initialize: the client already has it
                forward = False
            else:
                for mid in _response_ids(msg):
                    if mid in self._inflight:
                        self._inflight.remove(mid)
        if forward:
            self._to_client(line)

    def _child_gone(self, child):
        """The child's stdout ended: the in-flight requests get their error, and the next request starts a new
        child. Only the current child's reader settles (a newer child may already be running)."""
        with self._lock:
            if self.child is not child:
                return
            self.child = None
            ids, self._inflight = self._inflight, []
            self._swallow = None
            self._replay = True
        try:
            child.stdout.close()
        except OSError:
            pass
        try:
            child.wait(10)
        except subprocess.TimeoutExpired:
            child.kill()
            child.wait()
        for mid in ids:
            self._to_client(_error_line(mid, GONE))

    # the client loop

    def _process(self, line):
        try:
            msg = json.loads(line.decode('utf-8'))
        except (UnicodeDecodeError, ValueError):
            msg = None  # forwarded unchanged; the child answers the parse error
        ids = _request_ids(msg)
        if isinstance(msg, dict) and msg.get('method') == 'initialize' and 'id' in msg \
                and self._init_line is None:
            self._init_line = line
        if isinstance(msg, dict) and msg.get('method') == 'notifications/initialized' and 'id' not in msg \
                and self._inited_line is None:
            self._inited_line = line
        with self._lock:
            if self.child is None:
                started = self._start_child()
            else:
                started = True
            child = self.child if started else None
            if started:
                self._inflight.extend(mid for mid in ids if mid not in self._inflight)
        if child is None:
            for mid in ids:
                self._to_client(_error_line(mid, UNREACHABLE))
            return
        if not self._to_child(child, line):
            self._child_gone(child)  # includes the ids just registered

    def serve(self, inp):
        """Forward INP's lines to the child, and the child's lines to self.out, until INP ends; then leave no
        child behind. 0."""
        while True:
            line = inp.readline()
            if not line:
                break
            if not line.endswith(b'\n'):
                line += b'\n'  # the last line before EOF, without its newline: the child reads lines
            self._process(line)
        self._shutdown()
        return 0

    def _shutdown(self):
        """Close the child's stdin (the server answers EOF by exiting, and ssh follows), wait up to the grace
        for it to end, terminate it if it does not, then give the reader thread the answers the child already
        produced (they sit in the pipe and belong to the client: a daemon thread dies with the interpreter if
        this returns first), and answer every request that is still in flight with its error: a request the
        client sent never leaves this relay unanswered, and one the terminate cut short is exactly the case the
        -32000 message describes."""
        with self._lock:
            child, reader, self.child = self.child, self._reader, None
        if child is None:
            return
        try:
            child.stdin.close()
        except OSError:
            pass
        try:
            child.wait(self.grace)
        except subprocess.TimeoutExpired:
            child.terminate()
            try:
                child.wait(2)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()
        if reader is not None and reader is not threading.current_thread():
            reader.join(self.grace)  # the child is dead: its stdout is at EOF, the drain ends by itself
        with self._lock:
            ids, self._inflight = self._inflight, []
            self._swallow = None
        for mid in ids:
            self._to_client(_error_line(mid, GONE))


def run(target, remote_python=DEFAULT_REMOTE_PYTHON, profile='core', timeout_ms=DEFAULT_TIMEOUT_MS):
    """Relay this process's stdin and stdout to a server on TARGET (an ssh destination). The protocol keeps
    file descriptor 1 to itself: anything else that writes there (print, a C extension) goes to stderr, and the
    child's stderr comes to stderr too."""
    out = os.fdopen(os.dup(sys.stdout.fileno()), 'wb')
    sys.stdout.flush()
    os.dup2(sys.stderr.fileno(), sys.stdout.fileno())
    relay = Relay(child_command(target, remote_python, profile, timeout_ms), out, close_grace(timeout_ms))
    try:
        return relay.serve(sys.stdin.buffer)
    except KeyboardInterrupt:
        return 0
    finally:
        relay._shutdown()
        try:
            out.close()
        except OSError:
            pass
