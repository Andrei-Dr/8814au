# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MCP relay (python -m rtl8814au mcp --remote TARGET) and its radio-host endpoint (python -m rtl8814au
serve). The relay runs the MCP server itself and sends each op over one ssh session to the endpoint: tools,
resources, prompts and every envelope are byte for byte the direct server's; a session that drops with a write
in flight answers outcome unknown and never resends it; a read is retried once on a fresh session; a radio host
with another catalog is refused naming both. The endpoint here is a process over the fake kernel, so these
tests need no network and no kernel."""
import base64
import io
import json
import os
import select
import signal
import subprocess
import sys
import threading
import time

import fake
import pytest

from rtl8814au import cli, export, mcp, mcp_relay, ops, serve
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




# The radio-host endpoint in these tests: `python -m rtl8814au serve`'s Endpoint over the fake kernel, in its own
# process, so every op crosses the real line codec. The environment steers it: RELAY_TEST_RECORD logs every line
# it reads (one RUN line per start), RELAY_TEST_DIE_ON names ops whose call makes it exit without an answer
# (an ssh drop with the op in flight; with RELAY_TEST_DIE_ONCE, a file, only the first time), RELAY_TEST_API_ID
# replaces the catalog identity its hello answers (a radio host with another SDK).
FAKE_ENDPOINT = '''import json, os, sys, time
sys.path.insert(0, %r)
if os.environ.get('RELAY_TEST_FROZEN'):
    time.monotonic = lambda: 1000.0
import fake
from rtl8814au import ops, serve
from rtl8814au.manifest import load
rec = os.environ.get('RELAY_TEST_RECORD')
die_on = os.environ.get('RELAY_TEST_DIE_ON', '').split(',')
once = os.environ.get('RELAY_TEST_DIE_ONCE')
slow_on = os.environ.get('RELAY_TEST_SLOW_ON', '').split(',')     # these ops answer late
slow_hello = os.environ.get('RELAY_TEST_SLOW_HELLO')              # a hello is late once this file exists
api = os.environ.get('RELAY_TEST_API_ID')
no_open = os.environ.get('RELAY_TEST_NO_OPEN')
if no_open:
    import builtins, io
    real_open = builtins.open
    def guarded(file, *a, **kw):
        if isinstance(file, str) and file.startswith(no_open):
            raise AssertionError('the radio host opened ' + file)
        return real_open(file, *a, **kw)
    builtins.open = io.open = guarded
if rec:
    with open(rec, 'a') as f:
        f.write('RUN\\n')

class E(serve.Endpoint):
    def handle(self, line):
        msg = json.loads(line)
        if rec:
            with open(rec, 'a') as f:
                f.write(line.decode())
        if msg.get('method') in ('call', 'harvest') and msg['params'].get('op') in slow_on:
            time.sleep(float(os.environ.get('RELAY_TEST_SLOW_SECONDS', '3')))
        if msg.get('method') == 'hello' and slow_hello and os.path.exists(slow_hello):
            time.sleep(float(os.environ.get('RELAY_TEST_SLOW_HELLO_SECONDS', '3')))
        if msg.get('method') in ('call', 'harvest') and msg['params'].get('op') in die_on:
            if not once or not os.path.exists(once):
                if once:
                    open(once, 'w').close()
                os._exit(3)
        r = serve.Endpoint.handle(self, line)
        if api and msg.get('method') == 'hello':
            r['result']['api_id'] = api
        return r

out = os.fdopen(os.dup(1), 'wb')
os.dup2(2, 1)
sys.exit(E(ops.Caller(load(), ops.REGISTRY, fake.FakeTransport()), out).serve(sys.stdin.buffer))
''' % os.path.dirname(os.path.abspath(__file__))
ENDPOINT = [sys.executable, '-c', FAKE_ENDPOINT]
WRITE_ARGS = {'ifname': 'wlan0', 'enabled': False}  # iface.set_power_save, a write (reversible)


def env_for(**extra):
    return dict(os.environ, PYTHONPATH=SRC, PYTHONDONTWRITEBYTECODE='1', **extra)


@pytest.fixture
def child_env(monkeypatch):
    """The endpoint processes the relay spawns in this test process find the source tree."""
    monkeypatch.setenv('PYTHONPATH', SRC)
    monkeypatch.setenv('PYTHONDONTWRITEBYTECODE', '1')
    return monkeypatch


def wire(lines):
    return io.BytesIO(b''.join((x if isinstance(x, bytes) else json.dumps(x).encode()) + b'\n' for x in lines))


def relay_bytes(lines, profile='full', timeout_ms=30000, command=ENDPOINT):
    """LINES through the relay (the MCP server here, its ops on an endpoint process): the exit code and the
    raw stdout bytes."""
    out = io.BytesIO()
    err = io.StringIO()
    code = mcp_relay.serve(command, wire(lines), out, profile=profile, timeout_ms=timeout_ms, err=err)
    return code, out.getvalue(), err.getvalue()


def direct_bytes(lines, profile='full', timeout_ms=30000):
    """The same LINES to the server running the ops itself, over a fresh fake: the yardstick."""
    out = io.BytesIO()
    server = mcp.Server(ops.Caller(M, ops.REGISTRY, fake.FakeTransport()), timeout_ms=timeout_ms, profile=profile)
    assert server.serve(wire(lines), out) == 0
    return out.getvalue()


def answers(raw):
    return [json.loads(x) for x in raw.splitlines()]


def records(path):
    """What the endpoint processes read, from RELAY_TEST_RECORD: runs and the ops of their calls."""
    with open(path) as f:
        rows = f.read().splitlines()
    return [('RUN' if r == 'RUN' else json.loads(r).get('params', {}).get('op') or json.loads(r)['method'])
            for r in rows]


def test_initialize_tools_list_and_a_call_come_back_byte_for_byte_as_from_the_direct_server(child_env):
    lines = [INIT, INITED, req(1, 'tools/list'), call('rtl8814au_driver_identity', i=2)]
    code, got, _ = relay_bytes(lines)
    assert code == 0
    assert got == direct_bytes(lines)


def every_line(path):
    """Every request a client can make of the full profile: the lists, every resource and template (the skill
    files, the op list, a search), both prompts, and a tools/call of every op of the catalog with each of its
    examples' arguments (a path argument named PATH, so both modes write the same file name), then the
    meta-tools. One session, in this order."""
    out = [INIT, INITED, req(1, 'tools/list'), req(2, 'resources/list'), req(3, 'resources/templates/list'),
           req(4, 'prompts/list'), req(5, 'prompts/get', {'name': 'start-session'}),
           req(6, 'prompts/get', {'name': 'handoff', 'arguments': {'note': 'n'}})]
    uris = [r['uri'] for r in mcp.SkillSource.default().resources()] + [mcp.OPS_URI, mcp.SEARCH_URI + '?q=scan']
    out += [req(10 + n, 'resources/read', {'uri': u}) for n, u in enumerate(uris)]
    i = 100
    for name, method in M.methods.items():
        for ex in method['examples']:
            args = dict((p['name'], p['value']) for p in ex['params'])
            if 'path' in args:
                args['path'] = path
            out.append(call(export.tool_name(name), args, i=i))
            i += 1
    out += [call('rtl8814au_find', {'q': 'channel'}, i=i), call('rtl8814au_describe', {'op': 'iface.list'}, i=i + 1),
            call('rtl8814au_do', {'op': 'iface.list', 'args': {}}, i=i + 2)]
    # malformed calls: the caller judges them in both modes, so their refusals are the same bytes too
    out += [call('rtl8814au_do', {'op': 'iface.list', 'args': ['x']}, i=i + 3),
            call('rtl8814au_iface_list', {'timeout_ms': 0}, i=i + 4),
            call('rtl8814au_iface_set_power_save', dict(WRITE_ARGS, allow=['nope']), i=i + 5),
            call('rtl8814au_do', {'op': 'no.such_op', 'args': {}}, i=i + 6)]
    return out


def test_every_answer_of_every_op_and_resource_is_byte_for_byte_the_direct_servers(child_env, tmp_path):
    child_env.setenv('RELAY_TEST_FROZEN', '1')
    child_env.setattr(time, 'monotonic', lambda: 1000.0)  # the time left of a call names no clock in either mode
    path = str(tmp_path / 'cap.pcapng')
    lines = every_line(path)
    want = direct_bytes(lines)
    if os.path.exists(path):
        os.unlink(path)  # the direct capture's file: the relay's capture makes its own
    code, got, err = relay_bytes(lines)
    assert code == 0, err
    for w, g in zip(want.splitlines(), got.splitlines()):
        assert g == w
    assert got == want
    assert len(answers(got)) == len(lines) - 1  # every request answered, the notification not


def sample_script(fk):
    """Frames for a sample: decodable ones with and without a signal field, one cut, two that cannot be
    followed, over two blocks."""
    ofdm = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
    body = bytes.fromhex('80000000' 'ffffffffffff' '020000000002' '020000000002' '0000') + bytes(16)
    bare = bytes.fromhex('00000800' '00000000')  # a header that names no field: no signal

    def first():
        for i in range(4):
            fk.deliver(ofdm[:14] + bytes([200 + i]) + ofdm[15:] + body, sec=1765238400, nsec=i)
        fk.deliver(ofdm, len(ofdm) + len(body), sec=1765238400, nsec=7)            # cut
        fk.tick()

    def second():
        fk.deliver(b'\x01' + ofdm[1:], 58, sec=1765238401, nsec=1)                   # fails the shape check
        fk.deliver(bytes.fromhex('00000c00' '00000040' '00000000'), 40, sec=1765238401, nsec=2)
        fk.deliver(bare + body, sec=1765238401, nsec=3)
        fk.tick()
    fk.script.extend([first, second])
    return fk


@pytest.mark.parametrize('payload', [False, True])
def test_a_sample_decoded_on_the_relays_host_equals_the_radio_hosts_frame_for_frame(payload):
    from fakekernel import FakeKernel
    from rtl8814au._capture import session
    fk = sample_script(FakeKernel())
    direct = session._sample(fk, 16, 2000, payload, fk.clock)
    fk = sample_script(FakeKernel())
    with session.harvesting():
        harvested = session._sample(fk, 16, 2000, payload, fk.clock)
    done = session.finish_sample(harvest_over_the_wire(harvested.to_json()))
    assert done.to_json() == direct.to_json()
    assert json.dumps(done.to_json(), sort_keys=True) == json.dumps(direct.to_json(), sort_keys=True)
    assert len(done.frames) == len(direct.frames) == 8
    for a, b in zip(done.frames, direct.frames):
        assert (a.ts_ns, a.len, a.cap_len, bytes(a.data)) == (b.ts_ns, b.len, b.cap_len, bytes(b.data))
        assert a.rtap_error == b.rtap_error
        assert (a.rtap.to_dict() if a.rtap is not None else None) == (b.rtap.to_dict() if b.rtap is not None else None)
    assert direct.capture.malformed == 2 and direct.capture.cut >= 1  # the vectors reach every count


def harvest_over_the_wire(doc):
    """A harvest DOC as the relay's host holds it after the line: encoded by the endpoint, decoded by the relay."""
    return mcp_relay.decode_harvest(json.loads(json.dumps(doc, separators=(',', ':'), default=serve.encode)))


def test_the_capture_engine_hands_bytes_and_the_line_carries_them_as_base64():
    import base64
    from fakekernel import FakeKernel
    from rtl8814au._capture import session
    fk = sample_script(FakeKernel())
    with session.harvesting():
        harvested = session._sample(fk, 16, 2000, True, fk.clock)
    doc = harvested.to_json()
    assert all(isinstance(row[3], bytes) for row in doc['frames'])  # the engine knows nothing of the line
    line = json.dumps(doc, separators=(',', ':'), default=serve.encode)
    assert [row[3] for row in json.loads(line)['frames']] == [base64.b64encode(bytes(f.data)).decode('ascii')
                                                              for f in harvested.frames]
    assert '\\n' not in line
    assert [row[3] for row in harvest_over_the_wire(doc)['frames']] == [bytes(f.data) for f in harvested.frames]


def test_the_radio_host_decodes_no_frame_of_a_harvested_sample(monkeypatch):
    from fakekernel import FakeKernel
    from rtl8814au import radiotap
    from rtl8814au._capture import _py, frame, session

    def never(*a, **kw):
        raise AssertionError('the radio host decoded a frame')
    for mod, name in ((radiotap, 'parse_rx'), (radiotap, 'length'), (_py, 'no_signal'), (frame, 'no_signal')):
        monkeypatch.setattr(mod, name, never)
    fk = sample_script(FakeKernel())
    with session.harvesting():
        value = session._sample(fk, 16, 2000, True, fk.clock).to_json()
    assert value['$harvest'] == 'sample' and len(value['frames']) == 8


def test_the_relay_takes_a_sample_as_a_harvest_and_the_rest_as_calls(child_env, tmp_path):
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    lines = [INIT, INITED, call('rtl8814au_monitor_sample', {'ifname': 'mon0', 'wait_ms': 10}, i=1),
             call('rtl8814au_iface_list', {}, i=2)]
    code, got, _ = relay_bytes(lines)
    assert got == direct_bytes(lines)
    with open(rec) as f:
        methods = [json.loads(x)['method'] for x in f.read().splitlines() if x != 'RUN']
    assert methods == ['hello', 'harvest', 'call']


def test_a_dropped_session_mid_write_answers_outcome_unknown_and_never_resends(child_env, tmp_path):
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_DIE_ON', 'iface.set_power_save')
    lines = [INIT, INITED, call('rtl8814au_iface_set_power_save', WRITE_ARGS, i=1),
             call('rtl8814au_iface_list', {}, i=2)]
    code, got, _ = relay_bytes(lines)
    a = answers(got)
    env = json.loads(a[1]['result']['content'][0]['text'])
    assert env['ok'] is False and env['op'] == 'iface.set_power_save' and env['error']['code'] == 'unavailable'
    assert 'outcome is unknown' in env['error']['message'] and env['error']['retryable'] is False
    assert json.loads(a[2]['result']['content'][0]['text'])['ok'] is True  # the next call: a new session
    assert records(rec) == ['RUN', 'hello', 'iface.set_power_save', 'RUN', 'hello', 'iface.list']  # sent once, never again


def test_a_read_dropped_once_is_retried_once_on_a_fresh_session(child_env, tmp_path):
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_DIE_ON', 'iface.list')
    child_env.setenv('RELAY_TEST_DIE_ONCE', str(tmp_path / 'once'))
    code, got, _ = relay_bytes([INIT, INITED, call('rtl8814au_iface_list', {}, i=1)], timeout_ms=1000)
    assert json.loads(answers(got)[1]['result']['content'][0]['text'])['ok'] is True
    assert records(rec) == ['RUN', 'hello', 'iface.list', 'RUN', 'hello', 'iface.list']


def test_the_retry_of_a_dropped_read_waits_out_the_first_run(child_env, tmp_path):
    # the first run may still be running on the radio host until its own timeout_ms after the drop: the retry
    # is never sent before that, so two runs of one read never overlap
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_DIE_ON', 'iface.list')
    child_env.setenv('RELAY_TEST_DIE_ONCE', str(tmp_path / 'once'))
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        caller.open()
        t0 = time.monotonic()
        env = caller.call('iface.list', {}, timeout_ms=1000)
        took = time.monotonic() - t0
    finally:
        caller.close(0)
    assert env['ok'] is True and records(rec).count('iface.list') == 2
    assert took >= 1.0


def test_a_read_whose_own_timeout_does_not_fit_twice_is_never_retried(child_env, tmp_path):
    # a 10 s read: waiting out its first run leaves less than its own timeout_ms of the call's 15 s
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_DIE_ON', 'iface.list')
    child_env.setenv('RELAY_TEST_DIE_ONCE', str(tmp_path / 'once'))
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        caller.open()
        t0 = time.monotonic()
        env = caller.call('iface.list', {}, timeout_ms=10000)
        took = time.monotonic() - t0
    finally:
        caller.close(0)
    assert env['ok'] is False and env['error']['code'] == 'unavailable'
    assert 'retry of this read was not sent' in env['error']['message']
    assert records(rec).count('iface.list') == 1
    assert took < 2.0               # nothing was waited for: the retry could never fit


def test_a_read_that_names_a_file_is_never_resent_after_a_drop(child_env, tmp_path):
    # monitor.capture is side-effect free on the radio (safety class read) but makes a file: a resent capture
    # would meet the file the first one made, so a drop answers outcome unknown, as a write's does
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_DIE_ON', 'monitor.capture')
    child_env.setenv('RELAY_TEST_DIE_ONCE', str(tmp_path / 'once'))
    args = {'ifname': 'wlan0', 'path': str(tmp_path / 'c.pcapng'), 'duration_ms': 10}
    code, got, _ = relay_bytes([INIT, INITED, call('rtl8814au_monitor_capture', args, i=1)])
    env = json.loads(answers(got)[1]['result']['content'][0]['text'])
    assert env['ok'] is False and env['error']['code'] == 'unavailable'
    assert 'outcome is unknown' in env['error']['message']
    assert records(rec) == ['RUN', 'hello', 'monitor.capture']


def test_a_read_dropped_twice_answers_unavailable_after_one_retry(child_env, tmp_path):
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_DIE_ON', 'iface.list')
    code, got, _ = relay_bytes([INIT, INITED, call('rtl8814au_iface_list', {}, i=1)], timeout_ms=1000)
    env = json.loads(answers(got)[1]['result']['content'][0]['text'])
    assert env['ok'] is False and env['error']['code'] == 'unavailable'
    assert records(rec) == ['RUN', 'hello', 'iface.list', 'RUN', 'hello', 'iface.list']  # one retry, no more


def test_a_read_that_answers_late_is_not_resent_and_the_call_ends_within_its_grace(child_env, tmp_path):
    # no answer in time is not a drop: the op may still be running there, so it is never sent a second time
    child_env.setattr(mcp_relay, 'CLOSE_WAIT_SECONDS', 0.5)
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_SLOW_ON', 'iface.list')
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        caller.open()
        t0 = time.monotonic()
        env = caller.call('iface.list', {}, timeout_ms=100)
        took = time.monotonic() - t0
    finally:
        caller.close(0)
    assert env['ok'] is False and env['error']['code'] == 'unavailable'
    assert 'outcome is unknown' in env['error']['message']
    assert records(rec) == ['RUN', 'hello', 'iface.list']          # sent once
    assert took < 2.5               # the fake answers after 3 s: the call did not wait for it


def test_a_retry_after_a_drop_is_bounded_by_the_calls_own_grace_hello_included(child_env, tmp_path):
    # the read drops once; the fresh session's hello is slow: the call still ends within one grace. The grace
    # (2.1 s) leaves the first session's end time to be seen on a loaded host; the hello (10 s) is far past it
    child_env.setattr(mcp_relay, 'CLOSE_WAIT_SECONDS', 2.0)
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_DIE_ON', 'iface.list')
    child_env.setenv('RELAY_TEST_DIE_ONCE', str(tmp_path / 'once'))
    child_env.setenv('RELAY_TEST_SLOW_HELLO', str(tmp_path / 'once'))
    child_env.setenv('RELAY_TEST_SLOW_HELLO_SECONDS', '10')
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        caller.open()
        t0 = time.monotonic()
        env = caller.call('iface.list', {}, timeout_ms=100)
        took = time.monotonic() - t0
    finally:
        caller.close(0)
    assert env['ok'] is False and env['error']['code'] == 'unavailable'
    assert 'again' not in env['error']['message'] and 'retry of this read was not sent' in env['error']['message']
    assert records(rec).count('iface.list') == 1
    assert took < 4.0               # the slow hello takes 10 s: the call did not wait for it


def test_a_slow_hello_finishes_for_the_next_call(child_env, tmp_path):
    # a radio host whose endpoint starts slower than a short call's time: the session is kept, its hello is
    # read by the next call, and no second session is started
    child_env.setattr(mcp_relay, 'CLOSE_WAIT_SECONDS', 0.5)
    rec = str(tmp_path / 'rec')
    slow = tmp_path / 'slow'
    slow.write_text('')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_SLOW_HELLO', str(slow))
    child_env.setenv('RELAY_TEST_SLOW_HELLO_SECONDS', '1.5')
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        first = caller.call('iface.list', {}, timeout_ms=100)
        # the hello comes 1.5 s after the endpoint's start-up, however long that takes on this host: the next
        # call's time is far past both, and it reads that hello on the kept session
        later = caller.call('iface.list', {}, timeout_ms=10000)
    finally:
        caller.close(0)
    assert first['ok'] is False and first['error']['code'] == 'unavailable'
    assert later['ok'] is True
    assert records(rec) == ['RUN', 'hello', 'iface.list']   # one endpoint start, its hello read by a later call


def test_a_kept_session_whose_hello_never_came_ends_with_the_relay(child_env, tmp_path):
    child_env.setattr(mcp_relay, 'CLOSE_WAIT_SECONDS', 0.5)
    slow = tmp_path / 'slow'
    slow.write_text('')
    child_env.setenv('RELAY_TEST_SLOW_HELLO', str(slow))
    child_env.setenv('RELAY_TEST_SLOW_HELLO_SECONDS', '30')
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        env = caller.call('iface.list', {}, timeout_ms=100)
        kept = caller._opening[0].p
        assert kept.poll() is None
    finally:
        caller.close(0)
    assert env['ok'] is False and env['error']['code'] == 'unavailable'
    assert kept.poll() is not None      # no endpoint process is left behind


# An endpoint that, before it answers the hello, asks file steps with long ids (each of the relay's answers is
# larger than a pipe takes in one write) and never reads again: the answers fill the pipe to the endpoint, and
# the relay then waits to write the next one. 200 of them are more than any pipe holds, so that wait always comes.
# RELAY_TEST_FLOOD_DELAY is a slow start-up before its first line. The sleep is bounded, so the child of a red run
# ends by itself.
FLOOD = '''import json, os, sys, time
time.sleep(float(os.environ.get('RELAY_TEST_FLOOD_DELAY', '0')))
sys.stdin.buffer.readline()
for n in range(200):
    sys.stdout.buffer.write(json.dumps({'jsonrpc': '2.0', 'id': 'f%d-' % n + 'x' * 4000, 'method': 'file',
                                        'params': {'do': 'close'}}).encode() + b'\\n')
    sys.stdout.buffer.flush()
time.sleep(30)
'''


class WriteWait(object):
    """The relay's select module with its waits to write held short: a wait to write whose pipe is still full
    after 0.2 s marks `waiting` (the relay is waiting to write into a pipe the endpoint no longer reads, which
    stays full) and returns as a wait that timed out, so the relay looks at its deadline again at once."""

    def __init__(self):
        self.waiting = False

    def select(self, r, w, x, timeout):
        got = select.select(r, w, x, min(timeout, 0.2) if w else timeout)
        if w and not got[1]:
            self.waiting = True
        return got


class HeldClock(object):
    """The relay's time, held still until PASSED() holds and past every deadline from then on (also after 60 s of
    real time, so a red run ends): a deadline passes only once what PASSED marks has happened."""

    def __init__(self, passed):
        self.passed, self.t0 = passed, time.monotonic()

    def monotonic(self):
        if self.passed() or time.monotonic() - self.t0 > 60:
            return self.t0 + 1e6
        return self.t0

    def __getattr__(self, name):
        return getattr(time, name)


@pytest.mark.parametrize('delay', ['0', '2.5'])       # the endpoint's start-up: at once, or longer than the call
def test_a_hello_wait_cut_while_the_relay_waits_to_write_an_answer_keeps_no_session(child_env, delay):
    # only a session whose lines went out whole may be kept for the next call: one with part of a line on the
    # wire would carry the next call's request glued to it. The call's deadline passes only while the relay is
    # waiting to write an answer of the hello wait into the full pipe (seen by its own select, not by the
    # endpoint, so no order of the two processes decides it), however long the endpoint's start-up takes: the
    # deadline cuts that write, and the half-open session is not kept
    waits = WriteWait()
    child_env.setenv('RELAY_TEST_FLOOD_DELAY', delay)
    child_env.setattr(mcp_relay, 'select', waits)
    child_env.setattr(mcp_relay, 'time', HeldClock(lambda: waits.waiting))
    made, real = [], mcp_relay.Session
    child_env.setattr(mcp_relay, 'Session', lambda command: made.append(real(command)) or made[-1])
    caller = mcp_relay.RemoteCaller([sys.executable, '-c', FLOOD])
    try:
        env = caller.call('iface.list', {}, timeout_ms=100)
        kept, gone = caller._opening, made[0].p.poll()
    finally:
        caller.close(0)
    assert waits.waiting                # the deadline passed while the relay waited to write, not at the 60 s bound
    assert env['ok'] is False and env['error']['code'] == 'unavailable'
    assert kept is None
    assert gone is not None             # its endpoint process ended with it


def test_a_retry_with_less_than_the_ops_own_timeout_left_is_not_sent_and_says_so(child_env, tmp_path):
    # the read drops at once; the fresh session's hello outlasts the slack the call has beyond the op's timeout
    child_env.setattr(mcp_relay, 'CLOSE_WAIT_SECONDS', 0.01)
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    child_env.setenv('RELAY_TEST_DIE_ON', 'iface.list')
    child_env.setenv('RELAY_TEST_DIE_ONCE', str(tmp_path / 'once'))
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        caller.open()
        env = caller.call('iface.list', {}, timeout_ms=2000)
    finally:
        caller.close(0)
    assert env['ok'] is False and env['error']['code'] == 'unavailable'
    assert 'again' not in env['error']['message'] and 'retry of this read was not sent' in env['error']['message']
    assert records(rec).count('iface.list') == 1


def test_another_catalog_met_on_the_retrys_new_session_answers_drift_naming_both(child_env, tmp_path):
    # the read drops once and the radio host the retry reaches runs another catalog: drift, as at the start
    child_env.setenv('RELAY_TEST_DIE_ON', 'iface.list')
    child_env.setenv('RELAY_TEST_DIE_ONCE', str(tmp_path / 'once'))
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        caller.open()
        child_env.setenv('RELAY_TEST_API_ID', '9.9+000000000000')     # read by the next endpoint started
        env = caller.call('iface.list', {}, timeout_ms=1000)
    finally:
        caller.close(0)
    assert env['ok'] is False and env['error']['code'] == 'drift'
    assert '9.9+000000000000' in env['error']['message'] and M.rtw_api in env['error']['message']


def test_another_catalog_is_named_cut_short(child_env):
    # the radio host's hello names its catalog: the drift answer names it bounded, whatever it sent
    child_env.setenv('RELAY_TEST_API_ID', '9.9+' + 'x' * 100000)
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        env = caller.call('iface.list', {})
    finally:
        caller.close(0)
    assert env['ok'] is False and env['error']['code'] == 'drift'
    assert '9.9+x' in env['error']['message'] and len(env['error']['message']) < 400


def test_a_radio_host_with_another_catalog_is_refused_naming_both(child_env):
    child_env.setenv('RELAY_TEST_API_ID', '9.9+000000000000')
    code, got, err = relay_bytes([INIT, INITED, req(1, 'tools/list')])
    assert code == 1 and got == b''  # never serves this catalog over the other one
    assert '9.9+000000000000' in err and M.rtw_api in err


def test_another_catalog_met_on_a_new_session_answers_drift_naming_both(child_env, tmp_path):
    # the first session is this catalog's; the radio host changes under the relay, and the next session says so
    child_env.setenv('RELAY_TEST_DIE_ON', 'iface.set_power_save')
    flip = tmp_path / 'flip.py'
    flip.write_text('import os, sys\n'
                    'os.environ["RELAY_TEST_API_ID"] = "9.9+000000000000" if os.path.exists(%r) else ""\n'
                    'open(%r, "a").close()\n'
                    'exec(compile(sys.argv[1], "endpoint", "exec"))\n'
                    % (str(tmp_path / 'seen'), str(tmp_path / 'seen')))
    lines = [INIT, INITED, call('rtl8814au_iface_set_power_save', WRITE_ARGS, i=1),
             call('rtl8814au_iface_list', {}, i=2)]
    code, got, _ = relay_bytes(lines, command=[sys.executable, str(flip), FAKE_ENDPOINT])
    env = json.loads(answers(got)[2]['result']['content'][0]['text'])
    assert env['ok'] is False and env['error']['code'] == 'drift'
    assert '9.9+000000000000' in env['error']['message'] and M.rtw_api in env['error']['message']


def test_an_unreachable_radio_host_answers_each_op_unavailable_and_the_rest_locally(child_env):
    lines = [INIT, INITED, req(1, 'tools/list'), call('rtl8814au_iface_list', {}, i=2)]
    code, got, err = relay_bytes(lines, command=['/nonexistent/rtl8814au-endpoint'])
    a = answers(got)
    assert code == 0 and a[1] == answers(direct_bytes(lines))[1]  # the tools are this host's
    env = json.loads(a[2]['result']['content'][0]['text'])
    assert env['error']['code'] == 'unavailable' and 'unreachable' in env['error']['message']


def test_the_relay_runs_as_python_m_rtl8814au_mcp_remote_and_exits_zero_at_eof():
    p = subprocess.run([sys.executable, '-m', 'rtl8814au', 'mcp', '--remote', 'user@radio.example'],
                       input=(json.dumps(INIT) + '\n' + json.dumps(req(1, 'ping')) + '\n').encode(),
                       capture_output=True, cwd=ROOT, timeout=120,
                       env=env_for(RTL8814AU_RELAY_COMMAND=json.dumps(ENDPOINT)))
    assert p.returncode == 0, p.stderr
    assert [m['id'] for m in answers(p.stdout)] == [0, 1]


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


def test_the_endpoint_command_is_one_ssh_session_running_serve():
    assert mcp_relay.endpoint_command('user@radio.example', '/usr/bin/python3') == [
        'ssh', '-T', '-o', 'BatchMode=yes', '-o', 'ServerAliveInterval=15', '-o', 'ServerAliveCountMax=4',
        'user@radio.example', '/usr/bin/python3', '-m', 'rtl8814au', 'serve']
    assert mcp_relay.DEFAULT_REMOTE_PYTHON == 'python3'


def test_the_endpoint_command_quotes_every_remote_word_so_the_remote_shell_passes_it_literally():
    cmd = mcp_relay.endpoint_command('user@radio.example', '/opt/my py/python3')
    assert cmd[:9] == ['ssh', '-T', '-o', 'BatchMode=yes', '-o', 'ServerAliveInterval=15',
                       '-o', 'ServerAliveCountMax=4', 'user@radio.example']  # ssh parses the target itself
    assert cmd[9] == "'/opt/my py/python3'"  # one word to the remote shell, spaces and all
    assert cmd[10:] == ['-m', 'rtl8814au', 'serve']  # plain: plain
    quoted = mcp_relay.endpoint_command('user@radio.example', "/bin/sh;rm -rf'/tmp")[9]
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


@pytest.mark.parametrize('op,args,opts', [
    ('iface.list', ['x'], {}), ('iface.list', 'x', {}), ('iface.list', {}, {'timeout_ms': 0}),
    ('iface.set_power_save', WRITE_ARGS, {'allow': ['nope']}), ('no.such_op', {}, {}),
    ('iface.list', {}, {'timeout_ms': True}), ('iface.list', {}, {'dry_run': 'yes'})])
def test_a_malformed_call_through_the_relay_answers_what_the_local_caller_answers(child_env, op, args, opts):
    # the caller judges every call's arguments, in both modes: the relay never answers a wire failure for them
    want = ops.Caller(M, ops.REGISTRY, fake.FakeTransport()).call(op, args, **opts)
    caller = mcp_relay.RemoteCaller(ENDPOINT)
    try:
        got = caller.call(op, args, **opts)
    finally:
        caller.close()
    assert json.dumps(got, separators=(',', ':')) == json.dumps(want, separators=(',', ':'))


@pytest.mark.parametrize('line,code', [
    (b'{not json', -32700),
    (json.dumps(req(1, 'nope', {})).encode(), -32601),
    (json.dumps(req(1, 'call', {'args': {}})).encode(), -32602),                       # no op
    (json.dumps(req(1, 'call', {'op': 'iface.list', 'opts': {'bogus': 1}})).encode(), -32602),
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


# monitor.capture in relay mode: the radio host runs the op and the harvest; the file is made, written and
# counted on the relay's host (session.CaptureFiles), asked over the session (session.RemoteFiles).

def many_script(fk, blocks=3, per_block=40):
    """Enough frames that a max_bytes of 4096 is reached inside a block, in BLOCKS ring blocks."""
    ofdm = bytes.fromhex('00001200' '2e480000' '10' '6c' '6414' '4001' 'c9' '00' '0000')
    body = bytes.fromhex('80000000' 'ffffffffffff' '020000000002' '020000000002' '0000') + bytes(40)
    bare = bytes.fromhex('00000800' '00000000')

    def block(k):
        def run():
            for i in range(per_block):
                fk.deliver((bare if i % 7 == 3 else ofdm) + body, sec=1765238400 + k, nsec=i)
            fk.deliver(ofdm, len(ofdm) + len(body), sec=1765238400 + k, nsec=999)  # cut
            fk.tick()
        return run
    fk.script.extend(block(k) for k in range(blocks))
    return fk


def relay_files(path=None, pcap=None, exchange=None, **bounds):
    """The relay's side of a capture's file and the radio host's asker of it, over the wire's JSON both ways;
    BOUNDS the client's capture arguments the relay holds the file to (format, snaplen, ifname, max_frames,
    max_bytes)."""
    from rtl8814au._capture import session
    here = session.CaptureFiles(path=path, pcap=pcap, exchange=exchange, **dict({'ifname': 'wlan0'}, **bounds))
    return (here,) + wired(here)


def wired(here):
    """The radio host's asker of the relay's CaptureFiles HERE over the wire's JSON both ways, and the list of the
    steps it asked."""
    from rtl8814au._capture import session
    sent = []

    def ask(do, params):
        sent.append(do)
        step = json.loads(json.dumps(dict(params, do=do), separators=(',', ':'), default=serve.encode))
        got = here.answer(mcp_relay.decode_step(step))
        return serve.decode_answer(do, json.loads(json.dumps(got, separators=(',', ':'), default=serve.encode)))
    return session.RemoteFiles(ask), sent


@pytest.mark.parametrize('fmt,frames_max,bytes_max', [
    ('pcapng', None, None), ('pcap', None, None), ('pcapng', 50, None), ('pcap', None, 4096),
    ('pcapng', None, 4096)])
def test_a_capture_written_on_the_relays_host_is_byte_for_byte_the_direct_file(tmp_path, fmt, frames_max, bytes_max):
    from fakekernel import FakeKernel
    from rtl8814au._capture import session
    info = {'rtw_api': M.rtw_api}
    a, b = str(tmp_path / 'a.cap'), str(tmp_path / 'b.cap')
    fk = many_script(FakeKernel())
    direct = session._capture(fk, a, fmt, None, 2000, frames_max, bytes_max, info, fk.clock)
    fk = many_script(FakeKernel())
    # the relay holds the file to the client's own format and bounds: an honest capture passes them unchanged
    here, there, sent = relay_files(b, format=fmt, max_frames=frames_max, max_bytes=bytes_max)
    with session.harvesting(files=there):
        relayed = session._capture(fk, b, fmt, None, 2000, frames_max, bytes_max, info, fk.clock)
    assert dict(relayed.to_json(), path=a) == direct.to_json()
    with open(a, 'rb') as f, open(b, 'rb') as g:
        assert g.read() == f.read()
    assert os.stat(b).st_mode & 0o777 == 0o600
    assert direct.frames_written > 0 and (direct.capture.cut > 0 or bytes_max)
    assert sent[:2] == ['exists', 'create'] and sent[-1] == 'close' and 'write' in sent


def test_the_radio_host_writes_and_decodes_no_frame_of_a_relayed_capture(tmp_path, monkeypatch):
    from fakekernel import FakeKernel
    from rtl8814au._capture import _impl, _py, frame, session
    here, there, sent = relay_files(str(tmp_path / 'c.cap'))
    here.writer = _impl.record_writer()  # the relay's writer, taken before the radio host's is broken

    def never(*a, **kw):
        raise AssertionError('the radio host wrote or decoded a frame')
    # (the relay's writer counts with _py.no_signal in this same process: it stays)
    for mod, name in ((_impl, 'record_writer'), (_py, 'write_records'), (frame, 'no_signal')):
        monkeypatch.setattr(mod, name, never)
    fk = many_script(FakeKernel())
    with session.harvesting(files=there):
        got = session._capture(fk, str(tmp_path / 'c.cap'), 'pcapng', None, 2000, None, None, None, fk.clock)
    assert got.frames_written == 123


def pcap_rows(tmp_path):
    """monitor.inject and monitor.exchange with pcap: (name, op, arguments, the code direct mode answers)."""
    import struct
    probe = bytes.fromhex('40003c00ffffffffffff02000000000102000000000100000000')

    def write(name, linktype, frames, cut=0):
        data = struct.pack('=IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 262144, linktype)
        for f in frames:
            data += struct.pack('=IIII', 0, 0, len(f), len(f)) + f
        path = tmp_path / name
        path.write_bytes(data[:len(data) - cut])
        return str(path)
    good = write('good.pcap', 105, [probe, probe])
    rows = [('good', good, 'ok'), ('missing', str(tmp_path / 'none.pcap'), 'invalid_argument'),
            ('not a capture', write('junk.pcap', 105, []), None),
            ('truncated', write('cut.pcap', 105, [probe], cut=3), 'invalid_argument'),
            ('other link type', write('eth.pcap', 1, [probe]), 'invalid_argument'),
            ('a short frame', write('short.pcap', 105, [b'\x40\x00']), 'invalid_argument'),
            ('no frames', write('empty.pcap', 105, []), 'invalid_argument')]
    with open(rows[2][1], 'wb') as f:
        f.write(b'not a capture file at all')
    out = []
    for op in ('monitor.inject', 'monitor.exchange'):
        for name, path, code in rows:
            out.append(('%s %s' % (op, name), op, {'ifname': 'wlan0', 'pcap': path, 'allow': ['transmit']}, code))
        # a dry run reads the pcap to plan its frames (the one file step it asks) and sends nothing
        out.append(('%s dry run' % op, op, {'ifname': 'wlan0', 'pcap': good, 'dry_run': True}, 'ok'))
    out.append(('both', 'monitor.inject', {'ifname': 'wlan0', 'pcap': good, 'frames': [probe.hex()], 'allow': ['transmit']},
                'invalid_argument'))
    out.append(('bad interface', 'monitor.inject', {'ifname': 'nope0', 'pcap': str(tmp_path / 'none.pcap'), 'allow': ['transmit']},
                'not_found'))
    return out


def test_every_pcap_answer_through_the_relay_is_the_direct_one_and_the_file_is_read_on_the_relays_host(
        child_env, tmp_path):
    child_env.setenv('RELAY_TEST_FROZEN', '1')
    child_env.setattr(time, 'monotonic', lambda: 1000.0)
    child_env.setenv('RELAY_TEST_NO_OPEN', str(tmp_path))  # the radio host opens no file under tmp_path
    rows = pcap_rows(tmp_path)
    lines = [INIT, INITED] + [call(export.tool_name(op), args, i=n + 1) for n, (_, op, args, _) in enumerate(rows)]
    want = direct_bytes(lines)
    code, got, err = relay_bytes(lines)
    assert code == 0, err
    for (name, _, _, expect), w, g in zip(rows, answers(want)[1:], answers(got)[1:]):
        env = json.loads(w['result']['content'][0]['text'])
        if expect == 'ok':
            assert env['ok'] is True, (name, env.get('error'))
        elif expect is not None:
            assert env['ok'] is False and env['error']['code'] == expect, (name, env['error'])
        assert g == w, name
    assert got == want


def test_a_capture_whose_session_drops_leaves_its_file_closed_with_the_records_written(tmp_path):
    from rtl8814au import pcap
    from rtl8814au._capture import session
    path = str(tmp_path / 'c.pcap')
    here = session.CaptureFiles(path=path, format='pcap', ifname='wlan0', max_frames=1)
    assert here.answer({'do': 'exists', 'path': path})['exists'] is False
    assert here.answer({'do': 'create', 'path': path, 'header': pcap.pcap_header()}) == {}
    here.abandon()  # the session ended here: no close step came
    assert here.files.made[0].closed
    with open(path, 'rb') as f:
        assert f.read() == pcap.pcap_header()
    assert here.answer({'do': 'create', 'path': path, 'header': b'\x00'})['error']['strerror']  # never overwritten


def test_the_engine_of_a_relayed_capture_names_the_relays_parser_and_writer(tmp_path):
    # the parts run on two hosts: the report names the one that ran each (harvest there, parser and writer here)
    from fakekernel import FakeKernel
    from rtl8814au._capture import _impl, session
    here, there, sent = relay_files(str(tmp_path / 'c.cap'), format='pcap')
    answer = here.answer

    def other_kind(req):
        got = answer(req)
        if req['do'] == 'exists':
            got['engine'] = dict(got['engine'], parser='c', writer='c', harvest='c')
        return got
    here.answer = other_kind
    fk = many_script(FakeKernel())
    with session.harvesting(files=session.RemoteFiles(lambda do, p: here.answer(dict(p, do=do)))):
        got = session._capture(fk, str(tmp_path / 'c.cap'), 'pcap', None, 2000, None, None, None, fk.clock)
    local = _impl.engine_info()
    assert got.capture.engine == dict(local, parser='c', writer='c')  # harvest stays the radio host's own


def test_the_engine_of_a_relayed_sample_names_the_relays_parser(monkeypatch):
    from fakekernel import FakeKernel
    from rtl8814au._capture import _impl, session
    fk = sample_script(FakeKernel())
    with session.harvesting():
        value = harvest_over_the_wire(session._sample(fk, 16, 2000, True, fk.clock).to_json())
    radio = value['engine']
    monkeypatch.setattr(_impl, 'engine_info', lambda: dict(radio, parser='c', harvest='c', writer='c'))
    done = session.finish_sample(value).to_json()
    assert done['capture']['engine'] == dict(radio, parser='c')


def capture_rows(tmp_path):
    """The error matrix of monitor.capture: (name, arguments, the code direct mode answers, None: any)."""
    there = str(tmp_path / 'there.pcapng')
    with open(there, 'wb') as f:
        f.write(b'x')
    new = str(tmp_path / 'new.pcapng')
    null = str(tmp_path / 'null.pcapng')
    return [
        ('bad interface', {'ifname': 'nope0', 'path': new, 'duration_ms': 10}, 'not_found'),
        ('existing path', {'ifname': 'wlan0', 'path': there, 'duration_ms': 10}, 'invalid_argument'),
        ('both', {'ifname': 'nope0', 'path': there, 'duration_ms': 10}, 'not_found'),
        ('not monitor and existing path', {'ifname': 'wlan9', 'path': there, 'duration_ms': 10}, None),
        ('bad args', {'ifname': 'wlan0', 'path': new, 'duration_ms': 10, 'format': 'x'}, 'invalid_argument'),
        ('relative path', {'ifname': 'wlan0', 'path': 'rel.pcapng', 'duration_ms': 10}, 'invalid_argument'),
        ('no directory', {'ifname': 'wlan0', 'path': str(tmp_path / 'no' / 'c.pcapng'), 'duration_ms': 10},
         'invalid_argument'),
        # a null for an optional param is the param left out (tool-calling models send them): the default format
        ('null format', {'ifname': 'wlan0', 'path': null, 'duration_ms': 10, 'format': None}, 'ok'),
        ('dry run', {'ifname': 'wlan0', 'path': new, 'duration_ms': 10, 'dry_run': True}, 'ok'),   # makes no file
        ('made', {'ifname': 'wlan0', 'path': new, 'duration_ms': 10}, 'ok'),
    ]


def test_every_capture_answer_and_file_through_the_relay_is_the_direct_ones(child_env, tmp_path):
    child_env.setenv('RELAY_TEST_FROZEN', '1')
    child_env.setattr(time, 'monotonic', lambda: 1000.0)
    rec = str(tmp_path / 'rec')
    child_env.setenv('RELAY_TEST_RECORD', rec)
    rows = capture_rows(tmp_path)
    lines = [INIT, INITED] + [call('rtl8814au_monitor_capture', a, i=n + 1) for n, (_, a, _) in enumerate(rows)]
    made = [a['path'] for _, a, expect in rows if expect == 'ok' and not a.get('dry_run')]
    want = direct_bytes(lines)
    direct_files = {}
    for new in made:
        with open(new, 'rb') as f:
            direct_files[new] = f.read()
        os.unlink(new)
    code, got, err = relay_bytes(lines)
    assert code == 0, err
    for (name, _, expect), w, g in zip(rows, answers(want)[1:], answers(got)[1:]):
        env = json.loads(w['result']['content'][0]['text'])
        if expect == 'ok':
            assert env['ok'] is True, name
        elif expect is not None:
            assert env['ok'] is False and env['error']['code'] == expect, (name, env['error'])
        assert g == w, name
    assert got == want
    for new in made:
        with open(new, 'rb') as f:
            assert f.read() == direct_files[new], new
        assert os.stat(new).st_mode & 0o777 == 0o600
    assert not os.path.exists(str(tmp_path / 'no'))
    with open(rec) as f:
        methods = [json.loads(x)['method'] for x in f.read().splitlines() if x != 'RUN']
    assert set(methods) == {'hello', 'harvest'}  # every capture is a harvest: its file is the relay's


# monitor.exchange in relay mode: the radio host sends and harvests the answer window (the frames as the ring
# delivered them, the window's times and how it ended); the relay's host tells the echo from the answers, applies
# the rule and writes the warnings (op_monitor.finish_exchange).

PROBE = bytes.fromhex('40003c00ffffffffffff020000000001020000000001' '0000')
RESP = bytes.fromhex('50000000020000000001020000000002020000000002' '4006')
BEACON = bytes.fromhex('80000000ffffffffffff020000000003020000000003' '0000')
WINDOW_REPLIES = [(RESP, 1000000), (BEACON, 2000000), (RESP, 3000000), (RESP, 400000000), (RESP, -5000000)]


class SteppedClock(object):
    """The host's clocks for one run: they move only by each read and each sleep, so two runs of the same op
    read the same times in the same order and their answers can be compared byte for byte."""
    EPOCH_NS = 1765238400 * 10 ** 9

    def __init__(self):
        self.t = 10 ** 12

    def _read(self):
        self.t += 1000
        return self.t

    def monotonic(self):
        return self._read() / 1e9

    def monotonic_ns(self):
        return self._read()

    def time_ns(self):
        return self.EPOCH_NS + self._read()

    def time(self):
        return self.time_ns() / 1e9

    def sleep(self, seconds):
        self.t += int(seconds * 1e9)

    def __getattr__(self, name):
        return getattr(time, name)


class _GoesDown(object):
    """A capture whose interface goes down during the window: its first read hands what it has, then ends."""

    def __init__(self, cap):
        self._cap, self.ended = cap, None

    def frames(self, timeout_ms=None):
        self.ended = 'iface_down'
        return self._cap.frames(timeout_ms=timeout_ms)

    def __getattr__(self, name):
        return getattr(self._cap, name)


def _scenario(name, t):
    """The fake transport T changed for the window scenario NAME."""
    if name == 'down':
        stream = t.stream
        t.stream = lambda ifname, store='full': _GoesDown(stream(ifname, store))
    elif name == 'stopped':      # the send loop met the call's deadline before its last send
        inject = t.inject
        t.inject = lambda *a: dict(inject(*a), stopped_at_deadline=True)


def exchange_env(monkeypatch, args, files=None, replies=WINDOW_REPLIES, scenario=None, **opts):
    """The envelope of one monitor.exchange over the fake (a radio that hears itself and REPLIES) on a stepped
    clock, OPTS the call's options; with FILES, run as the endpoint runs it inside a relay harvest. SCENARIO:
    'radar' (a radar channel), 'down' (the interface goes down in the window), 'stopped' (the sends stop at the
    deadline)."""
    from rtl8814au import op_monitor
    from rtl8814au._capture import session
    clock = SteppedClock()
    for mod in (op_monitor, ops):
        monkeypatch.setattr(mod, 'time', clock)
    monkeypatch.setattr(fake, '_time', clock)
    w = fake.world()
    if scenario == 'radar':
        w = fake.synthetic_channels()
        w['ifaces']['wlan0'].update(freq=5260, width=0, center_freq1=5260)
    w = fake.with_exchange_replies(fake.with_self_rx(w), replies)
    t = fake.FakeTransport(w)
    _scenario(scenario, t)
    c = ops.Caller(M, ops.REGISTRY, t)
    a = dict({'ifname': 'wlan0', 'frames': [PROBE.hex()], 'window_ms': 50}, **args)
    if files is None:
        return c.call('monitor.exchange', a, allow=('transmit',), **opts)
    with session.harvesting(files=files):
        return c.call('monitor.exchange', a, allow=('transmit',), **opts)


def over_the_wire(env):
    """A harvest's envelope as the relay reads it off the endpoint's line (the relay's _finish decodes it)."""
    return json.loads(json.dumps(env, separators=(',', ':'), default=serve.encode))


WINDOW_CASES = [  # (args, opts, scenario, the warning direct mode answers in it)
    ({}, {}, None, None), ({'max_answers': 1}, {}, None, 'more frames after max_answers'),
    ({'count': 3, 'interval_ms': 10}, {}, None, None), ({'match': {'addr2': '02:00:00:00:00:03'}}, {}, None, None),
    ({'window_ms': 5000}, {'timeout_ms': 300}, None, 'is cut to'),
    ({}, {}, 'down', 'went down during the window: 2 answers so far'),
    ({}, {}, 'radar', 'is a radar or no-IR channel here'),
    ({}, {}, 'stopped', 'stopped at timeout_ms: 1 of 1 frames sent')]


@pytest.mark.parametrize('args,opts,scenario,warning', WINDOW_CASES)
def test_an_exchange_finished_on_the_relays_host_equals_the_direct_answer_frame_for_frame(monkeypatch, args, opts,
                                                                                          scenario, warning):
    direct = exchange_env(monkeypatch, args, scenario=scenario, **opts)
    monkeypatch.undo()
    # the relay's own CaptureFiles of the call, as its harvest makes them from the args and options it sends
    a = dict({'ifname': 'wlan0', 'frames': [PROBE.hex()], 'window_ms': 50}, **args)
    sent = dict({'dry_run': False, 'strict': True, 'timeout_ms': ops.DEFAULT_TIMEOUT_MS, 'allow': ['transmit']}, **opts)
    here = mcp_relay.call_files(M, 'monitor.exchange', {'op': 'monitor.exchange', 'args': a, 'opts': sent})
    there, _ = wired(here)
    harvested = over_the_wire(exchange_env(monkeypatch, args, files=there, scenario=scenario, **opts))
    assert harvested['result']['$harvest'] == 'exchange'
    relayed = mcp_relay._finish(harvested, here)
    assert json.dumps(relayed, separators=(',', ':')) == json.dumps(direct, separators=(',', ':'))
    assert direct['ok'] is True and direct['result']['self_rx']['count'] >= 1
    assert direct['result']['answers'] or args.get('match')
    assert warning is None or any(warning in w for w in direct['warnings']), direct['warnings']


PARSERS = ('parse_frames', 'check_tx_shape', 'check_rule')


def count_parsers(monkeypatch):
    """Counts of each run of the frames parser, the transmit-vector check and the match-rule check, by the host
    that ran it: 'relay' inside the relay's own steps (call_files, a step its CaptureFiles answers, _finish), else
    'host' (direct mode, or the radio host)."""
    from collections import Counter
    from rtl8814au import _exchange, _inject
    from rtl8814au._capture import session
    counts, side = Counter(), ['host']
    for mod, name in ((_inject, 'parse_frames'), (_inject, 'check_tx_shape'), (_exchange, 'check_rule')):
        def counted(*a, _real=getattr(mod, name), _name=name, **kw):
            counts[side[0], _name] += 1
            return _real(*a, **kw)
        monkeypatch.setattr(mod, name, counted)

    def on_the_relay(fn):
        def run(*a, **kw):
            side[0] = 'relay'
            try:
                return fn(*a, **kw)
            finally:
                side[0] = 'host'
        return run
    monkeypatch.setattr(session.CaptureFiles, 'answer', on_the_relay(session.CaptureFiles.answer))
    return counts, on_the_relay


def test_each_input_of_an_exchange_is_parsed_once_per_call_on_each_host(monkeypatch):
    # the binder's check of the args computes the frames, the transmit vector and the rule; the op, and the relay's
    # window and the frames it tells apart, take them from there, never parsing them again
    args = {'tx': {'rate_kbps': 6000, 'retries': 2}, 'match': {'addr2': '02:00:00:00:00:02'}}
    a = dict({'ifname': 'wlan0', 'frames': [PROBE.hex()], 'window_ms': 50}, **args)
    sent = {'dry_run': False, 'strict': True, 'timeout_ms': ops.DEFAULT_TIMEOUT_MS, 'allow': ['transmit']}
    counts, on_the_relay = count_parsers(monkeypatch)
    direct = exchange_env(monkeypatch, args)
    assert direct['ok'] is True and direct['result']['answers'], direct
    assert dict(counts) == dict((('host', name), 1) for name in PARSERS)
    counts.clear()
    here = on_the_relay(mcp_relay.call_files)(M, 'monitor.exchange', {'op': 'monitor.exchange', 'args': a,
                                                                      'opts': sent})
    there, steps = wired(here)
    harvested = over_the_wire(exchange_env(monkeypatch, args, files=there))
    relayed = on_the_relay(mcp_relay._finish)(harvested, here)
    assert 'heard' in steps and relayed['result'] == direct['result'], relayed
    assert dict(counts) == dict(((side, name), 1) for side in ('host', 'relay') for name in PARSERS)


def test_a_busy_window_crosses_in_blocks_while_it_is_heard_and_the_relay_keeps_max_answers(monkeypatch):
    # the radio host holds at most one block of the window: each crosses as a `heard` step while the window
    # runs, the relay tells the frames apart as they come and keeps max_answers of them, as direct mode does
    from rtl8814au import op_monitor
    from rtl8814au._capture import session
    busy = [(RESP, 1000000 + 1000 * n) for n in range(300)]
    args = {'max_answers': 4}
    direct = exchange_env(monkeypatch, args, replies=busy)
    monkeypatch.undo()
    monkeypatch.setattr(op_monitor, 'HEARD_BLOCK_BYTES', 2048)
    here = session.CaptureFiles(exchange=4, dot11=[PROBE])
    held = []

    def ask(do, params):
        step = json.loads(json.dumps(dict(params, do=do), separators=(',', ':'), default=serve.encode))
        if do == 'heard':
            held.append(sum(len(base64.b64decode(row[3])) for row in step['frames']))
        got = here.answer(mcp_relay.decode_step(step))
        return serve.decode_answer(do, json.loads(json.dumps(got, separators=(',', ':'), default=serve.encode)))
    harvested = over_the_wire(exchange_env(monkeypatch, args, files=session.RemoteFiles(ask), replies=busy))
    assert 'frames' not in harvested['result']                   # nothing of the window waits for the end
    assert len(held) > 2 and max(held) <= 2048 + 256 and sum(held) > 3 * 2048
    assert len(here.window.answers) == 4 and here.window.overflow > 200
    relayed = mcp_relay._finish(harvested, here)
    assert json.dumps(relayed, separators=(',', ':')) == json.dumps(direct, separators=(',', ':'))


def test_a_cut_windows_cut_ms_does_not_count_the_last_heard_steps_round_trip(monkeypatch):
    # cut_ms is the time the window had before the call's deadline cut it, as direct mode reports it: the
    # crossing of the last heard block, after the window, is no part of it
    from rtl8814au import op_monitor
    from rtl8814au._capture import session
    args, opts = {'window_ms': 5000}, {'timeout_ms': 300}
    direct = exchange_env(monkeypatch, args, **opts)
    monkeypatch.undo()
    here = session.CaptureFiles(exchange=64, dot11=[PROBE])

    def ask(do, params):
        if do == 'heard':
            op_monitor.time.sleep(0.2)        # the step's round trip, on the run's own clock
        step = json.loads(json.dumps(dict(params, do=do), separators=(',', ':'), default=serve.encode))
        got = here.answer(mcp_relay.decode_step(step))
        return serve.decode_answer(do, json.loads(json.dumps(got, separators=(',', ':'), default=serve.encode)))
    harvested = over_the_wire(exchange_env(monkeypatch, args, files=session.RemoteFiles(ask), **opts))
    cut = [w for w in direct['warnings'] if 'is cut to' in w]
    assert cut and ('is cut to %d ms' % harvested['result']['cut_ms']) in cut[0], (cut, harvested['result'])
    relayed = mcp_relay._finish(harvested, here)
    assert json.dumps(relayed, separators=(',', ':')) == json.dumps(direct, separators=(',', ':'))


# A radio-host endpoint process whose radio hears itself and BUSY answers to each frame it sends, on the stepped
# clock exchange_env gives direct mode: the same exchange reads the same times in both.
EXCHANGE_ENDPOINT = '''import os, sys
sys.path.insert(0, %r)
import fake
from test_mcp_relay import RESP, SteppedClock
from rtl8814au import op_monitor, ops, serve
from rtl8814au.manifest import load
op_monitor.time = ops.time = fake._time = SteppedClock()
busy = [(RESP, 1000000 + 1000 * n) for n in range(int(os.environ['RELAY_TEST_REPLIES']))]
w = fake.with_exchange_replies(fake.with_self_rx(fake.world()), busy)
out = os.fdopen(os.dup(1), 'wb')
os.dup2(2, 1)
sys.exit(serve.Endpoint(ops.Caller(load(), ops.REGISTRY, fake.FakeTransport(w)), out).serve(sys.stdin.buffer))
''' % os.path.dirname(os.path.abspath(__file__))


@pytest.mark.parametrize('left_out', [{}, {'max_answers': None}])     # absent, or a null (a tool-calling model's)
def test_an_exchange_relayed_through_an_endpoint_process_equals_direct_mode_with_max_answers_left_out(child_env,
                                                                                                    left_out):
    # the whole wire: the relay's default max_answers (the catalog's), the window and heard steps through
    # Session.request and serve.py, and the answer finished here; more answers than the default keeps
    params = M.methods['monitor.exchange']['params']
    default = next(p['schema']['default'] for p in params if p['name'] == 'max_answers')
    busy = [(RESP, 1000000 + 1000 * n) for n in range(default + 50)]
    direct = exchange_env(child_env, left_out, replies=busy)
    child_env.undo()
    child_env.setenv('PYTHONPATH', SRC)
    child_env.setenv('PYTHONDONTWRITEBYTECODE', '1')
    child_env.setenv('RELAY_TEST_REPLIES', str(len(busy)))
    caller = mcp_relay.RemoteCaller([sys.executable, '-c', EXCHANGE_ENDPOINT])
    try:
        relayed = caller.call('monitor.exchange', dict({'ifname': 'wlan0', 'frames': [PROBE.hex()], 'window_ms': 50},
                                                       **left_out), allow=('transmit',))
    finally:
        caller.close(0)
    assert direct['ok'] is True and len(direct['result']['answers']) == default
    assert any('more frames after max_answers' in w for w in direct['warnings']), direct['warnings']
    assert json.dumps(relayed, separators=(',', ':')) == json.dumps(direct, separators=(',', ':'))


def test_a_window_step_is_refused_outside_the_exchange_and_bound_to_the_clients_max_answers():
    from rtl8814au._capture import session
    opened = {'do': 'window', 'rule': {}, 'dot11': [PROBE], 'listen_epoch': 1, 't0_epoch': 1, 'window_end': 2,
              'interval_ns': 0, 'sent': 1, 'max_answers': 1024}
    for files in (session.CaptureFiles(path='/x.pcap'), session.CaptureFiles(exchange=4)):
        assert 'error' in files.answer(dict(opened)) and files.refused
    early = session.CaptureFiles(exchange=4)
    assert 'error' in early.answer({'do': 'heard', 'frames': []}) and early.refused


def test_the_equality_cases_reach_all_five_window_warnings():
    assert {w for _, _, _, w in WINDOW_CASES if w} == {
        'more frames after max_answers', 'is cut to', 'went down during the window: 2 answers so far',
        'is a radar or no-IR channel here', 'stopped at timeout_ms: 1 of 1 frames sent'}


def test_the_radio_host_decodes_no_frame_of_a_relayed_exchange(monkeypatch):
    from rtl8814au import _exchange, radiotap
    from rtl8814au._capture import frame, session
    # both hosts run in this process: the relay takes the window's steps once the decoders are back
    here, steps = session.CaptureFiles(exchange=64, dot11=[PROBE]), []

    def ask(do, params):
        steps.append(json.loads(json.dumps(dict(params, do=do), separators=(',', ':'), default=serve.encode)))
        return {}

    def never(*a, **kw):
        raise AssertionError('the radio host decoded a frame of the window')
    for mod, name in ((radiotap, 'parse_rx'), (radiotap, 'length'), (_exchange, 'match'),
                      (frame.Frame, 'to_json')):
        monkeypatch.setattr(mod, name, never)
    harvested = over_the_wire(exchange_env(monkeypatch, {}, files=session.RemoteFiles(ask)))
    monkeypatch.undo()
    assert harvested['ok'] is True, harvested
    assert harvested['result']['$harvest'] == 'exchange' and 'frames' not in harvested['result']
    assert [s['do'] for s in steps][:1] == ['window'] and sum(len(s.get('frames', ())) for s in steps) >= 4
    for step in steps:
        assert here.answer(mcp_relay.decode_step(step)) == {}
    finished = mcp_relay._finish(harvested, here)
    assert len(finished['result']['answers']) == 2


# the endpoint's writes and its wait for a file step's answer end at the op's own deadline: on a link that dies
# half-open (the relay neither reads nor answers, nor closes) the op unwinds as on a closed relay, which frees
# its ring and its interface, and the endpoint ends


class AskingCaller(object):
    """An ops.Caller whose op asks one file step of the relay (a create whose header is BIG bytes) and answers
    what that step met."""

    def __init__(self, big):
        self.big, self.met = big, []

    def call(self, op, args, **opts):
        from rtl8814au._capture import session
        try:
            session.harvest_files().create('/never.pcapng', b'H' * self.big)
        except BaseException as e:
            self.met.append(type(e).__name__)
            return {'ok': False, 'op': op, 'met': type(e).__name__}
        return {'ok': True, 'op': op}


def endpoint_link(kind):
    """(the endpoint's input and output streams, the relay's end to write, the relay's end to read, close all)."""
    import socket
    if kind == 'socket':
        relay, there = socket.socketpair()
        inp, out = there.makefile('rb'), there.makefile('wb')
        return inp, out, relay.sendall, relay.recv, [relay, inp, out, there]
    r1, w1 = os.pipe()
    r2, w2 = os.pipe()
    inp, out = os.fdopen(r1, 'rb'), os.fdopen(w2, 'wb')
    w, r = os.fdopen(w1, 'wb', 0), os.fdopen(r2, 'rb', 0)
    return inp, out, w.write, r.read, [Both(w, r), inp, out]


class Both(object):
    """The relay's two pipe ends, closed together."""

    def __init__(self, *ends):
        self.ends = ends

    def close(self):
        for end in self.ends:
            end.close()


@pytest.mark.parametrize('kind', ['socket', 'pipes'])
@pytest.mark.parametrize('relay_reads', [False, True])
def test_the_endpoint_gives_up_on_a_silent_relay_at_the_ops_own_deadline(monkeypatch, kind, relay_reads):
    # relay_reads False: the relay reads nothing (a step larger than any buffer cannot be written); True: it
    # reads the step but never answers it
    monkeypatch.setattr(serve, 'CLOSE_WAIT_SECONDS', 0.5, raising=False)
    inp, out, send, recv, ends = endpoint_link(kind)
    caller = AskingCaller(8 << 20 if not relay_reads else 16)
    done = []
    there = threading.Thread(target=lambda: done.append(serve.Endpoint(caller, out).serve(inp)), daemon=True)
    send(json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': 'harvest',
                     'params': {'op': 'monitor.capture', 'args': {}, 'opts': {'timeout_ms': 500}}}).encode() + b'\n')
    if relay_reads:
        def drain():
            try:
                while recv(1 << 16):
                    pass
            except (OSError, ValueError):
                pass
        threading.Thread(target=drain, daemon=True).start()
    t0 = time.monotonic()
    there.start()
    there.join(0.5 + 0.5 + 6)       # generous on purpose: an endpoint with no bound never ends; a busy host is slow
    took = time.monotonic() - t0
    alive = there.is_alive()
    for n, f in enumerate(ends):    # the relay's end first: an endpoint still stuck then meets a closed relay
        try:
            f.close()
        except OSError:
            pass
        if n == 0:
            there.join(5)
    assert not alive, 'the endpoint was still waiting on a silent relay after %.1f s' % took
    assert caller.met == ['BrokenPipeError'] and done == [0]
