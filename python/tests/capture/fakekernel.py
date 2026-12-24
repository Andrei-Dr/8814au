# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The kernel's side of a TPACKET_V3 ring, for the tests: blocks written in the kernel's layout.

Written from the uAPI structures (linux/if_packet.h): a block starts with a 48-byte tpacket_block_desc, each
frame with a 48-byte tpacket3_hdr; the frame's bytes lie tp_mac bytes behind its header; frames are chained by
tp_next_offset, which is 0 in the last one; everything is aligned to 16.

write_block() lays one closed block into a buffer. FakeKernel plays a whole packet socket with a ring: it is the
backend a Ring is opened on, and the test drives the kernel's half (a frame arrives, the retire timer fires, the
interface goes down). Its rules are the kernel's, each one stated where it is applied.
"""
import collections
import mmap
import struct

USER, LOSING, TMO = 1, 4, 32            # TP_STATUS_USER, TP_STATUS_LOSING, TP_STATUS_BLK_TMO
BLOCK_HDR = struct.Struct('=IIIIIIQIIII')   # version, offset_to_priv, status, num_pkts, first, blk_len, seq, ts first, ts last
FRAME_HDR = struct.Struct('=IIIIIIHH')      # next, sec, nsec, snaplen, len, status, mac, net
FIRST = 48
_U32 = struct.Struct('=I')
_STATS = struct.Struct('=III')          # tpacket_stats_v3: tp_packets (drops included), tp_drops, tp_freeze_q_cnt
_NO_COUNTS = bytes(_STATS.size)
_STATUS, _NUM_PKTS, _BLK_LEN, _TS_LAST = 8, 12, 20, 40
_DROP_ALL = ((0x06, 0, 0, 0),)          # ret #0


def align16(n):
    return (n + 15) & ~15


def write_block(buf, base, frames, seq=1, status=USER, tp_mac=96):
    """Lay a closed block into buf at base. frames: (stored bytes, wire length, sec, nsec). Returns blk_len."""
    off = FIRST
    for i, (data, wire, sec, nsec) in enumerate(frames):
        slot = align16(tp_mac + len(data))
        nxt = 0 if i == len(frames) - 1 else slot
        FRAME_HDR.pack_into(buf, base + off, nxt, sec, nsec, len(data), wire, 1, tp_mac, tp_mac + 14)
        buf[base + off + tp_mac:base + off + tp_mac + len(data)] = data
        off += slot
    first = frames[0][2:] if frames else (0, 0)
    last = frames[-1][2:] if frames else (0, 0)
    BLOCK_HDR.pack_into(buf, base, 1, 0, status, len(frames), FIRST, off, seq, first[0], first[1], last[0], last[1])
    return off


def _counter(i):
    """One of the fake's three counters (frames stored, frames dropped, queue freezes) as an attribute. They
    live together in one packed value, in the kernel's layout, so that one call can read and clear them."""
    def get(self):
        packets, drops, freezes = _STATS.unpack(self._counts.get('stats', _NO_COUNTS))
        return (packets - drops, drops, freezes)[i]

    def put(self, value):
        packets, drops, freezes = _STATS.unpack(self._counts.get('stats', _NO_COUNTS))
        now = [packets - drops, drops, freezes]
        now[i] = value
        self._counts['stats'] = _STATS.pack(now[0] + now[1], now[1], now[2])
    return property(get, put)


class FakeKernel(object):
    """A packet socket with a mapped ring, without a kernel.

    Backend half (what a Ring calls): open, poll, stats_into, attach, lost, rx_dropped, mac_rx, close, plus the facts
    page_size and mem_available(). Every call is appended to .calls; .fail[k] / .fail_after[k] is raised
    before / after the effect of call number k.

    Kernel half (what a test calls): deliver() is a frame reaching the socket, tick() the retire timer.
    .script holds things that happen while the engine waits in poll(), one per wait; one that returns 'idle'
    is a wait in which nothing happens.
    """

    page_size = 4096

    def __init__(self, tp_mac=96, linktype=803, mem=1 << 30, ifname='wlan0'):
        self.ifname = ifname
        self.tp_mac = tp_mac
        self.linktype = self.expected = self.type = linktype    # what the capture wants; the interface's now
        self.program = None
        self.mem = mem
        self.mm = None
        self.calls = []
        self.fail = {}
        self.fail_after = {}
        self.script = collections.deque()
        self.now_ns = 1000000000
        self.error = 0                  # the socket's pending error (SO_ERROR), read once by poll
        self.filter = None
        self.socket_closed = False
        self.netdev_rx_dropped = 0
        # what mac_rx() answers at the close: the backend's (counts, None) or (None, {code, reason})
        self.mac_window = (None, {'code': 'no_ethtool', 'reason': 'no interface of this adapter answers ethtool -S'})
        self.delivered = collections.Counter()
        self.patience = 20000           # waits with nothing left to happen before the fake gives up (5,000 s)
        self._quiet = 0
        self._asked = 0                 # looks at the clock since the last wait
        self._counts = {}

    # ---- backend half -----------------------------------------------------------------------------------

    def _call(self, name, effect, *args):
        k = len(self.calls)
        self.calls.append(name)
        if k in self.fail:
            raise self.fail[k]
        out = effect(*args)
        if k in self.fail_after:
            raise self.fail_after[k]
        return out

    def mem_available(self):
        return self.mem

    def clock(self):
        # an engine that asks for the time again and again without ever waiting would spin for good
        self._asked += 1
        assert self._asked < 200000, 'the engine spins: it looks at the clock and never waits'
        return self.now_ns

    def open(self, block_bytes, blocks, retire_ms, program):
        try:
            return self._call('open', self._open, block_bytes, blocks, retire_ms, program)
        except BaseException:
            if self.mm is not None:         # a backend's open hands over a mapping or leaves nothing behind
                self.mm.close()
                self.socket_closed = True
            raise

    def _open(self, block_bytes, blocks, retire_ms, program):
        self.block_bytes, self.blocks, self.retire_ms = block_bytes, blocks, retire_ms
        self.program = self.filter = tuple(program)
        self.mm = mmap.mmap(-1, block_bytes * blocks)
        self._kactive, self._frozen, self._seq = 0, False, 1
        self._open_block(0)
        return self.mm

    def poll(self, timeout_ms):
        return self._call('poll', self._poll, timeout_ms)

    def _poll(self, timeout_ms):
        assert 0 < timeout_ms <= 250, timeout_ms       # the engine never sleeps longer than one slice
        self._asked = 0
        while True:
            if self.error:
                err, self.error = self.error, 0
                return -err
            # packet_poll: readable while the block before the kernel's current one is not the kernel's
            if self._status((self._kactive - 1) % self.blocks) & USER:
                return 1
            if not self.script:
                # nothing more will ever happen in this test: an engine that goes on waiting must not hang it
                self._quiet += 1
                assert self._quiet < self.patience, 'the engine waits for traffic that will never come'
                self.now_ns += timeout_ms * 1000000
                return 0
            if self.script.popleft()() == 'idle':
                self.now_ns += timeout_ms * 1000000
                return 0

    _packets, _drops, _freezes = _counter(0), _counter(1), _counter(2)

    def stats_into(self, log):
        return self._call('stats', self._stats, log)

    def _stats(self, log):
        # packet_getsockopt(PACKET_STATISTICS): clear on read, and tp_packets includes the drops. As with the
        # real call, the read and the clearing happen inside one call into C code (dict.pop here), and what
        # it returns is appended to log inside that same call: no instruction of Python lies between the
        # three. A fake that did this in Python would give an interrupt places to arrive that do not exist.
        log.extend(map(self._counts.pop, ('stats',), (_NO_COUNTS,)))

    def attach(self, program):
        return self._call('attach', self._attach, program)

    def _attach(self, program):
        self.filter = tuple(program)

    def lost(self):
        return self._call('lost', lambda: self.type != self.expected)

    def rx_dropped(self):
        return self._call('rx_dropped', lambda: self.netdev_rx_dropped)

    def mac_rx(self):
        return self._call('mac_rx', lambda: self.mac_window)

    def close(self):
        return self._call('close', self._close)

    def _close(self):
        self.socket_closed = True

    @property
    def alive(self):
        """Is the socket still there? The mapping holds its own reference to it."""
        return not (self.socket_closed and self.mm.closed)

    # ---- kernel half ------------------------------------------------------------------------------------

    def _status(self, i):
        return _U32.unpack_from(self.mm, i * self.block_bytes + _STATUS)[0]

    def header(self, i):
        return BLOCK_HDR.unpack_from(self.mm, i * self.block_bytes)

    def _open_block(self, i):
        # prb_open_block: a new sequence number, no frames; opening thaws the queue. The status word is
        # left as the user released it.
        base = i * self.block_bytes
        status = _U32.unpack_from(self.mm, base + _STATUS)[0]
        assert not status & USER
        BLOCK_HDR.pack_into(self.mm, base, 1, FIRST, status, 0, FIRST, FIRST, self._seq, 0, 0, 0, 0)
        self._seq += 1
        self._frozen = False
        self._nxt, self._prev = FIRST, None

    def _retire(self, stat):
        # prb_close_block: LOSING while drops are pending since the last statistics read; the last frame's
        # next offset becomes 0; the status word is written last
        base = self._kactive * self.block_bytes
        status = USER | stat | (LOSING if self._drops else 0)
        if self._prev is not None:
            _U32.pack_into(self.mm, base + self._prev, 0)
            self.mm[base + _TS_LAST:base + _TS_LAST + 8] = self.mm[base + self._prev + 4:base + self._prev + 12]
        _U32.pack_into(self.mm, base + _STATUS, status)
        self._kactive = (self._kactive + 1) % self.blocks

    def _dispatch(self):
        # prb_dispatch_next_block: the next block is still the user's -> freeze
        if self._status(self._kactive) & USER:
            self._frozen = True
            self._freezes += 1
            return False
        self._open_block(self._kactive)
        return True

    def _fill(self, data, wire, sec, nsec):
        # prb_fill_curr_block + tpacket_rcv, under one lock in the kernel: the block's count and tp_packets
        base = self._kactive * self.block_bytes
        slot = align16(self.tp_mac + len(data))
        at = base + self._nxt
        FRAME_HDR.pack_into(self.mm, at, slot, sec, nsec, len(data), wire, 1, self.tp_mac, self.tp_mac + 14)
        self.mm[at + self.tp_mac:at + self.tp_mac + len(data)] = data
        if self._prev is None:
            self.mm[base + 32:base + 40] = self.mm[at + 4:at + 12]         # ts_first_pkt
        self._prev = self._nxt
        self._nxt += slot
        _U32.pack_into(self.mm, base + _NUM_PKTS, _U32.unpack_from(self.mm, base + _NUM_PKTS)[0] + 1)
        _U32.pack_into(self.mm, base + _BLK_LEN, self._nxt)
        self._packets += 1
        return 'stored'

    def deliver(self, data, wire=None, sec=1765238400, nsec=0):
        """A frame reaches the socket. Returns what became of it: filtered, stored or dropped."""
        out = self._deliver(data, len(data) if wire is None else wire, sec, nsec)
        self.delivered[out] += 1
        return out

    def _deliver(self, data, wire, sec, nsec):
        if self.socket_closed and self.mm.closed:
            return 'gone'
        if self.filter == _DROP_ALL:
            return 'filtered'               # the filter runs before anything is counted
        slot = align16(self.tp_mac + len(data))
        assert FIRST + slot < self.block_bytes, 'the fake does not clamp a frame larger than a block'
        if self._frozen:
            if self._status(self._kactive) & USER:
                self._drops += 1
                return 'dropped'
            self._open_block(self._kactive)
        if self._nxt + slot < self.block_bytes:
            return self._fill(data, wire, sec, nsec)
        self._retire(0)
        if not self._dispatch():
            self._drops += 1
            return 'dropped'
        return self._fill(data, wire, sec, nsec)

    def tick(self):
        """The retire timer fires: a block with frames closes, an empty one stays open."""
        if self.socket_closed and self.mm.closed:
            return
        if self._frozen:
            if not self._status(self._kactive) & USER:
                self._open_block(self._kactive)
            return
        if self.header(self._kactive)[3]:
            self._retire(TMO)
            self._dispatch()
