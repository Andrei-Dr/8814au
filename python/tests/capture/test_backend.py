# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""PacketBackend's open: the order of its steps, what each refusal is called, and that a step which fails
undoes the ones before it. The socket and the mapping are doubles here, so this runs everywhere; the same
backend against the real kernel is test_ring_real.py."""
import errno
import mmap
import os
import shutil
import tempfile
import types
import unittest
import weakref

import interrupts
from rtl8814au._capture import backend as backendmod
from rtl8814au._capture import bpf
from rtl8814au._capture.backend import PacketBackend
from rtl8814au.errors import CaptureError
from rtl8814au.manifest import load

# the engine sits below the catalog and names its fixing ops itself; they must be the ops the catalog's
# monitor.capture preconditions name (fixed_by), so a catalog change that moves a fix fails here
FIXED_BY = dict(('link' if 'link' in p else p.get('iface_type'), p['fixed_by'])
                for p in load().methods['monitor.capture']['x-preconditions'])

PROGRAM = bpf.capture_program(803, 'radiotap')
STEPS = ['socket', 'version', 'ignore_outgoing', 'rx_ring', 'mmap', 'attach', 'bind']


class World(object):
    """Doubles for the socket, mmap and select modules as backend.py uses them."""

    def __init__(self):
        self.log = []
        self.fail = {}                  # step name -> exception
        self.maps = []
        self.socks = []
        world = self

        class Sock(object):
            def __init__(self, family, kind, proto):
                world.step('socket')
                assert (family, kind, proto) == (17, 3, 0)
                self.closed = False
                world.socks.append(self)

            def fileno(self):
                return 99

            def setsockopt(self, level, option, value):
                world.step({(263, 10): 'version', (263, 23): 'ignore_outgoing', (263, 5): 'rx_ring',
                            (1, 26): 'attach'}[(level, option)], value)

            def bind(self, address):
                world.step('bind', address)

            def close(self):
                world.log.append('close')
                self.closed = True

        def fake_mmap(fd, size, flags, prot):
            world.step('mmap', size)
            world.maps.append(mmap.mmap(-1, size))
            return world.maps[-1]

        class Poller(object):
            def register(self, fd, events):
                world.log.append('register')

        self.socket = types.SimpleNamespace(socket=Sock, AF_PACKET=17, SOCK_RAW=3, SOL_SOCKET=1, SO_ERROR=4)
        self.mmap = types.SimpleNamespace(mmap=fake_mmap, MAP_SHARED=1, PROT_READ=1, PROT_WRITE=2, PAGESIZE=4096)
        self.select = types.SimpleNamespace(poll=Poller, POLLIN=1, POLLERR=8, POLLHUP=16, POLLNVAL=32)
        self.sys = types.SimpleNamespace(platform='linux')

    def step(self, name, value=None):
        self.log.append(name)
        self.values = getattr(self, 'values', {})
        self.values[name] = value
        if name in self.fail:
            raise self.fail[name]


class Case(unittest.TestCase):
    def setUp(self):
        self.world = World()
        for name in ('socket', 'mmap', 'select', 'sys'):
            self.addCleanup(setattr, backendmod, name, getattr(backendmod, name))
            setattr(backendmod, name, getattr(self.world, name))
        self.sysfs = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.sysfs)
        self.interface('mon0')

    def interface(self, name, kind=803, flags=0x1003, rx_dropped=5):
        os.makedirs('%s/%s/statistics' % (self.sysfs, name), exist_ok=True)
        for leaf, text in (('type', '%d\n' % kind), ('flags', '0x%x\n' % flags),
                           ('statistics/rx_dropped', '%d\n' % rx_dropped)):
            with open('%s/%s/%s' % (self.sysfs, name, leaf), 'w') as f:
                f.write(text)

    def backend(self, name='mon0', **kw):
        kw.setdefault('ethtool_stats', self.mac.stats)
        return PacketBackend(name, sysfs=self.sysfs, **kw)

    @property
    def mac(self):
        if not hasattr(self, '_mac'):
            self._mac = MacAnswers()
        return self._mac

    def wiphy(self, name, phy):
        """Put interface NAME on the wiphy PHY, as sysfs shows it (its phy80211 link)."""
        target = '%s/../ieee80211/%s' % (self.sysfs, phy)
        os.makedirs(target, exist_ok=True)
        os.symlink(target, '%s/%s/phy80211' % (self.sysfs, name))

    def refused(self, code, name='mon0', **kw):
        with self.assertRaises(CaptureError) as caught:
            self.backend(name, **kw).open(65536, 4, 25, PROGRAM)
        self.assertEqual(caught.exception.code, code)
        self.assertEqual(caught.exception.transport, {'kind': 'packet'})
        return caught.exception


MAC_NAMES = ['rx_urb_ok', 'mac_rx_ok_cck', 'mac_rx_ok_ofdm', 'mac_rx_ok_ht', 'mac_rx_ok_vht',
             'mac_rx_fifo_drop', 'mac_rx_reads']


class MacAnswers(object):
    """ethtool -S as the backend asks it: per interface, an answer (names, values), an exception, or nothing
    (EOPNOTSUPP, the monitor vif the driver gives no ethtool operations)."""

    def __init__(self):
        from rtl8814au.transport import TransportError
        self.by = {}
        self.asked = []
        self.log = None
        self._none = TransportError(errno.EOPNOTSUPP, 'no ethtool statistics')

    def totals(self, name, ofdm=0, fifo=0, reads=0, names=MAC_NAMES):
        values = {'mac_rx_ok_ofdm': ofdm, 'mac_rx_fifo_drop': fifo, 'mac_rx_reads': reads}
        self.by[name] = (list(names), [values.get(n, 0) for n in names])

    def stats(self, name):
        self.asked.append(name)
        if self.log is not None:
            self.log.append('ethtool %s' % name)
        out = self.by.get(name, self._none)
        if isinstance(out, BaseException):
            raise out
        return out


class Interface(Case):
    def test_no_such_interface(self):
        self.refused('not_found', 'wlan9')
        self.assertEqual(self.world.log, [])                    # refused before a socket exists

    def test_not_a_monitor_interface(self):
        self.interface('wlan0', kind=1)
        error = self.refused('wrong_state', 'wlan0')
        self.assertIn(FIXED_BY['monitor'], error.hint)
        self.assertEqual(self.world.log, [])

    def test_an_interface_that_is_down(self):
        self.interface('mon1', flags=0x1002)
        error = self.refused('wrong_state', 'mon1')
        self.assertIn(FIXED_BY['link'], error.hint)
        self.assertEqual(self.world.log, [])

    def test_names_that_are_not_interface_names(self):
        for name in ('', '.', '..', '../mon0', 'a/b', 'x' * 16, 'mon\0'):
            with self.assertRaises(CaptureError) as caught:
                self.backend(name)
            self.assertEqual(caught.exception.code, 'invalid_argument', name)

    def test_only_linux_has_the_ring(self):
        self.world.sys.platform = 'darwin'
        error = self.refused('unavailable')
        self.assertIn('Linux', error.message)
        self.assertEqual(self.world.log, [])

    def test_the_link_type_is_a_parameter(self):
        self.interface('lo', kind=772)
        self.backend('lo', linktype=772).open(4096, 2, 25, PROGRAM).close()
        self.refused('wrong_state', 'lo')


class Open(Case):
    def test_the_steps_in_order(self):
        be = self.backend()
        mm = be.open(65536, 4, 25, PROGRAM)
        self.assertEqual(self.world.log, STEPS + ['register'])
        values = self.world.values
        self.assertEqual(values['version'], 2)                                      # TPACKET_V3
        self.assertEqual(values['rx_ring'], backendmod._REQ3.pack(65536, 4, 65536, 4, 25, 0, 0))
        self.assertEqual(values['mmap'], 4 * 65536)
        self.assertEqual(len(values['attach']), len(bpf.fprog(PROGRAM)[0]))         # a struct sock_fprog
        self.assertEqual(values['bind'], ('mon0', 3))                               # ETH_P_ALL: delivery starts
        self.assertIs(mm, self.world.maps[0])
        self.assertTrue(be.ignore_outgoing)
        self.assertEqual(be.rx_dropped(), 0)
        self.interface('mon0', rx_dropped=12)
        self.assertEqual(be.rx_dropped(), 7)                    # since the open, not since boot
        mm.close()
        be.close()
        be.close()
        self.assertEqual(self.world.log.count('close'), 1)

    def test_a_drop_counter_that_went_back_is_unknown(self):
        # the interface was registered again under the name: its counter started over, the delta means nothing
        be = self.backend()
        be.open(65536, 4, 25, PROGRAM)
        self.interface('mon0', rx_dropped=2)
        self.assertIsNone(be.rx_dropped())
        be.close()

    def test_the_mac_totals_are_read_before_delivery_starts(self):
        # read at the open with the interface's own drop counter: the window starts where delivery does
        be = self.backend(ethtool_stats=self.mac.stats)
        self.mac.log = self.world.log
        be.open(65536, 4, 25, PROGRAM)
        self.assertLess(self.world.log.index('ethtool mon0'), self.world.log.index('bind'))
        be.close()

    def test_a_step_that_fails_undoes_the_steps_before_it(self):
        codes = {'socket': 'kernel', 'version': 'kernel', 'rx_ring': 'kernel', 'mmap': 'kernel',
                 'attach': 'kernel', 'bind': 'kernel'}
        for step, code in codes.items():
            for error in (OSError(errno.EIO, 'injected'), KeyboardInterrupt()):
                self.world.__init__()
                for name in ('socket', 'mmap', 'select', 'sys'):
                    setattr(backendmod, name, getattr(self.world, name))
                self.world.fail[step] = error
                be = self.backend()
                with self.assertRaises((CaptureError, KeyboardInterrupt)) as caught:
                    be.open(65536, 4, 25, PROGRAM)
                where = '%s %r' % (step, error)
                if isinstance(error, OSError):
                    self.assertEqual((caught.exception.code, caught.exception.errno), (code, errno.EIO), where)
                else:
                    self.assertIs(caught.exception, error, where)
                self.assertEqual(self.world.log[:-1 if step != 'socket' else None],
                                 STEPS[:STEPS.index(step) + 1], where)
                self.assertTrue(all(m.closed for m in self.world.maps), where)
                self.assertTrue(all(s.closed for s in self.world.socks), where)
                self.assertEqual(self.world.log.count('close'), len(self.world.socks), where)

    def test_what_each_refusal_is_called(self):
        cases = [('socket', PermissionError(errno.EPERM, 'x'), 'permission', 'CAP_NET_RAW'),
                 ('version', OSError(errno.EINVAL, 'x'), 'unavailable', 'TPACKET_V3'),
                 ('version', OSError(errno.ENOPROTOOPT, 'x'), 'unavailable', 'TPACKET_V3'),
                 ('rx_ring', OSError(errno.ENOMEM, 'x'), 'kernel', '4 blocks of 65536 bytes'),
                 ('rx_ring', OSError(errno.ENOPROTOOPT, 'x'), 'unavailable', 'packet ring'),
                 ('mmap', OSError(errno.ENOMEM, 'x'), 'kernel', '4 blocks of 65536 bytes'),
                 ('attach', OSError(errno.EINVAL, 'x'), 'kernel', 'filter'),
                 ('bind', OSError(errno.ENODEV, 'x'), 'no_device', 'went away')]
        for step, error, code, text in cases:
            self.world.fail = {step: error}
            refused = self.refused(code)
            self.assertIn(text, refused.message, step)
            self.assertEqual(refused.errno, error.errno, step)

    def test_a_kernel_without_ignore_outgoing_is_tolerated(self):
        self.world.fail['ignore_outgoing'] = OSError(errno.ENOPROTOOPT, 'x')
        be = self.backend()
        be.open(65536, 4, 25, PROGRAM).close()
        self.assertFalse(be.ignore_outgoing)                    # the filter's guard rejects outgoing frames
        self.assertEqual(self.world.log[-2:], ['bind', 'register'])

    def test_the_filter_is_attached_before_delivery_starts(self):
        self.backend().open(65536, 4, 25, PROGRAM).close()
        log = self.world.log
        self.assertLess(log.index('attach'), log.index('bind'))
        self.assertLess(log.index('mmap'), log.index('bind'))


class MacTotals(Case):
    """The MAC's receive totals of the capture's window: read at the open and at mac_rx() (the close)."""

    def opened(self, name='mon0'):
        be = self.backend(name)
        be.open(65536, 4, 25, PROGRAM)
        self.addCleanup(be.close)
        return be

    def test_the_window_is_the_close_minus_the_open(self):
        self.mac.totals('mon0', ofdm=100, fifo=1, reads=10)
        be = self.opened()
        self.mac.totals('mon0', ofdm=350, fifo=4, reads=12)
        self.assertEqual(be.mac_rx(), ({'received': 250, 'fifo_dropped': 3, 'reads': 2}, None))

    def test_a_vif_without_ethtool_reads_an_interface_of_its_own_wiphy(self):
        # the counters are the device's: any interface of the same wiphy answers for them, one of another never
        self.interface('wlan0', kind=1)
        self.interface('wlan1', kind=1)
        self.wiphy('mon0', 'phy3')
        self.wiphy('wlan0', 'phy3')
        self.wiphy('wlan1', 'phy4')
        self.mac.totals('wlan0', ofdm=10, reads=1)
        self.mac.totals('wlan1', ofdm=99999, reads=99)
        be = self.opened()
        self.mac.totals('wlan0', ofdm=40, reads=2)
        self.assertEqual(be.mac_rx(), ({'received': 30, 'fifo_dropped': 0, 'reads': 1}, None))
        self.assertEqual(self.mac.asked, ['mon0', 'wlan0', 'mon0', 'wlan0'])

    def test_no_interface_that_answers_is_said_with_the_errors_text(self):
        be = self.opened()
        counts, why = be.mac_rx()
        self.assertIsNone(counts)
        self.assertEqual(why['code'], 'no_ethtool')
        self.assertIn('no ethtool statistics', why['reason'])

    def test_a_module_without_the_rows_is_said(self):
        self.mac.totals('mon0', names=['rx_urb_ok'])
        be = self.opened()
        self.assertEqual(be.mac_rx()[1]['code'], 'no_rows')

    def test_a_failed_read_is_a_reason_not_an_exception(self):
        self.mac.totals('mon0', reads=1)
        be = self.opened()
        self.mac.by['mon0'] = OSError(errno.EIO, 'Input/output error')
        counts, why = be.mac_rx()
        self.assertIsNone(counts)
        self.assertEqual(why['code'], 'no_ethtool')
        self.mac.by['mon0'] = ImportError('no module named pyroute2')
        self.assertEqual(be.mac_rx()[1]['code'], 'no_ethtool')

    def test_before_the_open_there_is_no_window(self):
        self.assertEqual(self.backend().mac_rx()[1]['code'], 'open')


class StatisticsRead(unittest.TestCase):
    """The kernel clears its counters when they are read. What that read returned must be in the engine's
    log before an interrupt can be seen, or it is gone for good."""

    def test_the_read_lands_inside_its_call(self):
        import interrupts
        import queue
        from rtl8814au._capture import _impl
        # A stand-in for the socket whose getsockopt is C code that leaves a mark when it is called: an item
        # in a queue. At every place an interrupt can arrive, the call has not happened or its result is in
        # the log; never "it happened and nothing is in the log".
        self.assertEqual(type(queue.SimpleQueue().put).__name__, 'builtin_function_or_method')
        files = (backendmod.__file__, _impl.__file__)

        def run(n):
            called, log = queue.SimpleQueue(), []
            be = PacketBackend('wlan0')
            be._sock = types.SimpleNamespace(getsockopt=called.put)
            with interrupts.Trap(files, n, 'arrival') as trap:
                try:
                    be.stats_into(log)
                except KeyboardInterrupt:
                    pass
            return called.qsize(), len(log), trap
        calls, landed, trap = run(-1)
        self.assertEqual((calls, landed), (1, 1))
        self.assertGreaterEqual(trap.count, 3)
        for n in range(trap.count):
            calls, landed, trap = run(n)
            self.assertEqual(calls, landed, trap.fired)


class MemAvailable(unittest.TestCase):
    def setUp(self):
        fd, self.path = tempfile.mkstemp(prefix='rtl8814au-meminfo-')
        self.addCleanup(os.unlink, self.path)
        with os.fdopen(fd, 'w') as f:
            f.write('MemTotal:        3884964 kB\nMemFree:          213044 kB\nMemAvailable:    1949532 kB\n'
                    'Buffers:           94196 kB\n')
        self.opened = []

        def opener(path, *args):
            self.assertEqual(path, '/proc/meminfo')
            f = open(self.path, *args)
            self.opened.append(weakref.ref(f))      # not a reference: a real caller keeps none either
            return f
        backendmod.open = opener                # a module's own name comes before the built-in one
        self.addCleanup(delattr, backendmod, 'open')

    def test_the_kernels_figure_in_bytes(self):
        self.assertEqual(PacketBackend('wlan0').mem_available(), 1949532 * 1024)
        self.assertTrue(self.opened[0]() is None or self.opened[0]().closed)

    def test_an_interrupt_wherever_one_can_arrive_leaves_the_file_closed(self):
        # CPython 3.12 to 3.14 leave the closing jump of a loop whose body ends in an `if` outside the handlers of
        # the `with` around it: an interrupt there would leave the descriptor open as long as its traceback lives
        files = (backendmod.__file__,)
        total = interrupts.places(files, 'arrival', PacketBackend('wlan0').mem_available)
        self.assertGreater(total, 3)
        for n in range(total):
            del self.opened[:]
            kept = None
            with interrupts.Trap(files, n, 'arrival') as trap:
                try:
                    PacketBackend('wlan0').mem_available()
                except KeyboardInterrupt as error:
                    kept = error
            self.assertIsNotNone(kept, n)
            self.assertTrue(all(r() is None or r().closed for r in self.opened), 'place %d (%s): the file is open' % (n, trap.fired))
            del kept


if __name__ == '__main__':
    unittest.main()
