# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The control-interface client (rtl8814au._wpactrl) against a fake daemon on a real unix datagram socket."""
import json
import os
import socket
import time

import pytest

from rtl8814au import _wpactrl
from rtl8814au.errors import Rtl8814auError
from wpadaemon import Daemon, short_dir

HINT = 'start wpa_supplicant with a ctrl_interface'


@pytest.fixture
def daemon():
    replies = {'PING': 'PONG\n', 'STATUS': 'wpa_state=DISCONNECTED\naddress=02:00:00:00:00:01\n'}
    d = Daemon(lambda cmd: replies.get(cmd, 'UNKNOWN COMMAND\n'))
    yield d
    d.close()


def _conn(path):
    return _wpactrl.Conn(path, missing_hint=HINT)


def test_a_request_gets_the_daemons_reply(daemon):
    c = _conn(daemon.path)
    try:
        assert c.request('STATUS', 1.0) == 'wpa_state=DISCONNECTED\naddress=02:00:00:00:00:01\n'
        assert c.request('PING', 1.0) == 'PONG\n'
    finally:
        c.close()
    assert daemon.received == ['STATUS', 'PING']


def test_a_missing_socket_is_unavailable_with_the_hint_naming_the_daemon():
    d = short_dir()
    try:
        with pytest.raises(Rtl8814auError) as e:
            _conn(os.path.join(d, 'wlan0'))
    finally:
        os.rmdir(d)
    assert e.value.code == 'unavailable'
    assert HINT in e.value.hint
    assert e.value.transport['kind'] == 'wpa_ctrl' and e.value.transport['socket'].endswith('/wlan0')


def test_a_stale_socket_without_a_daemon_is_unavailable():
    d = short_dir()
    p = os.path.join(d, 'wlan0')
    s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    s.bind(p)
    s.close()  # the file stays: a daemon that died without cleaning up
    try:
        with pytest.raises(Rtl8814auError) as e:
            _conn(p)
    finally:
        os.unlink(p)
        os.rmdir(d)
    assert e.value.code == 'unavailable'
    assert HINT in e.value.hint


@pytest.mark.skipif(os.geteuid() == 0, reason='root connects through any file mode')
def test_a_socket_this_process_may_not_use_is_permission(daemon):
    os.chmod(daemon.path, 0)
    with pytest.raises(Rtl8814auError) as e:
        _conn(daemon.path)
    assert e.value.code == 'permission'
    assert 'ctrl_interface' in e.value.hint


def test_a_daemon_that_does_not_answer_is_a_retryable_timeout():
    d = Daemon(lambda cmd: None)
    c = _conn(d.path)
    try:
        t0 = time.monotonic()
        with pytest.raises(Rtl8814auError) as e:
            c.request('STATUS', 0.2)
        assert time.monotonic() - t0 < 2
    finally:
        c.close()
        d.close()
    assert e.value.code == 'timeout' and e.value.retryable is True
    assert e.value.transport['request'] == 'STATUS'


def test_the_error_shows_the_redacted_request_never_the_real_one():
    d = Daemon(lambda cmd: None)
    c = _conn(d.path)
    try:
        with pytest.raises(Rtl8814auError) as e:
            c.request('SET_NETWORK 0 psk "hunter2-made-up"', 0.1, shown='SET_NETWORK 0 psk "<redacted>"')
    finally:
        c.close()
        d.close()
    text = json.dumps(e.value.to_json()) + str(e.value)
    assert 'hunter2-made-up' not in text
    assert e.value.transport['request'] == 'SET_NETWORK 0 psk "<redacted>"'


def test_events_that_arrive_before_a_reply_are_kept_in_order(daemon):
    c = _conn(daemon.path)
    try:
        c.attach(1.0)
        daemon.handler = lambda cmd: (daemon.event('CTRL-EVENT-SCAN-STARTED '),
                                      daemon.event('CTRL-EVENT-SCAN-RESULTS '), 'PONG\n')[-1]
        assert c.request('PING', 1.0) == 'PONG\n'
        assert c.event(1.0) == 'CTRL-EVENT-SCAN-STARTED '
        assert c.event(1.0) == 'CTRL-EVENT-SCAN-RESULTS '
        assert c.event(0.1) is None
    finally:
        c.close()
    assert daemon.received[0] == 'ATTACH'
    assert daemon.received[-1] == 'DETACH'


def test_an_event_waits_for_the_daemon(daemon):
    c = _conn(daemon.path)
    try:
        c.attach(1.0)
        daemon.event('CTRL-EVENT-CONNECTED - Connection to 02:00:00:00:00:02 completed [id=0 id_str=]', level=3)
        assert c.event(1.0).startswith('CTRL-EVENT-CONNECTED ')
    finally:
        c.close()


def test_a_command_the_daemon_refuses_is_an_error_naming_request_and_reply():
    d = Daemon(lambda cmd: 'FAIL\n')
    c = _conn(d.path)
    try:
        with pytest.raises(Rtl8814auError) as e:
            c.request_ok('REMOVE_NETWORK 3', 1.0)
    finally:
        c.close()
        d.close()
    assert e.value.code == 'kernel'
    assert e.value.transport == {'kind': 'wpa_ctrl', 'socket': d.path, 'request': 'REMOVE_NETWORK 3',
                                 'reply': 'FAIL'}


def test_ok_is_the_only_success_of_request_ok(daemon):
    daemon.handler = lambda cmd: 'OK\n'
    c = _conn(daemon.path)
    try:
        assert c.request_ok('DISCONNECT', 1.0) is None
    finally:
        c.close()


def test_close_removes_the_clients_own_socket_and_directory(daemon):
    c = _conn(daemon.path)
    mine = c.local_dir
    assert os.path.isdir(mine)
    c.close()
    assert not os.path.exists(mine)
    c.close()  # twice is harmless


def test_the_client_directory_is_private(daemon):
    c = _conn(daemon.path)
    try:
        assert os.stat(c.local_dir).st_mode & 0o077 == 0
    finally:
        c.close()


def slow_daemon():
    """A daemon that answers SLOW later than any sane grace: the caller gives up, the reply comes after."""
    def handler(cmd):
        if cmd == 'SLOW':
            time.sleep(0.2)
            return 'OK\n'
        return {'PING': 'PONG\n', 'STATUS': 'wpa_state=DISCONNECTED\n'}.get(cmd, 'UNKNOWN COMMAND\n')
    return Daemon(handler)


def test_a_reply_late_for_one_command_does_not_answer_the_next_one():
    # F-WPA-LATE-REPLY: the daemon answers SLOW after request() gave up. That 'OK' belongs to the abandoned
    # command, but it lands in this client's queue and the NEXT command reads it as its own answer - the
    # success path of sta.connect hits exactly this (a REMOVE_NETWORK whose grace passed answers the final
    # STATUS). After a timeout the connection's queue can hold nothing useful, so the next command goes out
    # on a re-established connection.
    d = slow_daemon()
    try:
        c = _conn(d.path)
        with pytest.raises(Rtl8814auError) as e:
            c.request('SLOW', 0.05)
        assert e.value.code == 'timeout'
        time.sleep(0.25)                                   # the abandoned reply arrives: it answers nobody
        assert c.request('PING', 1.0) == 'PONG\n'          # red today: the late 'OK' answers PING
        c.close()
        assert d.received.count('PING') == 1               # one PING, after the re-establishment
    finally:
        d.close()


def test_the_reconnect_after_a_timeout_keeps_the_client_a_monitor():
    # a caller that had ATTACHed is a monitor again after the re-establishment: the daemon's events reach it
    d = slow_daemon()
    try:
        c = _conn(d.path)
        c.attach(1.0)
        with pytest.raises(Rtl8814auError):
            c.request('SLOW', 0.05)
        time.sleep(0.25)
        assert c.request('PING', 1.0) == 'PONG\n'
        d.event('CTRL-EVENT-SCAN-RESULTS ')                # the daemon sends events to the ATTACHed client
        assert c.event(1.0) == 'CTRL-EVENT-SCAN-RESULTS '  # red today: no reconnect, and no second ATTACH
        assert d.received.count('ATTACH') == 2
        c.close()
    finally:
        d.close()


def test_a_failed_reconnect_leaves_the_client_answering_domain_errors_not_an_attributeerror():
    # the reconnect itself can fail: the daemon's socket is gone by the time the client re-establishes
    # (the daemon died while the command was outstanding). That one raise is a domain error; the
    # connection must stay stale, so the next command re-establishes again rather than sending on a
    # socket that is not there - a domain error on every call, never an AttributeError out of the
    # client's own send.
    d = slow_daemon()
    try:
        c = _conn(d.path)
        with pytest.raises(Rtl8814auError):
            c.request('SLOW', 0.05)                      # stale: the next command reconnects
        d.close()                                        # the daemon and its socket are gone
        with pytest.raises(Rtl8814auError) as e:
            c.request('PING', 0.2)                       # the reconnect's connect: unavailable, nothing sent
        assert e.value.code == 'unavailable'
        with pytest.raises(Rtl8814auError) as e:         # red today: AttributeError out of self.sock.send
            c.request('PING', 0.2)
        assert e.value.code == 'unavailable'
        c.close()                                        # half-dead is still safe to close
    finally:
        d.close()


def slow_attach_daemon():
    """A daemon that answers no command and takes 0.2 s even with the reply to ATTACH: a client that
    re-establishes itself against it spends most of a command's own deadline before the command is
    even sent."""
    d = Daemon(lambda cmd: None)
    d.delays['ATTACH'] = 0.2
    return d


def test_the_reconnect_spends_the_deadline_of_the_command_it_retries_under():
    # F-WPA-LATE-REPLY re-establishes the connection before the first command after a timeout; the
    # ATTACH of the new connection has to fit the deadline that command was given, not a fresh one
    # of the same length: the documented timeout_ms is the command's wall-clock bound also on the
    # reconnect path (the grace-bounded cleanup commands of sta.connect depend on it the same way).
    d = slow_attach_daemon()
    try:
        c = _conn(d.path)
        c.attach(0.4)                                    # a monitor: the reconnect must ATTACH again, and
        with pytest.raises(Rtl8814auError):              # this daemon takes its time with every ATTACH
            c.request('SLOW', 0.4)                       # never answered: the connection is stale now
        t0 = time.monotonic()
        with pytest.raises(Rtl8814auError) as e:
            c.request('PING', 0.4)                       # the reconnect's ATTACH eats 0.2 of these 0.4
        waited = time.monotonic() - t0
        assert e.value.code == 'timeout'
        assert waited < 0.55, waited                     # red today: ATTACH gets a fresh 0.4 and PING
                                                         # its own 0.4 after it - 0.6 for one command
        c.close()
    finally:
        d.close()


def test_a_monitor_is_detached_only_by_the_rules_the_daemon_uses(daemon):
    # the daemon (wpa_supplicant/ctrl_iface_unix.c): a send that lands clears a monitor's error count;
    # a failed send counts, and the monitor is detached only when the send hit ENOENT or EPERM, or
    # after more than 10 errors. A client that re-established its connection leaves its old address
    # behind and that answers ECONNREFUSED - neither of the two - so the address lingers until the
    # 11th failure; a model that drops at the first failure hides exactly that difference.
    c = _conn(daemon.path)
    c.attach(1.0)
    dead = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    dead_path = os.path.join(daemon.dir, 'gone')
    dead.bind(dead_path)
    dead.connect(daemon.path)
    dead.sendall(b'ATTACH')
    assert dead.recv(65536) == b'OK\n'
    dead.close()                        # the socket is gone, its path stays: sends to it are refused
    for _ in range(10):
        daemon.event('CTRL-EVENT-SCAN-STARTED ')
        assert c.event(1.0) == 'CTRL-EVENT-SCAN-STARTED '    # the live monitor hears every one
    assert len(daemon.monitors) == 2, daemon.monitors        # red today: dropped at the first failure
    daemon.event('CTRL-EVENT-SCAN-STARTED ')                 # the 11th in a row: detached, as the daemon
    assert len(daemon.monitors) == 1, daemon.monitors
    c.close()


def test_a_monitor_whose_socket_file_is_gone_is_detached_at_once(daemon):
    # ENOENT is one of the daemon's immediate detach errors (ctrl_iface_unix.c): no error count first
    c = _conn(daemon.path)
    c.attach(1.0)
    dead = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    dead_path = os.path.join(daemon.dir, 'gone')
    dead.bind(dead_path)
    dead.connect(daemon.path)
    dead.sendall(b'ATTACH')
    assert dead.recv(65536) == b'OK\n'
    dead.close()
    os.unlink(dead_path)                # the path is gone too: the next send answers ENOENT
    daemon.event('CTRL-EVENT-SCAN-STARTED ')
    assert daemon.monitors == [os.path.join(c.local_dir, _wpactrl.LOCAL_NAME)], daemon.monitors
    c.close()


def test_the_daemon_drops_a_command_past_its_buffer_without_answering():
    # wpa_supplicant receives one command into CTRL_IFACE_MAX_LEN + 1 bytes and drops a longer one unread,
    # answering nothing (wpa_supplicant/ctrl_iface.h, ctrl_iface_unix.c). The model daemon has the same
    # rule, so a command the SDK builds past the buffer is observable in the unit world - an over-long
    # SET_NETWORK line hangs there exactly as it hangs on a host, instead of answering happily.
    d = Daemon(lambda cmd: 'PONG\n')
    s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    try:
        # FreeBSD sends raise EMSGSIZE over the socket's send space (2048 by default) long before
        # wpa_supplicant's own bound is reached: the buffers are set to the size a Linux host's
        # defaults give the control socket, so the test measures the daemon's rule, not the OS's
        s.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 65536)
        own = os.path.join(d.dir, 'probe')
        s.bind(own)
        s.connect(d.path)
        s.settimeout(0.2)
        s.sendall(b'S' * 8192)
        assert s.recv(65536) == b'PONG\n'                  # exactly the bound is read and answered
        s.sendall(b'S' * 8193)                             # one byte over: never parsed, never answered
        with pytest.raises(socket.timeout):
            s.recv(65536)
        s.sendall(b'PING')
        assert s.recv(65536) == b'PONG\n'                  # the daemon is whole after the dropped datagram
    finally:
        s.close()
        d.close()

