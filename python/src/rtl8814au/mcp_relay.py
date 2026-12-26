# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MCP relay: python -m rtl8814au mcp --remote TARGET [--remote-python PATH] [--profile core|full] [--timeout-ms N].

The MCP server (mcp.Server) runs here, on the host the relay runs on, and only the ops run on the radio host: the
server's caller is a RemoteCaller, which sends each op over ONE long-lived ssh session to the radio host's
endpoint (serve.py): `ssh -T -o BatchMode=yes -o ServerAliveInterval=15 -o ServerAliveCountMax=4 TARGET PATH -m
rtl8814au serve`. The tools, the resources and their search, the prompts and the session prime are this host's
own code over the same catalog, so every answer is byte for byte the one the server gives on the radio host; the
radio host runs no MCP server and keeps its CPU for the ops.

Every session starts with the endpoint's hello: a radio host whose SDK version or catalog identity differs from
this one is refused, naming both (at the start the relay exits 1 with the reason on stderr; met on a later
session, the op answers a drift envelope). A radio host that cannot be reached answers each op an unavailable
envelope; the tools, resources and prompts are still this host's.

A session that ends while an op is in flight (an ssh drop, the endpoint exiting) or gives no answer within the
op's timeout_ms / 1000 + 5 s is discarded and the op answers an unavailable envelope saying its outcome is
unknown: a write is never resent, because running an op that may already have run is the caller's call. A read
(safety class read, side-effect free) is retried once on a fresh session after a drop, unless it names a file (a
path or a pcap argument: a resent capture would meet the file the first one made); never after no answer in time,
when it may still be running there. Two runs of one read never overlap: the first may still run there until its
own timeout_ms after the drop, so the retry is sent only then, and only if its own timeout_ms still fits in the
call after that. That one bound, timeout_ms / 1000 + 5 s, covers the whole call: a new session's hello, the
answer and the retry; so only a read whose timeout_ms is well under 5 s is ever retried. The next op opens a new
session. A new session whose hello the call's bound cut short is kept, not killed, and the next op reads its
hello (within 30 s of its start), so a radio host whose endpoint starts slower than a short call is still reached.

The environment variable RTL8814AU_RELAY_COMMAND (a JSON list) replaces the whole ssh command line: the test seam
that lets the endpoint be a local process with no network.
"""
import binascii
import json
import math
import os
import select
import shlex
import subprocess
import sys
import time

from . import _jsonline
from .errors import Rtl8814auError
from .ops import DEFAULT_TIMEOUT_MS, bind_call, error_envelope
from .serve import encode    # the line's encoding of captured bytes (a pcap's frames, sent to the endpoint)
from .transport import TransportError

COMMAND_ENV = 'RTL8814AU_RELAY_COMMAND'
DEFAULT_REMOTE_PYTHON = 'python3'
CLOSE_WAIT_SECONDS = 5  # the floor of the close grace, and the slack an answer gets past the op's timeout
HELLO_SECONDS = 30      # a session's hello: ssh's own connect and the endpoint's start on a slow radio host
UNREACHABLE = 'the radio host is unreachable: no session to its endpoint could be opened; nothing was sent'
GONE = ('the radio host connection ended while %s was in flight: the outcome is unknown (it may or may not have '
        'run) and it was not resent')
GONE_READ = 'the radio host connection ended while %s was in flight, and again on the one retry of this read'
GONE_UNSENT = ('the radio host connection ended while %s was in flight, and the one retry of this read was not sent: '
               '%s')
LATE = ('the radio host gave no answer to %s within its timeout_ms + 5 s: the session was closed; the outcome is '
        'unknown (it may or may not have run) and it was not resent')
OVERLONG = ('the radio host sent a line longer than %s bytes while %s was in flight: the session was closed; the '
            'outcome is unknown (it may or may not have run) and it was not resent')
MALFORMED = ('the radio host sent a line this relay does not take (%s) while %s was in flight: the session was '
             'closed; the outcome is unknown (it may or may not have run) and it was not resent')
UNTAKEN = ('the radio host\'s answer to %s could not be taken here (%s): the session was closed; the outcome is '
           'unknown (it may or may not have run) and it was not resent')
# The longest line the relay takes from the endpoint. The longest legitimate one is a monitor.sample harvest of
# its most frames (1000, the catalog's maximum) stored whole: 802.11 frames of at most 11454 bytes plus their
# radiotap header, about 16 MB as base64; a capture block or an exchange's heard block is about 350 kB. A longer
# line ends the session. A line of many small containers decodes to far more memory than its bytes (a line of
# "{}," to about 24 times), so a line of more than MAX_LINE_CONTAINERS objects and arrays is not decoded either:
# the worst a line within both bounds costs this host is then about a dozen times MAX_LINE_BYTES (a line of
# short distinct strings), not the 24 times plus unbounded nesting a line of containers would.
MAX_LINE_BYTES = 24 << 20
MAX_LINE_CONTAINERS = 1 << 18       # an honest line holds a few per frame row: at most about 6000 rows a line
# A line nested deeper than MAX_LINE_DEPTH is not decoded either, decided on its bytes (_jsonline has the
# reason for the number): the decoder's own RecursionError comes at a depth each interpreter sets for itself.
MAX_LINE_DEPTH = _jsonline.MAX_DEPTH
SKEW = ('the radio host runs another SDK or driver API: there sdk %s, driver API %s; here sdk %s, driver API %s. '
        'Install the same rtl8814au on both hosts')


def close_grace(timeout_ms):
    """The seconds the relay waits for an op's answer, and for the endpoint to end at the close: the endpoint
    bounds every op by timeout_ms, so its answer comes within timeout_ms / 1000 + CLOSE_WAIT_SECONDS; never less
    than CLOSE_WAIT_SECONDS."""
    return max(CLOSE_WAIT_SECONDS, timeout_ms / 1000.0 + CLOSE_WAIT_SECONDS)


def endpoint_command(target, remote_python):
    """The endpoint's command line: one ssh session running `PATH -m rtl8814au serve`. ssh joins the remote
    words into one string its shell parses, so every remote word is quoted: a path with a space or a shell
    character reaches the shell literally. The target is not quoted: ssh parses it itself."""
    remote = [remote_python, '-m', 'rtl8814au', 'serve']
    return ['ssh', '-T', '-o', 'BatchMode=yes', '-o', 'ServerAliveInterval=15', '-o', 'ServerAliveCountMax=4',
            target] + [shlex.quote(word) for word in remote]


def _seam(command):
    argv = os.environ.get(COMMAND_ENV)
    if argv:
        try:
            seam = json.loads(argv)
        except ValueError:
            seam = None
        if isinstance(seam, list) and seam and all(isinstance(x, str) for x in seam):
            return seam
    return list(command)


# The ops whose frames are decoded or written here: the radio host only harvests them (serve.py harvest). A
# capture's file is this host's: the radio host asks each step of it (session.CaptureFiles answers them).
HARVESTED = ('monitor.sample', 'monitor.capture', 'monitor.inject', 'monitor.exchange')
FILE_OPS = ('monitor.capture', 'monitor.inject', 'monitor.exchange')


def decode_harvest(doc):
    """A harvest's result DOC as it came off the line, its captured bytes (base64 there) back to bytes."""
    if doc.get('$harvest') == 'sample':
        doc['frames'] = _rows(doc['frames'])
    return doc


def _rows(rows):
    """Frame rows as they came off the line, each row's bytes (base64 there) back to bytes. A row of another
    shape is left as it is: session.frames_of refuses it where the frames are taken."""
    def take(row):
        if isinstance(row, list) and len(row) == 4 and isinstance(row[3], str):
            try:
                return [row[0], row[1], row[2], binascii.a2b_base64(row[3])]
            except (binascii.Error, ValueError):
                pass
        return row
    return [take(row) for row in rows] if isinstance(rows, list) else rows


def decode_step(step):
    """A file step the endpoint asked, as it came off the line: its captured bytes (base64 there) to bytes: a
    capture's header or block, an exchange window's sent frames (dot11) or heard frames."""
    for key in ('header', 'block'):
        if key in step:
            step[key] = binascii.a2b_base64(step[key])
    if step.get('do') == 'window':
        step['dot11'] = [binascii.a2b_base64(f) for f in step['dot11']]
    elif step.get('do') == 'heard':
        step['frames'] = _rows(step['frames'])
    return step


def _finish(env, files=None, most_ms=None):
    """ENV with a harvested result decoded here into the result the op answers in direct mode; FILES the
    CaptureFiles of the call (an exchange's window was told apart in files.window as it crossed); MOST_MS the
    longest a sample of the call can have run."""
    result = env.get('result') if isinstance(env, dict) else None
    kind = result.get('$harvest') if isinstance(result, dict) else None
    if kind is not None:
        decode_harvest(result)
    if kind == 'sample':
        from ._capture import session
        env['result'] = session.finish_sample(result, most_ms).to_json()
    elif kind == 'exchange':
        # the radio host's warnings come first: the window's own (iface down, window cut, overflow) follow
        from .op_monitor import finish_exchange
        env['result'], more = finish_exchange(result, files.window)
        env['warnings'] = env['warnings'] + more
    return env


# The harvest each op answers ok with ($harvest of its result): the others answer a plain result.
HARVEST_KINDS = {'monitor.sample': 'sample', 'monitor.exchange': 'exchange'}


def _result_why(m, op, params, env, files):
    """Why the radio host's envelope ENV of the harvested OP is not one this call can answer, or None. A harvest
    is decoded only for the op that has one; a capture's result is a fact about the file on this host, so it
    must be what this host wrote (FILES, the call's CaptureFiles): the file made and closed, its path and format
    the client's, its frames and bytes this host's own counts, and its report one a capture gives (the catalog's
    CaptureReport, its words the SDK's own: taken into ENV with the radio host's words cut). Every number of the
    answer, an error's too, is one a counter holds. A dry run answers no result and touches no file."""
    if not isinstance(env, dict):
        return 'the radio host answered %s with something that is not an envelope' % op
    result = env.get('result')
    kind = result.get('$harvest') if isinstance(result, dict) else None
    big = _number_why(env)
    if big is not None:
        return 'the radio host answered %s with %s, a number no counter holds' % (op, big)
    if env.get('ok') is not True:
        return None if kind is None else 'the radio host answered %s with an error that carries a harvest' % op
    # the client's dry_run as sent: an ok answer means the radio host took it, so it was a bool there and here
    if result is None and params['opts'].get('dry_run') is True:
        return None
    if kind != HARVEST_KINDS.get(op):
        from ._capture.session import quoted
        return 'the radio host answered %s with a result of another op (harvest %s)' % (op, quoted(kind))
    if op == 'monitor.exchange':
        why = _end_why(params, result, files)
        if why is not None:
            return 'the radio host answered monitor.exchange with an end no exchange gives (%s)' % why
        warnings = env.get('warnings')
        if not isinstance(warnings, list) or any(type(w) is not str for w in warnings):
            return 'the radio host answered monitor.exchange with warnings that are not a list of text'
        env['warnings'] = held_warnings(warnings)
        return None
    if op != 'monitor.capture':
        return None
    if not (files.begun and files.closed):
        return 'the radio host answered monitor.capture ok for a file it did not make and close here'
    wrote = {'path': files.path, 'format': files.format, 'frames_written': files.frames, 'bytes_written': files.size}
    if any(type(result.get(k)) is not type(v) or result.get(k) != v for k, v in wrote.items()):
        return ('the radio host answered monitor.capture with a file other than the one written here (%d frames, '
                '%d bytes)' % (files.frames, files.size))
    from . import _schema
    from ._capture import session
    errs = _schema.validate(result.get('capture'), m.schemas['CaptureReport'], m.schemas, '$.capture')
    try:
        if errs:
            raise session.BadTally(session.quoted(errs[0], 120))
        result['capture'] = session.checked_report(result['capture'])
    except session.BadTally as e:
        return 'the radio host answered monitor.capture with a report no capture gives (%s)' % e
    return None


U64 = 1 << 64
FREQ_MOST = (1 << 32) - 1     # a frequency of nl80211 is a u32 of MHz


# A number the radio host answers is held to what a counter or a reading holds: an integer of 64 bits (signed or
# not: -2**63 to 2**64 - 1) or a finite float. JSON carries any integer and Python decodes NaN and Infinity, so a
# larger one, which no kernel or op gives, is refused before anything counts with it.
def _number_why(value):
    """The first number in VALUE, a decoded answer of the radio host, that no counter holds (its words), or None."""
    left = [value]
    while left:
        v = left.pop()
        if isinstance(v, dict):
            left.extend(v.values())
        elif isinstance(v, list):
            left.extend(v)
        elif type(v) is int and not -(1 << 63) <= v < (1 << 64):
            return 'an integer of %d bits' % v.bit_length()
        elif type(v) is float and not math.isfinite(v):
            return repr(v)
    return None


def _own_ms(timeout_ms):
    """The call's own timeout_ms as this host waits for it: the default for one the radio host refuses."""
    return timeout_ms if type(timeout_ms) is int and timeout_ms > 0 else DEFAULT_TIMEOUT_MS


def _most_ms(params):
    """The longest an op of the call PARAMS can have run, in ms: what the relay waits for its answer."""
    return int(close_grace(_own_ms(params['opts'].get('timeout_ms'))) * 1000)


# The end of a harvested exchange, as monitor.exchange builds it on the radio host (op_monitor): how its send went
# (res) and how its window ended. The relay formats and returns these fields, so each is held to what the op gives
# before anything reads it: exact keys, flags that are true or false, counts that fit the call's own frames.
END_KEYS = frozenset(('$harvest', 'res', 'total', 'freq', 'radar', 'down', 'stopped', 'window_ms', 'cut_ms'))
END_RES_KEYS = frozenset(('sent', 'errors', 'first_errno', 'stopped_at_deadline'))
MAX_ERRNO = 4095        # an errno is 1 to 4095 (the kernel's MAX_ERRNO)


# The radio host's warnings of an exchange answer, held like its other words: text only, each cut at WARNING_MOST
# (marked) and at most WARNINGS_MOST of them. The SDK's own wording comes whole: the longest warning an exchange
# words on the radio host (an RTS before group frames sent with no_ack) runs under 300 characters with counts of
# 7 digits. The radio host's own words in them (a module's rtw_api, a kernel value this SDK does not know) are
# what is cut; one warning per unknown kernel value can be many, so the rest are counted in a last entry.
WARNING_MOST = 512
WARNINGS_MOST = 256


def held_warnings(warnings):
    """WARNINGS, a radio host's list of text, each cut at WARNING_MOST (marked), and when there are more than
    WARNINGS_MOST, the first WARNINGS_MOST - 1 and a last entry counting the rest. Holding twice gives what
    holding once gives."""
    from ._capture.frame import host_text
    held = [host_text(w, WARNING_MOST) for w in warnings[:WARNINGS_MOST]]
    if len(warnings) > WARNINGS_MOST:
        held[-1] = 'and %d more warnings of the radio host, not shown' % (len(warnings) - WARNINGS_MOST + 1)
    return held


def _whole(v, lo, hi):
    return type(v) is int and lo <= v <= hi


def _end_why(params, end, files):
    """Why END, a radio host's end of the exchange of the call PARAMS (FILES its CaptureFiles, the window open), is
    not one monitor.exchange gives, or None. It is held to the values the op ran on: the client's count and
    window_ms as the binder gave them (files.count, files.window_ms: ints), and the frames the window was opened
    on (the client's, or the pcap frames this host read; the window step takes none else)."""
    if set(end) != END_KEYS:
        return 'its fields are not the %d an exchange gives' % len(END_KEYS)
    res = end['res']
    if not isinstance(res, dict) or set(res) != END_RES_KEYS:
        return 'its res is not the %d fields a send gives' % len(END_RES_KEYS)
    if any(type(v) is not bool for v in (end['radar'], end['down'], end['stopped'], res['stopped_at_deadline'])):
        return 'radar, down, stopped or stopped_at_deadline is not true or false'
    frames = files.dot11 if files.dot11 is not None else files.sent_pcap
    total = end['total']
    if not (_whole(total, 0, U64 - 1) and total == files.count * len(frames)):
        return 'its total is not the call\'s count times its frames'
    sent, errors = res['sent'], res['errors']
    if not (_whole(sent, 0, total) and _whole(errors, 0, total - sent)):
        return 'its sent and errors are not counts of its total'
    if not (type(files.window.sent) is int and sent == files.window.sent):
        return 'its sent is not the count its window was opened with'
    if not (res['first_errno'] is None or _whole(res['first_errno'], 1, MAX_ERRNO)):
        return 'its first_errno is no errno'
    if not _whole(end['freq'], 1, FREQ_MOST):
        return 'its freq is no channel frequency'
    if not (type(end['window_ms']) is int and end['window_ms'] == files.window_ms):
        return 'its window_ms is not the call\'s own'
    if not (end['cut_ms'] is None if not end['stopped'] else _whole(end['cut_ms'], 0, _most_ms(params))):
        return 'its cut_ms is not one its window gives'
    return None


def call_files(m, op, params):
    """The CaptureFiles of the file op OP's call PARAMS (as this host sends them): every step is bound to the
    client's own arguments, never to a step's. They are taken as the radio host binds them: the args and options
    after the line's JSON round trip, through ops.bind_call with this host's catalog M (the hello proved the radio
    host runs the same SDK version and driver API, so the catalog of the same release): an explicit null is the
    param left out, a default filled in, a tuple a list. One call the radio host refuses before its op runs (an
    argument or option that does not pass) takes no step at all."""
    from ._capture import session
    try:
        wire = _jsonline.loads(json.dumps({'args': params['args'], 'opts': params['opts']}, separators=(',', ':'),
                                          default=encode), MAX_LINE_DEPTH)
        bound, checked = bind_call(m, op, m.methods[op], wire['args'], **wire['opts'])
    except Rtl8814auError as e:
        return session.CaptureFiles(barred='it answers %s: %s' % (e.code, session.quoted(e.message, 80)))
    # the line cannot carry them (too deep for its bound, or for the encoder's own limit): never sent to the radio host
    except (TypeError, ValueError, RecursionError):
        return session.CaptureFiles(barred='its arguments do not cross the line')
    dry = wire['opts']['dry_run']       # a bool here: a dry run takes no step but the pcap read
    if op == 'monitor.capture':
        # the file's format, header and bounds are the client's (the catalog's default when it gave none)
        return session.CaptureFiles(path=bound['path'], dry_run=dry, **dict(
            (name, bound[name]) for name in ('format', 'snaplen', 'ifname', 'max_frames', 'max_bytes')))
    if op == 'monitor.exchange':
        # the window keeps the client's max_answers (the catalog's default when it gave none), never a step's, and
        # tells frames apart by the client's own match rule and sent frames, never the step's: as the binder
        # checked them above, parsed once
        return session.CaptureFiles(pcap=bound['pcap'], rule=checked['rule'], dot11=checked['frames'],
                                    exchange=bound['max_answers'], dry_run=dry, count=bound['count'],
                                    window_ms=bound['window_ms'])
    return session.CaptureFiles(pcap=bound['pcap'], dry_run=dry)


# The parameters that name a file: an op that takes one makes or reads a file, which a resend would meet again
# (a capture's second run finds the file its first one made), whatever its safety class says about the radio.
FILE_PARAMS = ('path', 'pcap')


def _resendable(method):
    """Whether an op may be sent again on a fresh session after a drop: side-effect free by its safety class
    (read) and naming no file."""
    if method is None or method.get('x-safety') != 'read':
        return False
    return not any(p.get('name') in FILE_PARAMS for p in method.get('params', ()))


class Gone(Exception):
    """The session ended (or gave no answer in time) with a request in flight."""


class Late(Gone):
    """No answer in time: the session is discarded as a dropped one is, but the request may still be running
    there, so it is never resent."""


class Cut(Late):
    """A line to the endpoint was not all written before its deadline: part of it may be on the wire, so the
    session carries nothing more (a half-open session is never kept with it)."""


class Overlong(Late):
    """The endpoint sent a line longer than MAX_LINE_BYTES: the session is discarded, the request not resent."""


class Malformed(Late):
    """The endpoint sent a line nested or counted past what this host decodes: the session is discarded, the
    request not resent."""


class Unsent(Gone):
    """The retry of a dropped read was not sent: no fresh session in the call's time, or too little of it left."""


class Refused(Exception):
    """The endpoint answered a JSON-RPC error: the wire, not the op, failed."""


class Skew(Exception):
    """The radio host's SDK or catalog is not this one's."""


class Session(object):
    """One endpoint process (the ssh session): requests written one line each, answers read until the one with
    the request's id. A `file` request the endpoint makes in between (a step of the file of the capture in
    flight, params.call naming the request) is answered with on_file(params); any other gets an error."""

    def __init__(self, command):
        self.p = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0,
                                  start_new_session=True)
        # a write waits for room in select, never in the kernel: a radio host that stops reading holds a write
        # only until the call's deadline
        os.set_blocking(self.p.stdin.fileno(), False)
        self._buf = bytearray()
        self._scan = 0                  # how much of _buf is known to hold no newline
        self._id = 0

    def _send(self, msg, what, deadline):
        """Write MSG as one line, all of it, before DEADLINE (time.monotonic()): Cut when the endpoint does not
        take it in time (the line may then be cut on the wire: the session is dropped, as for a late answer),
        Gone when the session ended. A short write goes on with the rest of the line."""
        line = memoryview(json.dumps(msg, separators=(',', ':'), default=encode).encode('utf-8') + b'\n')
        try:
            fd = self.p.stdin.fileno()
            while line:
                left = deadline - time.monotonic()
                if left <= 0:
                    raise Cut('%s was not taken in time: the radio host stopped reading' % what)
                _, ready, _ = select.select([], [fd], [], left)
                if not ready:
                    continue
                try:
                    line = line[os.write(fd, line):]
                except BlockingIOError:
                    continue
        except (BrokenPipeError, ConnectionResetError, OSError, ValueError):
            raise Gone('the session ended before %s was written' % what)

    def request(self, method, params, timeout_s, on_file=None):
        deadline = time.monotonic() + timeout_s     # the request's own write is inside it too
        return self.answer(self.start(method, params, deadline), deadline, on_file)

    def start(self, method, params, deadline):
        """Write the request METHOD with PARAMS before DEADLINE; its id."""
        self._id += 1
        self._send({'jsonrpc': '2.0', 'id': self._id, 'method': method, 'params': params}, 'the request', deadline)
        return self._id

    def answer(self, mid, deadline, on_file=None):
        """The result of the request MID, read before DEADLINE (Late when none came: the request stays in
        flight, and a later answer() may still read it)."""
        while True:
            msg = self._next(deadline)
            if not isinstance(msg, dict):
                continue
            if 'method' in msg and 'id' in msg:
                step = msg.get('params')
                if (msg['method'] == 'file' and on_file is not None and isinstance(step, dict)
                        and step.get('call') == mid):
                    try:
                        result = on_file(step)
                    except Exception as e:
                        # whatever the step met, it is answered: the endpoint waits for this answer, and a step
                        # left unanswered would eat the next request as its own
                        result = {'error': {'errno': None, 'strerror': 'the relay could not take the file step: '
                                                                       '%s: %s' % (type(e).__name__, e)}}
                else:
                    result = {'error': {'errno': None, 'strerror': 'no %s request is open here' % msg['method']}}
                self._send({'jsonrpc': '2.0', 'id': msg['id'], 'result': result}, 'an answer', deadline)
                continue
            if msg.get('id') != mid:
                continue
            if 'error' in msg:
                from ._capture.session import quoted
                e = msg['error'] if isinstance(msg['error'], dict) else {}
                raise Refused('%s (%s)' % (quoted(e.get('message'), 200), quoted(e.get('code'))))
            return msg.get('result')

    def _next(self, deadline):
        fd = self.p.stdout.fileno()
        while True:
            at = self._buf.find(b'\n', self._scan)
            if at >= 0:
                line = bytes(self._buf[:at])
                del self._buf[:at + 1]
                self._scan = 0
                if line.count(b'[') + line.count(b'{') > MAX_LINE_CONTAINERS:
                    raise Malformed('more than %d objects and arrays' % MAX_LINE_CONTAINERS)
                if _jsonline.deeper_than(line, MAX_LINE_DEPTH):
                    raise Malformed('nested deeper than %d arrays and objects' % MAX_LINE_DEPTH)
                try:
                    return json.loads(line.decode('utf-8'))
                except (UnicodeDecodeError, ValueError):
                    return None         # a line that is not JSON (stray output of the far side) is passed over
            self._scan = len(self._buf)     # the next look starts where this one ended
            if len(self._buf) > MAX_LINE_BYTES:
                raise Overlong('a line longer than %d bytes' % MAX_LINE_BYTES)
            left = deadline - time.monotonic()
            if left <= 0:
                raise Late('no answer in time')
            ready, _, _ = select.select([fd], [], [], left)
            if not ready:
                continue
            chunk = os.read(fd, 1 << 16)
            if not chunk:
                raise Gone('the session ended')
            self._buf += chunk

    def close(self, grace):
        """Close the endpoint's stdin (it exits at its end, after the call in flight), wait up to GRACE seconds,
        then terminate and kill it: no process is left behind."""
        try:
            self.p.stdin.close()
        except OSError:
            pass
        try:
            self.p.wait(grace)
        except subprocess.TimeoutExpired:
            self.p.terminate()
            try:
                self.p.wait(2)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait()
        try:
            self.p.stdout.close()
        except OSError:
            pass


class _RemoteFiles(object):
    """The part of the transport the session prime reads directly (who controls an interface): listdir, on the
    radio host."""

    def __init__(self, caller):
        self._caller = caller

    def listdir(self, path):
        try:
            got = self._caller._request('listdir', {'path': path}, HELLO_SECONDS)
        except (Gone, Refused, Skew, OSError) as e:
            raise TransportError(None, 'the radio host could not list %s: %s' % (path, e))
        if isinstance(got, dict) and isinstance(got.get('error'), dict):
            raise TransportError(got['error'].get('errno'), str(got['error'].get('message')))
        return got.get('names') if isinstance(got, dict) else None


class RemoteCaller(object):
    """An ops.Caller whose ops run on the radio host: m and reg are this host's catalog and registry (the same as
    the radio host's, which every session's hello checks), call() sends the op over the session."""

    def __init__(self, command, manifest=None, registry=None):
        if manifest is None:
            from .manifest import load
            manifest = load()
        if registry is None:
            from .ops import REGISTRY
            registry = REGISTRY
        self.m = manifest
        self.reg = registry
        self.t = _RemoteFiles(self)
        self.command = list(command)
        self.session = None
        self._opening = None        # (a session, its hello's id, when its hello must be answered by)

    def open(self, deadline=None):
        """A session checked by its hello: the current one, or a new one whose hello is answered within
        HELLO_SECONDS of its start and before DEADLINE (time.monotonic()). A session whose hello the call's
        DEADLINE cut short is kept, half open, and the next call reads its hello (a slow radio host's endpoint
        start is never killed by a short call); one whose HELLO_SECONDS passed is closed. OSError when none can be
        started, it ends before its hello is answered or no hello came in time; Skew when the radio host's SDK or
        catalog is another."""
        if self.session is not None:
            return self.session
        from . import __version__
        now = time.monotonic()
        if self._opening is not None and self._opening[2] <= now:
            self._close_opening()
        if self._opening is None:
            s = Session(self.command)
            until = now + HELLO_SECONDS
            try:
                mid = s.start('hello', {}, until if deadline is None else min(until, deadline))
            except Gone as e:
                s.close(0)
                raise OSError('no hello from the endpoint: %s' % e)
            self._opening = (s, mid, until)
        s, mid, until = self._opening
        by = until if deadline is None else min(until, deadline)
        try:
            hello = s.answer(mid, by)
        except Late as e:
            # kept only when no answer came yet: a line this host did not get out whole (Cut), one too long
            # (Overlong) or not decodable (Malformed) leaves a session nothing more may cross
            if type(e) is Late and by < until:
                raise OSError('no hello from the endpoint within the call\'s time: the session is kept for the '
                              'next call')
            self._close_opening()
            raise OSError('no hello from the endpoint: %s' % e)
        except (Gone, Refused) as e:
            self._close_opening()
            raise OSError('no hello from the endpoint: %s' % e)
        self._opening = None
        there = (hello.get('sdk_version'), hello.get('api_id')) if isinstance(hello, dict) else (None, None)
        if there != (__version__, self.m.rtw_api):
            from ._capture.session import quoted
            s.close(0)
            raise Skew(SKEW % (quoted(there[0]), quoted(there[1]), __version__, self.m.rtw_api))
        self.session = s
        return s

    def _close_opening(self):
        opening, self._opening = self._opening, None
        if opening is not None:
            opening[0].close(0)

    def _drop(self):
        s, self.session = self.session, None
        if s is not None:
            s.close(0)

    def _harvest(self, op, params, wait):
        if op not in FILE_OPS:
            env = self._request('harvest', params, wait)
            why = _result_why(self.m, op, params, env, None)
            if why is None:
                from ._capture import session
                try:
                    return _finish(env, None, _most_ms(params))
                except session.BadRow as e:
                    why = 'the radio host sent a sampled frame the ring never delivers (%s)' % e
                except session.BadTally as e:
                    why = 'the radio host sent a sample no ring gives (%s)' % e
                except ArithmeticError as e:     # numbers the checks let through that still do not count
                    why = 'the radio host sent a sample whose numbers do not count (%s)' % type(e).__name__
            return self._refused(op, why)
        files = call_files(self.m, op, params)

        def take(step):
            # a step outside the call is refused before anything of it is decoded; a step of the call's own that
            # does not decode (a block that is not base64) is answered an error, as any failed step is
            refused = files.screen(step)
            if refused is not None:
                return refused
            try:
                step = decode_step(step)
            except Exception as e:
                return {'error': {'errno': None, 'strerror': 'the file step does not decode here: %s'
                                                             % type(e).__name__}}
            return files.answer(step)
        try:
            env = self._request('harvest', params, wait, take)
        except (Gone, Refused):
            if files.refused is None:
                raise
            env = None
        finally:
            files.abandon()     # a session that ended mid-capture leaves the file closed with what it holds
        result = env.get('result') if isinstance(env, dict) else None
        if (files.refused is None and isinstance(result, dict) and result.get('$harvest') == 'exchange'
                and files.window is None):
            files.refused = 'the radio host ended the exchange without opening its window: nothing was told apart'
        why = files.refused if files.refused is not None else _result_why(self.m, op, params, env, files)
        if why is not None:
            return self._refused(op, why)
        try:
            return _finish(env, files)
        except ArithmeticError as e:
            return self._refused(op, 'the radio host sent an answer whose numbers do not count (%s)'
                                 % type(e).__name__)

    def _refused(self, op, why):
        """A radio host that asked a step outside the call's own file, or answered what the call cannot have
        given, is not trusted for the call: whatever it answered, the call answers this, and its session is not
        used again."""
        self._drop()
        return self._envelope(op, 'permission', why,
                              hint='the relay takes from the radio host only what the call\'s own arguments allow; '
                                   'check what runs on the radio host')

    def _request(self, method, params, timeout_s, on_file=None):
        s = self.open()
        try:
            return s.request(method, params, timeout_s, on_file)
        except Gone:
            self._drop()
            raise

    def _envelope(self, op, code, message, retryable=False, hint=None):
        return error_envelope(self.m, op, Rtl8814auError(code, message, retryable=retryable, hint=hint))

    def call(self, op, args=None, *, dry_run=False, strict=True, timeout_ms=DEFAULT_TIMEOUT_MS, allow=()):
        params = {'op': op, 'args': {} if args is None else args,
                  'opts': {'dry_run': dry_run, 'strict': strict, 'timeout_ms': timeout_ms,
                           'allow': list(allow) if isinstance(allow, (list, tuple)) else allow}}
        # a timeout_ms the radio host refuses (ops.bind_call) sets only how long this host waits for that refusal;
        # a file op of such a call takes no step (call_files)
        own_ms = _own_ms(timeout_ms)
        # one deadline for the whole call: a new session's hello, the answer and the one retry all fit in it
        deadline = time.monotonic() + close_grace(own_ms)
        method = self.m.methods.get(op) if isinstance(op, str) else None
        tries = 2 if _resendable(method) else 1
        dropped = None
        for n in range(tries):
            try:
                if n:
                    # the retry: never while the first run may still be running there (up to its own timeout_ms
                    # after the drop was seen here), so it is sent only once that has passed, on a fresh session,
                    # and only if its own timeout_ms then still fits in the call; a fresh session with another
                    # catalog answers drift, as at the start
                    start = dropped + own_ms / 1000.0
                    if start + own_ms / 1000.0 > deadline:
                        raise Unsent('the first run may run until its own timeout_ms has passed, and the call\'s '
                                     'time has no room for a second run after it')
                    try:
                        self.open(deadline)
                    except OSError:
                        raise Unsent('no fresh session to the radio host could be opened within the call\'s time')
                    wait = start - time.monotonic()
                    if wait > 0:
                        time.sleep(wait)
                    if deadline - time.monotonic() < own_ms / 1000.0:
                        raise Unsent('less than its own timeout_ms of the call\'s time was left')
                else:
                    self.open(deadline)
                if op in HARVESTED:
                    return self._harvest(op, params, deadline - time.monotonic())
                env = self._request('call', params, deadline - time.monotonic())
                big = _number_why(env)          # the whole answer: an error's data too
                if big is not None:
                    return self._refused(op, 'the radio host answered %s with %s, a number no counter holds'
                                         % (op, big))
                return env
            except Late as e:
                # no answer in time is not a drop: the op may still be running there, so it is never resent
                why = (OVERLONG % (MAX_LINE_BYTES, op) if isinstance(e, Overlong)
                       else MALFORMED % (e, op) if isinstance(e, Malformed) else LATE % op)
                return self._envelope(op, 'unavailable', why, retryable=tries > 1,
                                      hint='read the state the op changes before you run it again; the next '
                                           'call opens a new session')
            except Skew as e:
                return self._envelope(op, 'drift', str(e), hint='the relay serves one catalog: the same SDK on '
                                                                 'both hosts')
            except OSError:
                return self._envelope(op, 'unavailable', UNREACHABLE, retryable=True,
                                      hint='check the ssh target and that rtl8814au is installed there')
            except Refused as e:
                return self._envelope(op, 'kernel', 'the radio host\'s endpoint refused the call: %s' % e)
            except Gone as e:
                if n + 1 < tries:
                    dropped = time.monotonic()
                    continue
                if isinstance(e, Unsent):
                    return self._envelope(op, 'unavailable', GONE_UNSENT % (op, e), retryable=True,
                                          hint='the next call opens a new session')
                if tries > 1:
                    return self._envelope(op, 'unavailable', GONE_READ % op, retryable=True,
                                          hint='the next call opens a new session')
                return self._envelope(op, 'unavailable', GONE % op,
                                      hint='read the state the op changes before you run it again; the next '
                                           'call opens a new session')
            except Exception as e:
                # an answer of a shape the op cannot have (a harvest missing its keys, values of the wrong type):
                # the session is not used again, and the call answers, never an internal error
                self._drop()
                return self._envelope(op, 'unavailable', UNTAKEN % (op, type(e).__name__),
                                      hint='read the state the op changes before you run it again; the next '
                                           'call opens a new session; check what runs on the radio host')

    def close(self, grace=CLOSE_WAIT_SECONDS):
        self._close_opening()       # a half-open session has no call in flight: it ends at once
        s, self.session = self.session, None
        if s is not None:
            s.close(grace)


def serve(command, inp, out, profile='core', timeout_ms=DEFAULT_TIMEOUT_MS, err=None):
    """The MCP server on the binary streams INP and OUT, its ops run by the endpoint COMMAND starts; 0, or 1
    when the radio host's catalog is another (the reason on ERR)."""
    from . import mcp
    err = err if err is not None else sys.stderr
    caller = RemoteCaller(command)
    try:
        caller.open()
    except Skew as e:
        err.write('rtl8814au mcp --remote: refused: %s\n' % e)
        return 1
    except OSError as e:
        err.write('rtl8814au mcp --remote: %s; each op answers unavailable until it is reachable\n' % e)
    try:
        return mcp.Server(caller, timeout_ms=timeout_ms, profile=profile).serve(inp, out)
    finally:
        caller.close(close_grace(timeout_ms))


def run(target, remote_python=DEFAULT_REMOTE_PYTHON, profile='core', timeout_ms=DEFAULT_TIMEOUT_MS):
    """The relay on this process's stdin and stdout, its ops run on TARGET (an ssh destination). File descriptor
    1 is the protocol's alone: anything else that writes there (print, a C extension) goes to stderr, and the
    endpoint's stderr comes to stderr too."""
    out = os.fdopen(os.dup(sys.stdout.fileno()), 'wb')
    sys.stdout.flush()
    os.dup2(sys.stderr.fileno(), sys.stdout.fileno())
    try:
        return serve(_seam(endpoint_command(target, remote_python)), sys.stdin.buffer, out, profile, timeout_ms)
    except KeyboardInterrupt:
        return 0
    finally:
        try:
            out.close()
        except OSError:
            pass
