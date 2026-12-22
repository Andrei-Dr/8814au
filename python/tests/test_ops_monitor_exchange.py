# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""monitor.exchange over the fake transport: the sent frame, its echo, and the answers the rule collects.

The fake streams what it hears: a world made to with_self_rx echoes every accepted frame back into every
capture stream opened on that interface before the send (self-RX as the kernel would hand it, the same
bytes, the kernel's receive clock), and with_exchange_replies scripts further answers delivered behind
the host clock at a given offset from the send; the default world hears nothing, as the recording does.
The window and the deadline run on the host's real clock, so the fake's empty waits cost real time: the
windows here are the smallest honest ones. The frames are the fixtures' locally administered addresses;
PROBE is a probe request whose TA is the interface's own MAC in the recording.
"""
import errno
import sys
import time
import warnings

sys.path.insert(0, __file__.rsplit('/', 1)[0])
import fake  # noqa: E402
from rtl8814au import _schema, ops  # noqa: E402
from rtl8814au.manifest import load  # noqa: E402

M = load()
TA = '02:00:00:00:00:01'
PROBE = ('40 00 3c 00 ff ff ff ff ff ff 02 00 00 00 00 01 02 00 00 00 00 01 00 00').replace(' ', '')
RESP = ('50 00 00 00 02 00 00 00 00 01 02 00 00 00 00 02 02 00 00 00 00 02 40 06').replace(' ', '')
BEACON = ('80 00 00 00 ff ff ff ff ff ff 02 00 00 00 00 03 02 00 00 00 00 03 00 00').replace(' ', '')


def caller(w=None):
    t = fake.FakeTransport(w)
    return ops.Caller(M, ops.REGISTRY, t), t


def ex(c, params, allow=('transmit',), **kw):
    return c.call('monitor.exchange', params, allow=allow, **kw)


def one(params=None, allow=('transmit',), world=None, **kw):
    """An exchange of one PROBE with a hearing radio and the smallest honest window, params merged over the
    defaults. Pass world= to stand the default world by another (a hearing radio is added to it)."""
    args = {'ifname': 'wlan0', 'frames': [PROBE], 'window_ms': 50}
    args.update(params or {})
    c, t = caller(fake.with_self_rx(world if world is not None else fake.world()))
    return ex(c, args, allow=allow, **kw), t


def valid(env):
    assert env['ok'] is True, env
    assert _schema.validate(env['result'], M.methods['monitor.exchange']['result']['schema'], M.schemas) == []
    return env['result']


def fail(env, code='invalid_argument'):
    assert env['ok'] is False, env
    assert env['error']['code'] == code, env
    return env['error']['message']


# ---- the round trip: the echo is the answer the fake always gives ----

def test_a_probe_and_its_echo_come_back_in_the_shape_of_the_op():
    env, t = one()
    res = valid(env)
    assert res['sent'] == 1 and res['errors'] == 0 and res['first_errno'] is None
    assert res['answers'] == []                       # the echo is ourselves: it is not an answer
    assert res['self_rx']['heard'] is True and res['self_rx']['count'] == 1
    assert isinstance(res['self_rx']['first_ts_ns'], int)
    assert res['window_ms'] == 50 and res['stopped_at_deadline'] is False
    assert res['self_rx']['first_ts_ns'] >= 0
    assert ('packet', 'wlan0') in t.calls             # the ring opened: the ears were open before the send


def test_the_send_is_the_same_plan_monitor_inject_sends():
    _, t = one()
    sent = [x for x in t.sent if 'inject' in x]
    assert len(sent) == 1 and sent[0]['inject'] == 'wlan0'
    assert len(sent[0]['buffers']) == 1               # one frame, sent once


# ---- the answers: the rule, the window, the caps ----

def test_the_default_rule_collects_an_answer_addressed_to_our_own_addr2():
    w = fake.with_exchange_replies(fake.world(), [(bytes.fromhex(RESP), 0)])
    env, _ = one(world=w)
    res = valid(env)
    assert len(res['answers']) == 1
    a = res['answers'][0]
    assert a['frame']['dot11'] == RESP
    assert a['frame']['ts_source'] == 'kernel-rx'
    assert a['ts_ns'] >= 0 and 0 <= a['delta_ns'] < 100_000_000


def test_an_answer_addressed_elsewhere_is_not_taken_by_the_default_rule():
    w = fake.with_exchange_replies(fake.world(), [(bytes.fromhex(BEACON), 0)])
    res = valid(one(world=w)[0])
    assert res['answers'] == []


def test_an_explicit_rule_replaces_the_default_one():
    w = fake.with_exchange_replies(fake.world(), [(bytes.fromhex(BEACON), 0)])
    res = valid(one({'match': {'type': 0, 'subtype': 8}}, world=w)[0])
    assert [a['frame']['dot11'] for a in res['answers']] == [BEACON]


def test_a_bad_rule_key_is_refused_before_anything_is_sent():
    env, t = one({'match': {'foo': 1}})
    assert 'foo' in fail(env)
    assert [x for x in t.calls if x[0] == 'packet'] == []
    assert t.sent == []


def test_an_answer_behind_the_window_is_not_taken():
    w = fake.with_exchange_replies(fake.world(), [(bytes.fromhex(RESP), 10_000_000_000)])
    res = valid(one(world=w)[0])
    assert res['answers'] == []


def test_max_answers_keeps_the_first_ones_and_says_more_were_there():
    w = fake.with_exchange_replies(fake.world(), [(bytes.fromhex(RESP), 0)] * 3)
    env, _ = one({'max_answers': 2}, world=w)
    res = valid(env)
    assert len(res['answers']) == 2
    assert any('max_answers 2' in w for w in env['warnings'])


# ---- the echo and the count ----

def test_three_sends_are_echoed_three_times():
    res = valid(one({'count': 3})[0])
    assert res['sent'] == 3
    assert res['self_rx']['heard'] is True and res['self_rx']['count'] == 3
    assert isinstance(res['self_rx']['first_ts_ns'], int)


def test_frames_the_kernel_refused_are_reported_and_nothing_is_heard():
    w = fake.world()
    w['inject_enobufs'] = 999
    res = valid(one(world=w)[0])
    assert res['sent'] == 0 and res['errors'] == 1 and res['first_errno'] == errno.ENOBUFS
    assert res['self_rx']['heard'] is False and res['self_rx']['count'] == 0


# ---- the deadline ----

class _RunClock(object):
    """One clock for the op, the deadline and the fake: it moves only by each read and each sleep, so how loaded
    the host is never shows in a run."""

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
        return 1765238400 * 10 ** 9 + self._read()

    def time(self):
        return self.time_ns() / 1e9

    def sleep(self, seconds):
        self.t += int(seconds * 1e9)

    def __getattr__(self, name):
        return getattr(time, name)


def on_run_clock(monkeypatch, opening=0.0, late=0.0, **kw):
    """one() with every clock the call reads on a _RunClock; the capture takes OPENING seconds to open, each of
    its waits returns LATE seconds after it was due (a loaded host's scheduler) and it takes as long to close."""
    from rtl8814au import op_monitor
    clock = _RunClock()
    for mod in (op_monitor, ops):
        monkeypatch.setattr(mod, 'time', clock)
    monkeypatch.setattr(fake, '_time', clock)
    stream = fake.FakeTransport.stream

    class Slow(object):
        def __init__(self, cap):
            self._cap = cap

        def frames(self, timeout_ms=None):
            got = self._cap.frames(timeout_ms=timeout_ms)
            clock.sleep(late)
            return got

        def close(self):
            clock.sleep(late)
            return self._cap.close()

        def __getattr__(self, name):
            return getattr(self._cap, name)

    def slow_stream(self, *a, **k):
        clock.sleep(opening)
        return Slow(stream(self, *a, **k))
    monkeypatch.setattr(fake.FakeTransport, 'stream', slow_stream)
    return one(**kw)


def test_the_window_cut_by_the_calls_deadline_warns_and_says_so(monkeypatch):
    env, _ = on_run_clock(monkeypatch, params={'window_ms': 5000}, timeout_ms=150)
    res = valid(env)
    assert res['stopped_at_deadline'] is True
    assert any('window_ms 5000 is cut to 14' in w and 'timeout_ms' in w for w in env['warnings']), env['warnings']


def test_a_window_cut_at_the_deadline_answers_its_cut_however_late_its_last_wait_returns(monkeypatch):
    # the window runs to the call's deadline and a loaded host wakes it past it: nothing after the window may
    # be a call that checks the deadline, or the op answers timeout for a window that was heard
    env, _ = on_run_clock(monkeypatch, late=1.0, params={'window_ms': 5000}, timeout_ms=150)
    assert valid(env)['stopped_at_deadline'] is True
    assert any('window_ms 5000 is cut to' in w for w in env['warnings']), env['warnings']


def test_a_capture_slower_to_open_than_the_timeout_answers_timeout_with_nothing_sent(monkeypatch):
    # the send checks the deadline before it goes out: an op whose start outlives timeout_ms sends nothing
    env, t = on_run_clock(monkeypatch, opening=0.2, params={'window_ms': 5000}, timeout_ms=150)
    message = fail(env, 'timeout')
    assert 'nothing more was sent' in message and 'sent before it' not in message
    assert t.calls.count(('packet', 'wlan0')) == 1          # the capture opened; no send followed it


def test_a_window_fitting_the_timeout_says_nothing_about_the_deadline(monkeypatch):
    env, _ = on_run_clock(monkeypatch, params={'window_ms': 50}, timeout_ms=1000)
    assert valid(env)['stopped_at_deadline'] is False and env['warnings'] == []


class _WindowClock(object):
    """The op's wall clock, with the read after the first wait landing LEFT_NS before the window's end: the
    window has less than a whole millisecond left while the call's deadline is far away."""

    def __init__(self, window_ms, left_ns):
        self.calls, self.base, self.window_ns, self.left_ns = 0, None, window_ms * 1000000, left_ns

    def time_ns(self):
        self.calls += 1
        if self.base is None:
            self.base = time.time_ns()       # the listen stamp: the window ends WINDOW_NS after it
        if self.calls <= 2:
            return self.base                 # the stamp itself, then the first wait's full window
        return self.base + self.window_ns - self.left_ns

    def __getattr__(self, name):
        return getattr(time, name)


def test_a_window_ending_inside_its_last_millisecond_was_not_cut_by_the_deadline(monkeypatch):
    # the loop waits in whole milliseconds: with under one left of the window it stops waiting, and the
    # window, not the deadline, ended the call
    from rtl8814au import op_monitor
    monkeypatch.setattr(op_monitor, 'time', _WindowClock(50, 500000))
    env, _ = one({'window_ms': 50}, timeout_ms=5000)
    assert valid(env)['stopped_at_deadline'] is False and env['warnings'] == []


# ---- the dry run and the refusals ----

def test_dry_run_sends_nothing_and_opens_no_capture():
    env, t = one(dry_run=True)
    assert env['ok'] is True and env['result'] is None and env['changed'] is True
    assert [x for x in t.calls if x[0] == 'packet'] == []
    assert t.sent == []
    assert env['would_send'][0]['msg'] == 'inject' and env['would_send'][0]['count'] == 1
    assert env['would_send'][0]['window_ms'] == 50 and env['would_send'][0]['match'] == {}


def test_a_station_interface_is_refused_before_anything_is_sent():
    env, t = one({'ifname': 'wlan0'}, world=fake.world(iftype='station'))
    assert 'monitor' in fail(env, 'wrong_state')
    assert t.sent == []


def test_a_radar_channel_warns_after_the_frames_went_out():
    w = fake.synthetic_channels()
    w['ifaces']['wlan0'].update(freq=5260, width=0, center_freq1=5260)
    env, _ = one(world=w)
    assert valid(env)['sent'] == 1
    assert [x for x in env['warnings'] if 'radar or no-IR' in x and 'the frames were sent' in x]


def test_the_window_closes_after_the_real_last_send_not_the_pacing_estimate():
    # F-EXCH-WINDOW: the code estimated the last send at (sent-1)*interval_ms after the capture opened and
    # closed the window WINDOW_MS after that estimate. A plan whose sends took longer than the pacing rule
    # says (the waits a dry pool makes its sends wait out are in no estimate) then cut the tail of the
    # window the caller asked for. The world: the plan's last frame leaves 50 ms after the estimate said,
    # and an answer arrives 70 ms behind the send call - inside the real window (which closes 50 ms after
    # the real last send, at +100 ms), outside the estimated one (closed at +50 ms).
    w = fake.with_exchange_replies(fake.world(), [(bytes.fromhex(RESP), 70_000_000)])
    w['inject_send_span'] = (0.0, 0.05)      # the host-clock stamps the fake gives its sends: last is +50 ms
    env, _ = one({'window_ms': 50}, world=w)
    res = valid(env)
    assert len(res['answers']) == 1          # red today: the estimate had already closed the window
    assert 60_000_000 <= res['answers'][0]['delta_ns'] < 100_000_000


def test_the_window_opens_at_the_first_send_not_when_the_ears_opened():
    # F-EXCH-WINDOW: the schema says the window opens at the first send; the code opened it when the
    # capture opened (the ears must be open before the mouth for the echo, but that is not the window),
    # so a frame between the two counted as an answer to a frame not yet sent. The world: the first send
    # goes out 50 ms after the ears opened, and an answer lands 10 ms behind the send call - before the
    # first send: nobody's answer. The echo stays ourselves (the self window runs from the capture).
    w = fake.with_exchange_replies(fake.world(), [(bytes.fromhex(RESP), 10_000_000)])
    w['inject_send_span'] = (0.05, 0.0)
    env, _ = one({'window_ms': 50}, world=w)
    res = valid(env)
    assert res['answers'] == []              # red today: it opened when the ears opened, and counted it
    assert res['self_rx']['count'] == 1


def test_a_send_that_raises_still_closes_the_capture():
    # F-EXCH-LEAK: the ears open before the mouth and the send is what can fail - a netdev gone under the
    # call, a transmit ring the kernel will not map. The code let that error escape before the capture's
    # close stood anywhere it could run: the fd and its ring mapping stayed open until the garbage collector
    # took the capture, which is exactly when nothing is sure - on another interpreter, or while the
    # traceback of that very error still holds the frame, the socket is still open. The proof is the
    # finalizer's own report (the ring warns when a capture was never closed): the error must leave through
    # a close, not through a collection.
    w = fake.with_self_rx(fake.world())
    w['inject_error'] = errno.ENETDOWN
    with warnings.catch_warnings(record=True) as seen:
        warnings.simplefilter('always')
        env, t = one(world=w)
    assert env['ok'] is False
    assert env['error']['errno_name'] == 'ENETDOWN'
    assert not [x for x in seen if issubclass(x.category, ResourceWarning)]   # closed on the way out
    assert t.streams and not t.streams[-1][1].alive     # the capture of this call is closed: fd and ring
