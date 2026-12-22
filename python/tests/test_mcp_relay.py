# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MCP relay (python -m rtl8814au mcp --remote TARGET): a plain forwarder to one long-lived child
(`ssh -T ... python -m rtl8814au mcp`), byte for byte, in order; a request in flight when the child dies
gets a -32000 error with its own id and is never resent; the next request replays only the client's own
initialize (swallowed) to a new child. The child here is the real server (or a recorder) through the
RTL8814AU_RELAY_COMMAND seam, so these tests need no network and no kernel."""
import io
import json
import os
import signal
import subprocess
import sys
import threading
import time

import fake
import pytest

from rtl8814au import cli, mcp_relay, ops
from rtl8814au.manifest import load

M = load()
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
SRC = os.path.join(ROOT, 'python', 'src')

INIT = {'jsonrpc': '2.0', 'id': 0, 'method': 'initialize',
        'params': {'protocolVersion': '2025-06-18', 'capabilities': {},
                   'clientInfo': {'name': 'relay-test', 'version': '0'}}}
INITED = {'jsonrpc': '2.0', 'method': 'notifications/initialized'}


def req(i, method, params=None):
    m = {'jsonrpc': '2.0', 'id': i, 'method': method}
    if params is not None:
        m['params'] = params
    return m


def call(name, arguments=None, i=1):
    p = {'name': name}
    if arguments is not None:
        p['arguments'] = arguments
    return req(i, 'tools/call', p)


# The child the relay spawns in these tests is named by RTL8814AU_RELAY_COMMAND (a JSON list, the whole
# command line). The real server, so the answers are the server's own bytes:
SERVER = [sys.executable, '-m', 'rtl8814au', 'mcp', '--profile', 'full']

# A wrapper that records its pid (one line per spawn, so the test can stop or kill the real child and
# count respawns) and execs the real server in place.
WRAPPER = '''import os, sys
with open(os.environ['RELAY_TEST_PIDS'], 'a') as f:
    f.write('%d\\n' % os.getpid())
os.execv(sys.executable, [sys.executable, '-m', 'rtl8814au', 'mcp', '--profile', 'full'])
'''

# A stand-in child that logs every line it reads (one RUN marker per spawn) and answers each request
# with its number in this process: it proves what the relay forwards to a child, and what it swallows.
RECORDER = '''import json, sys
n = 0
out = sys.stdout
rec = open(__import__('os').environ['RELAY_TEST_RECORD'], 'a')
rec.write('RUN %d\\n' % __import__('os').getpid())
rec.flush()
for line in sys.stdin:
    rec.write(line)
    rec.flush()
    try:
        msg = json.loads(line)
    except ValueError:
        continue
    if isinstance(msg, dict) and 'id' in msg and 'method' in msg:
        n += 1
        out.write(json.dumps({'jsonrpc': '2.0', 'id': msg['id'], 'result': {'n': n}}) + '\\n')
        out.flush()
'''


def wait_dead(pid, timeout=15):
    """The process is gone, and a moment for the relay's reader thread to notice the pipe closed."""
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            break
        time.sleep(0.02)
    time.sleep(0.3)


# A child that answers every request at once except tools/call, which it sits on for 30 s: it lets a test
# close the client stdin while a request is genuinely in flight.
HANGER = '''import json, sys, time
for line in sys.stdin:
    try:
        msg = json.loads(line)
    except ValueError:
        continue
    if isinstance(msg, dict) and 'id' in msg and 'method' in msg:
        if msg.get('method') == 'tools/call':
            time.sleep(30)
        sys.stdout.write(json.dumps({'jsonrpc': '2.0', 'id': msg['id'], 'result': {'done': msg['id']}}) + '\\n')
        sys.stdout.flush()
'''

# A child like the one behind the live proof: a tools/call that answers at ~5.5 s (longer than the 5 s floor,
# inside the grace of a small --timeout-ms), the rest answered at once.
SLOW = HANGER.replace('time.sleep(30)', 'time.sleep(5.5)')


def env_for(**extra):
    return dict(os.environ, PYTHONPATH=SRC, PYTHONDONTWRITEBYTECODE='1', **extra)


class Relay(object):
    """The relay as a process: python -m rtl8814au mcp --remote TARGET, whose child is COMMAND."""

    def __init__(self, command, extra_env=None, argv=('--remote', 'user@radio.example')):
        env = env_for(RTL8814AU_RELAY_COMMAND=json.dumps(command))
        env.update(extra_env or {})
        self.p = subprocess.Popen([sys.executable, '-m', 'rtl8814au', 'mcp'] + list(argv),
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  env=env, cwd=ROOT)

    def send(self, msg):
        line = msg if isinstance(msg, bytes) else json.dumps(msg).encode()
        self.p.stdin.write(line + b'\n')
        self.p.stdin.flush()

    def line(self, timeout=60):
        """The next stdout line; fails instead of hanging when none comes."""
        box = {}
        t = threading.Thread(target=lambda: box.setdefault('line', self.p.stdout.readline()), daemon=True)
        t.start()
        t.join(timeout)
        assert box.get('line'), 'no line from the relay within %ds' % timeout
        return box['line']

    def pids(self, path):
        with open(path) as f:
            return [int(x) for x in f.read().split()]

    def wait_file(self, path, timeout=30):
        t0 = time.time()
        while time.time() - t0 < timeout:
            if os.path.exists(path):
                return path
            time.sleep(0.05)
        raise AssertionError('no %s within %ds' % (path, timeout))

    def close(self, timeout=15):
        """Close the client stdin; the relay's exit code."""
        try:
            self.p.stdin.close()
        except OSError:
            pass
        try:
            return self.p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait()
            raise AssertionError('the relay did not exit within %ds' % timeout)

    def kill(self):
        self.p.kill()
        self.p.wait()
        self.p.stdout.close()
        self.p.stderr.close()


def direct(lines):
    """The same lines sent straight to the server process: the raw stdout bytes (the relay's yardstick)."""
    p = subprocess.run([sys.executable, '-m', 'rtl8814au'] + SERVER[3:],
                       input=b''.join((x if isinstance(x, bytes) else json.dumps(x).encode()) + b'\n'
                                      for x in lines),
                       capture_output=True, env=env_for(), cwd=ROOT, timeout=120)
    assert p.returncode == 0, p.stderr
    return p.stdout


# forwarding


def test_initialize_tools_list_and_a_call_come_back_byte_for_byte_as_from_the_server_itself():
    lines = [INIT, INITED, req(1, 'tools/list'), call('rtl8814au_driver_identity', i=2)]
    r = Relay(SERVER)
    try:
        for m in lines:
            r.send(m)
        out = b''.join(r.line() for _ in range(3))  # the notification answers nothing
        assert r.close() == 0
        assert out == direct(lines)
        ids = [json.loads(x)['id'] for x in out.splitlines()]
        assert ids == [0, 1, 2]  # the initialize, the list, the call: none invented, none reordered
    finally:
        r.kill()


def test_the_prompts_pass_the_relay_byte_for_byte():
    # the relay judges no method: prompts/list and prompts/get reach the server and come back unchanged
    lines = [INIT, INITED, req(1, 'prompts/list'), req(2, 'prompts/get', {'name': 'start-session'})]
    r = Relay(SERVER)
    try:
        for m in lines:
            r.send(m)
        out = b''.join(r.line() for _ in range(3))
        assert r.close() == 0
        assert out == direct(lines)
        assert [json.loads(x)['id'] for x in out.splitlines()] == [0, 1, 2]
        assert 'result' in json.loads(out.splitlines()[2])
    finally:
        r.kill()


def test_a_notification_is_forwarded_and_no_answer_is_invented():
    r = Relay(SERVER)
    try:
        r.send(INIT)
        assert json.loads(r.line())['id'] == 0
        r.send(INITED)
        r.send(req('x', 'ping'))  # a string id, forwarded unchanged
        reply = json.loads(r.line())
        assert reply['id'] == 'x' and reply['result'] == {}
        assert r.close() == 0
    finally:
        r.kill()


def test_a_batch_is_answered_unchanged():
    batch = json.dumps([req(1, 'ping'), req(2, 'ping')])
    r = Relay(SERVER)
    try:
        r.send(INIT)
        r.line()
        r.send(batch.encode())
        assert r.line() == direct([INIT, batch.encode()]).splitlines(keepends=True)[1]
        assert r.close() == 0
        rest = [json.loads(x) for x in r.p.stdout.read().splitlines()]
        # the server rejects the batch with one id-null error, so the batch's ids are still in flight when the
        # connection ends: the relay owes each of them its answer, as it does for any abandoned request
        assert [(x['id'], x['error']['code']) for x in rest] == [(1, -32000), (2, -32000)]
    finally:
        r.kill()


# the child dying


def stoppable_child(tmp_path):
    script = tmp_path / 'child.py'
    script.write_text(WRAPPER)
    pids = tmp_path / 'pids'
    return [sys.executable, str(script)], str(pids)


def test_a_request_in_flight_when_the_child_dies_gets_the_error_and_is_never_resent(tmp_path):
    command, pids = stoppable_child(tmp_path)
    r = Relay(command, {'RELAY_TEST_PIDS': pids})
    try:
        r.send(INIT)
        assert json.loads(r.line())['id'] == 0
        (pid,) = r.pids(r.wait_file(pids))
        os.kill(pid, signal.SIGSTOP)  # the child is alive and stopped: the next call is in flight for sure
        r.send(call('rtl8814au_driver_identity', i=7))
        time.sleep(0.3)
        os.kill(pid, signal.SIGKILL)
        err = json.loads(r.line())
        assert err['jsonrpc'] == '2.0' and err['id'] == 7 and 'result' not in err
        assert err['error']['code'] == -32000
        assert err['error']['message'] == 'the radio host connection ended; the request may or may not have run'
        assert err['error']['data'] == {'retryable': False}
        assert r.pids(pids) == [pid]  # nothing resent: no new child until the next request
    finally:
        r.kill()


def test_the_next_request_after_the_kill_starts_a_new_child_and_is_answered(tmp_path):
    command, pids = stoppable_child(tmp_path)
    r = Relay(command, {'RELAY_TEST_PIDS': pids})
    try:
        r.send(INIT)
        assert json.loads(r.line())['id'] == 0
        (pid,) = r.pids(r.wait_file(pids))
        os.kill(pid, signal.SIGKILL)
        wait_dead(pid)
        r.send(call('rtl8814au_manifest_get', i=8))
        reply = json.loads(r.line())
        assert reply['id'] == 8 and 'error' not in reply
        env = json.loads(reply['result']['content'][0]['text'])
        assert env['ok'] is True and env['result']['rtw_api'] == M.rtw_api  # answered by the new child
        assert len(r.pids(pids)) == 2  # the new child, started by this request
    finally:
        r.kill()


def runs_of(path, need=2, timeout=30):
    """The recorder log split per child process: [{'pid': int, 'lines': [bytes]}], at least NEED runs."""
    t0 = time.time()
    while True:
        try:
            with open(path) as f:
                text = f.read()
        except OSError:
            text = ''
        runs, cur = [], None
        for line in text.splitlines(keepends=True):
            if line.startswith('RUN '):
                cur = {'pid': int(line[4:]), 'lines': []}
                runs.append(cur)
            elif cur is not None:
                cur['lines'].append(line)
        if len(runs) >= need or time.time() - t0 > timeout:
            return runs
        time.sleep(0.05)


def test_the_replay_to_a_new_child_is_the_clients_initialize_once_and_its_answer_is_swallowed(tmp_path):
    script = tmp_path / 'recorder.py'
    script.write_text(RECORDER)
    record = str(tmp_path / 'record')
    r = Relay([sys.executable, str(script)], {'RELAY_TEST_RECORD': record})
    try:
        r.send(INIT)
        assert json.loads(r.line())['result'] == {'n': 1}
        r.send(INITED)
        r.send(req(1, 'ping'))
        assert json.loads(r.line())['result'] == {'n': 2}
        first = runs_of(record, need=1)
        os.kill(first[0]['pid'], signal.SIGKILL)
        wait_dead(first[0]['pid'])
        r.send(req(2, 'ping'))
        reply = json.loads(r.line())  # the child answers its replayed initialize n=1: swallowed
        assert reply == {'jsonrpc': '2.0', 'id': 2, 'result': {'n': 2}}  # ping is child 2's second request
        assert r.close() == 0
        runs = runs_of(record)
        assert len(runs) == 2 and runs[0]['pid'] != runs[1]['pid']
        assert [json.loads(x)['method'] for x in runs[1]['lines']] == \
            ['initialize', 'notifications/initialized', 'ping']  # replayed once, in order, then the request
        assert runs[1]['lines'][0] == json.dumps(INIT) + '\n'  # the client's own line, unchanged
    finally:
        r.kill()


def test_a_request_still_running_at_the_close_gets_the_error_after_the_grace(tmp_path):
    """Client stdin closes while the child is still working: the grace (timeout_ms/1000 + 5 s, here 1000 ms
    so 6 s) ends in a terminate, and the abandoned request must still get its -32000 answer, not silence."""
    script = tmp_path / 'hanger.py'
    script.write_text(HANGER)
    r = Relay([sys.executable, str(script)],
              argv=('--remote', 'user@radio.example', '--timeout-ms', '1000'))
    try:
        r.send(INIT)
        assert json.loads(r.line())['result'] == {'done': 0}
        r.send(call('rtl8814au_driver_identity', i=5))  # the hanger sleeps 30 s on this one: never answers
        t0 = time.time()
        assert r.close(timeout=20) == 0
        err = json.loads(r.line())  # what the relay owes the request it abandoned
        assert err['jsonrpc'] == '2.0' and err['id'] == 5 and 'result' not in err
        assert err['error']['code'] == -32000
        assert err['error']['message'] == 'the radio host connection ended; the request may or may not have run'
        assert err['error']['data'] == {'retryable': False}
        assert 5.5 <= time.time() - t0 < 12  # terminated after the 6 s grace of --timeout-ms 1000, not before
    finally:
        r.kill()


def test_a_client_that_closes_at_once_still_gets_an_answer_the_server_gives_inside_its_timeout(tmp_path):
    """The live-proof case: the op answers at ~5.5 s. A fixed 5 s close grace would terminate the child and
    answer the request with -32000; the grace that follows the op's own timeout (1000 ms here, so 6 s) lets
    the real answer through even though the client closed its stdin at once."""
    script = tmp_path / 'slow.py'
    script.write_text(SLOW)
    r = Relay([sys.executable, str(script)],
              argv=('--remote', 'user@radio.example', '--timeout-ms', '1000'))
    try:
        r.send(INIT)
        r.send(call('rtl8814au_driver_identity', i=6))
        t0 = time.time()
        assert r.close(timeout=20) == 0
        got = [json.loads(x) for x in r.p.stdout.read().splitlines()]
        assert [x['id'] for x in got] == [0, 6]  # nothing lost, nothing turned into an error
        assert got[1]['result'] == {'done': 6} and 'error' not in got[1]
        assert time.time() - t0 < 12
    finally:
        r.kill()


def test_a_child_that_cannot_start_answers_unreachable_for_that_request():
    r = Relay(['/nonexistent-radio-host-command'])
    try:
        r.send(INIT)
        err = json.loads(r.line())
        assert err['jsonrpc'] == '2.0' and err['id'] == 0 and 'result' not in err
        assert err['error']['code'] == -32000
        assert err['error']['message'] == 'the radio host is unreachable'
        assert err['error']['data'] == {'retryable': False}
        r.send(req(3, 'ping'))  # still cannot start: the same answer, this request's id
        err = json.loads(r.line())
        assert err['id'] == 3 and err['error']['message'] == 'the radio host is unreachable'
        assert r.close() == 0
    finally:
        r.kill()


def test_the_client_stdin_closing_exits_zero_and_leaves_no_child(tmp_path):
    command, pids = stoppable_child(tmp_path)
    r = Relay(command, {'RELAY_TEST_PIDS': pids})
    try:
        r.send(INIT)
        assert json.loads(r.line())['id'] == 0
        (pid,) = r.pids(r.wait_file(pids))
        assert r.close(timeout=6) == 0
        t0 = time.time()
        while True:
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                break
            assert time.time() - t0 < 6, 'the child survived the relay'
            time.sleep(0.05)
    finally:
        r.kill()


def test_everything_the_child_answered_reaches_the_client_before_the_relay_exits(tmp_path):
    """The live-proof pattern: a client that pipes all its lines and goes (printf ... | relay). Closing the
    client stdin must not swallow answers the child already produced: the relay drains them, then exits 0."""
    r = Relay(SERVER)
    try:
        r.send(INIT)
        r.send(INITED)
        r.send(call('rtl8814au_manifest_get', i=1))
        assert r.close(timeout=15) == 0
        rest = r.p.stdout.read()  # what still arrives after the stdin close: the rest of the answers
    finally:
        r.kill()
    ids = [json.loads(x)['id'] for x in rest.splitlines()]
    assert 0 in ids and 1 in ids  # the initialize and the call, both delivered before the exit
    assert ids == [0, 1]  # in order, nothing invented


# the command line


@pytest.mark.parametrize('argv', [['mcp', '--remote-python', '/usr/bin/python3'],  # --remote-python alone
                                  ['mcp', '--remote'], ['mcp', '--remote', ''],
                                  ['mcp', '--remote', '-oProxyCommand=touch /tmp/x'],  # ssh would eat it
                                  ['mcp', '--remote', 'user@radio.example', '--nope'],
                                  ['mcp', '--remote', 'user@radio.example', '--profile', 'nope'],
                                  ['mcp', '--remote', 'user@radio.example', '--timeout-ms', '0']])
def test_the_relay_options_are_refused_when_the_combination_is_bad(argv):
    out = io.StringIO()
    assert cli.main(argv, caller=ops.Caller(M, ops.REGISTRY, fake.FakeTransport()), stdout=out) == 2
    assert json.loads(out.getvalue())['error']['code'] == 'invalid_argument'


def test_the_child_command_is_the_briefs_ssh_command_line_with_the_options_passed_through():
    assert mcp_relay.child_command('user@radio.example', '/usr/bin/python3', 'full', 40000) == [
        'ssh', '-T', '-o', 'BatchMode=yes', '-o', 'ServerAliveInterval=15', '-o', 'ServerAliveCountMax=4',
        'user@radio.example', '/usr/bin/python3', '-m', 'rtl8814au', 'mcp',
        '--profile', 'full', '--timeout-ms', '40000']
    assert mcp_relay.DEFAULT_REMOTE_PYTHON == 'python3'


def test_the_child_command_quotes_every_remote_word_so_the_remote_shell_passes_it_literally():
    cmd = mcp_relay.child_command('user@radio.example', '/opt/my py/python3', 'core', 30000)
    assert cmd[:9] == ['ssh', '-T', '-o', 'BatchMode=yes', '-o', 'ServerAliveInterval=15',
                       '-o', 'ServerAliveCountMax=4', 'user@radio.example']  # ssh parses the target itself
    assert cmd[9] == "'/opt/my py/python3'"  # one word to the remote shell, spaces and all
    assert cmd[10:] == ['-m', 'rtl8814au', 'mcp', '--profile', 'core', '--timeout-ms', '30000']  # plain: plain
    quoted = mcp_relay.child_command('user@radio.example', "/bin/sh;rm -rf'/tmp", 'core', 30000)[9]
    import shlex
    assert shlex.split(quoted) == ["/bin/sh;rm -rf'/tmp"]  # shell characters, still one literal word


def test_the_close_grace_follows_the_op_timeout_with_the_five_second_floor():
    # the server bounds every op by timeout_ms, so a request in flight at the close can still be answered
    # within timeout_ms/1000 + 5 s; 5 s (CLOSE_WAIT_SECONDS) is the floor when timeout_ms says less
    assert mcp_relay.close_grace(30000) == 35
    assert mcp_relay.close_grace(1000) == 6
    assert mcp_relay.close_grace(0) == mcp_relay.CLOSE_WAIT_SECONDS


# the radio-host endpoint: python -m rtl8814au serve (line-delimited JSON-RPC 2.0, one object per line)


def endpoint_lines(lines, caller=None):
    """LINES (dicts or raw bytes) through an Endpoint over CALLER (a fake by default): its exit code, the
    answers it wrote, parsed, and the raw bytes."""
    from rtl8814au import serve
    caller = caller or ops.Caller(M, ops.REGISTRY, fake.FakeTransport())
    out = io.BytesIO()
    inp = io.BytesIO(b''.join((x if isinstance(x, bytes) else json.dumps(x).encode()) + b'\n' for x in lines))
    code = serve.Endpoint(caller, out).serve(inp)
    raw = out.getvalue()
    assert raw.endswith(b'\n') or not raw
    return code, [json.loads(x) for x in raw.splitlines()], raw


def test_the_endpoint_hello_names_the_sdk_the_catalog_and_the_loaded_module():
    from rtl8814au import __version__
    code, answers, _ = endpoint_lines([req(1, 'hello', {})])
    assert code == 0
    r = answers[0]['result']
    assert answers[0]['id'] == 1 and answers[0]['jsonrpc'] == '2.0'
    assert sorted(r) == ['api_id', 'python', 'rtw_api', 'sdk_version']
    assert r['sdk_version'] == __version__ and r['api_id'] == M.rtw_api
    assert r['rtw_api'] == M.rtw_api  # the fake world's module is a build of this tree
    assert r['python'] == '%d.%d.%d' % sys.version_info[:3]
    _, answers, _ = endpoint_lines([req(2, 'hello', {})], ops.Caller(M, ops.REGISTRY, fake.FakeTransport(
        fake.world(rtw_api=None))))
    assert answers[0]['result']['rtw_api'] is None  # a module that reports none


def test_the_endpoint_call_answers_the_local_callers_envelope_unchanged():
    want = ops.Caller(M, ops.REGISTRY, fake.FakeTransport()).call('iface.list', {}, timeout_ms=5000)
    _, answers, raw = endpoint_lines([req(3, 'call', {'op': 'iface.list', 'args': {}, 'opts': {'timeout_ms': 5000}})])
    assert answers[0]['result'] == want
    assert raw == json.dumps({'jsonrpc': '2.0', 'id': 3, 'result': want}, separators=(',', ':')).encode() + b'\n'
    # an op's failure is an Envelope inside a result, never a JSON-RPC error
    _, answers, _ = endpoint_lines([req(4, 'call', {'op': 'iface.info', 'args': {'ifname': 'nope0'}})])
    assert 'error' not in answers[0] and answers[0]['result']['ok'] is False
    # every keyword option of the local caller passes by its own name
    _, answers, _ = endpoint_lines([req(5, 'call', {'op': 'iface.list', 'args': {},
                                                    'opts': {'dry_run': False, 'strict': True, 'timeout_ms': 900,
                                                             'allow': []}})])
    assert answers[0]['result']['ok'] is True


@pytest.mark.parametrize('line,code', [
    (b'{not json', -32700),
    (json.dumps(req(1, 'nope', {})).encode(), -32601),
    (json.dumps(req(1, 'call', {'args': {}})).encode(), -32602),                       # no op
    (json.dumps(req(1, 'call', {'op': 'iface.list', 'opts': {'bogus': 1}})).encode(), -32602),
    (json.dumps(req(1, 'call', {'op': 'iface.list', 'args': []})).encode(), -32602),
    (json.dumps([req(1, 'hello', {})]).encode(), -32600),                              # a batch
])
def test_a_transport_level_failure_is_a_jsonrpc_error_object(line, code):
    _, answers, _ = endpoint_lines([line])
    assert answers[0]['error']['code'] == code and 'result' not in answers[0]


def test_the_endpoint_answers_in_order_and_exits_zero_at_eof_after_the_last_call():
    code, answers, _ = endpoint_lines([req(1, 'hello', {}), {'jsonrpc': '2.0', 'method': 'note'},
                                       req(2, 'call', {'op': 'iface.list'})])
    assert code == 0 and [a['id'] for a in answers] == [1, 2]  # a notification gets no answer


def test_the_endpoint_runs_as_python_m_rtl8814au_serve_and_ends_at_eof():
    p = subprocess.run([sys.executable, '-m', 'rtl8814au', 'serve'], input=b'', capture_output=True,
                       env=env_for(), cwd=ROOT, timeout=60)
    assert p.returncode == 0 and p.stdout == b''
