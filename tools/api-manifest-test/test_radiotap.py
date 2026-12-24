# SPDX-License-Identifier: GPL-2.0
"""facts_radiotap.py: api/radiotap.json from the RX header builder and the injection parser."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import facts_radiotap  # noqa: E402
from test_params import tree  # noqa: E402

HDR = r"""
#define RTW_RX_RTAP_CHAINS	4
#define RTW_RX_RTAP_MAX_LEN	64
#define RTW_RTAP_FLAGS		1
#define RTW_RTAP_RATE		2
#define RTW_RTAP_CHANNEL	3
#define RTW_RTAP_DBM_ANTSIGNAL	5
#define RTW_RTAP_ANTENNA	11
#define RTW_RTAP_EXT		31	/* another presence word follows */
static inline unsigned int rtw_rx_rtap_build(const struct rtw_rx_rtap *in, u8 *buf)
{
	u32 present = (1u << RTW_RTAP_FLAGS) | (1u << RTW_RTAP_CHANNEL);
	if (in->rate <= RTW_RTAP_RATE_OFDM_LAST) {
		present |= 1u << RTW_RTAP_RATE;
	}
	if (in->have_signal)
		present |= 1u << RTW_RTAP_DBM_ANTSIGNAL;
	if (left)
		present |= (1u << RTW_RTAP_EXT);
	for (i = 1; i < words; i++) {
		present = (1u << RTW_RTAP_DBM_ANTSIGNAL) | (1u << RTW_RTAP_ANTENNA);
	}
	return len;
}
"""

RECV = r"""
static int fill_radiotap_hdr(void)
{
	if (pattrib->mfrag)
		rtap.flags |= IEEE80211_RADIOTAP_F_FRAG;
	if (pattrib->crc_err)
		rtap.flags |= IEEE80211_RADIOTAP_F_BADFCS;
	return 0;
}
"""

XMIT = r"""
#define RTW_INJECT_GROUP_ID_MAX		63
#define RTW_INJECT_PARTIAL_AID_MAX	511
static u8 rtw_inject_ignored_field(unsigned int index)
{
	switch (index) {
	case IEEE80211_RADIOTAP_DB_TX_ATTENUATION:
	case IEEE80211_RADIOTAP_DBM_TX_POWER:
		return RTW_INJECT_IGN_TX_POWER;
	case IEEE80211_RADIOTAP_ANTENNA:
		return RTW_INJECT_IGN_ANTENNA;
	default:
		return 0;
	}
}
static void rtw_inject_req_field(struct rtw_inject_req *req, unsigned int index, const u8 *arg)
{
	switch (index) {
	case IEEE80211_RADIOTAP_FLAGS:
		req->has_fcs = !!(*arg & IEEE80211_RADIOTAP_F_FCS);
		if (*arg & IEEE80211_RADIOTAP_F_SHORTPRE)
			req->ignored |= RTW_INJECT_IGN_SHORT_PREAMBLE;
		break;
	case IEEE80211_RADIOTAP_MCS:
		if (!(arg[0] & IEEE80211_RADIOTAP_MCS_HAVE_MCS))
			break;
		break;
	default:
		req->ignored |= rtw_inject_ignored_field(index);
		break;
	}
}
static void rtw_inject_req_done(struct rtw_inject_req *req)
{
	if (!req->has_tx_flags)
		req->ignored &= ~(RTW_INJECT_IGN_ANTENNA | RTW_INJECT_IGN_SHORT_PREAMBLE);
}
static int rtw_inject_parse_radiotap(u8 *rtap, unsigned int rtap_len, struct rtw_inject_req *req)
{
	while (!ret)
		rtw_inject_req_field(req, it.this_arg_index, it.this_arg);
	return 0;
}
static void apply(void)
{
	if (req->has_tx_flags && (req->tx_flags & IEEE80211_RADIOTAP_F_TX_NOACK))
		x();
	if (hal->current_channel_bw != CHANNEL_WIDTH_40)
		r->ignored |= RTW_INJECT_IGN_SUBCHANNEL;
}
"""


VENDOR_HDR = HDR.replace('#define RTW_RTAP_EXT', r"""#define RTW_RTAP_VENDOR_NAMESPACE	30	/* a vendor's */
#define RTW_RX_RTAP_OUI_0		0x00
#define RTW_RX_RTAP_OUI_1		0xe0
#define RTW_RX_RTAP_OUI_2		0x4c
#define RTW_RX_RTAP_QUAL_SUBNS		0x14
#define RTW_RX_RTAP_QUAL_FIELD		0
#define RTW_RX_RTAP_QUAL_LEN		16
#define RTW_RX_RTAP_QUAL_MAX_LEN	90
#define RTW_RTAP_EXT""").replace("""	if (left)
		present |= (1u << RTW_RTAP_EXT);
""", """	if (left)
		present |= (1u << RTW_RTAP_EXT);
	else if (vendor)
		present |= (1u << RTW_RTAP_EXT) | (1u << RTW_RTAP_VENDOR_NAMESPACE);
""")

QUAL = r"""
#define RTW_RX_QUAL_PATHS	4
#define RTW_RX_QUAL_V_SNR		0	/* + path */
#define RTW_RX_QUAL_V_EVM		4
#define RTW_RX_QUAL_V_SIG_EVM		8
"""


class Radiotap(unittest.TestCase):
    def setUp(self):
        root = tree({'include/rtw_rx_radiotap.h': HDR, 'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': XMIT})
        self.f = facts_radiotap.generate(root)

    def test_rx_fields(self):
        rx = {(x['field'], x['word']): x for x in self.f['rx']['fields']}
        self.assertEqual(rx[('flags', 'common')]['when'], 'always')
        self.assertEqual(rx[('flags', 'common')]['bit'], 1)
        self.assertEqual(rx[('rate', 'common')]['when'], 'in->rate <= RTW_RTAP_RATE_OFDM_LAST')
        self.assertEqual(rx[('dbm_antsignal', 'common')]['when'], 'in->have_signal')
        self.assertEqual(rx[('dbm_antsignal', 'per_chain')]['when'], 'always')
        self.assertEqual(rx[('ext', 'common')]['when'], 'left')
        self.assertEqual(self.f['rx']['max_len'], 64)
        self.assertEqual(self.f['rx']['chains'], 4)

    def test_rx_flags(self):
        self.assertEqual(self.f['rx']['flags'], [
            {'flag': 'FRAG', 'when': 'pattrib->mfrag'}, {'flag': 'BADFCS', 'when': 'pattrib->crc_err'}])

    def test_never(self):
        self.assertNotIn('tsft', [x['field'] for x in self.f['rx']['fields']])

    def test_tx(self):
        self.assertEqual(self.f['tx']['fields'], ['flags', 'mcs'])
        self.assertEqual(self.f['tx']['bits'], ['F_FCS', 'F_TX_NOACK', 'MCS_HAVE_MCS'])

    def test_tx_ignored(self):
        self.assertEqual(self.f['tx']['ignored'], [
            {'request': 'tx_power', 'fields': ['db_tx_attenuation', 'dbm_tx_power'], 'when': 'always'},
            {'request': 'antenna', 'fields': ['antenna'], 'when': 'always', 'unless': '!req->has_tx_flags'},
            {'request': 'short_preamble', 'fields': [], 'when': '*arg & IEEE80211_RADIOTAP_F_SHORTPRE',
             'unless': '!req->has_tx_flags'},
            {'request': 'subchannel', 'fields': [], 'when': 'hal->current_channel_bw != CHANNEL_WIDTH_40'}])

    def test_ignored_fields_are_not_honored_fields(self):
        self.assertNotIn('dbm_tx_power', self.f['tx']['fields'])
        self.assertNotIn('F_SHORTPRE', self.f['tx']['bits'])
        self.assertNotIn('DBM_TX_POWER', self.f['tx']['bits'])

    def test_no_ignored_field_fails_closed(self):
        root = tree({'include/rtw_rx_radiotap.h': HDR, 'core/rtw_recv.c': RECV,
                     'core/rtw_xmit.c': XMIT.replace('return RTW_INJECT_IGN_', 'return RTW_X_')})
        with self.assertRaises(facts_radiotap.FactsError):
            facts_radiotap.generate(root)

    def test_ignored_condition_over_two_lines_fails_closed(self):
        xmit = XMIT.replace('if (*arg & IEEE80211_RADIOTAP_F_SHORTPRE)',
                            'if (*arg &\n\t\t    IEEE80211_RADIOTAP_F_SHORTPRE)')
        root = tree({'include/rtw_rx_radiotap.h': HDR, 'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': xmit})
        with self.assertRaises(facts_radiotap.FactsError):
            facts_radiotap.generate(root)

    def test_passed_over_request_never_set_fails_closed(self):
        xmit = XMIT.replace('~(RTW_INJECT_IGN_ANTENNA |', '~(RTW_INJECT_IGN_NOPE |')
        root = tree({'include/rtw_rx_radiotap.h': HDR, 'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': xmit})
        with self.assertRaises(facts_radiotap.FactsError):
            facts_radiotap.generate(root)

    def test_passed_over_without_a_condition_fails_closed(self):
        xmit = XMIT.replace('\tif (!req->has_tx_flags)\n\t\treq->ignored &=', '\treq->ignored &=')
        self.assertNotEqual(xmit, XMIT)
        root = tree({'include/rtw_rx_radiotap.h': HDR, 'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': xmit})
        with self.assertRaises(facts_radiotap.FactsError):
            facts_radiotap.generate(root)

    def test_tx_limits(self):
        self.assertEqual(self.f['tx']['limits'], {'group_id_max': 63, 'partial_aid_max': 511})

    def test_no_tx_limit_fails_closed(self):
        root = tree({'include/rtw_rx_radiotap.h': HDR, 'core/rtw_recv.c': RECV,
                     'core/rtw_xmit.c': XMIT.replace('RTW_INJECT_PARTIAL_AID_MAX', 'RTW_X')})
        with self.assertRaises(facts_radiotap.FactsError):
            facts_radiotap.generate(root)

    def test_no_tx_status_report_in_the_source(self):
        self.assertEqual(self.f['tx']['status_reports'], [])

    def test_tx_status_reports_are_the_wifi_ack_calls(self):
        ack = ('#ifdef CONFIG_X\nstatic void done(struct sk_buff *skb, bool acked)\n{\n'
               '\tskb_complete_wifi_ack(skb, acked);\n}\n#endif\n')
        root = tree({'include/rtw_rx_radiotap.h': HDR, 'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': XMIT,
                     'hal/x/tx_report.c': ack, 'tools/t/ignored.c': 'skb_complete_wifi_ack(a, b);\n'})
        self.assertEqual(facts_radiotap.generate(root)['tx']['status_reports'],
                         [{'file': 'hal/x/tx_report.c', 'guard': ['CONFIG_X']}])

    def test_no_vendor_namespace(self):
        self.assertIsNone(self.f['rx']['vendor'])

    def test_vendor_namespace(self):
        root = tree({'include/rtw_rx_radiotap.h': VENDOR_HDR, 'include/rtw_rx_quality.h': QUAL,
                     'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': XMIT})
        rx = facts_radiotap.generate(root)['rx']
        self.assertEqual(rx['vendor'], {'oui': '00:e0:4c', 'sub_namespace': 20, 'field': 0, 'len': 16, 'max_len': 90,
                                        'valid_bits': {'snr': 0, 'evm': 4, 'sig_evm': 8}})
        self.assertEqual(rx['max_len'], 64)
        self.assertIn({'field': 'vendor_namespace', 'bit': 30, 'word': 'common', 'when': 'vendor'}, rx['fields'])

    def test_vendor_namespace_without_its_constants_fails_closed(self):
        for gone in ('RTW_RX_RTAP_OUI_1', 'RTW_RX_RTAP_QUAL_SUBNS', 'RTW_RX_RTAP_QUAL_LEN', 'RTW_RX_RTAP_QUAL_MAX_LEN'):
            root = tree({'include/rtw_rx_radiotap.h': VENDOR_HDR.replace('#define %s\t' % gone, '#define X_%s\t' % gone),
                         'include/rtw_rx_quality.h': QUAL, 'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': XMIT})
            with self.assertRaises(facts_radiotap.FactsError, msg=gone):
                facts_radiotap.generate(root)
        root = tree({'include/rtw_rx_radiotap.h': VENDOR_HDR, 'include/rtw_rx_quality.h': '#define RTW_RX_QUAL_PATHS 4\n',
                     'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': XMIT})
        with self.assertRaises(facts_radiotap.FactsError):
            facts_radiotap.generate(root)

    def test_unknown_presence_token_fails_closed(self):
        root = tree({'include/rtw_rx_radiotap.h': HDR.replace('RTW_RTAP_RATE;', 'RTW_RTAP_NOPE;'),
                     'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': XMIT})
        with self.assertRaises(facts_radiotap.FactsError):
            facts_radiotap.generate(root)


if __name__ == '__main__':
    unittest.main()
