# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The catalog's shapes for monitor.sample and the capture engine: what the engine returns must validate.

The capture engine (rtl8814au._capture) builds these documents; the catalog owns their key names. Each
document here is one the engine produces by contract, and each broken copy one it must never produce.
"""
import copy
import unittest

from rtl8814au import _schema
from rtl8814au import manifest

ENGINE = {'c_extension': 'present-but-disabled', 'c_extension_version': '1', 'parser': 'python',
          'harvest': 'python', 'writer': 'python'}

RTAP = {'it_len': 36, 'flags': 16, 'fcs_included': True, 'fcs_ok': True, 'wep': False, 'frag': False,
        'freq': 5220, 'band': '5ghz', 'modulation': 'dyn', 'rate_kbps': None, 'mcs': None,
        'vht': {'mcs': 9, 'nss': 2, 'bw': 80, 'sgi': None}, 'signal_dbm': -48, 'antenna': None,
        'chains': [{'antenna': 0, 'signal_dbm': -50}, {'antenna': 1, 'signal_dbm': -52}],
        'ampdu_ref': 7, 'rx_flags': 0, 'vendor': None, 'quality': None}

LEGACY = {'it_len': 18, 'flags': 0, 'fcs_included': False, 'fcs_ok': True, 'wep': False, 'frag': False,
          'freq': 2437, 'band': '2ghz', 'modulation': 'cck', 'rate_kbps': 1000, 'mcs': None, 'vht': None,
          'signal_dbm': None, 'antenna': 0, 'chains': None, 'ampdu_ref': None, 'rx_flags': 0,
          'vendor': None, 'quality': None}

REPORT = {'ended': 'max_frames', 'duration_ms': 412, 'frames_returned': 3, 'frames_unread': 37,
          'kernel_stored': 40, 'kernel_dropped': 0, 'ring_freezes': 0, 'cut': 2, 'malformed': 1, 'netdev_rx_dropped_delta': 3,
          'mac_received': 50, 'mac_fifo_dropped': 2, 'mac_reads': 3, 'completeness': 0.8,
          'completeness_unavailable': None,
          'no_signal': {'frames': 1, 'ampdu': 1, 'unknown': 0},
          'accounting': 'exact', 'filter': None, 'snaplen': 'radiotap',
          'ring': {'block_bytes': 65536, 'blocks': 4, 'retire_ms': 25}, 'engine': ENGINE}

SAMPLE = {
    'frames': [
        {'ts_ns': 1765238400123456789, 'ts_source': 'kernel-rx', 'len': 1586, 'cap_len': 36, 'rtap': RTAP},
        {'ts_ns': 1765238400123456790, 'ts_source': 'kernel-rx', 'len': 32, 'cap_len': 32, 'rtap': LEGACY,
         'rtap_raw': '00001200', 'dot11': 'd4000000', 'fcs_len': 0},
        {'ts_ns': 1765238400123456791, 'ts_source': 'kernel-rx', 'len': 40, 'cap_len': 40, 'rtap': None,
         'rtap_error': 'it_len 72 runs past the frame'},
    ],
    'capture': REPORT,
}


class Shapes(unittest.TestCase):
    def setUp(self):
        self.m = manifest.load()
        self.comp = self.m.schemas

    def errs(self, doc, name):
        return _schema.validate(doc, self.m.methods[name]['result']['schema'], self.comp)

    def test_sample_validates(self):
        self.assertEqual(self.errs(SAMPLE, 'monitor.sample'), [])

    def test_sample_needs_its_report_and_lengths(self):
        for path in (('capture',), ('frames', 0, 'len'), ('frames', 0, 'cap_len'), ('capture', 'engine'),
                     ('capture', 'kernel_dropped'), ('frames', 0, 'rtap', 'chains')):
            doc = copy.deepcopy(SAMPLE)
            node = doc
            for k in path[:-1]:
                node = node[k]
            del node[path[-1]]
            self.assertNotEqual(self.errs(doc, 'monitor.sample'), [], path)

    def test_no_unknown_keys(self):
        for path in (('x',), ('frames', 0, 'x'), ('frames', 0, 'rtap', 'x'), ('capture', 'x'),
                     ('capture', 'engine', 'x'), ('capture', 'ring', 'x'), ('frames', 0, 'rtap', 'vht', 'x')):
            doc = copy.deepcopy(SAMPLE)
            node = doc
            for k in path[:-1]:
                node = node[k]
            node[path[-1]] = 1
            self.assertNotEqual(self.errs(doc, 'monitor.sample'), [], path)

    def test_closed_vocabularies(self):
        for path, bad in ((('capture', 'ended'), 'done'), (('capture', 'accounting'), 'roughly'),
                          (('capture', 'engine', 'c_extension'), 'yes'), (('capture', 'engine', 'parser'), 'scapy'),
                          (('frames', 0, 'rtap', 'band'), '5g'), (('frames', 0, 'ts_source'), 'tsft'),
                          (('frames', 1, 'fcs_len'), 2)):
            doc = copy.deepcopy(SAMPLE)
            node = doc
            for k in path[:-1]:
                node = node[k]
            node[path[-1]] = bad
            self.assertNotEqual(self.errs(doc, 'monitor.sample'), [], path)

    def test_identity_carries_the_capture_engine(self):
        ident = {'module': {'loaded': True, 'version': 'v', 'srcversion': 's', 'rtw_api': '1.0+abc'},
                 'kernel': '6.1.21', 'match': 'exact', 'adapters': [], 'capture_engine': ENGINE}
        self.assertEqual(self.errs(ident, 'driver.identity'), [])
        del ident['capture_engine']
        self.assertNotEqual(self.errs(ident, 'driver.identity'), [])

    def test_sample_declares_the_engine_errors(self):
        codes = set(e['message'] for e in self.m.methods['monitor.sample']['errors'])
        self.assertTrue({'permission', 'not_found', 'unavailable', 'no_device', 'invalid_argument',
                         'kernel'} <= codes, codes)


if __name__ == '__main__':
    unittest.main()


FILE_REPORT = dict(REPORT, ended='max_bytes', snaplen=256, frames_unread=0, kernel_stored=3)
CAPTURE_FILE = {'path': '/tmp/cap.pcapng', 'format': 'pcapng', 'frames_written': 3, 'bytes_written': 4096,
                'capture': FILE_REPORT}


class FileShapes(unittest.TestCase):
    """monitor.capture: a bounded capture into a pcap or pcapng file, and its report."""

    def setUp(self):
        self.m = manifest.load()
        self.method = self.m.methods['monitor.capture']

    def errs(self, doc):
        return _schema.validate(doc, self.method['result']['schema'], self.m.schemas)

    def test_capture_file_validates(self):
        self.assertEqual(self.errs(CAPTURE_FILE), [])
        for ended in ('duration', 'max_bytes', 'max_frames', 'iface_down', 'interrupted'):
            self.assertEqual(self.errs(dict(CAPTURE_FILE, capture=dict(FILE_REPORT, ended=ended))), [], ended)
        for snaplen in ('radiotap', 'full', 1, 65535):
            self.assertEqual(self.errs(dict(CAPTURE_FILE, capture=dict(FILE_REPORT, snaplen=snaplen))), [], snaplen)

    def test_capture_file_is_closed(self):
        for k in CAPTURE_FILE:
            doc = copy.deepcopy(CAPTURE_FILE)
            del doc[k]
            self.assertNotEqual(self.errs(doc), [], k)
        for path, bad in ((('x',), 1), (('format',), 'pcapz'), (('capture', 'snaplen'), 0),
                          (('capture', 'snaplen'), 'some'), (('frames_written',), -1)):
            doc = copy.deepcopy(CAPTURE_FILE)
            node = doc
            for k in path[:-1]:
                node = node[k]
            node[path[-1]] = bad
            self.assertNotEqual(self.errs(doc), [], (path, bad))

    def test_params_bound_the_capture(self):
        p = dict((x['name'], x) for x in self.method['params'])
        self.assertEqual(sorted(p), ['duration_ms', 'format', 'ifname', 'max_bytes', 'max_frames', 'path', 'snaplen'])
        self.assertEqual(sorted(n for n, x in p.items() if x.get('required')), ['ifname', 'path'])
        self.assertEqual(self.method['x-params-any-of'], [['duration_ms', 'max_frames', 'max_bytes']])
        bind = lambda a: _schema.bind_params(self.method, a, self.m.schemas)[1]  # noqa: E731
        ok = {'ifname': 'wlan0', 'path': '/tmp/a.pcapng', 'max_frames': 10}
        self.assertEqual(bind(ok), [])
        self.assertEqual(bind(dict(ok, format='pcap', snaplen=128, duration_ms=1000, max_bytes=4096)), [])
        for bad in ({'path': 'rel.pcapng'}, {'format': 'json'}, {'snaplen': 0}, {'max_bytes': 4095},
                    {'duration_ms': 3600001}, {'max_frames': 0}):
            self.assertNotEqual(bind(dict(ok, **bad)), [], bad)
        self.assertEqual(bind({'ifname': 'wlan0', 'path': '/tmp/a.pcapng'}),
                         ['$: give at least one of duration_ms, max_frames, max_bytes'])

    def test_capture_is_a_monitor_read_with_the_engine_errors(self):
        m = self.method
        self.assertEqual((m['x-privilege'], m['x-safety'], m['x-idempotent']), ('CAP_NET_RAW', 'read', False))
        self.assertEqual(m['x-preconditions'], [{'iface_type': 'monitor', 'fixed_by': 'iface.set_type'},
                                               {'link': 'up', 'fixed_by': 'link.set_state'}])
        self.assertEqual(sorted(e['message'] for e in m['errors']),
                         sorted(['not_found', 'not_our_driver', 'permission', 'unsupported', 'unavailable',
                                 'invalid_argument', 'no_device', 'kernel', 'wrong_state', 'timeout']))
