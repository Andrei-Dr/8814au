# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The fast transmit path: the TPACKET_V2 PACKET_TX_RING ring, on a scripted kernel.

run_inject_ring fills slots of a mapping (a bytearray here, the kernel's ring there), hands each filled batch
to the kernel with one send, and takes a slot back only when the kernel has returned it. The scripted Kernel
holds slots and gives them back on poll, refuses one as TP_STATUS_WRONG_FORMAT, or stops taking frames, and it
checks every slot still in its hands against what it took: an early reuse is a violation it counts. The
threshold that picks the ring over the plain send, the option sequence that sets the ring up and the path the
answer reports are checked through LinuxTransport.inject on a scripted socket and mmap world (the same swap
test_transport_linux uses for the plain path).
"""
import errno
import os
import struct
import sys
import time

import pytest

sys.path.insert(0, __file__.rsplit('/', 1)[0])
from rtl8814au import transport_linux  # noqa: E402

HEADER = struct.pack('<BBHI', 0, 0, 8, 0)      # an empty radiotap header: it_len 8
BUF = HEADER + bytes(range(24))                # 32 bytes on the wire, 24 of 802.11
DATA_OFF = 32                                  # TPACKET2_HDRLEN - sizeof(struct sockaddr_ll), v6.12 uapi
AVAILABLE, SEND_REQUEST, SENDING, WRONG = 0, 1, 2, 4       # include/uapi/linux/if_packet.h, Tx ring status
PAGE = 4096


def tag(n):
    """A buffer whose every byte says which frame of the plan it is, so a slot's bytes show who wrote it."""
    return HEADER + bytes([n]) * 24


def align(x):
    return (x + 15) & ~15


class Kernel(object):
    """A scripted kernel over a bytearray TX ring of frame_nr slots of frame_size bytes (data at 32).

    A kick sends every SEND_REQUEST slot in one syscall, as send() does, scanning forward from the slot the
    kernel stopped at last and halting at the first slot that is not marked for it, as
    tpacket_getnext_tx_frame does. FREE says when a taken
    slot comes back to AVAILABLE: at once ('now'), one per poll ('poll') or never ('none'). A slot named in
    WRONG comes back as WRONG_FORMAT and that kick answers EINVAL, as the kernel does with a frame it cannot
    take; the slot is the kernel's no longer once it has said so. FAIL_KICKS makes that many kicks refuse
    with ENOBUFS (the driver's pool dry: the frames stay SEND_REQUEST for the next kick). The kernel snapshots
    every slot it takes and rechecks the ones it still holds at every kick: a slot the SDK rewrote early is a
    violation, and a slot it rewrote after the kernel said WRONG_FORMAT is a violation too.
    """

    def __init__(self, frame_size, frame_nr, free='now', wrong=(), fail_kicks=0):
        self.frame_size, self.frame_nr, self.free = frame_size, frame_nr, free
        self.wrong, self.fail_kicks = set(wrong), fail_kicks
        self.ring = bytearray(frame_size * frame_nr)
        self.kicks, self.claims, self.polls, self.violations = [], [], [], 0
        self.held, self.queue, self.now, self.pos = {}, [], 0.0, 0

    def slot(self, i):
        base = i * self.frame_size
        st, n = struct.unpack_from('<II', self.ring, base)
        return st, n, bytes(self.ring[base + DATA_OFF:base + DATA_OFF + n])

    def set_status(self, i, v):
        struct.pack_into('<I', self.ring, i * self.frame_size, v)

    def kick(self):
        for i, data in self.held.items():
            if data != self.slot(i)[2]:
                self.violations += 1
        if self.fail_kicks:
            self.fail_kicks -= 1
            raise OSError(errno.ENOBUFS, os.strerror(errno.ENOBUFS))
        seen, err = [], None
        for k in range(self.frame_nr):            # the kernel scans forward from where it stands, and stops
            i = (self.pos + k) % self.frame_nr    # at the first slot that is not marked for it
            st, n, data = self.slot(i)
            if st == SEND_REQUEST:
                seen.append((i, st, n, data))
                if i in self.wrong:
                    self.wrong.discard(i)
                    self.set_status(i, WRONG)
                    self.pos = i                  # the kernel stands at the frame it refused
                    err = errno.EINVAL
                    break
                self.claims.append((i, n, data))
                self.set_status(i, AVAILABLE if self.free == 'now' else SENDING)
                if self.free != 'now':
                    self.held[i] = data
                    self.queue.append(i)
            elif st == WRONG:
                err = errno.EINVAL                # still stands refused: the same answer again
                break
            else:
                break
        if err is None:
            self.pos = (self.pos + len(seen)) % self.frame_nr
        self.kicks.append(seen)
        if err is not None:
            raise OSError(err, os.strerror(err))

    def poll(self, seconds):
        self.polls.append(seconds)
        self.now += seconds
        if self.free == 'poll' and self.queue:
            i = self.queue.pop(0)
            self.set_status(i, AVAILABLE)
            del self.held[i]

    def clock(self):
        return self.now


def run(k, buffers, count=1, deadline=1e9):
    return transport_linux.run_inject_ring(k.ring, k.frame_size, k.frame_nr, list(buffers), count, deadline,
                                           k.kick, k.poll, k.clock)


def test_the_slot_layout_is_the_kernels_one_byte_for_byte():
    # one frame on a ring of two slots: the kernel finds tp_status at 0 and tp_len at 4 of the slot and reads
    # the frame at TPACKET2_HDRLEN - sizeof(struct sockaddr_ll) = 32, and touches nothing else of the slot
    k = Kernel(frame_size=align(DATA_OFF + len(BUF)), frame_nr=2)
    r = run(k, [BUF])
    assert k.kicks == [[(0, SEND_REQUEST, len(BUF), BUF)]]         # what the kernel read at the kick
    assert struct.unpack_from('<II', k.ring, 0) == (AVAILABLE, len(BUF))   # status back, tp_len still the frame
    assert bytes(k.ring[DATA_OFF:DATA_OFF + len(BUF)]) == BUF
    assert bytes(k.ring[k.frame_size:]) == bytes(k.frame_size)     # slot 1 was never written
    assert r == {'sent': 1, 'errors': 0, 'first_errno': None, 'backpressure_waits': 0, 'bytes': 24,
                 'elapsed_ns': 0, 'stopped_at_deadline': False}
    assert k.violations == 0


def test_a_slot_is_reused_only_after_the_kernel_returns_it():
    # a ring of two slots, five frames, and a kernel that returns one slot per poll: the loop must never
    # write a slot that is still in the kernel's hands (the kernel's own snapshot check says so), and it
    # waits with poll instead of spinning
    buffers = [tag(i) for i in range(3)]
    k = Kernel(frame_size=align(DATA_OFF + 32), frame_nr=2, free='poll')
    r = run(k, buffers, count=5)
    assert r['sent'] == 15 and r['errors'] == 0 and k.violations == 0
    assert [d[8] for _, _, d in k.claims] == [0, 1, 2] * 5           # the plan's order, nothing twice
    assert r['backpressure_waits'] == len(k.polls) == 15                    # one wait per frame, waited not spun
    assert k.polls == [0.01] * 15


def test_a_wrong_format_slot_is_that_frames_error_and_the_loop_goes_on():
    # the kernel refuses frame 1 with TP_STATUS_WRONG_FORMAT and answers its kick EINVAL: that frame is an
    # error of errno EINVAL, the frames behind the bad one go out at the next kick, and the plan finishes
    buffers = [tag(i) for i in range(6)]
    k = Kernel(frame_size=align(DATA_OFF + 32), frame_nr=4, wrong={1})
    r = run(k, buffers, count=1)
    assert r == {'sent': 5, 'errors': 1, 'first_errno': errno.EINVAL, 'backpressure_waits': 0,
                 'bytes': 5 * 24, 'elapsed_ns': 0, 'stopped_at_deadline': False}
    assert sorted(d[8] for _, _, d in k.claims) == [0, 2, 3, 4, 5]   # every frame but the refused one, once
    assert len(k.kicks) == 2                          # the second kick delivered what the refusal left behind
    assert k.violations == 0


def test_the_deadline_stops_filling_and_the_kernel_keeps_what_it_took():
    # a kernel that never returns a slot: the loop fills the ring, hands it over and stops at the deadline
    # without filling past it; what the kick already handed the kernel stands in 'sent' (it took the bytes)
    k = Kernel(frame_size=align(DATA_OFF + 32), frame_nr=4, free='none')
    r = run(k, [tag(i) for i in range(4)], count=100, deadline=0.03)
    assert r['sent'] == 4 and r['errors'] == 0 and r['stopped_at_deadline'] is True
    assert r['backpressure_waits'] == len(k.polls) == 3
    assert k.polls == pytest.approx([0.01] * 3)            # the last is the deadline's remainder
    assert len(k.claims) == 4                                   # nothing was filled or kicked past it
    assert r['elapsed_ns'] == 30_000_000
    assert r['bytes'] == 4 * 24


def test_one_kick_per_batch_never_one_per_frame():
    # the whole point of the ring: four slots full is a kick, the plan's end is a kick, ten frames over four
    # slots are three syscalls, and a kernel that returns everything costs no wait
    k = Kernel(frame_size=align(DATA_OFF + 32), frame_nr=4)
    r = run(k, [tag(i) for i in range(5)], count=2)
    assert [len(batch) for batch in k.kicks] == [4, 4, 2]
    assert r['sent'] == 10 and k.polls == [] and r['backpressure_waits'] == 0


def test_a_dry_driver_pool_is_waited_out_on_the_kick_like_the_plain_path():
    # the driver's transmit pool full makes the kick itself answer ENOBUFS with the frames still marked:
    # the wait is the plain path's wait (a real, deadline-capped one, counted) and the next kick takes them
    k = Kernel(frame_size=align(DATA_OFF + 32), frame_nr=4, fail_kicks=2)
    r = run(k, [tag(i) for i in range(4)])
    assert r['sent'] == 4 and r['errors'] == 0 and r['backpressure_waits'] == 2
    assert k.polls == [0.01, 0.01] and [len(b) for b in k.kicks] == [4]


def test_a_kick_refused_at_the_deadline_with_the_ring_untouched_counts_the_batch_as_errors():
    # the driver's pool dry when a fresh batch is handed over: every kick refuses with ENOBUFS, the kernel
    # reads none of the batch, the wait budget runs out at the deadline and the batch's frames are errors
    # of that errno with their slots given back (they were not sent)
    k = Kernel(frame_size=align(DATA_OFF + 32), frame_nr=2, free='none', fail_kicks=2)
    r = run(k, [tag(0), tag(1)], count=2, deadline=0.005)
    assert r == {'sent': 0, 'errors': 2, 'first_errno': errno.ENOBUFS, 'backpressure_waits': 1, 'bytes': 0,
                 'elapsed_ns': 5_000_000, 'stopped_at_deadline': True}
    assert k.claims == [] and k.violations == 0
    assert k.polls == [0.005]                 # the wait is the deadline's whole remaining time, never more
    assert struct.unpack_from('<II', k.ring, 0)[0] == AVAILABLE          # the batch's slots were given back
    assert struct.unpack_from('<II', k.ring, k.frame_size)[0] == AVAILABLE


def test_the_full_ring_wait_is_cut_short_by_the_time_left_before_the_deadline():
    # the ring full and the kernel slow to return slots: every wait is a real one (the scripted clock moves
    # by what the loop asked for) and no wait is longer than the time left before the deadline — the last
    # one is the deadline's remaining fraction, and the loop stops there instead of spinning past it
    k = Kernel(frame_size=align(DATA_OFF + 32), frame_nr=1, free='none')
    r = run(k, [tag(0)], count=4, deadline=0.015)
    assert k.polls == pytest.approx([0.01, 0.005])
    assert r['backpressure_waits'] == 2 and r['sent'] == 1 and r['errors'] == 0
    assert r['stopped_at_deadline'] is True and r['elapsed_ns'] == 15_000_000


def test_the_ring_geometry_holds_to_the_kernels_constraints():
    # packet_mmap.rst, "PACKET_MMAP setting constraints": the block is a multiple of the page size and holds
    # an exact number of slots, the slot is a multiple of TPACKET_ALIGNMENT and holds the header plus frame
    for max_len in (24, 100, 1500, 4100):
        frame_size, block_size, block_nr, frame_nr = transport_linux.tx_ring_geometry(max_len, PAGE)
        assert frame_size % 16 == 0 and frame_size >= DATA_OFF + max_len
        assert block_size % PAGE == 0 and block_size % frame_size == 0
        assert frame_nr == block_nr * (block_size // frame_size)
        assert block_size * block_nr <= 1 << 20 or block_nr == 1   # one block is the floor for huge frames
    # a 100-byte frame exactly: the slot is TPACKET_ALIGN(32 + 100), the block the least common multiple of
    # that slot and the page, and the mapping the biggest whole number of blocks under 1 MiB
    assert transport_linux.tx_ring_geometry(100, PAGE) == (144, 36864, 28, 28 * 256)


def test_the_ring_is_for_a_paceless_plan_of_at_least_64_frames():
    use = transport_linux.use_ring
    assert use(64, 1, 0) is True and use(32, 2, 0) is True and use(1, 64, 0) is True
    assert use(63, 1, 0) is False and use(1, 63, 0) is False       # below it the plain path is cheaper
    assert use(1000, 1, 1) is False                                # pacing per frame is a per-frame send


# ---- the whole call through a scripted socket + mmap world (runs on any host) --------------------

class World(object):
    """The socket, select and mmap modules of a kernel with a TX ring, tight enough for inject(): the
    options land in EVENTS, the ring call's geometry is decoded and the mmap answers a ring of that size
    (a bytearray that records its close), send(b'', flags) is the kick and any other send the plain path.
    REFUSED options answer ENOPROTOOPT, as a kernel without them does."""

    AF_PACKET = 17
    SOCK_RAW = 3
    MSG_DONTWAIT = 64
    PAGESIZE = PAGE
    MAP_SHARED = 1
    PROT_READ = 1
    PROT_WRITE = 2

    def __init__(self, refused=(), bypass=True):
        self.refused, self.bypass = set(refused), bypass
        self.events, self.k = [], None

    # the socket module
    def socket(self, family, type_, proto):
        self.events.append(('socket', family, type_, proto))
        return self

    # the socket
    def setblocking(self, flag):
        self.events.append(('setblocking', flag))

    def bind(self, addr):
        self.events.append(('bind', addr))

    def setsockopt(self, level, opt, val):
        self.events.append(('setsockopt', level, opt, val))
        if opt in self.refused:
            raise OSError(errno.ENOPROTOOPT, os.strerror(errno.ENOPROTOOPT))
        if opt == 13:                                              # PACKET_TX_RING: keep the geometry
            self.events[-1] = ('setsockopt', level, opt, struct.unpack('=4I', val))

    def fileno(self):
        return 7

    def send(self, buf, flags=0):
        if buf:
            self.events.append(('send', buf))
        else:
            self.events.append(('send', b'', flags))
            self.k.kick()
        return len(buf)

    def close(self):
        self.events.append(('close',))

    # select
    def register(self, sock, flags):
        self.events.append(('register', flags))

    def poll(self, ms):
        self.events.append(('poll', ms))
        if self.k:
            self.k.poll(ms / 1000.0)
        return []

    # the mmap module
    def mmap(self, fileno, nbytes, flags, prot):
        self.events.append(('mmap', nbytes))
        _, _, _, (block_size, block_nr, frame_size, frame_nr) = \
            [e for e in self.events if e[0] == 'setsockopt' and e[2] == 13][-1]
        assert nbytes == block_size * block_nr
        world = self

        class Ring(bytearray):
            def close(self):
                world.events.append(('ring.close',))

        self.k = Kernel(frame_size, frame_nr)
        self.k.ring = Ring(self.k.ring)
        return self.k.ring


def patch_world(monkeypatch, world):
    import types
    monkeypatch.setitem(sys.modules, 'socket', world)
    monkeypatch.setitem(sys.modules, 'select', types.SimpleNamespace(poll=lambda: world, POLLOUT=4))
    monkeypatch.setitem(sys.modules, 'mmap', world)
    monkeypatch.setattr(transport_linux, 'LINUX', True)


def call(world, buffers, count=1, interval_ms=0):
    return transport_linux.LinuxTransport().inject('wlan0', list(buffers), count, interval_ms,
                                                   time.monotonic() + 5.0)


def test_a_big_plan_sets_up_the_ring_and_answers_path_ring(monkeypatch):
    w = World()
    patch_world(monkeypatch, w)
    res = call(w, [BUF], count=64)
    assert ('setsockopt', 263, 10, 1) in w.events                     # PACKET_VERSION, TPACKET_V2
    frame_size, block_size, block_nr, frame_nr = transport_linux.tx_ring_geometry(len(BUF), PAGE)
    geom = ('setsockopt', 263, 13, (block_size, block_nr, frame_size, frame_nr))   # tpacket_req's own order
    assert geom in w.events                                           # PACKET_TX_RING, the geometry above
    assert ('mmap', 1 << 20) in w.events
    assert w.events.index(geom) < w.events.index(('mmap', 1 << 20))
    assert ('bind', ('wlan0', 0)) in w.events and w.events.index(('bind', ('wlan0', 0))) < w.events.index(geom)
    assert ('send', b'', 64) in w.events                              # the kick: send(b'', MSG_DONTWAIT)
    assert ('ring.close',) in w.events and w.events[-1] == ('close',)  # unmapped and closed in a finally
    assert [d[:8] for _, _, d in w.k.claims] == [BUF[:8]] * 64
    elapsed, res = res.pop('elapsed_ns'), dict(res)
    assert elapsed >= 0 and res == {'sent': 64, 'errors': 0, 'first_errno': None, 'backpressure_waits': 0,
                                    'bytes': 64 * 24, 'stopped_at_deadline': False, 'path': 'ring',
                                    'qdisc_bypass': True}


def test_a_plan_of_63_frames_never_touches_the_ring(monkeypatch):
    w = World()
    patch_world(monkeypatch, w)
    res = call(w, [BUF], count=63)
    assert res['path'] == 'send' and res['sent'] == 63
    assert [e for e in w.events if e[0] == 'send'] == [('send', BUF)] * 63
    assert [e for e in w.events if e[0] in ('setsockopt', 'mmap')] == [('setsockopt', 263, 20, 1)]


def test_pacing_picks_the_plain_path_at_any_size(monkeypatch):
    w = World()
    patch_world(monkeypatch, w)
    res = call(w, [BUF], count=64, interval_ms=5)
    assert res['path'] == 'send' and res['sent'] == 64


def test_a_kernel_without_the_ring_sends_the_plain_way(monkeypatch):
    # ENOPROTOOPT on the ring option is not an error the caller has to know: the plain path sends the same
    # plan and the answer says which way it went
    w = World(refused={13})
    patch_world(monkeypatch, w)
    res = call(w, [BUF], count=64)
    assert res['path'] == 'send' and res['sent'] == 64 and res['qdisc_bypass'] is True
    assert ('mmap', 1 << 20) not in w.events and ('send', BUF) in w.events
