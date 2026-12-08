# SPDX-License-Identifier: GPL-2.0
"""uapi_names.py: enum names and values from a uAPI header, fail closed."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import uapi_names  # noqa: E402

HDR = """
/* a comment with enum x { A = 1 }; inside */
enum nl80211_commands {
\tNL80211_CMD_UNSPEC,
\tNL80211_CMD_GET_WIPHY,		/* can dump */
\tNL80211_CMD_SET_WIPHY,
\tNL80211_CMD_START_AP = 15,
\tNL80211_CMD_SET_BEACON,
\tNL80211_CMD_NEW_BEACON = NL80211_CMD_START_AP,
\t// a line comment
\t__NL80211_CMD_AFTER_LAST,
\tNL80211_CMD_MAX = __NL80211_CMD_AFTER_LAST - 1
};

enum nl80211_feature_flags {
\tNL80211_FEATURE_SK_TX_STATUS\t\t\t= 1 << 0,
\tNL80211_FEATURE_HT_IBSS\t\t\t\t= 1<<1,
\tNL80211_FEATURE_ND_RANDOM_MAC_ADDR\t\t= 1U << 31,
};

enum nl80211_iftype {
\tNL80211_IFTYPE_UNSPECIFIED,
\tNL80211_IFTYPE_ADHOC,
\tNL80211_IFTYPE_MONITOR = 0x6,

\t/* keep last */
\tNUM_NL80211_IFTYPES,
\tNL80211_IFTYPE_MAX = NUM_NL80211_IFTYPES - 1
};
"""


class Parse(unittest.TestCase):
    def setUp(self):
        self.enums = uapi_names.parse(HDR)

    def test_enum_order_and_names(self):
        self.assertEqual(list(self.enums), ['nl80211_commands', 'nl80211_feature_flags', 'nl80211_iftype'])
        names = [n for n, _ in self.enums['nl80211_commands']]
        self.assertEqual(names[:4], ['NL80211_CMD_UNSPEC', 'NL80211_CMD_GET_WIPHY', 'NL80211_CMD_SET_WIPHY',
                                     'NL80211_CMD_START_AP'])

    def test_implicit_values_count_on(self):
        cmds = dict(self.enums['nl80211_commands'])
        self.assertEqual(cmds['NL80211_CMD_SET_WIPHY'], 2)
        self.assertEqual(cmds['NL80211_CMD_SET_BEACON'], 16)

    def test_alias_and_after_alias(self):
        cmds = dict(self.enums['nl80211_commands'])
        self.assertEqual(cmds['NL80211_CMD_NEW_BEACON'], 15)
        self.assertEqual(cmds['__NL80211_CMD_AFTER_LAST'], 16)
        self.assertEqual(cmds['NL80211_CMD_MAX'], 15)

    def test_shifts_and_hex(self):
        f = dict(self.enums['nl80211_feature_flags'])
        self.assertEqual(f['NL80211_FEATURE_SK_TX_STATUS'], 1)
        self.assertEqual(f['NL80211_FEATURE_HT_IBSS'], 2)
        self.assertEqual(f['NL80211_FEATURE_ND_RANDOM_MAC_ADDR'], 1 << 31)
        t = dict(self.enums['nl80211_iftype'])
        self.assertEqual(t['NL80211_IFTYPE_MONITOR'], 6)
        self.assertEqual(t['NL80211_IFTYPE_MAX'], 6)

    def test_unknown_expression_fails_closed(self):
        with self.assertRaises(uapi_names.ParseError):
            uapi_names.parse('enum e { A = sizeof(int), };')

    def test_unknown_name_fails_closed(self):
        with self.assertRaises(uapi_names.ParseError):
            uapi_names.parse('enum e { A = NOT_DEFINED, };')

    def test_preprocessor_inside_enum_fails_closed(self):
        with self.assertRaises(uapi_names.ParseError):
            uapi_names.parse('enum e {\n#ifdef X\n A,\n#endif\n};')

    def test_duplicate_name_fails_closed(self):
        with self.assertRaises(uapi_names.ParseError):
            uapi_names.parse('enum e { A, };\nenum f { A, };')

    def test_document_carries_source_and_sha(self):
        doc = uapi_names.document(HDR, 'v6.12')
        self.assertEqual(doc['source']['file'], 'include/uapi/linux/nl80211.h')
        self.assertEqual(doc['source']['tag'], 'v6.12')
        self.assertEqual(len(doc['source']['sha256']), 64)
        self.assertEqual(doc['enums']['nl80211_iftype'][2], ['NL80211_IFTYPE_MONITOR', 6])


if __name__ == '__main__':
    unittest.main()
