# SPDX-License-Identifier: GPL-2.0
"""facts_nl80211.py: api/nl80211.json from os_dep/linux/ioctl_cfg80211.c."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import facts_nl80211  # noqa: E402
from test_params import tree  # noqa: E402

CFG = r"""
static const u32 rtw_cipher_suites[] = {
	WLAN_CIPHER_SUITE_WEP40,
	WLAN_CIPHER_SUITE_CCMP,
#ifdef CONFIG_WAPI_SUPPORT
	WLAN_CIPHER_SUITE_SMS4,
#endif
};

static void rtw_cfg80211_preinit_wiphy(_adapter *adapter, struct wiphy *wiphy)
{
	wiphy->max_scan_ssids = RTW_SSID_SCAN_AMOUNT;
	wiphy->interface_modes =	BIT(NL80211_IFTYPE_STATION)
#ifdef CONFIG_AP_MODE
								| BIT(NL80211_IFTYPE_AP)
#endif
								;
	wiphy->software_iftypes |= BIT(NL80211_IFTYPE_MONITOR);
	wiphy->flags |= WIPHY_FLAG_HAVE_AP_SME;
	/* wiphy->flags |= WIPHY_FLAG_OFFCHAN_TX; */
	if (regsty->power_mgnt != PS_MODE_ACTIVE)
		wiphy->flags |= WIPHY_FLAG_PS_ON_BY_DEFAULT;
	else
		wiphy->flags &= ~WIPHY_FLAG_PS_ON_BY_DEFAULT;
#ifdef CONFIG_RTW_MESH
	wiphy->features |= 0
		| NL80211_FEATURE_USERSPACE_MPM
		;
#endif
	wiphy->features |= NL80211_FEATURE_SAE;
}

static int cfg80211_rtw_change_iface(void)
{
	if (flags & MONITOR_FLAG_CHANGED && flags & MONITOR_FLAG_FCSFAIL)
		cfg80211_scan_done(a, b);
	return 0;
}

static struct cfg80211_ops rtw_cfg80211_ops = {
	.change_virtual_intf = cfg80211_rtw_change_iface,
#ifdef CONFIG_AP_MODE
	.start_ap = cfg80211_rtw_start_ap,
#endif
};
"""

NAMES = {'nl80211_mntr_flags': [['__NL80211_MNTR_FLAG_INVALID', 0], ['NL80211_MNTR_FLAG_FCSFAIL', 1],
                                ['NL80211_MNTR_FLAG_PLCPFAIL', 2]]}


class Nl80211(unittest.TestCase):
    def gen(self, text=CFG):
        root = tree({'os_dep/linux/ioctl_cfg80211.c': text})
        return facts_nl80211.generate(root, NAMES)

    def setUp(self):
        self.f = self.gen()

    def test_ops_in_order_with_guards(self):
        self.assertEqual(self.f['ops'], [
            {'member': 'change_virtual_intf', 'function': 'cfg80211_rtw_change_iface', 'guard': []},
            {'member': 'start_ap', 'function': 'cfg80211_rtw_start_ap', 'guard': ['CONFIG_AP_MODE']}])

    def test_iftypes(self):
        self.assertEqual([(x['name'], x['guard'], x['op']) for x in self.f['interface_modes']],
                         [('NL80211_IFTYPE_STATION', [], 'set'), ('NL80211_IFTYPE_AP', ['CONFIG_AP_MODE'], 'set')])
        self.assertEqual([x['name'] for x in self.f['software_iftypes']], ['NL80211_IFTYPE_MONITOR'])

    def test_flags_set_clear_runtime(self):
        fl = [(x['name'], x['op'], x['runtime']) for x in self.f['wiphy_flags']]
        self.assertIn(('WIPHY_FLAG_HAVE_AP_SME', 'set', None), fl)
        self.assertIn(('WIPHY_FLAG_PS_ON_BY_DEFAULT', 'set', 'if (regsty->power_mgnt != PS_MODE_ACTIVE)'), fl)
        self.assertIn(('WIPHY_FLAG_PS_ON_BY_DEFAULT', 'clear', 'else'), fl)
        self.assertNotIn('WIPHY_FLAG_OFFCHAN_TX', [x[0] for x in fl])

    def test_features(self):
        self.assertEqual([(x['name'], x['guard']) for x in self.f['features']],
                         [('NL80211_FEATURE_USERSPACE_MPM', ['CONFIG_RTW_MESH']), ('NL80211_FEATURE_SAE', [])])

    def test_ciphers_and_limits(self):
        self.assertEqual([(x['name'], x['guard']) for x in self.f['ciphers']],
                         [('WLAN_CIPHER_SUITE_WEP40', []), ('WLAN_CIPHER_SUITE_CCMP', []),
                          ('WLAN_CIPHER_SUITE_SMS4', ['CONFIG_WAPI_SUPPORT'])])
        self.assertEqual(self.f['limits'], [{'field': 'max_scan_ssids', 'value': 'RTW_SSID_SCAN_AMOUNT',
                                             'guard': [], 'runtime': None}])

    def test_monitor_flags_read_are_uapi_flags_only(self):
        self.assertEqual(self.f['monitor_flags_read'], ['FCSFAIL'])

    def test_events(self):
        self.assertEqual(self.f['events'], [{'function': 'cfg80211_scan_done', 'sites': 1, 'guards': [[]]}])

    def test_runtime_of_a_braced_block(self):
        f = self.gen(CFG.replace('\twiphy->features |= NL80211_FEATURE_SAE;\n',
                                 '\tif (is_primary_adapter(adapter)) {\n\t\tx();\n'
                                 '\t\twiphy->features |= NL80211_FEATURE_SAE;\n\t}\n'))
        self.assertEqual(f['features'][-1]['runtime'], 'if (is_primary_adapter(adapter))')

    def test_unclassified_cfg80211_call_fails_closed(self):
        with self.assertRaises(facts_nl80211.FactsError):
            self.gen(CFG.replace('cfg80211_scan_done(a, b)', 'cfg80211_something_new(a)'))

    def test_unknown_wiphy_token_fails_closed(self):
        with self.assertRaises(facts_nl80211.FactsError):
            self.gen(CFG.replace('BIT(NL80211_IFTYPE_MONITOR)', 'rtw_iftypes()'))

    def test_a_cipher_the_driver_defines_carries_its_selector(self):
        f = self.gen('#define WLAN_CIPHER_SUITE_SMS4\t\t0x00147201\n' + CFG)
        self.assertEqual([(x['name'], x['selector']) for x in f['ciphers']],
                         [('WLAN_CIPHER_SUITE_WEP40', None), ('WLAN_CIPHER_SUITE_CCMP', None),
                          ('WLAN_CIPHER_SUITE_SMS4', '00-14-72:1')])

    def test_no_monitor_vif_function_means_no_vif_fact(self):
        self.assertIsNone(self.f['monitor_vif'])

    def test_one_monitor_vif_per_adapter_from_the_refusal(self):
        # the driver keeps one vif pointer per adapter and refuses a second add while it is set
        f = self.gen(CFG + ADD_MONITOR)
        self.assertEqual(f['monitor_vif'], {'max_per_adapter': 1, 'refusal': 'EBUSY', 'guard': ['CONFIG_AP_MODE']})

    def test_the_vif_pointer_read_through_rcu_is_the_same_limit(self):
        # the monitor-vif rework reads the pointer with rcu_access_pointer()
        f = self.gen(CFG + ADD_MONITOR.replace('if (pwdev_priv->pmon_ndev) {',
                                               'if (rcu_access_pointer(pwdev_priv->pmon_ndev)) {'))
        self.assertEqual(f['monitor_vif']['max_per_adapter'], 1)

    def test_a_monitor_vif_limit_of_another_form_fails_closed(self):
        with self.assertRaises(facts_nl80211.FactsError):
            self.gen(CFG + ADD_MONITOR.replace('if (pwdev_priv->pmon_ndev) {', 'if (pwdev_priv->nvifs > 2) {'))


ADD_MONITOR = r"""
static int rtw_cfg80211_add_monitor_if(_adapter *padapter, char *name, struct net_device **ndev)
{
	int ret = 0;
	if (!name) {
		ret = -EINVAL;
		goto out;
	}
#ifdef CONFIG_AP_MODE
	if (pwdev_priv->pmon_ndev) {
		RTW_INFO(FUNC_ADPT_FMT" monitor interface exist\n", FUNC_ADPT_ARG(padapter));
		ret = -EBUSY;
		goto out;
	}
#endif
out:
	return ret;
}
"""


if __name__ == '__main__':
    unittest.main()
