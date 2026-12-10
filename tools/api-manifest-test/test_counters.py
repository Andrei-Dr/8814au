# SPDX-License-Identifier: GPL-2.0
"""facts_counters.py: api/counters.json from the ethtool -S names initializer."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import facts_counters  # noqa: E402
from test_params import tree  # noqa: E402

RECV_H = r"""
#define RTW_RX_URB_STATS(X) \
	X(submit_err)		/* usb_submit_urb failed */ \
	X(skbq_drop)		/* aggregate dropped */

#define RTW_RX_DROP_REASONS(DROP, SKIP) \
	DROP(AGG_CHAIN, agg_chain)	/* USB aggregate: lengths */ \
	DROP(RUNT, runt)		/* shorter than an ACK */ \
	SKIP(CRC_ERR, crc_err)		/* FCS error, not asked for */
"""

INTFS = r"""
static const char rtw_ethtool_stat_names[][ETH_GSTRING_LEN] = {
	/* in the order of enum rtw_rx_drop_reason */
#define RTW_RX_DROP_NAME(id, name) "rx_drop_" #name,
#define RTW_RX_SKIP_NAME(id, name) "rx_skip_" #name,
#define RTW_RX_NO_NAME(id, name)
	RTW_RX_DROP_REASONS(RTW_RX_DROP_NAME, RTW_RX_NO_NAME)
	RTW_RX_DROP_REASONS(RTW_RX_NO_NAME, RTW_RX_SKIP_NAME)
#undef RTW_RX_DROP_NAME
#undef RTW_RX_SKIP_NAME
#undef RTW_RX_NO_NAME
#ifdef CONFIG_RTW_RX_URB_RECOVERY
#define RTW_RX_URB_STAT_NAME(name) "rx_urb_" #name,
	RTW_RX_URB_STATS(RTW_RX_URB_STAT_NAME)
#undef RTW_RX_URB_STAT_NAME
	"rx_urb_in_flight",	/* bulk-in URBs submitted */
	"rx_skbq_hwm",
#endif
	"tx_acked",		/* frames a peer acknowledged */
};
"""


class Counters(unittest.TestCase):
    def setUp(self):
        root = tree({'include/rtw_recv.h': RECV_H, 'os_dep/linux/os_intfs.c': INTFS})
        self.facts = facts_counters.generate(root)
        self.names = [c['name'] for c in self.facts['counters']]
        self.by = {c['name']: c for c in self.facts['counters']}

    def test_order_is_ethtool_order(self):
        self.assertEqual(self.names, ['rx_drop_agg_chain', 'rx_drop_runt', 'rx_skip_crc_err', 'rx_urb_submit_err',
                                      'rx_urb_skbq_drop', 'rx_urb_in_flight', 'rx_skbq_hwm', 'tx_acked'])

    def test_docs_from_the_comments(self):
        self.assertEqual(self.by['rx_skip_crc_err']['doc'], 'FCS error, not asked for')
        self.assertEqual(self.by['tx_acked']['doc'], 'frames a peer acknowledged')
        self.assertEqual(self.by['rx_skbq_hwm']['doc'], '')

    def test_guards(self):
        self.assertEqual(self.by['rx_urb_submit_err']['guard'], ['CONFIG_RTW_RX_URB_RECOVERY'])
        self.assertEqual(self.by['rx_skbq_hwm']['guard'], ['CONFIG_RTW_RX_URB_RECOVERY'])
        self.assertEqual(self.by['tx_acked']['guard'], [])

    def test_meaning_pending_until_the_stat_table(self):
        self.assertEqual(self.facts['source'], 'names-initializer')
        for c in self.facts['counters']:
            self.assertIsNone(c['kind'])
            self.assertIsNone(c['domain'])

    def test_unknown_line_fails_closed(self):
        bad = INTFS.replace('"tx_acked",', 'SOMETHING_ELSE(tx_acked),')
        root = tree({'include/rtw_recv.h': RECV_H, 'os_dep/linux/os_intfs.c': bad})
        with self.assertRaises(facts_counters.FactsError):
            facts_counters.generate(root)

    def test_unknown_table_fails_closed(self):
        bad = INTFS.replace('RTW_RX_URB_STATS(RTW_RX_URB_STAT_NAME)', 'RTW_NO_TABLE(RTW_RX_URB_STAT_NAME)')
        root = tree({'include/rtw_recv.h': RECV_H, 'os_dep/linux/os_intfs.c': bad})
        with self.assertRaises(facts_counters.FactsError):
            facts_counters.generate(root)

    def test_duplicate_name_fails_closed(self):
        bad = INTFS.replace('"tx_acked",', '"tx_acked",\n\t"tx_acked",')
        root = tree({'include/rtw_recv.h': RECV_H, 'os_dep/linux/os_intfs.c': bad})
        with self.assertRaises(facts_counters.FactsError):
            facts_counters.generate(root)


class Sources(unittest.TestCase):
    """Where each counter's name and doc are copied from (the provenance gate blames these lines)."""

    def test_each_counter_names_its_source_line(self):
        root = tree({'include/rtw_recv.h': RECV_H, 'os_dep/linux/os_intfs.c': INTFS})
        src = dict((n, (p, ln)) for n, p, ln in facts_counters.sources(root))
        self.assertEqual(sorted(src), sorted(c['name'] for c in facts_counters.generate(root)['counters']))
        self.assertEqual(src['tx_acked'], ('os_dep/linux/os_intfs.c', INTFS.split('\n').index(
            '\t"tx_acked",\t\t/* frames a peer acknowledged */') + 1))
        self.assertEqual(src['rx_drop_runt'], ('include/rtw_recv.h', RECV_H.split('\n').index(
            '\tDROP(RUNT, runt)\t\t/* shorter than an ACK */ \\') + 1))
        self.assertEqual(src['rx_skip_crc_err'][0], 'include/rtw_recv.h')
        self.assertEqual(src['rx_urb_skbq_drop'], ('include/rtw_recv.h', 4))



TABLE_H = """/* SPDX-License-Identifier: GPL-2.0 */
/* the table: one row per line, the comment at its end is its doc */
#define RTW_STAT_KIND_counter 1
#define RTW_STAT_KIND_gauge 1
#define RTW_STAT_SCOPE_interface 1
#define RTW_STAT_SCOPE_device 1
#define RTW_STAT_SCOPE_primary 1
#define RTW_STAT_UNIT_frames 1
#define RTW_STAT_UNIT_transfers 1
#define RTW_STAT_UNIT_flag 1
#define RTW_STAT_DOMAIN_air 1
#define RTW_STAT_DOMAIN_usb 1
#define RTW_STAT_DOMAIN_policy 1

#ifndef RTW_STAT_RX_DROP
#define RTW_STAT_RX_DROP(id, name, scope, unit, domain) RTW_STAT(rx_drop_##name, counter, scope, unit, domain, x(id))
#endif
#ifndef RTW_STAT_RX_URB
#define RTW_STAT_RX_URB(name, unit, domain) RTW_STAT(rx_urb_##name, counter, device, unit, domain, y.name)
#endif

RTW_STAT_RX_DROP(RUNT, runt, primary, frames, air)	/* shorter than an ACK */
#ifdef CONFIG_RTW_RX_URB_RECOVERY
RTW_STAT_RX_URB(bad_len, transfers, usb)	/* completed with an impossible length */
RTW_STAT(rx_urb_in_flight, gauge, device, transfers, usb, max(a(b, c) - 1, 0))	/* in flight */
#endif
RTW_STAT(mon_fcsfail_if, gauge, interface, flag, policy, f(READ_ONCE(rx->m), 1))	/* asked for FCS errors */

#undef RTW_STAT
#undef RTW_STAT_RX_DROP
#undef RTW_STAT_RX_URB
"""


class StatTable(unittest.TestCase):
    """include/rtw_ethtool_stats.h, when the driver has it, is the source: every column of every row."""

    def facts(self, text=TABLE_H):
        return facts_counters.generate(tree({'include/rtw_ethtool_stats.h': text,
                                             'os_dep/linux/os_intfs.c': '/* no initializer */\n'}))

    def test_rows_in_order_with_their_columns(self):
        f = self.facts()
        self.assertEqual(f['source'], 'stat-table')
        self.assertEqual([c['name'] for c in f['counters']],
                         ['rx_drop_runt', 'rx_urb_bad_len', 'rx_urb_in_flight', 'mon_fcsfail_if'])
        c = dict((x['name'], x) for x in f['counters'])
        self.assertEqual((c['rx_drop_runt']['kind'], c['rx_drop_runt']['scope'], c['rx_drop_runt']['unit'],
                          c['rx_drop_runt']['domain']), ('counter', 'primary', 'frames', 'air'))
        self.assertEqual(c['rx_urb_bad_len']['scope'], 'device')
        self.assertEqual(c['rx_urb_in_flight']['guard'], ['CONFIG_RTW_RX_URB_RECOVERY'])
        self.assertEqual(c['mon_fcsfail_if']['doc'], 'asked for FCS errors')

    def test_the_vocabulary_is_the_tables_legend(self):
        v = self.facts()['vocabulary']
        self.assertEqual(v, {'kind': ['counter', 'gauge'], 'scope': ['interface', 'device', 'primary'],
                             'unit': ['frames', 'transfers', 'flag'], 'domain': ['air', 'usb', 'policy']})

    def test_a_word_outside_the_legend_fails_closed(self):
        bad = TABLE_H.replace('runt, primary, frames, air)', 'runt, primary, octets, air)')
        with self.assertRaises(facts_counters.FactsError):
            self.facts(bad)

    def test_an_unknown_line_fails_closed(self):
        with self.assertRaises(facts_counters.FactsError):
            self.facts(TABLE_H.replace('#undef RTW_STAT\n', 'RTW_COUNT(x)\n#undef RTW_STAT\n'))

    def test_a_reason_row_without_its_scope_fails_closed(self):
        with self.assertRaises(facts_counters.FactsError):
            self.facts(TABLE_H.replace('runt, primary, frames, air)', 'runt, frames, air)'))


if __name__ == '__main__':
    unittest.main()
