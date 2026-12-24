# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MAC's own receive counts over a capture's window (macrx): the totals of an ethtool -S answer, their
difference between the open and the close, each reason they cannot be had, and the completeness figure."""
import unittest

from rtl8814au._capture import macrx
from rtl8814au.manifest import load

M = load()

NAMES = ['rx_urb_ok', 'mac_rx_ok_cck', 'mac_rx_ok_ofdm', 'mac_rx_ok_ht', 'mac_rx_ok_vht', 'mac_rx_crc_err_cck',
         'mac_rx_fifo_drop', 'mac_rx_reads']


def answer(cck=0, ofdm=0, ht=0, vht=0, fifo=0, reads=0, names=NAMES):
    by = {'mac_rx_ok_cck': cck, 'mac_rx_ok_ofdm': ofdm, 'mac_rx_ok_ht': ht, 'mac_rx_ok_vht': vht,
          'mac_rx_fifo_drop': fifo, 'mac_rx_reads': reads}
    return list(names), [by.get(n, 7) for n in names]


def read(**kw):
    return macrx.totals(*answer(**kw)), None


class Rows(unittest.TestCase):
    def test_the_rows_it_reads_are_the_catalogs_with_their_units(self):
        by = dict((c['name'], c) for c in M.counters['counters'])
        for name in macrx.OK_ROWS + (macrx.FIFO_ROW,):
            self.assertEqual((by[name]['kind'], by[name]['unit']), ('counter', 'MPDUs'), name)
        self.assertEqual((by[macrx.READS_ROW]['kind'], by[macrx.READS_ROW]['unit']), ('counter', 'events'))
        # every MAC "received intact" row is summed: a new PHY type row would be missed silently otherwise
        self.assertEqual(sorted(macrx.OK_ROWS), sorted(n for n in by if n.startswith('mac_rx_ok_')))

    def test_every_mac_row_says_the_parameter_it_needs(self):
        # counters.read hands an agent these rows with their doc: a 0 must not read as "the MAC received nothing"
        docs = dict((c['name'], c['doc']) for c in M.counters['counters'] if c['name'].startswith('mac_rx_'))
        self.assertEqual(len(docs), 10)
        for name, doc in sorted(docs.items()):
            self.assertIn('rtw_mac_rx_counters=1', doc, name)

    def test_the_totals_sum_the_intact_rows_and_keep_the_fifo_and_the_reads(self):
        t = macrx.totals(*answer(cck=1, ofdm=20, ht=300, vht=4000, fifo=5, reads=6))
        self.assertEqual((t.received, t.fifo_dropped, t.reads), (4321, 5, 6))

    def test_an_answer_without_one_of_the_rows_has_no_totals(self):
        for missing in macrx.OK_ROWS + (macrx.FIFO_ROW, macrx.READS_ROW):
            self.assertIsNone(macrx.totals(*answer(names=[n for n in NAMES if n != missing])), missing)


class Window(unittest.TestCase):
    def test_the_counts_of_the_window_are_the_close_minus_the_open(self):
        counts, why = macrx.window(read(ofdm=100, fifo=2, reads=10), read(ofdm=1100, ht=50, fifo=9, reads=13))
        self.assertIsNone(why)
        self.assertEqual(counts, {'received': 1050, 'fifo_dropped': 7, 'reads': 3})

    def test_no_read_in_the_window_is_not_a_zero(self):
        # the option is off (the totals stand still) or the capture ended inside one watchdog period
        counts, why = macrx.window(read(ofdm=100, reads=10), read(ofdm=100, reads=10))
        self.assertIsNone(counts)
        self.assertEqual(why['code'], 'not_read')
        self.assertIn('rtw_mac_rx_counters', why['reason'])

    def test_totals_that_went_back_mean_nothing(self):
        for before, after in ((dict(ofdm=100, reads=10), dict(ofdm=5, reads=12)),
                              (dict(fifo=9, reads=10), dict(fifo=1, reads=12)),
                              (dict(reads=10), dict(reads=2))):
            counts, why = macrx.window(read(**before), read(**after))
            self.assertIsNone(counts)
            self.assertEqual(why['code'], 'went_back', (before, after))

    def test_a_reason_at_the_open_or_the_close_is_carried(self):
        gone = (None, macrx.unavailable('no_rows'))
        self.assertEqual(macrx.window(gone, read(reads=3)), gone)
        self.assertEqual(macrx.window(read(reads=3), gone), gone)

    def test_each_reason_has_its_text(self):
        for code in macrx.CODES:
            why = macrx.unavailable(code)
            self.assertEqual(sorted(why), ['code', 'reason'])
            self.assertTrue(why['reason'], code)
        with self.assertRaises(KeyError):
            macrx.unavailable('guess')

    def test_the_codes_are_the_catalogs(self):
        prop = M.schemas['CaptureReport']['properties']['completeness_unavailable']
        self.assertEqual(sorted(prop['properties']['code']['enum']), sorted(macrx.CODES))


class Completeness(unittest.TestCase):
    COUNTS = {'received': 1000, 'fifo_dropped': 7, 'reads': 3}

    def test_the_figure_is_the_frames_stored_over_the_frames_the_mac_received(self):
        out = macrx.fields((dict(self.COUNTS), None), 950, None)
        self.assertEqual(out, {'mac_received': 1000, 'mac_fifo_dropped': 7, 'mac_reads': 3,
                               'completeness': 0.95, 'completeness_unavailable': None})

    def test_it_is_as_measured_never_clamped(self):
        # frames with a failed FCS (monitor flag fcsfail) are stored but not among the MAC's intact ones
        self.assertEqual(macrx.fields((dict(self.COUNTS), None), 1200, None)['completeness'], 1.2)

    def test_a_filter_keeps_the_mac_counts_and_withholds_the_figure(self):
        out = macrx.fields((dict(self.COUNTS), None), 10, 'type mgt')
        self.assertEqual((out['mac_received'], out['mac_fifo_dropped'], out['mac_reads']), (1000, 7, 3))
        self.assertIsNone(out['completeness'])
        self.assertEqual(out['completeness_unavailable']['code'], 'filtered')

    def test_nothing_received_is_no_ratio(self):
        out = macrx.fields(({'received': 0, 'fifo_dropped': 0, 'reads': 2}, None), 0, None)
        self.assertEqual(out['mac_received'], 0)
        self.assertIsNone(out['completeness'])
        self.assertEqual(out['completeness_unavailable']['code'], 'none_received')

    def test_without_the_counts_every_field_is_null_and_the_reason_is_said(self):
        for code in ('no_rows', 'no_ethtool', 'not_read', 'went_back', 'open'):
            out = macrx.fields((None, macrx.unavailable(code)), 950, None)
            self.assertEqual([out[k] for k in ('mac_received', 'mac_fifo_dropped', 'mac_reads', 'completeness')],
                             [None] * 4, code)
            self.assertEqual(out['completeness_unavailable']['code'], code)

    def test_the_catalog_defines_the_figure_and_its_standing(self):
        # an agent reads what the number is, its unit, what resets it and how far it can be trusted, there
        schema = M.schemas['CaptureReport']
        self.assertTrue(set(macrx.FIELDS) <= set(schema['required']))
        said = ' '.join(schema['properties'][k].get('description', '') for k in macrx.FIELDS)
        for words in ('kernel_stored / mac_received', 'a ratio', 'rtw_mac_rx_counters', 'watchdog period',
                      'each capture', 'not confirmed on hardware', 'fcsfail', 'mac_rx_fifo_drop',
                      'mac_rx_reads', 'never 0'):
            self.assertIn(words, said)
        for code in macrx.CODES:
            self.assertIn('`%s`' % code, said)

    def test_a_ring_not_yet_counted_says_so(self):
        out = macrx.fields(None, 950, None)
        self.assertIsNone(out['completeness'])
        self.assertEqual(out['completeness_unavailable']['code'], 'open')


class StatedLimits(unittest.TestCase):
    # what the totals do not cover is said where an agent reads them: the row docs and the report catalog
    LIMITS = ('failed', 'power save', 'DBG_RX_COUNTER_DUMP', 'MP mode', '19 control transfers', 'command thread')

    def test_the_reads_row_says_which_periods_no_total_covers(self):
        doc = dict((c['name'], c['doc']) for c in M.counters['counters'])['mac_rx_reads']
        for words in self.LIMITS:
            self.assertIn(words, doc)

    def test_the_completeness_text_says_it_can_read_high(self):
        schema = M.schemas['CaptureReport']
        said = ' '.join(schema['properties'][k].get('description', '') for k in macrx.FIELDS)
        for words in self.LIMITS + ('a lower bound', 'can exceed 1'):
            self.assertIn(words, said)


if __name__ == '__main__':
    unittest.main()
