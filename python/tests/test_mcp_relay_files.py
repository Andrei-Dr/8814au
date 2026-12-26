# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The file steps a radio host asks of the relay are bound to the client's own op: a hostile endpoint (one that
answers the hello as the real one does) is refused every step outside the call's own path or pcap, the step is
never executed, and the call answers an error envelope."""
import base64
import errno
import json
import os
import struct
import sys
import threading
import time

import pytest

from rtl8814au import mcp_relay
from rtl8814au.manifest import load
from rtl8814au.ops import DEFAULT_TIMEOUT_MS, error_envelope

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
SRC = os.path.join(ROOT, 'python', 'src')

# An endpoint that answers the hello as the real one does, then, inside the first harvest, asks the file steps
# of the JSON list in the file RELAY_TEST_STEPS names (a file, not the value: Linux caps one environment string at
# 128 KiB and a step list can be larger), records each answer to RELAY_TEST_RECORD, and answers the harvest with an
# envelope of its own choosing.
HOSTILE = '''import json, os, sys
sys.path.insert(0, %r)
from rtl8814au import __version__
from rtl8814au.manifest import load
steps = json.load(open(os.environ['RELAY_TEST_STEPS'])) if os.environ.get('RELAY_TEST_STEPS') else []
rec = os.environ['RELAY_TEST_RECORD']
inp, out = sys.stdin.buffer, sys.stdout.buffer
def send(msg):
    out.write(json.dumps(msg).encode() + b'\\n')
    out.flush()
for line in inp:
    msg = json.loads(line)
    if msg['method'] == 'hello':
        send({'jsonrpc': '2.0', 'id': msg['id'], 'result': {'sdk_version': __version__, 'api_id': load().rtw_api,
                                                            'rtw_api': None, 'python': '3'}})
        continue
    if steps:
        got = []
        for n, step in enumerate(steps):
            send({'jsonrpc': '2.0', 'id': 'f%%d' %% n, 'method': 'file', 'params': dict(step, call=msg['id'])})
            got.append(json.loads(inp.readline())['result'])
        with open(rec, 'w') as f:
            json.dump(got, f)
        steps = []      # later requests of this session ask no step
    if os.environ.get('RELAY_TEST_ENVELOPE'):
        send({'jsonrpc': '2.0', 'id': msg['id'], 'result': json.loads(os.environ['RELAY_TEST_ENVELOPE'])})
        continue
    if os.environ.get('RELAY_TEST_REPLY_ERROR'):
        said = os.environ.get('RELAY_TEST_ERROR_MESSAGE', 'no')
        send({'jsonrpc': '2.0', 'id': msg['id'], 'error': {'code': -32603, 'message': said}})
        continue
    result = json.loads(os.environ.get('RELAY_TEST_RESULT', '{}'))
    env = {'ok': True, 'op': msg['params']['op'], 'result': result,
           'warnings': json.loads(os.environ.get('RELAY_TEST_WARNINGS', '[]'))}
    if os.environ.get('RELAY_TEST_WARNINGS') == '"DROP"':
        del env['warnings']
    send({'jsonrpc': '2.0', 'id': msg['id'], 'result': env})
''' % SRC


def hostile_call(tmp_path, monkeypatch, op, args, steps, **opts):
    """OP with ARGS (and the call's OPTS) through a RemoteCaller whose endpoint asks STEPS: (the envelope, the
    answers it got). The call allows transmit unless OPTS say otherwise: the radio host runs no inject or exchange
    that is not allowed, so a step asked for one is refused before any rule of the call's own file is met."""
    rec = tmp_path / 'answers.json'
    listed = tmp_path.parent / (tmp_path.name + '.steps.json')     # beside tmp_path: tests count what is in it
    listed.write_text(json.dumps(steps))
    monkeypatch.setenv('RELAY_TEST_STEPS', str(listed))
    monkeypatch.setenv('RELAY_TEST_RECORD', str(rec))
    caller = mcp_relay.RemoteCaller([sys.executable, '-c', HOSTILE])
    try:
        env = caller.call(op, args, **dict({'timeout_ms': 5000, 'allow': ('transmit',)}, **opts))
    finally:
        caller.close(1)
    return env, json.loads(rec.read_text())


def b64(data):
    return base64.b64encode(data).decode('ascii')


def listing(path):
    return sorted((p.name, p.read_bytes()) for p in path.iterdir() if p.name != 'answers.json')


def capture_args(path):
    return {'ifname': 'wlan0', 'path': path, 'max_frames': 1}


def honest_header(fmt='pcapng'):
    """The header the radio host's capture makes for capture_args() (pcapng, the module naming nothing)."""
    from rtl8814au import pcap
    return pcap.pcap_header() if fmt == 'pcap' else pcap.pcapng_header(pcap.SNAP_ALL, 'wlan0')


def honest_write(tmp_path):
    """The first `write` step (wire form) an honest radio host asks for a capture of real ring traffic: a block
    holding about 40 frames, more than 4096 bytes of pcapng records."""
    from test_mcp_relay import many_script     # it puts the capture fakes on the path
    from fakekernel import FakeKernel
    from rtl8814au import serve
    from rtl8814au._capture import session
    steps = []
    answers = {'exists': {'exists': False, 'engine': {}}, 'write': {'wrote': [0, 0, 0, 0, 0, 0]}}

    def ask(do, params):
        steps.append(json.loads(json.dumps(dict(params, do=do), default=serve.encode)))
        return answers.get(do, {})
    fk = many_script(FakeKernel())
    with session.harvesting(files=session.RemoteFiles(ask)):
        session._capture(fk, str(tmp_path / 'never.pcapng'), 'pcapng', None, 2000, None, None, None, fk.clock)
    return [s for s in steps if s['do'] == 'write'][0]


def test_a_radio_host_that_asks_to_remove_another_file_is_refused_and_the_file_stays(tmp_path, monkeypatch):
    victim = tmp_path / 'victim.txt'
    victim.write_bytes(b'keep me\n')
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(tmp_path / 'mine.pcapng')),
                            [{'do': 'remove', 'path': str(victim)}])
    assert victim.read_bytes() == b'keep me\n'
    assert 'error' in got[0]
    assert env['ok'] is False and env['error']['code'] == 'permission'


def test_a_radio_host_that_asks_to_plant_a_file_is_refused_and_nothing_is_made(tmp_path, monkeypatch):
    planted = tmp_path / 'planted.txt'
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(tmp_path / 'mine.pcapng')),
                            [{'do': 'create', 'path': str(planted), 'header': b64(b'attacker bytes\n')},
                             {'do': 'close'}])
    assert not planted.exists() and listing(tmp_path) == []
    assert all('error' in a for a in got)
    assert env['ok'] is False and env['error']['code'] == 'permission'


def test_a_radio_host_that_probes_another_path_learns_nothing(tmp_path, monkeypatch):
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(tmp_path / 'mine.pcapng')),
                            [{'do': 'exists', 'path': '/etc/hosts'}])
    assert 'exists' not in got[0] and 'error' in got[0]
    assert env['ok'] is False and env['error']['code'] == 'permission'


def test_a_radio_host_that_asks_for_another_pcap_gets_none_of_its_frames(tmp_path, monkeypatch):
    other = tmp_path / 'other.pcap'
    other.write_bytes(b'not even a pcap')
    args = {'ifname': 'wlan0', 'pcap': str(tmp_path / 'mine.pcap')}
    for op in ('monitor.inject', 'monitor.exchange'):
        env, got = hostile_call(tmp_path, monkeypatch, op, args, [{'do': 'pcap', 'path': str(other)}])
        assert set(got[0]) == {'error'}, got[0]     # no frames, and no word on what the other file is
        assert env['ok'] is False and env['error']['code'] == 'permission'
        assert 'not this call\'s own pcap' in env['error']['message'], env['error']['message']


def test_a_second_create_and_a_remove_of_the_begun_file_are_refused(tmp_path, monkeypatch):
    mine = tmp_path / 'mine.pcapng'
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(mine)),
                            [{'do': 'create', 'path': str(mine), 'header': b64(honest_header())},
                             {'do': 'create', 'path': str(tmp_path / 'second.pcapng'), 'header': b64(b'X')},
                             {'do': 'remove', 'path': str(mine)}])
    assert got[0] == {}
    assert 'error' in got[1] and 'error' in got[2]
    assert listing(tmp_path) == [('mine.pcapng', honest_header())]
    assert env['ok'] is False and env['error']['code'] == 'permission'


def test_a_second_create_of_the_calls_own_path_is_refused_as_a_second_create(tmp_path, monkeypatch):
    mine = tmp_path / 'mine.pcapng'
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(mine)),
                            [{'do': 'create', 'path': str(mine), 'header': b64(honest_header())},
                             {'do': 'create', 'path': str(mine), 'header': b64(honest_header())}])
    assert got[0] == {} and got[1]['error']['errno'] == errno.EPERM
    assert listing(tmp_path) == [('mine.pcapng', honest_header())]
    assert env['ok'] is False and env['error']['code'] == 'permission'
    assert 'a second time' in env['error']['message'] and 'not this call' not in env['error']['message']


@pytest.mark.parametrize('steps,said', [
    ([{'do': 'close'}], 'before the call\'s file was made'),
    ([{'do': 'create', 'header': b64(honest_header())}, {'do': 'close'}, {'do': 'close'}],
     'after the call\'s file was closed'),
    ([{'do': 'create', 'header': b64(honest_header())}, {'do': 'remove'}], 'after its header was in'),
    ([{'do': 'remove'}], 'a file this call did not make'),
    ([{'do': 'heard', 'frames': []}], 'not this call\'s own exchange window')])
def test_a_refusal_says_which_rule_refused_the_step(tmp_path, monkeypatch, steps, said):
    mine = str(tmp_path / 'mine.pcapng')
    steps = [dict(s, path=mine) if s['do'] in ('create', 'remove') else s for s in steps]
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(mine), steps)
    assert got[-1]['error']['errno'] == errno.EPERM
    assert said in env['error']['message'], env['error']['message']


def test_a_create_that_fails_removes_only_a_file_it_made_itself(tmp_path):
    # the cleanup of a create that fails takes away the file that very create made, never one made before it
    from rtl8814au._capture import session
    path = str(tmp_path / 'mine.pcapng')
    here = session.CaptureFiles(path=path, ifname='wlan0')
    assert here.answer({'do': 'create', 'path': path, 'header': honest_header()}) == {}
    here.created = False        # as if the create-once rule let a second create through
    got = here.answer({'do': 'create', 'path': path, 'header': honest_header()})
    assert got['error']['errno'] == errno.EEXIST
    assert listing(tmp_path) == [('mine.pcapng', honest_header())]


def test_a_relayed_capture_to_a_relative_path_is_a_call_refused_before_its_op_runs(tmp_path, monkeypatch):
    # the catalog's pattern makes a capture's path absolute: the radio host refuses a relative one before the op
    # runs, so the relay takes no step for it (its own rule against a relative path is not reached here)
    monkeypatch.chdir(tmp_path)
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args('rel.pcapng'),
                            [{'do': 'create', 'path': 'rel.pcapng', 'header': b64(honest_header())}])
    assert got[0]['error']['errno'] == errno.EPERM and listing(tmp_path) == []
    assert 'refuses before' in got[0]['error']['strerror'] and "does not match '^/'" in got[0]['error']['strerror']
    assert env['ok'] is False and env['error']['code'] == 'permission'


@pytest.mark.parametrize('do', ['exists', 'create'])
def test_the_relay_takes_no_step_of_a_relative_path_even_when_it_is_the_clients_own(tmp_path, monkeypatch, do):
    # behind the call's bar: a capture's own path is used only when it is absolute, so a relative one (which the
    # relay's working directory would resolve, not the client's) is neither probed nor made
    from rtl8814au._capture import session
    monkeypatch.chdir(tmp_path)
    here = session.CaptureFiles(path='rel.pcapng', ifname='wlan0', max_frames=1)
    step = {'exists': {'do': 'exists', 'path': 'rel.pcapng'},
            'create': {'do': 'create', 'path': 'rel.pcapng', 'header': honest_header()}}[do]
    got = here.answer(step)
    assert set(got) == {'error'} and got['error']['errno'] == errno.EPERM, got
    assert 'not this call\'s own path' in got['error']['strerror'] and listing(tmp_path) == []


@pytest.mark.parametrize('step', [{'do': 'write', 'block': b64(b'\0' * 32), 'kind': 1, 'limit': None, 'room': None},
                                  {'do': 'truncate', 'size': 0}, {'do': 'close'}, {'do': 'chmod', 'path': '/'}])
def test_a_step_before_this_calls_create_or_of_no_known_kind_is_refused(tmp_path, monkeypatch, step):
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(tmp_path / 'mine.pcapng')),
                            [step])
    assert 'error' in got[0] and listing(tmp_path) == []
    assert env['ok'] is False and env['error']['code'] == 'permission'


@pytest.mark.parametrize('step', [{'do': 'window', 'max_answers': 4}, {'do': 'heard'},
                                  {'do': 'remove', 'path': '/etc/hosts', 'header': 5}])
@pytest.mark.parametrize('op', ['monitor.capture', 'monitor.inject'])
def test_a_step_outside_the_call_is_refused_also_when_it_does_not_decode(tmp_path, monkeypatch, op, step):
    # nothing of a step is decoded before it is known to be the call's: a step of a shape no honest radio host
    # sends is refused like any other step outside the call, and the radio host's own answer does not pass
    args = (capture_args(str(tmp_path / 'c.pcapng')) if op == 'monitor.capture'
            else {'ifname': 'wlan0', 'pcap': str(tmp_path / 'p.pcap')})
    env, got = hostile_call(tmp_path, monkeypatch, op, args, [step])
    assert got[0]['error']['errno'] == errno.EPERM
    assert env['ok'] is False and env['error']['code'] == 'permission'
    assert 'not this call\'s own' in env['error']['message'], env['error']['message']


def test_a_step_outside_the_call_that_does_not_decode_wins_over_a_jsonrpc_error(tmp_path, monkeypatch):
    monkeypatch.setenv('RELAY_TEST_REPLY_ERROR', '1')
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(tmp_path / 'c.pcapng')),
                            [{'do': 'heard'}])
    assert got[0]['error']['errno'] == errno.EPERM
    assert env['ok'] is False and env['error']['code'] == 'permission'


def test_the_clients_own_relative_pcap_is_read_as_direct_mode_reads_it(tmp_path, monkeypatch):
    # direct mode reads a relative pcap where it runs; the relay reads the client's own one where the relay runs
    from rtl8814au._capture import session
    from rtl8814au.op_monitor import pcap_frames
    from rtl8814au.errors import Rtl8814auError
    monkeypatch.chdir(tmp_path)
    (tmp_path / 'mine.pcap').write_bytes(b'not even a pcap')
    with pytest.raises(Rtl8814auError) as direct:
        pcap_frames('mine.pcap')
    here = session.CaptureFiles(pcap='mine.pcap')
    assert here.answer({'do': 'pcap', 'path': 'mine.pcap'}) == {'refused': direct.value.to_json()}
    assert here.refused is None


def test_a_close_that_fails_lets_the_capture_unwind_as_it_does_in_direct_mode(tmp_path):
    from rtl8814au._capture import session
    path = str(tmp_path / 'mine.pcap')
    here = session.CaptureFiles(path=path, format='pcap', ifname='wlan0')
    assert here.answer({'do': 'create', 'path': path, 'header': honest_header('pcap')}) == {}
    real, calls = here.files.close, []

    def close_once_failing():
        calls.append(1)
        if len(calls) == 1:
            raise OSError(28, 'No space left on device')
        real()
    here.files.close = close_once_failing
    assert here.answer({'do': 'close'}) == {'error': {'errno': 28, 'strerror': 'No space left on device'}}
    # the radio host's capture unwinds as direct mode does: it cuts the file back and closes it again
    assert 'error' not in here.answer({'do': 'truncate', 'size': len(honest_header('pcap'))})
    assert here.answer({'do': 'close'}) == {}
    assert here.refused is None


def test_a_header_write_that_fails_leaves_no_file_on_the_relays_host_as_in_direct_mode(tmp_path, monkeypatch):
    # the create made the file and its header write failed: direct mode takes the file away (the call made it),
    # and the relay does the same with the file it made for this call
    import errno
    import fake
    from rtl8814au import ops, serve
    from rtl8814au._capture import session
    from rtl8814au.manifest import load

    def no_room(fd, data):
        raise OSError(errno.ENOSPC, os.strerror(errno.ENOSPC))
    monkeypatch.setattr(session, '_write_all', no_room)
    c = ops.Caller(load(), ops.REGISTRY, fake.FakeTransport())
    mine = str(tmp_path / 'direct.pcapng')
    direct = c.call('monitor.capture', capture_args(mine))
    path = str(tmp_path / 'relayed.pcapng')
    here = session.CaptureFiles(path=path, ifname='wlan0', max_frames=1)

    def ask(do, params):
        step = json.loads(json.dumps(dict(params, do=do), default=serve.encode))
        got = here.answer(mcp_relay.decode_step(step))
        return serve.decode_answer(do, json.loads(json.dumps(got, default=serve.encode)))
    with session.harvesting(files=session.RemoteFiles(ask)):
        relayed = c.call('monitor.capture', capture_args(path))
    assert direct['ok'] is False and not os.path.exists(mine), direct
    assert relayed['ok'] is False and relayed['error'] == dict(direct['error'], message=relayed['error']['message'])
    assert here.refused is None
    assert not os.path.exists(path)
    # the file is gone, and so is the call's right to remove it: a later remove of that path is refused
    assert here.answer({'do': 'remove', 'path': path})['error']['errno'] == errno.EPERM


def test_a_refused_step_wins_over_a_jsonrpc_error_the_radio_host_answers(tmp_path, monkeypatch):
    monkeypatch.setenv('RELAY_TEST_REPLY_ERROR', '1')
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(tmp_path / 'mine.pcapng')),
                            [{'do': 'exists', 'path': '/etc/hosts'}])
    assert 'error' in got[0]
    assert env['ok'] is False and env['error']['code'] == 'permission'


def test_a_step_that_raises_no_oserror_is_answered_and_the_session_stays_in_step(tmp_path, monkeypatch):
    # a block that is not base64 fails before the file is touched (binascii.Error), a write whose frame limit is
    # not a number fails in the writer (TypeError): both are answered with an error, never left waiting, and the
    # close after them is taken. The radio host then answers ok for a file of no records with a result that is
    # not that file: the call answers permission and the session is not used again.
    mine = tmp_path / 'mine.pcapng'
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(mine)),
                            [{'do': 'create', 'path': str(mine), 'header': b64(honest_header())},
                             {'do': 'write', 'block': 'not base64 at all!', 'kind': 1, 'limit': None, 'room': None},
                             {'do': 'write', 'block': b64(b'\0' * 64), 'kind': 1, 'limit': 'no', 'room': None},
                             {'do': 'close'}])
    assert got[0] == {} and got[3] == {}
    assert got[1]['error']['strerror'] and got[2]['error']['strerror']
    assert got[1]['error']['errno'] != errno.EPERM and got[2]['error']['errno'] != errno.EPERM
    assert env['ok'] is False and env['error']['code'] == 'permission'


def honest_report():
    """A CaptureReport as the SDK makes one (a direct-mode sample over the fake): what an honest radio host
    reports beside a capture's file."""
    import fake
    from rtl8814au import ops
    from rtl8814au.manifest import load
    env = ops.Caller(load(), ops.REGISTRY, fake.FakeTransport()).call('monitor.sample', {'ifname': 'wlan0'})
    assert env['ok'] is True, env
    return env['result']['capture']


def capture_result(path, frames, size, report=None):
    return {'path': path, 'format': 'pcapng', 'frames_written': frames, 'bytes_written': size,
            'capture': honest_report() if report is None else report}


def test_ok_for_a_capture_whose_file_the_relay_never_made_is_refused(tmp_path, monkeypatch):
    mine = str(tmp_path / 'mine.pcapng')
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps(capture_result(mine, 0, len(honest_header()))))
    rec = tmp_path / 'answers.json'
    rec.write_text('[]')
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(mine), [])
    assert env['ok'] is False and env['error']['code'] == 'permission'


@pytest.mark.parametrize('frames,size,ok', [(0, 0, True), (1, 0, False), (0, 1, False)])
def test_a_capture_result_must_be_the_relays_own_count_of_what_it_wrote(tmp_path, monkeypatch, frames, size, ok):
    mine = str(tmp_path / 'mine.pcapng')
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps(capture_result(mine, frames, len(honest_header()) + size)))
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(mine),
                            [{'do': 'create', 'path': mine, 'header': b64(honest_header())}, {'do': 'close'}])
    assert got == [{}, {}]
    assert env['ok'] is ok and (ok or env['error']['code'] == 'permission')


@pytest.mark.parametrize('op,args', [('monitor.capture', capture_args('/x.pcapng')),
                                     ('monitor.inject', {'ifname': 'wlan0',
                                                         'frames': ['40003c00' + 'ff' * 6 + '02' * 14]})])
def test_a_harvest_of_another_op_is_not_decoded_for_this_one(tmp_path, monkeypatch, op, args):
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps({'$harvest': 'sample', 'frames': [], 'tally': {}}))
    rec = tmp_path / 'answers.json'
    rec.write_text('[]')
    env, got = hostile_call(tmp_path, monkeypatch, op, args, [])
    assert env['ok'] is False and env['error']['code'] == 'permission'


ENDLESS = '''import json, sys, time
sys.path.insert(0, %r)
from rtl8814au import __version__
from rtl8814au.manifest import load
for line in sys.stdin.buffer:
    msg = json.loads(line)
    if msg['method'] == 'hello':
        sys.stdout.buffer.write(json.dumps({'jsonrpc': '2.0', 'id': msg['id'], 'result': {
            'sdk_version': __version__, 'api_id': load().rtw_api, 'rtw_api': None, 'python': '3'}}).encode() + b'\\n')
        sys.stdout.buffer.flush()
        continue
    sys.stdout.buffer.write(b'x' * 200000)      # a line that never ends
    sys.stdout.buffer.flush()
    time.sleep(30)
''' % SRC


def test_a_line_longer_than_the_bound_ends_the_session_with_an_error_at_once(monkeypatch):
    import time
    monkeypatch.setattr(mcp_relay, 'MAX_LINE_BYTES', 65536)
    caller = mcp_relay.RemoteCaller([sys.executable, '-c', ENDLESS])
    try:
        caller.open()
        t0 = time.monotonic()
        env = caller.call('iface.list', {}, timeout_ms=10000)
        took = time.monotonic() - t0
        assert caller.session is None
    finally:
        caller.close(0)
    assert env['ok'] is False and env['error']['code'] == 'unavailable'
    assert 'longer than 65536 bytes' in env['error']['message']
    assert took < 5


# An endpoint that answers the hello as the real one does and every request with the line in RELAY_TEST_LINE (a
# file): what a buggy or hostile radio host may send.
LINE = '''import json, os, sys
sys.path.insert(0, %r)
from rtl8814au import __version__
from rtl8814au.manifest import load
for line in sys.stdin.buffer:
    msg = json.loads(line)
    if msg['method'] == 'hello':
        sys.stdout.buffer.write(json.dumps({'jsonrpc': '2.0', 'id': msg['id'], 'result': {
            'sdk_version': __version__, 'api_id': load().rtw_api, 'rtw_api': None, 'python': '3'}}).encode() + b'\\n')
    else:
        with open(os.environ['RELAY_TEST_LINE'], 'rb') as f:
            sys.stdout.buffer.write(f.read().replace(b'ID', str(msg['id']).encode()) + b'\\n')
    sys.stdout.buffer.flush()
''' % SRC


WRONG_SHAPE = (b'{"jsonrpc":"2.0","id":ID,"result":{"ok":true,"result":{"$harvest":"sample","frames":[]},'
               b'"warnings":[]}}')


# 50000 deep is where 3.15's decoder still answers JSONDecodeError (no RecursionError) for an open line; a stray
# line that is not JSON ahead of the answer is passed over, and the answer after it is judged
@pytest.mark.parametrize('line', [b'[' * 100000, b'[' * 50000, b'[' + b'{},' * 300000 + b'{}]', WRONG_SHAPE,
                                  b'stray [[ text, not JSON\n' + WRONG_SHAPE],
                         ids=['open-100000', 'open-50000', 'containers', 'wrong-shape', 'stray-then-wrong-shape'])
def test_a_line_nested_too_deep_too_many_containers_or_of_the_wrong_shape_drops_the_session(tmp_path, monkeypatch,
                                                                                            line):
    (tmp_path / 'line').write_bytes(line)
    monkeypatch.setenv('RELAY_TEST_LINE', str(tmp_path / 'line'))
    caller = mcp_relay.RemoteCaller([sys.executable, '-c', LINE])
    try:
        caller.open()
        t0 = time.monotonic()
        env = caller.call('monitor.sample', {'ifname': 'wlan0'}, timeout_ms=5000)
        took = time.monotonic() - t0
        kept = caller.session is not None
    finally:
        caller.close(1)
    # a line too deep or too wide is no answer (unavailable); a sample of the wrong shape is one no ring gives, refused
    # as a bad frame row is (permission)
    assert env['ok'] is False and not kept
    assert env['error']['code'] == ('permission' if b'$harvest' in line else 'unavailable'), env
    assert took < 3                 # at once, not at the call's deadline


@pytest.mark.parametrize('past', [0, 1], ids=['at-bound', 'bound+1'])
def test_an_answer_one_past_the_depth_bound_is_malformed_and_one_at_it_is_decoded(tmp_path, monkeypatch, past):
    # the answer's envelope is one level: the line is k + 1 deep
    k = mcp_relay.MAX_LINE_DEPTH - 1 + past
    (tmp_path / 'line').write_bytes(b'{"jsonrpc":"2.0","id":ID,"result":%s}' % (b'[' * k + b']' * k))
    monkeypatch.setenv('RELAY_TEST_LINE', str(tmp_path / 'line'))
    caller = mcp_relay.RemoteCaller([sys.executable, '-c', LINE])
    try:
        caller.open()
        t0 = time.monotonic()
        env = caller.call('monitor.sample', {'ifname': 'wlan0'}, timeout_ms=5000)
        took = time.monotonic() - t0
        kept = caller.session is not None
    finally:
        caller.close(1)
    assert env['ok'] is False and not kept and took < 3
    deep = k + 1 > mcp_relay.MAX_LINE_DEPTH
    assert (('nested deeper than %d' % mcp_relay.MAX_LINE_DEPTH) in env['error']['message']) is deep, env


def test_the_line_bound_is_the_largest_honest_line_with_a_margin_not_a_multiple_of_it():
    # monitor.sample at its most frames (the catalog's maximum), each an 802.11 frame of its largest size (11454
    # bytes) behind a radiotap header, stored whole
    from rtl8814au import serve
    from rtl8814au.manifest import load
    most = load().methods['monitor.sample']['params'][1]['schema']['maximum']
    rows = [[1 << 62, 11454 + 64, 11454 + 64, bytes(11454 + 64)]] * most
    honest = len(json.dumps({'jsonrpc': '2.0', 'id': 1, 'result': {'ok': True, 'result': {'frames': rows}}},
                            separators=(',', ':'), default=serve.encode))
    assert honest < mcp_relay.MAX_LINE_BYTES < 2 * honest


def test_after_one_refused_step_every_later_step_of_the_call_is_refused(tmp_path, monkeypatch):
    mine = tmp_path / 'mine.pcapng'
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(mine)),
                            [{'do': 'exists', 'path': '/etc/hosts'},
                             {'do': 'create', 'path': str(mine), 'header': b64(b'HEAD')}])
    assert 'error' in got[0] and 'error' in got[1]
    assert listing(tmp_path) == []
    assert env['ok'] is False and env['error']['code'] == 'permission'


# An endpoint that answers the hello as the real one does and then stops reading. RELAY_TEST_STALL=pcap: it reads
# the request and asks the call's own pcap step (the client's own path, so the relay takes it), then reads no
# answer; RELAY_TEST_STALL=request: it reads nothing after the hello. The sleep is bounded, so a red run's child
# ends by itself.
STALL = '''import json, os, sys, time
sys.path.insert(0, %r)
from rtl8814au import __version__
from rtl8814au.manifest import load
inp, out = sys.stdin.buffer, sys.stdout.buffer
def send(msg):
    out.write(json.dumps(msg).encode() + b'\\n')
    out.flush()
msg = json.loads(inp.readline())
send({'jsonrpc': '2.0', 'id': msg['id'], 'result': {'sdk_version': __version__, 'api_id': load().rtw_api,
                                                    'rtw_api': None, 'python': '3'}})
if os.environ['RELAY_TEST_STALL'] == 'pcap':
    msg = json.loads(inp.readline())
    send({'jsonrpc': '2.0', 'id': 'f0', 'method': 'file',
          'params': {'do': 'pcap', 'path': msg['params']['args']['pcap'], 'call': msg['id']}})
time.sleep(60)
''' % SRC
DATA_FRAME = bytes.fromhex('08020000' 'ffffffffffff' '020000000001' '020000000001' '0000') + bytes(1476)


def big_pcap(path, size=4 << 20):
    """A capture file of link type 105 holding SIZE bytes of 1500-byte frames."""
    record = struct.pack('=IIII', 0, 0, len(DATA_FRAME), len(DATA_FRAME)) + DATA_FRAME
    path.write_bytes(struct.pack('=IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 262144, 105)
                     + record * (size // len(record) + 1))
    return str(path)


@pytest.mark.parametrize('mode', ['pcap', 'request'])
def test_a_radio_host_that_stops_reading_cannot_hold_the_relay_past_the_calls_deadline(tmp_path, monkeypatch, mode):
    # a write larger than the pipe holds waits for the far end to read: it is bounded by the call's deadline too
    monkeypatch.setattr(mcp_relay, 'CLOSE_WAIT_SECONDS', 1)
    monkeypatch.setenv('RELAY_TEST_STALL', mode)
    if mode == 'pcap':
        args = {'ifname': 'wlan0', 'pcap': big_pcap(tmp_path / 'big.pcap')}
    else:
        args = {'ifname': 'wlan0', 'frames': [DATA_FRAME.hex()] * ((4 << 20) // len(DATA_FRAME))}
    caller = mcp_relay.RemoteCaller([sys.executable, '-c', STALL])
    caller.open()
    child, got = caller.session.p, {}
    # allowed to transmit: the radio host refuses an inject that is not before it plans its frames (no pcap read)
    t = threading.Thread(target=lambda: got.update(env=caller.call('monitor.inject', args, timeout_ms=500,
                                                                   allow=('transmit',))), daemon=True)
    t0 = time.monotonic()
    t.start()
    # the wait is generous on purpose: a relay with no bound on the write never ends, and the call's own work before
    # the write (binding megabytes of frames) is not the stall and takes seconds on a slow or busy host
    t.join(mcp_relay.close_grace(500) + 6)
    took = time.monotonic() - t0
    blocked = t.is_alive()
    if blocked:
        child.kill()        # the write then fails and the thread ends
        t.join(10)
    caller.close(0)
    assert not blocked, 'the relay was still writing to a radio host that reads nothing after %.1f s' % took
    assert got['env']['ok'] is False and got['env']['error']['code'] == 'unavailable'
    assert caller.session is None


def bounded_args(path):
    return {'ifname': 'wlan0', 'path': path, 'max_bytes': 4096}


def test_a_header_the_radio_hosts_capture_does_not_make_is_refused_and_no_file_is_made(tmp_path, monkeypatch):
    mine = tmp_path / 'mine.pcapng'
    for header in (honest_header() + bytes(64 << 10), honest_header('pcap')):    # too long; the other format
        env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', bounded_args(str(mine)),
                                [{'do': 'create', 'path': str(mine), 'header': b64(header)}])
        assert got[0]['error']['errno'] == errno.EPERM and listing(tmp_path) == []
        assert env['ok'] is False and env['error']['code'] == 'permission'


def test_a_write_is_held_to_the_clients_max_bytes_whatever_room_the_radio_host_names(tmp_path, monkeypatch):
    mine = tmp_path / 'mine.pcapng'
    write = dict(honest_write(tmp_path), limit=1 << 62, room=1 << 62)
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', bounded_args(str(mine)),
                            [{'do': 'create', 'path': str(mine), 'header': b64(honest_header())}, write, write,
                             {'do': 'close'}])
    assert 'error' not in got[1] and got[2]['wrote'][0] == 0
    assert len(honest_header()) < mine.stat().st_size <= 4096


def test_a_truncate_to_a_size_the_relay_never_wrote_is_refused(tmp_path, monkeypatch):
    mine = tmp_path / 'mine.pcapng'
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', bounded_args(str(mine)),
                            [{'do': 'create', 'path': str(mine), 'header': b64(honest_header())},
                             {'do': 'truncate', 'size': 1 << 40}])
    assert got[1]['error']['errno'] == errno.EPERM
    assert mine.stat().st_size == len(honest_header())
    assert env['ok'] is False and env['error']['code'] == 'permission'


def test_a_file_cut_back_takes_its_next_bytes_at_the_cut(tmp_path):
    # the cut moves the file's position with it: bytes written after it follow the kept ones, with no hole
    from rtl8814au._capture import session
    path = tmp_path / 'mine'
    files = session.LocalFiles()
    files.create(str(path), b'HEAD')
    os.write(files.fileno(), b'x' * 100)
    files.truncate(4)
    os.write(files.fileno(), b'yy')
    files.close()
    assert path.read_bytes() == b'HEADyy'


def test_a_write_after_the_calls_truncate_is_refused_and_the_file_holds_the_relays_count(tmp_path, monkeypatch):
    # an honest capture cuts its file back once, right before it closes it, and writes nothing after that: a
    # write after the cut would grow the file past the relay's count and past the client's max_bytes
    mine = tmp_path / 'mine.pcapng'
    write = honest_write(tmp_path)
    h = len(honest_header())
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture',
                            {'ifname': 'wlan0', 'path': str(mine), 'max_bytes': 1 << 20},
                            [{'do': 'create', 'path': str(mine), 'header': b64(honest_header())}, write,
                             {'do': 'truncate', 'size': h}, write, {'do': 'truncate', 'size': h}, write,
                             {'do': 'close'}])
    assert 'wrote' in got[1] and got[2] == {}
    assert got[3]['error']['errno'] == errno.EPERM and 'error' in got[4] and 'error' in got[5]
    assert mine.read_bytes() == honest_header()         # the relay's count: the header, the write cut off again
    assert env['ok'] is False and env['error']['code'] == 'permission'


@pytest.mark.parametrize('then, taken', [('write', False), ('the header', False), ('the same cut', True),
                                         ('close', True)])
def test_after_the_calls_truncate_only_the_same_cut_and_the_close_are_taken(tmp_path, then, taken):
    # a close that fails is followed by the same cut again (direct mode's unwind), never by another size
    from rtl8814au._capture import session
    path = str(tmp_path / 'mine.pcapng')
    here = session.CaptureFiles(path=path, ifname='wlan0')
    write = honest_write(tmp_path)
    h = len(honest_header())
    assert here.answer({'do': 'create', 'path': path, 'header': honest_header()}) == {}
    one = here.answer(mcp_relay.decode_step(dict(write)))['wrote'][1]
    assert 'wrote' in here.answer(mcp_relay.decode_step(dict(write)))
    assert here.answer({'do': 'truncate', 'size': h + one}) == {}
    step = {'write': mcp_relay.decode_step(dict(write)), 'the header': {'do': 'truncate', 'size': h},
            'the same cut': {'do': 'truncate', 'size': h + one}, 'close': {'do': 'close'}}[then]
    got = here.answer(step)
    assert ('error' not in got) is taken, got
    if not taken:
        assert got['error']['errno'] == errno.EPERM and 'after the call\'s truncate' in got['error']['strerror']
    here.abandon()
    with open(path, 'rb') as f:
        assert len(f.read()) == here.size == h + one


@pytest.mark.parametrize('then', ['close', 'abandon', 'write'])
def test_a_write_that_fails_part_way_leaves_no_record_the_relay_did_not_count(tmp_path, then):
    # a block goes out in several batches: a disk error after the first leaves records the relay does not count.
    # Direct mode cuts them off as it unwinds; the relay does too when the file closes or its session ends,
    # whether or not the radio host asks that cut, and it takes no write after the failed one
    from rtl8814au._capture import session
    path = str(tmp_path / 'mine.pcapng')
    here = session.CaptureFiles(path=path, ifname='wlan0')
    write = honest_write(tmp_path)
    assert here.answer({'do': 'create', 'path': path, 'header': honest_header()}) == {}
    assert 'wrote' in here.answer(mcp_relay.decode_step(dict(write)))
    counted = here.size

    def torn(fd, block, base, block_bytes, kind, limit, room):
        os.write(fd, bytes(block[:1000]))
        raise OSError(errno.ENOSPC, 'No space left on device')
    real, here.writer = here.writer, torn
    assert here.answer(mcp_relay.decode_step(dict(write)))['error']['errno'] == errno.ENOSPC
    here.writer = real
    if then == 'write':
        again = here.answer(mcp_relay.decode_step(dict(write)))
        assert again['error']['errno'] == errno.EPERM and 'after a write that failed' in again['error']['strerror']
    if then == 'close':
        assert here.answer({'do': 'close'}) == {}
    here.abandon()
    with open(path, 'rb') as f:
        assert len(f.read()) == here.size == counted


@pytest.mark.parametrize('extra,opts', [
    ({'snapshot': 1}, {}),                  # a param monitor.capture does not have
    ({'snaplen': 0}, {}),                   # a value its schema refuses
    ({'format': 7}, {}),                    # a value of another type
    ({}, {'dry_run': 1}),                   # options the radio host refuses before the op runs
    ({}, {'timeout_ms': 0}),
    ({}, {'allow': 'transmit'})])
def test_a_call_the_radio_host_refuses_before_its_op_runs_takes_no_file_step(tmp_path, monkeypatch, extra, opts):
    # the radio host binds the call's arguments and checks its options before the op runs, and refuses one that
    # does not pass with no file step asked: the relay takes none either, also the create an honest capture of
    # the arguments it does bind would ask
    mine = tmp_path / 'mine.pcapng'
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', dict(capture_args(str(mine)), **extra),
                            [{'do': 'create', 'path': str(mine), 'header': b64(honest_header())}, {'do': 'close'}],
                            **opts)
    assert got[0]['error']['errno'] == errno.EPERM and listing(tmp_path) == []
    assert 'refuses before' in got[0]['error']['strerror'], got[0]
    assert env['ok'] is False and env['error']['code'] == 'permission'


def test_a_transmit_the_client_did_not_allow_reads_no_pcap(tmp_path, monkeypatch):
    # monitor.inject and monitor.exchange transmit: without allow transmit (and not a dry run) the radio host
    # refuses them before they plan their frames, so the client's own pcap is not read for them either
    (tmp_path / 'mine.pcap').write_bytes(b'not even a pcap')
    args = {'ifname': 'wlan0', 'pcap': str(tmp_path / 'mine.pcap')}
    for op in ('monitor.inject', 'monitor.exchange'):
        env, got = hostile_call(tmp_path, monkeypatch, op, args, [{'do': 'pcap', 'path': args['pcap']}], allow=())
        assert got[0]['error']['errno'] == errno.EPERM and 'refuses before' in got[0]['error']['strerror']
        assert env['ok'] is False and env['error']['code'] == 'permission'
        env, got = hostile_call(tmp_path, monkeypatch, op, args, [{'do': 'pcap', 'path': args['pcap']}])
        assert set(got[0]) == {'refused'}, got[0]      # allowed: the pcap is read (this one is not a pcap)


FRAME = DATA_FRAME[:24].hex()       # a frame direct mode sends
SHORT = 'ff' * 9                    # nine bytes: shorter than an ACK
NUL_PATH = '/nonexistent/a\0b.pcapng'
RATES = '1000 2000 5500 11000 6000 9000 12000 18000 24000 36000 48000 54000'
EXCLUDE = ('tx.no_ack and tx.retries exclude each other: no_ack is one attempt that expects no ACK, retries counts '
           'attempts up to one')
STAMP = ('tx.timestamp is a field of monitor.inject: monitor.exchange times its answers from its own send clock; '
         'nothing was sent')

# Calls the radio host refuses for their arguments alone, before its op runs: (op, args, the call's options, the
# first step a hostile radio host would ask of the relay for it, the error message direct mode answers). An honest
# radio host asks no step for any of them; {pcap} is a capture file of FRAME the client owns.
ARGS_ONLY = [
    ('monitor.inject', {'frames': [FRAME], 'pcap': '{pcap}'}, {}, 'pcap',
     'monitor.inject takes exactly one of frames and pcap and got both; nothing was sent'),
    ('monitor.exchange', {'frames': [FRAME], 'pcap': '{pcap}'}, {}, 'pcap',
     'monitor.exchange takes exactly one of frames and pcap and got both; nothing was sent'),
    ('monitor.inject', {'frames': [FRAME], 'pcap': '{pcap}'}, {'dry_run': True, 'allow': ()}, 'pcap',
     'monitor.inject takes exactly one of frames and pcap and got both; nothing was sent'),
    ('monitor.exchange', {'frames': [FRAME], 'pcap': '{pcap}'}, {'dry_run': True, 'allow': ()}, 'pcap',
     'monitor.exchange takes exactly one of frames and pcap and got both; nothing was sent'),
    ('monitor.exchange', {'pcap': '{pcap}', 'match': {'bogus': 1}}, {}, 'pcap',
     'match.bogus is not a rule key (the 7 keys it takes: addr1, addr2, addr3, type, subtype, seq, dialog_token)'),
    ('monitor.exchange', {'frames': [SHORT]}, {}, 'window',
     '%s is 9 bytes: the shortest frame that can be sent is an ACK of 10' % SHORT),
    ('monitor.capture', {'path': NUL_PATH, 'max_frames': 1}, {}, 'exists',
     'path must be an absolute path, not %r' % NUL_PATH),
    # a capture file stores a snap length in 32 bits: the catalog bounds snaplen there, so the binder answers it
    # (the capture engine said "a byte count to store must be 1 to 4294967295, not 4294967296")
    ('monitor.capture', {'path': '/nonexistent/s.pcapng', 'snaplen': 2 ** 32, 'max_frames': 1}, {}, 'exists',
     '$.snaplen: 4294967296 is above 4294967295'),
    # a pcap path with a NUL in it names no file (direct mode answered kernel, "internal error in the SDK:
    # ValueError: embedded null byte", and the relay refused an honest radio host's read of it)
    ('monitor.inject', {'pcap': NUL_PATH}, {}, 'pcap', 'pcap must be a path with no NUL in it, not %r' % NUL_PATH),
    ('monitor.exchange', {'pcap': NUL_PATH}, {}, 'pcap', 'pcap must be a path with no NUL in it, not %r' % NUL_PATH),
    # a transmit vector the driver cannot send as asked, whatever the interface is tuned to: refused before the
    # window opens on the client's own frames, and before the client's pcap is read
    ('monitor.exchange', {'frames': [FRAME], 'tx': {'bogus': 1}}, {}, 'window',
     "'bogus' is not a field of tx (the 7 it takes: rate_kbps, mcs, vht, no_ack, retries, protect, timestamp)"),
    ('monitor.exchange', {'frames': [FRAME], 'tx': {'rate_kbps': 1000, 'mcs': {}}}, {}, 'window',
     'tx asks 2 rates (rate_kbps and mcs): a frame goes out at one rate'),
    ('monitor.exchange', {'frames': [FRAME], 'tx': {'rate_kbps': 7}}, {}, 'window',
     'tx.rate_kbps 7: the rates the driver sends are %s' % RATES),
    ('monitor.exchange', {'frames': [FRAME], 'tx': {'rate_kbps': 7000}}, {}, 'window',
     'tx.rate_kbps 7000 is not a rate the driver sends (%s)' % RATES),
    ('monitor.exchange', {'frames': [FRAME], 'tx': {'retries': 64}}, {}, 'window',
     "tx.retries 64: the descriptor's retry limit is 0 to 63"),
    ('monitor.exchange', {'frames': [FRAME], 'tx': {'no_ack': True, 'retries': 1}}, {}, 'window', EXCLUDE),
    ('monitor.inject', {'pcap': '{pcap}', 'tx': {'no_ack': True, 'retries': 1}}, {}, 'pcap', EXCLUDE),
    ('monitor.exchange', {'pcap': '{pcap}', 'tx': {'no_ack': True, 'retries': 1}}, {}, 'pcap', EXCLUDE),
    ('monitor.inject', {'pcap': '{pcap}', 'tx': {'retries': -1}}, {'dry_run': True, 'allow': ()}, 'pcap',
     "tx.retries -1: the descriptor's retry limit is 0 to 63"),
    # the catalog's schema answers a tx that is no object and a no_ack that is no boolean
    ('monitor.exchange', {'frames': [FRAME], 'tx': 7}, {}, 'window', '$.tx: 7 is not of type object'),
    ('monitor.exchange', {'frames': [FRAME], 'tx': {'no_ack': 1}}, {}, 'window',
     '$.tx.no_ack: 1 is not of type boolean'),
    ('monitor.exchange', {'frames': [FRAME], 'tx': {'protect': 'x'}}, {}, 'window',
     "tx.protect 'x': the protection sent ahead of the frame is 'rts' (RTS/CTS) or 'cts' (CTS-to-self)"),
    # a transmit stamp is monitor.inject's: an exchange refuses it before its window and before the client's pcap
    ('monitor.exchange', {'frames': [FRAME], 'tx': {'timestamp': True}}, {}, 'window', STAMP),
    ('monitor.exchange', {'pcap': '{pcap}', 'tx': {'timestamp': True}}, {}, 'pcap', STAMP),
]
ARGS_ONLY_IDS = ['inject-both', 'exchange-both', 'inject-both-dry', 'exchange-both-dry', 'exchange-bad-match',
                 'exchange-short-frame', 'capture-nul-path', 'capture-snaplen-past-32-bits', 'inject-nul-pcap',
                 'exchange-nul-pcap', 'exchange-tx-unknown-key', 'exchange-tx-two-rates', 'exchange-tx-rate-range',
                 'exchange-tx-rate-off-the-twelve', 'exchange-tx-retries-range', 'exchange-tx-no-ack-and-retries',
                 'inject-pcap-tx-no-ack-and-retries', 'exchange-pcap-tx-no-ack-and-retries',
                 'inject-pcap-tx-retries-range-dry', 'exchange-tx-not-an-object', 'exchange-tx-no-ack-type',
                 'exchange-tx-protect', 'exchange-tx-timestamp', 'exchange-pcap-tx-timestamp']


def frame_pcap(path):
    """A pcap file (802.11, link type 105) of FRAME at PATH: one direct mode sends."""
    frame = bytes.fromhex(FRAME)
    path.write_bytes(struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 105)
                     + struct.pack('<IIII', 0, 0, len(frame), len(frame)) + frame)
    return str(path)


def args_only_call(tmp_path, op, args):
    pcap = frame_pcap(tmp_path / 'mine.pcap')
    return dict(dict((k, pcap if v == '{pcap}' else v) for k, v in args.items()), ifname='wlan0')


@pytest.mark.parametrize('op,args,opts,first,said', ARGS_ONLY, ids=ARGS_ONLY_IDS)
def test_a_call_refused_for_its_arguments_alone_takes_no_step_on_the_relay(tmp_path, monkeypatch, op, args, opts,
                                                                            first, said):
    # the radio host refuses these before its op runs, so an honest one asks no step: the relay takes none either,
    # not the read of the client's own pcap (whose frames, or the first bytes of a file that is no capture, would
    # reach the radio host), not the probe of the client's own path, not the window
    call = args_only_call(tmp_path, op, args)
    step = {'pcap': {'do': 'pcap', 'path': call.get('pcap')}, 'exists': {'do': 'exists', 'path': call.get('path')},
            # the window of the client's own frames and rule, the one an honest radio host would open
            'window': {'do': 'window', 'rule': {}, 'dot11': [b64(bytes.fromhex(f)) for f in call.get('frames', ())],
                       'listen_epoch': 1, 't0_epoch': 1, 'window_end': 2, 'interval_ns': 0, 'sent': 1,
                       'max_answers': 64}}[first]
    env, got = hostile_call(tmp_path, monkeypatch, op, call, [step], **opts)
    assert set(got[0]) == {'error'}, got[0]
    assert got[0]['error']['errno'] == errno.EPERM and 'refuses before' in got[0]['error']['strerror'], got[0]
    assert env['ok'] is False and env['error']['code'] == 'permission'


@pytest.mark.parametrize('op,args,opts,first,said', ARGS_ONLY, ids=ARGS_ONLY_IDS)
def test_direct_mode_answers_a_call_refused_for_its_arguments_alone_in_its_words(tmp_path, op, args, opts, first,
                                                                                 said):
    # the words of every row whose comment names no change are the ones direct mode answered when these
    # refusals ran inside the op: the binder runs the op's own check of its args, so only when it answers is moved
    import fake
    from rtl8814au import ops
    from rtl8814au.manifest import load
    env = ops.Caller(load(), ops.REGISTRY, fake.FakeTransport()).call(
        op, args_only_call(tmp_path, op, args), **dict({'timeout_ms': 5000, 'allow': ('transmit',)}, **opts))
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    assert env['error']['message'] == said


# The fields of an MCS or VHT rate that the driver cannot send at any channel, with direct mode's words for each
# on an interface tuned to 80 MHz at 5 GHz (where nothing else of the call is at fault)
TX_RATE_SHAPE = [
    ({'vht': {'mcs': 1, 'nss': 1, 'bw': [80]}}, 'tx.vht.bw [80]: VHT is injected at 20, 40 or 80 MHz'),
    ({'vht': {'mcs': 1, 'nss': 1, 'bw': {}}}, 'tx.vht.bw {}: VHT is injected at 20, 40 or 80 MHz'),
    ({'mcs': {'index': 0, 'bw': [40]}}, 'tx.mcs.bw [40]: HT MCS is sent at 20 or 40 MHz'),
    ({'mcs': {'bogus': 1}}, "'bogus' is not a field of tx.mcs (the 6 it takes: index, bw, sgi, ldpc, stbc, sideband)"),
    ({'mcs': {}}, "tx.mcs: 'index' is missing"),
    ({'mcs': {'index': 'x'}}, "tx.mcs.index 'x' is not an integer"),
    ({'mcs': {'index': 32}}, 'tx.mcs.index 32: an HT MCS is 0 to 31'),
    ({'mcs': {'index': 0, 'bw': 30}}, 'tx.mcs.bw 30: HT MCS is sent at 20 or 40 MHz'),
    ({'mcs': {'index': 0, 'stbc': 4}}, 'tx.mcs.stbc 4: STBC is 0 to 3'),
    ({'mcs': {'index': 9, 'stbc': 1}},
     'tx.mcs.stbc 1: STBC carries the frame on all its streams (2 for MCS 9), or 0 to say none'),
    ({'mcs': {'index': 0, 'sgi': 1}}, 'tx.mcs.sgi 1 is not True or False'),
    ({'mcs': {'index': 0, 'ldpc': 1}}, 'tx.mcs.ldpc 1 is not True or False'),
    ({'vht': {'bogus': 1}},
     "'bogus' is not a field of tx.vht (the 9 it takes: mcs, nss, bw, sgi, ldpc, stbc, sideband, group_id, "
     "partial_aid)"),
    ({'vht': {'nss': 1}}, "tx.vht: 'mcs' is missing"),
    ({'vht': {'mcs': 1}}, "tx.vht: 'nss' is missing"),
    ({'vht': {'mcs': 10, 'nss': 1}}, 'tx.vht.mcs 10: a VHT MCS is 0 to 9'),
    ({'vht': {'mcs': 1, 'nss': 5}}, 'tx.vht.nss 5: a VHT frame carries 1 to 4 streams'),
    ({'vht': {'mcs': 1, 'nss': 1, 'bw': 160}}, 'tx.vht.bw 160: VHT is injected at 20, 40 or 80 MHz'),
    ({'vht': {'mcs': 9, 'nss': 1}}, 'tx.vht: VHT MCS 9 at 20 MHz is defined for 3 streams only, not 1'),
    ({'vht': {'mcs': 6, 'nss': 3, 'bw': 80}}, 'tx.vht: VHT MCS 6 at 80 MHz is not defined for 3 streams'),
    ({'vht': {'mcs': 1, 'nss': 1, 'sgi': 1}}, 'tx.vht.sgi 1 is not True or False'),
    ({'vht': {'mcs': 1, 'nss': 1, 'ldpc': 1}}, 'tx.vht.ldpc 1 is not True or False'),
    ({'vht': {'mcs': 1, 'nss': 1, 'stbc': 1}}, 'tx.vht.stbc 1 is not True or False'),
    # the halves, parts and group fields of the transmit header: wrong at every channel as well
    ({'mcs': {'index': 0, 'sideband': 'middle'}},
     "tx.mcs.sideband 'middle': an HT frame is placed in the 'lower' or 'upper' half of 40 MHz"),
    ({'mcs': {'index': 0, 'bw': 40, 'sideband': 'lower'}},
     "tx.mcs.sideband 'lower' with bw 40: only a 20 MHz frame is placed in a half of 40 MHz"),
    ({'vht': {'mcs': 1, 'nss': 1, 'bw': 80, 'sideband': 'lower'}},
     "tx.vht.sideband 'lower' with bw 80: a frame of that width has no part of a channel to go in, whatever the "
     "tuning (the driver refuses a part the tuning does not have)"),
    ({'vht': {'mcs': 1, 'nss': 1, 'group_id': 256}},
     'tx.vht.group_id 256: the VHT field carries a group id of 0 to 255'),
    ({'vht': {'mcs': 1, 'nss': 1, 'partial_aid': 65536}},
     'tx.vht.partial_aid 65536: the VHT field carries a partial AID of 0 to 65535'),
]


def tuned_5ghz_80():
    import fake
    w = fake.world()
    w['ifaces']['wlan0'].update(freq=5180, width=3, center_freq1=5210)     # NL80211_CHAN_WIDTH_80
    return fake.FakeTransport(w)


@pytest.mark.parametrize('tx,said', TX_RATE_SHAPE)
def test_a_rate_the_driver_sends_at_no_channel_takes_no_step_on_the_relay(tmp_path, monkeypatch, tx, said):
    # read from the vector alone, so the radio host refuses it before its op runs: no window of the client's frames
    window = {'do': 'window', 'rule': {}, 'dot11': [b64(bytes.fromhex(FRAME))], 'listen_epoch': 1, 't0_epoch': 1,
              'window_end': 2, 'interval_ns': 0, 'sent': 1, 'max_answers': 64}
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.exchange', {'ifname': 'wlan0', 'frames': [FRAME],
                                                                        'tx': tx}, [window])
    assert set(got[0]) == {'error'}, got[0]
    assert got[0]['error']['errno'] == errno.EPERM and 'refuses before' in got[0]['error']['strerror'], got[0]
    assert env['ok'] is False and env['error']['code'] == 'permission'


@pytest.mark.parametrize('op', ['monitor.inject', 'monitor.exchange'])
@pytest.mark.parametrize('tx,said', TX_RATE_SHAPE)
def test_direct_mode_answers_a_rate_the_driver_sends_at_no_channel_in_its_words(op, tx, said):
    from rtl8814au import ops
    from rtl8814au.manifest import load
    env = ops.Caller(load(), ops.REGISTRY, tuned_5ghz_80()).call(
        op, {'ifname': 'wlan0', 'frames': [FRAME], 'tx': tx}, timeout_ms=5000, allow=('transmit',))
    assert env['ok'] is False and env['error']['code'] == 'invalid_argument', env
    assert env['error']['message'] == said


def test_a_vht_field_fault_on_a_2ghz_interface_answers_the_field_first():
    # the field is wrong at every channel and is answered before the op reads the band (it said "tx.vht on a
    # 2.4 GHz interface: VHT is 5 GHz only" when the whole vector was judged inside the op)
    import fake
    from rtl8814au import ops
    from rtl8814au.manifest import load
    env = ops.Caller(load(), ops.REGISTRY, fake.FakeTransport()).call(
        'monitor.inject', {'ifname': 'wlan0', 'frames': [FRAME], 'tx': {'vht': {'mcs': 10, 'nss': 1}}},
        timeout_ms=5000, allow=('transmit',))
    assert env['error']['message'] == 'tx.vht.mcs 10: a VHT MCS is 0 to 9', env


@pytest.mark.parametrize('tx', [{'rate_kbps': 1000}, {'mcs': {'index': 0, 'bw': 40}},
                                {'vht': {'mcs': 1, 'nss': 1, 'bw': 40}}, {'vht': {'mcs': 1, 'nss': 1}},
                                {'vht': {'mcs': 1, 'nss': 1, 'sideband': 'lower'}}])
def test_a_rate_judged_against_the_tuned_channel_is_left_to_the_op(tx):
    # CCK on 5 GHz, a width past the tuned channel and VHT at 2.4 GHz need the interface's live state: the binder
    # lets them through (the relay holds no window rule for them), and direct mode refuses them inside the op
    from rtl8814au import mcp_relay
    from rtl8814au.manifest import load
    files = mcp_relay.call_files(load(), 'monitor.exchange', {
        'args': {'ifname': 'wlan0', 'frames': [FRAME], 'tx': tx},
        'opts': {'dry_run': False, 'allow': ['transmit'], 'timeout_ms': 5000}})
    assert files.barred is None


@pytest.mark.parametrize('steps', [['create', 'close'], ['exists']])
def test_a_dry_run_of_a_capture_takes_no_file_step(tmp_path, monkeypatch, steps):
    # an honest dry run of monitor.capture returns before the op runs: it asks no file step at all, and a dry-run
    # answer after a file was made would tell the client nothing ran
    mine = tmp_path / 'mine.pcapng'
    asked = {'create': {'do': 'create', 'path': str(mine), 'header': b64(honest_header())}, 'close': {'do': 'close'},
             'exists': {'do': 'exists', 'path': str(mine)}}
    monkeypatch.setenv('RELAY_TEST_RESULT', 'null')
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(str(mine)),
                            [asked[s] for s in steps], dry_run=True)
    assert got[0]['error']['errno'] == errno.EPERM and 'in a dry run' in got[0]['error']['strerror']
    assert listing(tmp_path) == []
    assert env['ok'] is False and env['error']['code'] == 'permission'


def test_a_dry_run_of_an_exchange_opens_no_window_and_reads_its_pcap():
    # a dry run of monitor.inject or monitor.exchange plans its frames: it reads the client's pcap, the one file
    # step it asks, and opens no window
    from rtl8814au._capture import session
    here = session.CaptureFiles(pcap='/nonexistent/p.pcap', exchange=4, dry_run=True)
    assert 'refused' in here.answer({'do': 'pcap', 'path': '/nonexistent/p.pcap'})
    got = here.answer({'do': 'window', 'max_answers': 4})
    assert got['error']['errno'] == errno.EPERM and 'in a dry run' in got['error']['strerror']


def test_records_of_the_other_format_are_refused(tmp_path, monkeypatch):
    mine = tmp_path / 'mine.pcapng'
    write = dict(honest_write(tmp_path), kind=0)        # pcap records into the client's pcapng file
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', bounded_args(str(mine)),
                            [{'do': 'create', 'path': str(mine), 'header': b64(honest_header())}, write])
    assert got[1]['error']['errno'] == errno.EPERM
    assert mine.stat().st_size == len(honest_header())
    assert env['ok'] is False and env['error']['code'] == 'permission'


def sample_doc(rows):
    """A monitor.sample harvest as an honest radio host answers it (over the fake), its frames replaced by ROWS."""
    import io
    import fake
    from rtl8814au import ops, serve
    from rtl8814au.manifest import load
    there = serve.Endpoint(ops.Caller(load(), ops.REGISTRY, fake.FakeTransport()), io.BytesIO())
    doc = json.loads(json.dumps(there.harvest({'op': 'monitor.sample', 'args': {'ifname': 'wlan0'}, 'opts': {}}),
                                default=serve.encode))['result']
    assert doc['$harvest'] == 'sample'
    return dict(doc, frames=rows)


def sampled(tmp_path, monkeypatch, rows, tally=None, fields=None, timeout_ms=5000):
    """monitor.sample through a radio host that answers ROWS, and its ring numbers with TALLY's keys set (a value
    of None for a key: the key left out), and the harvest's own FIELDS set: (the envelope, whether the session was
    kept)."""
    doc = dict(sample_doc(rows), **(fields or {}))
    for key, value in (tally or {}).items():
        if value is None:
            del doc['tally'][key]
        else:
            doc['tally'][key] = value
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps(doc))
    monkeypatch.delenv('RELAY_TEST_STEPS', raising=False)
    monkeypatch.setenv('RELAY_TEST_RECORD', str(tmp_path / 'answers.json'))
    caller = mcp_relay.RemoteCaller([sys.executable, '-c', HOSTILE])
    try:
        return (caller.call('monitor.sample', {'ifname': 'wlan0'}, timeout_ms=timeout_ms),
                caller.session is not None)
    finally:
        caller.close(1)


@pytest.mark.parametrize('row', [[1, 200, 100, b64(bytes(8))], [1, 200, 'x', b64(bytes(8))], [1, 4, 8, b64(bytes(8))],
                                 [True, 8, 8, b64(bytes(8))], [-1, 8, 8, b64(bytes(8))], [1, 8, 8, 8],
                                 [1, 8, 8, '%%%'], [1, 1 << 32, 8, b64(bytes(8))], [1, 8, 8]])
def test_a_sampled_frame_row_the_ring_never_delivers_is_refused(tmp_path, monkeypatch, row):
    env, kept = sampled(tmp_path, monkeypatch, [row])
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept
    assert len(env['error']['message']) < 300


def test_a_sampled_frame_row_as_the_ring_delivers_it_is_taken(tmp_path, monkeypatch):
    env, kept = sampled(tmp_path, monkeypatch, [[1, 200, 8, b64(bytes(8))]])
    assert env['ok'] is True and kept
    assert [(f['len'], f['cap_len']) for f in env['result']['frames']] == [(200, 8)]


COUNTS = {'received': 10, 'fifo_dropped': 1, 'reads': 2}


# the MAC's receive counts over the sample (macrx.window): ({received, fifo_dropped, reads}, None) or
# (None, {code, reason}); anything else is no window a ring reads, and is refused as a bad frame row is
@pytest.mark.parametrize('window', [
    'x', 7, [], [COUNTS], [COUNTS, None, None], [None, None], [COUNTS, {'code': 'open', 'reason': 'r'}],
    [{'received': 10, 'fifo_dropped': 1}, None], [dict(COUNTS, more=1), None], [dict(COUNTS, received=-1), None],
    [dict(COUNTS, received=True), None], [dict(COUNTS, reads='2'), None], [dict(COUNTS, received=1.5), None],
    [None, {'code': 'bogus', 'reason': 'r'}], [None, {'code': 'open'}], [None, {'code': 'open', 'reason': 7}],
    [None, 'open'], [None, {'code': 'open', 'reason': 'r', 'more': 1}]])
def test_a_sampled_mac_count_window_no_ring_reads_is_refused(tmp_path, monkeypatch, window):
    env, kept = sampled(tmp_path, monkeypatch, [[1, 200, 8, b64(bytes(8))]], {'mac_window': window})
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env
    assert len(env['error']['message']) < 300


@pytest.mark.parametrize('key,value', [
    ('kernel_stored', 'x'), ('frames_returned', -1), ('kernel_dropped', True), ('blocks', 1.5), ('ring_freezes', []),
    ('accounting', 7), ('accounting', 'complete'), ('netdev_rx_dropped', 'x'), ('max_block_hold_ms', -1),
    ('mac_window', None), ('frames_unread', None)])
def test_a_sampled_ring_number_no_ring_counts_is_refused(tmp_path, monkeypatch, key, value):
    # a value None leaves the key out
    env, kept = sampled(tmp_path, monkeypatch, [[1, 200, 8, b64(bytes(8))]], {key: value})
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env
    assert len(env['error']['message']) < 300


def test_a_sampled_ring_with_more_numbers_than_a_ring_counts_is_refused(tmp_path, monkeypatch):
    env, kept = sampled(tmp_path, monkeypatch, [[1, 200, 8, b64(bytes(8))]], {'bogus': 1})
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env


def not_read():
    from rtl8814au._capture import macrx
    return macrx.unavailable('not_read')


@pytest.mark.parametrize('window,said', [
    ([COUNTS, None], {'mac_received': 10, 'mac_fifo_dropped': 1, 'mac_reads': 2, 'completeness_unavailable': None}),
    ([None, not_read()], {'mac_received': None, 'completeness_unavailable': not_read()})])
def test_a_sampled_mac_count_window_as_the_ring_reads_it_is_taken(tmp_path, monkeypatch, window, said):
    env, kept = sampled(tmp_path, monkeypatch, [[1, 200, 8, b64(bytes(8))]], {'mac_window': window})
    assert env['ok'] is True and kept, env
    report = env['result']['capture']
    assert dict((k, report[k]) for k in said) == said


# Every number the relay takes from the radio host is held to what its source can hold: the ring's and the MAC's
# counters are 64-bit (ethtool -S totals are u64), a run time is within the call's own bound (its timeout_ms + 5 s).
# A number past that is refused as a bad frame row is, and no arithmetic on it is left to fail as an internal error.
U64 = 1 << 64
ROW = [[1, 200, 8, b64(bytes(8))]]


@pytest.mark.parametrize('value', [U64, 10 ** 400], ids=['2**64', '10**400'])
@pytest.mark.parametrize('key', ['kernel_stored', 'frames_returned', 'kernel_dropped', 'netdev_rx_dropped',
                                 'max_block_hold_ms'])
def test_a_sampled_ring_number_past_a_64_bit_counter_is_refused(tmp_path, monkeypatch, key, value):
    env, kept = sampled(tmp_path, monkeypatch, ROW, {key: value, 'mac_window': [dict(COUNTS, received=1), None]})
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env
    assert len(env['error']['message']) < 300


@pytest.mark.parametrize('value', [U64, 10 ** 400], ids=['2**64', '10**400'])
@pytest.mark.parametrize('field', ['received', 'fifo_dropped', 'reads'])
def test_a_sampled_mac_count_past_a_64_bit_counter_is_refused(tmp_path, monkeypatch, field, value):
    env, kept = sampled(tmp_path, monkeypatch, ROW, {'mac_window': [dict(COUNTS, **{field: value}), None]})
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env
    assert len(env['error']['message']) < 300


def test_a_sampled_count_at_the_top_of_a_64_bit_counter_is_taken(tmp_path, monkeypatch):
    env, kept = sampled(tmp_path, monkeypatch, ROW, {'kernel_stored': U64 - 1,
                                                     'mac_window': [dict(COUNTS, received=1), None]})
    assert env['ok'] is True and kept, env
    assert env['result']['capture']['kernel_stored'] == U64 - 1


@pytest.mark.parametrize('ran_ms', [-1, 10001, U64, 10 ** 400, 1.5, True, None])
def test_a_sampled_run_time_past_the_calls_own_bound_is_refused(tmp_path, monkeypatch, ran_ms):
    # the call's timeout_ms is 5000: the relay waits 10 s for its answer, so no sample of it ran longer
    env, kept = sampled(tmp_path, monkeypatch, ROW, fields={'ran_ms': ran_ms})
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env


@pytest.mark.parametrize('timeout_ms', [True, 'x', 0, None])
def test_a_sampled_run_time_is_bounded_whatever_timeout_the_call_gave(tmp_path, monkeypatch, timeout_ms):
    # a timeout_ms the radio host would refuse: the relay waits the default's time, so no sample ran longer
    most = int(mcp_relay.close_grace(DEFAULT_TIMEOUT_MS) * 1000)
    env, kept = sampled(tmp_path, monkeypatch, ROW, fields={'ran_ms': most + 1}, timeout_ms=timeout_ms)
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env


def test_a_sampled_run_time_within_the_calls_own_bound_is_taken(tmp_path, monkeypatch):
    env, kept = sampled(tmp_path, monkeypatch, ROW, fields={'ran_ms': 10000})
    assert env['ok'] is True and kept, env


def test_every_end_the_sdk_reports_is_the_catalogs():
    from rtl8814au._capture import session
    from rtl8814au.manifest import load
    assert sorted(session.ENDED) == sorted(load().schemas['CaptureReport']['properties']['ended']['enum'])


@pytest.mark.parametrize('ended', ['bogus', 'x' * 1500, None, 7])
def test_a_sampled_end_no_sample_gives_is_refused(tmp_path, monkeypatch, ended):
    env, kept = sampled(tmp_path, monkeypatch, ROW, fields={'ended': ended})
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env
    assert len(env['error']['message']) < 300


def engine_with(**change):
    engine = dict(sample_doc(ROW)['engine'], **change)
    return dict((k, v) for k, v in engine.items() if v != 'DROP')


@pytest.mark.parametrize('engine', [
    lambda: {}, lambda: engine_with(bogus='c'), lambda: engine_with(harvest='fortran'),
    lambda: engine_with(c_extension='maybe'), lambda: engine_with(c_extension_version=7),
    lambda: engine_with(writer='DROP'), lambda: 'c'], ids=['empty', 'extra', 'job', 'c_extension', 'version-type',
                                                         'missing', 'not-object'])
def test_a_sampled_engine_the_sdk_never_reports_is_refused(tmp_path, monkeypatch, engine):
    env, kept = sampled(tmp_path, monkeypatch, ROW, fields={'engine': engine()})
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env


@pytest.mark.parametrize('reason', ['r', 'x' * 5000, 'the MAC counted no frame received intact while the capture ran'])
def test_a_sampled_mac_reason_not_the_sdks_own_for_its_code_is_refused(tmp_path, monkeypatch, reason):
    env, kept = sampled(tmp_path, monkeypatch, ROW, {'mac_window': [None, {'code': 'not_read', 'reason': reason}]})
    assert env['ok'] is False and env['error']['code'] == 'permission' and not kept, env
    assert len(env['error']['message']) < 300


def test_the_radio_hosts_own_words_in_a_sample_are_cut_at_the_stated_length(tmp_path, monkeypatch):
    from rtl8814au._capture import macrx, session
    why = macrx.unavailable('no_ethtool', 'd' * 5000)
    env, kept = sampled(tmp_path, monkeypatch, ROW, {'mac_window': [None, why]},
                        fields={'engine': engine_with(c_extension_version='v' * 5000)})
    assert env['ok'] is True and kept, env
    report = env['result']['capture']
    said = report['completeness_unavailable']
    assert said['code'] == 'no_ethtool' and said['reason'].startswith(macrx.unavailable('no_ethtool')['reason'])
    assert len(said['reason']) <= len(macrx.unavailable('no_ethtool')['reason']) + session.HOST_TEXT_MOST + 20
    assert said['reason'].endswith('... (cut))')
    assert len(report['engine']['c_extension_version']) <= session.HOST_TEXT_MOST + 10


@pytest.mark.parametrize('result', [{'n': 10 ** 400}, {'n': U64}, {'n': float('inf')}, {'n': float('nan')},
                                    {'rows': [{'v': -(1 << 63) - 1}]}],
                         ids=['10**400', '2**64', 'inf', 'nan', 'below-int64'])
def test_a_relayed_answer_with_a_number_no_counter_holds_is_refused(tmp_path, monkeypatch, result):
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps(result))
    (tmp_path / 'answers.json').write_text('[]')
    env, got = hostile_call(tmp_path, monkeypatch, 'iface.list', {}, [])
    assert env['ok'] is False and env['error']['code'] == 'permission', env


def error_answer(op, data):
    from rtl8814au.errors import Rtl8814auError
    env = error_envelope(load(), op, Rtl8814auError('kernel', 'the kernel said no'))
    env['error']['data'] = data
    return env


@pytest.mark.parametrize('op,args', [('iface.list', {}), ('monitor.sample', {'ifname': 'wlan0'})])
@pytest.mark.parametrize('data', [{'n': float('nan')}, {'n': float('inf')}, {'n': 10 ** 400}, [U64]],
                         ids=['nan', 'inf', '10**400', '2**64'])
def test_a_relayed_error_with_a_number_no_counter_holds_is_refused(tmp_path, monkeypatch, op, args, data):
    # an error is the radio host's answer too: NaN would reach the client as JSON no parser takes
    monkeypatch.setenv('RELAY_TEST_ENVELOPE', json.dumps(error_answer(op, data)))
    (tmp_path / 'answers.json').write_text('[]')
    env, got = hostile_call(tmp_path, monkeypatch, op, args, [])
    assert env['ok'] is False and env['error']['code'] == 'permission', env


@pytest.mark.parametrize('op,args', [('iface.list', {}), ('monitor.sample', {'ifname': 'wlan0'})])
def test_a_relayed_error_with_numbers_a_counter_holds_is_its_own(tmp_path, monkeypatch, op, args):
    monkeypatch.setenv('RELAY_TEST_ENVELOPE', json.dumps(error_answer(op, {'n': U64 - 1, 'f': 0.5})))
    (tmp_path / 'answers.json').write_text('[]')
    env, got = hostile_call(tmp_path, monkeypatch, op, args, [])
    assert env['ok'] is False and env['error']['code'] == 'kernel', env


def test_a_mac_reasons_detail_is_cut_at_its_source_so_both_modes_say_the_same():
    from rtl8814au._capture import frame, macrx
    own = macrx.unavailable('no_ethtool')['reason']
    why = macrx.unavailable('no_ethtool', 'x' * 5000)
    assert why['reason'] == own + ' (' + 'x' * macrx.DETAIL_MOST + '... (cut))', why['reason'][-40:]
    assert frame.reason_of(why) == why
    assert macrx.unavailable('no_ethtool', 'y' * macrx.DETAIL_MOST)['reason'] == own + ' (' + 'y' * 200 + ')'


def test_a_relayed_answer_with_numbers_a_counter_holds_is_taken(tmp_path, monkeypatch):
    result = {'n': U64 - 1, 'm': -(1 << 63), 'f': 0.5}
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps(result))
    (tmp_path / 'answers.json').write_text('[]')
    env, got = hostile_call(tmp_path, monkeypatch, 'iface.list', {}, [])
    assert env['ok'] is True and env['result'] == result, env


# a relayed capture's report is the radio host's word about the ring: held to the catalog's CaptureReport and to
# the same bounds as a sample's numbers and words
@pytest.mark.parametrize('change', [
    {'kernel_stored': U64}, {'frames_returned': 10 ** 400}, {'mac_received': U64}, {'completeness': float('inf')},
    {'ended': 'bogus'}, {'ended': 'x' * 1500}, {'cut': -1}, {'engine': {}}, {'accounting': 'complete'},
    {'completeness_unavailable': {'code': 'not_read', 'reason': 'r'}}, {'duration_ms': 1.5}, 'DROP-ended'],
    ids=['stored-2**64', 'returned-10**400', 'mac-2**64', 'completeness-inf', 'ended', 'ended-long', 'cut-negative',
         'engine', 'accounting', 'reason', 'duration-float', 'missing'])
def test_a_relayed_capture_report_no_capture_gives_is_refused(tmp_path, monkeypatch, change):
    mine = str(tmp_path / 'mine.pcapng')
    report = honest_report()
    if change == 'DROP-ended':
        del report['ended']
    else:
        report.update(change)
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps(capture_result(mine, 0, len(honest_header()), report)))
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(mine),
                            [{'do': 'create', 'path': mine, 'header': b64(honest_header())}, {'do': 'close'}])
    assert env['ok'] is False and env['error']['code'] == 'permission', env
    assert len(env['error']['message']) < 300


def test_a_relayed_capture_reports_own_words_are_cut_at_the_stated_length(tmp_path, monkeypatch):
    from rtl8814au._capture import macrx, session
    mine = str(tmp_path / 'mine.pcapng')
    report = dict(honest_report(), completeness_unavailable=macrx.unavailable('no_ethtool', 'd' * 5000),
                  completeness=None, mac_received=None, mac_fifo_dropped=None, mac_reads=None)
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps(capture_result(mine, 0, len(honest_header()), report)))
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(mine),
                            [{'do': 'create', 'path': mine, 'header': b64(honest_header())}, {'do': 'close'}])
    assert env['ok'] is True, env
    reason = env['result']['capture']['completeness_unavailable']['reason']
    assert reason.endswith('... (cut))') and len(reason) < 400 + session.HOST_TEXT_MOST


def test_a_heard_frame_row_the_ring_never_delivers_is_refused():
    from rtl8814au._capture import session
    here = session.CaptureFiles(exchange=4, dot11=[DATA_FRAME])
    assert here.answer({'do': 'window', 'rule': {}, 'dot11': [DATA_FRAME], 'listen_epoch': 1, 't0_epoch': 1,
                        'window_end': 2, 'interval_ns': 0, 'sent': 1, 'max_answers': 4}) == {}
    assert here.answer({'do': 'heard', 'frames': [[1, 200, 100, bytes(8)]]})['error']['errno'] == errno.EPERM
    assert here.refused


@pytest.mark.parametrize('rule,dot11', [({}, [DATA_FRAME]), ({'addr2': '02:00:00:00:00:01'}, [DATA_FRAME[:24]])])
def test_a_window_is_held_to_the_clients_match_rule_and_sent_frames(rule, dot11):
    from rtl8814au._capture import session
    here = session.CaptureFiles(exchange=4, rule={'addr2': '02:00:00:00:00:01'}, dot11=[DATA_FRAME])
    window = {'do': 'window', 'rule': rule, 'dot11': dot11, 'listen_epoch': 1, 't0_epoch': 1, 'window_end': 2,
              'interval_ns': 0, 'sent': 1, 'max_answers': 4}
    assert here.answer(window)['error']['errno'] == errno.EPERM and here.refused


def test_a_window_with_the_clients_rule_and_frames_opens():
    from rtl8814au._capture import session
    here = session.CaptureFiles(exchange=4, rule={'addr2': '02:00:00:00:00:01'}, dot11=[DATA_FRAME])
    assert here.answer({'do': 'window', 'rule': {'addr2': '02:00:00:00:00:01'}, 'dot11': [DATA_FRAME],
                        'listen_epoch': 1, 't0_epoch': 1, 'window_end': 2, 'interval_ns': 0, 'sent': 1,
                        'max_answers': 4}) == {}
    assert here.refused is None


def test_a_relayed_exchange_window_with_another_rule_answers_permission(tmp_path, monkeypatch):
    window = {'do': 'window', 'rule': {}, 'dot11': [b64(DATA_FRAME)], 'listen_epoch': 1, 't0_epoch': 1,
              'window_end': 2, 'interval_ns': 0, 'sent': 1, 'max_answers': 64}
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.exchange',
                            {'ifname': 'wlan0', 'frames': [DATA_FRAME.hex()], 'match': {'addr2': '02:00:00:00:00:01'}},
                            [window])
    assert got[0]['error']['errno'] == errno.EPERM
    assert env['ok'] is False and env['error']['code'] == 'permission'
    assert 'match rule is not the client\'s' in env['error']['message'], env['error']['message']


LONG = 'x' * 100000


@pytest.mark.parametrize('steps', [
    [{'do': LONG}], [{'do': 'exists', 'path': LONG}], [{'do': [[0] * 10] * 10000}],
    [{'do': 'create', 'path': '{mine}', 'header': b64(honest_header())},
     {'do': 'write', 'block': b64(b'\0' * 32), 'kind': LONG, 'limit': 1, 'room': 1}],
    [{'do': 'create', 'path': '{mine}', 'header': b64(honest_header())}, {'do': 'truncate', 'size': LONG}]])
def test_a_refusal_names_the_radio_hosts_words_cut_short(tmp_path, monkeypatch, steps):
    # the client (often a model) reads the refusal: the radio host's text in it is bounded and called its own
    mine = str(tmp_path / 'mine.pcapng')
    steps = [dict(s, path=mine) if s.get('path') == '{mine}' else s for s in steps]
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.capture', capture_args(mine), steps)
    message = env['error']['message']
    assert env['error']['code'] == 'permission'
    assert len(message) < 300 and message.startswith('the radio host'), message[:400]


def test_a_jsonrpc_error_of_the_radio_host_is_named_cut_short(tmp_path, monkeypatch):
    monkeypatch.delenv('RELAY_TEST_STEPS', raising=False)
    monkeypatch.setenv('RELAY_TEST_RECORD', str(tmp_path / 'answers.json'))
    monkeypatch.setenv('RELAY_TEST_REPLY_ERROR', '1')
    monkeypatch.setenv('RELAY_TEST_ERROR_MESSAGE', LONG)
    caller = mcp_relay.RemoteCaller([sys.executable, '-c', HOSTILE])
    try:
        env = caller.call('iface.list', {}, timeout_ms=5000)
    finally:
        caller.close(1)
    assert env['error']['code'] == 'kernel'
    assert len(env['error']['message']) < 400 and 'radio host' in env['error']['message']


# The honest radio host of a capture of real traffic: serve.Endpoint over ops.Caller and the fake transport, whose
# capture runs the real engine over a fake kernel ring that delivers test_mcp_relay.many_script's frames.
HONEST = '''import os, sys
sys.path.insert(0, %r)
import fake
from test_mcp_relay import many_script
from rtl8814au import ops, serve
from rtl8814au.manifest import load
kernel = fake.FakeKernel
fake.FakeKernel = lambda: many_script(kernel())
out = os.fdopen(os.dup(1), 'wb')
os.dup2(2, 1)
sys.exit(serve.Endpoint(ops.Caller(load(), ops.REGISTRY, fake.FakeTransport()), out).serve(sys.stdin.buffer))
''' % os.path.dirname(os.path.abspath(__file__))

# The hostile endpoint while the step list RELAY_TEST_STEPS names exists, the honest one once it is gone: a new
# session after a refusal starts this same command again.
TURNING = [sys.executable, '-c', 'import os, sys\nexec(sys.argv[1] if os.path.exists(os.environ["RELAY_TEST_STEPS"]) '
           'else sys.argv[2])', HOSTILE, HONEST]


@pytest.mark.parametrize('steps', [
    [{'do': 'create', 'path': 'planted.txt', 'header': b64(honest_header())}],     # a path outside the call
    [{'do': 'create', 'path': 'mine.pcapng', 'header': b64(honest_header('pcap'))}]])     # a header it does not make
def test_after_a_refusal_the_next_call_opens_a_new_session_and_captures_as_direct_mode(tmp_path, monkeypatch, steps):
    # a refused call drops its session; the same caller's next call opens a new one, and the honest radio host
    # there writes, through the relay, the very file direct mode writes of the same traffic
    import fake
    from test_mcp_relay import many_script
    from rtl8814au import ops
    from rtl8814au.manifest import load
    monkeypatch.setenv('PYTHONPATH', SRC)
    monkeypatch.setenv('PYTHONDONTWRITEBYTECODE', '1')
    mine = tmp_path / 'mine.pcapng'
    args = dict(capture_args(str(mine)), duration_ms=2000)
    listed = tmp_path.parent / (tmp_path.name + '.steps.json')
    listed.write_text(json.dumps([dict(s, path=str(tmp_path / s['path'])) for s in steps]))
    monkeypatch.setenv('RELAY_TEST_STEPS', str(listed))
    monkeypatch.setenv('RELAY_TEST_RECORD', str(tmp_path.parent / (tmp_path.name + '.answers.json')))
    caller = mcp_relay.RemoteCaller(TURNING)
    try:
        refused = caller.call('monitor.capture', args, timeout_ms=5000)
        assert refused['ok'] is False and refused['error']['code'] == 'permission', refused
        assert caller.session is None
        assert listing(tmp_path) == []      # nothing was made: not the planted file, not the call's own
        listed.unlink()
        relayed = caller.call('monitor.capture', args, timeout_ms=5000)
    finally:
        caller.close(1)
    there = tmp_path / 'direct' / 'mine.pcapng'
    there.parent.mkdir()
    kernel = fake.FakeKernel
    monkeypatch.setattr(fake, 'FakeKernel', lambda: many_script(kernel()))
    direct = ops.Caller(load(), ops.REGISTRY, fake.FakeTransport()).call('monitor.capture', dict(args, path=str(there)),
                                                                         timeout_ms=5000)
    assert direct['ok'] is True and direct['result']['frames_written'] == 1, direct
    assert relayed == dict(direct, result=dict(direct['result'], path=str(mine))), relayed
    assert mine.read_bytes() == there.read_bytes()



def honest_end(**change):
    """The end monitor.exchange gives on the radio host for one frame sent once at 2412 MHz, its window not cut;
    CHANGE sets a field ('res.x' one of res; DROP leaves it out)."""
    end = {'$harvest': 'exchange', 'res': {'sent': 1, 'errors': 0, 'first_errno': None, 'stopped_at_deadline': False},
           'total': 1, 'freq': 2412, 'radar': False, 'down': False, 'stopped': False, 'window_ms': 200, 'cut_ms': None}
    for key, value in change.items():
        where, key = (end['res'], key[4:]) if key.startswith('res_') else (end, key)
        if value == 'DROP':
            del where[key]
        else:
            where[key] = value
    return end


def exchanged(tmp_path, monkeypatch, end, args=None):
    """monitor.exchange of one frame through a radio host that opens the client's own window and answers END."""
    window = {'do': 'window', 'rule': {}, 'dot11': [b64(DATA_FRAME)], 'listen_epoch': 1, 't0_epoch': 1,
              'window_end': 2, 'interval_ns': 0, 'sent': 1, 'max_answers': 64}
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps(end))
    env, got = hostile_call(tmp_path, monkeypatch, 'monitor.exchange',
                            dict({'ifname': 'wlan0', 'frames': [DATA_FRAME.hex()]}, **(args or {})), [window])
    return env


def test_an_honest_exchange_end_is_taken_as_direct_mode_words_it(tmp_path, monkeypatch):
    env = exchanged(tmp_path, monkeypatch, honest_end())
    assert env['ok'] is True and env['result']['sent'] == 1 and env['result']['window_ms'] == 200, env
    env = exchanged(tmp_path, monkeypatch, honest_end(stopped=True, cut_ms=150, res_stopped_at_deadline=True))
    assert env['ok'] is True and env['result']['stopped_at_deadline'] is True, env
    assert any('cut to 150 ms' in w for w in env['warnings']), env['warnings']
    env = exchanged(tmp_path, monkeypatch, honest_end(total=3, res_errors=2, res_first_errno=105),
                    {'count': 3, 'window_ms': 50})
    assert env['ok'] is False and env['error']['code'] == 'permission', env       # window_ms 200 is not the call's
    env = exchanged(tmp_path, monkeypatch, honest_end(total=3, res_errors=2, res_first_errno=105, window_ms=50),
                    {'count': 3, 'window_ms': 50})
    assert env['ok'] is True and env['result']['errors'] == 2 and env['result']['first_errno'] == 105, env


END_FAULTS = [
    # a key left out
    dict(res='DROP'), dict(cut_ms='DROP'), dict(window_ms='DROP'), dict(res_sent='DROP'), dict(res_first_errno='DROP'),
    # a value of another type
    dict(res=[]), dict(res='x'), dict(res_sent='x', res_stopped_at_deadline=True), dict(total='1'),
    dict(window_ms='200'), dict(freq=2412.0), dict(radar=1), dict(stopped='no'), dict(down=None),
    dict(res_stopped_at_deadline=0),
    # a bool for an int
    dict(res_sent=True), dict(res_errors=False), dict(total=True), dict(freq=True), dict(window_ms=True),
    dict(res_first_errno=True), dict(stopped=True, cut_ms=True, res_stopped_at_deadline=True),
    # a number no exchange gives
    dict(total=(1 << 64) - 1), dict(res_sent=2), dict(res_sent=0), dict(res_errors=1), dict(total=2),
    dict(res_first_errno=0), dict(res_first_errno=-1), dict(res_first_errno=4096), dict(freq=0), dict(freq=1 << 32),
    dict(window_ms=201), dict(window_ms=0), dict(stopped=True, cut_ms=None, res_stopped_at_deadline=True),
    dict(cut_ms=5), dict(stopped=True, cut_ms=-1, res_stopped_at_deadline=True),
    dict(stopped=True, cut_ms=10 ** 9, res_stopped_at_deadline=True),
    # a container nested where a value is
    dict(freq=[2412]), dict(res_first_errno={}), dict(radar={}), dict(window_ms=[200]), dict(res={'res': {}}),
    # a key no exchange gives
    dict(bogus=1), dict(res_bogus=1), dict(answers=[]),
]


@pytest.mark.parametrize('change', END_FAULTS, ids=[','.join('%s=%.12r' % kv for kv in sorted(c.items()))
                                                    for c in END_FAULTS])
def test_an_exchange_end_no_exchange_gives_is_refused_as_permission(tmp_path, monkeypatch, change):
    # before, a missing key or a value of another type escaped as KeyError or TypeError: the call answered
    # unavailable ("an answer ... it cannot take"), and the rest went to the caller as the radio host sent them
    env = exchanged(tmp_path, monkeypatch, honest_end(**change))
    assert env['ok'] is False and env['error']['code'] == 'permission', env
    assert 'an end no exchange gives' in env['error']['message'], env['error']['message']
    assert len(env['error']['message']) < 300


# what the ring send loop of transport_linux gives: errors counted with no errno at the deadline (frames the
# kernel never read), an errno named by a refusal that counted no frame, and frames counted nowhere at a stop
@pytest.mark.parametrize('change', [
    dict(total=3, res_errors=1, res_stopped_at_deadline=True), dict(res_first_errno=105),
    dict(total=3, res_stopped_at_deadline=True), dict(total=3, res_errors=2, res_first_errno=None)])
def test_an_end_the_send_loops_give_is_taken(tmp_path, monkeypatch, change):
    env = exchanged(tmp_path, monkeypatch, honest_end(**change), {'count': 3} if 'total' in change else None)
    assert env['ok'] is True, env


def test_an_exchange_end_with_no_frames_or_count_the_call_has_is_refused_before_the_check(tmp_path, monkeypatch):
    # the end check holds the total to the call's own frames and bound count: an end of a pcap exchange whose
    # window opened on frames this host never read, or of a call the binder bars, never reaches it
    path = tmp_path / 'one.pcap'
    path.write_bytes(struct.pack('=IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 262144, 105)
                     + struct.pack('=IIII', 0, 0, len(DATA_FRAME), len(DATA_FRAME)) + DATA_FRAME)
    window = {'do': 'window', 'rule': {}, 'dot11': [b64(DATA_FRAME)], 'listen_epoch': 1, 't0_epoch': 1,
              'window_end': 2, 'interval_ns': 0, 'sent': 1, 'max_answers': 64}
    monkeypatch.setenv('RELAY_TEST_RESULT', json.dumps(honest_end()))
    for args, steps in (({'ifname': 'wlan0', 'pcap': str(path)}, [window]),
                        ({'ifname': 'wlan0', 'frames': [DATA_FRAME.hex()], 'count': 2.0}, [window]),
                        ({'ifname': 'wlan0', 'frames': [DATA_FRAME.hex()], 'count': 2.0}, [])):
        env, _ = hostile_call(tmp_path, monkeypatch, 'monitor.exchange', args, steps)
        assert env['ok'] is False and env['error']['code'] == 'permission', (args, steps, env)


def warned(tmp_path, monkeypatch, warnings):
    """The relayed envelope of an honest exchange whose radio host answers WARNINGS ("DROP": none at all)."""
    monkeypatch.setenv('RELAY_TEST_WARNINGS', json.dumps(warnings))
    return exchanged(tmp_path, monkeypatch, honest_end())


# before, a warnings that is no list escaped _finish as TypeError (the call answered unavailable and the session
# was dropped), and a list of anything was handed on as the radio host sent it
@pytest.mark.parametrize('warnings', ['DROP', None, 'a word', {'w': 'x'}, 7, [7], ['ok', None], [['x']], [{}],
                                      [True]])
def test_an_exchange_answer_whose_warnings_are_not_words_is_refused_as_permission(tmp_path, monkeypatch, warnings):
    env = warned(tmp_path, monkeypatch, warnings)
    assert env['ok'] is False and env['error']['code'] == 'permission', env
    assert 'warnings' in env['error']['message'] and len(env['error']['message']) < 300, env['error']['message']


def test_the_radio_hosts_warnings_are_cut_and_bounded_and_its_own_come_whole(tmp_path, monkeypatch):
    own = ['tx asks for rts, which the driver passes over: an RTS no station would answer (the frame is sent with '
           'no_ack and 1000 of the 1000 frames are sent to a group address or name no receiver): those frames go '
           'without it; it counts each such frame in tx_inject_req_ignored (tx.ignored request rts)']
    env = warned(tmp_path, monkeypatch, own)
    assert env['ok'] is True and env['warnings'] == own, env['warnings']
    long = 'w' * 100000         # the hostile host reads its answer from the environment: kept under ARG_MAX
    env = warned(tmp_path, monkeypatch, [long, 'short'])
    assert env['ok'] is True and env['warnings'] == [long[:mcp_relay.WARNING_MOST] + '... (cut)', 'short']
    many = ['dfs_state of %d MHz: unknown' % n for n in range(3000)]
    env = warned(tmp_path, monkeypatch, many)
    most = mcp_relay.WARNINGS_MOST
    assert env['ok'] is True and len(env['warnings']) == most, len(env['warnings'])
    assert env['warnings'][:most - 1] == many[:most - 1]
    assert env['warnings'][-1] == 'and %d more warnings of the radio host, not shown' % (len(many) - most + 1)
    assert env['warnings'] == mcp_relay.held_warnings(env['warnings'])       # holding twice gives what once gives
