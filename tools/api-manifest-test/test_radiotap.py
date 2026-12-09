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
static int rtw_inject_parse_radiotap(u8 *rtap, unsigned int rtap_len, struct rtw_inject_req *req)
{
	while (!ret) {
		switch (it.this_arg_index) {
		case IEEE80211_RADIOTAP_FLAGS:
			req->has_fcs = !!(*it.this_arg & IEEE80211_RADIOTAP_F_FCS);
			break;
		case IEEE80211_RADIOTAP_MCS:
			if (!(it.this_arg[0] & IEEE80211_RADIOTAP_MCS_HAVE_MCS))
				break;
		}
	}
	return 0;
}
static void apply(void)
{
	if (req->has_tx_flags && (req->tx_flags & IEEE80211_RADIOTAP_F_TX_NOACK))
		x();
}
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

    def test_no_tx_status_report_in_the_source(self):
        self.assertEqual(self.f['tx']['status_reports'], [])

    def test_tx_status_reports_are_the_wifi_ack_calls(self):
        ack = ('#ifdef CONFIG_X\nstatic void done(struct sk_buff *skb, bool acked)\n{\n'
               '\tskb_complete_wifi_ack(skb, acked);\n}\n#endif\n')
        root = tree({'include/rtw_rx_radiotap.h': HDR, 'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': XMIT,
                     'hal/x/tx_report.c': ack, 'tools/t/ignored.c': 'skb_complete_wifi_ack(a, b);\n'})
        self.assertEqual(facts_radiotap.generate(root)['tx']['status_reports'],
                         [{'file': 'hal/x/tx_report.c', 'guard': ['CONFIG_X']}])

    def test_unknown_presence_token_fails_closed(self):
        root = tree({'include/rtw_rx_radiotap.h': HDR.replace('RTW_RTAP_RATE;', 'RTW_RTAP_NOPE;'),
                     'core/rtw_recv.c': RECV, 'core/rtw_xmit.c': XMIT})
        with self.assertRaises(facts_radiotap.FactsError):
            facts_radiotap.generate(root)


if __name__ == '__main__':
    unittest.main()
