# SPDX-License-Identifier: GPL-2.0
"""advertised.py: the commands of a wiphy dump's SUPPORTED_COMMANDS nest, read from nl80211.c."""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'api-manifest'))
import advertised  # noqa: E402

# the shape of nl80211.c (v6.12): the unsplit list, then the nest that calls it and adds the split-only commands
SRC = '''
#define CMD(op, n)							\\
	 do {								\\
		if (rdev->ops->op) {					\\
			i++;						\\
			if (nla_put_u32(msg, i, NL80211_CMD_ ## n)) 	\\
				goto nla_put_failure;			\\
		}							\\
	} while (0)

static int nl80211_add_commands_unsplit(struct cfg80211_registered_device *rdev,
					struct sk_buff *msg)
{
	int i = 0;

	CMD(add_virtual_intf, NEW_INTERFACE);
	CMD(change_virtual_intf, SET_INTERFACE);
	if (rdev->wiphy.flags & WIPHY_FLAG_NETNS_OK) {
		i++;
		if (nla_put_u32(msg, i, NL80211_CMD_SET_WIPHY_NETNS))
			goto nla_put_failure;
	}
	CMD(add_virtual_intf, NEW_INTERFACE);
	return i;
 nla_put_failure:
	return -ENOBUFS;
}

static int nl80211_send_wiphy(void)
{
	case 4:
		nl_cmds = nla_nest_start_noflag(msg,
						NL80211_ATTR_SUPPORTED_COMMANDS);
		i = nl80211_add_commands_unsplit(rdev, msg);
		if (state->split) {
			CMD(crit_proto_start, CRIT_PROTOCOL_START);
			if (rdev->wiphy.sar_capa)
				CMD(set_sar_specs, SET_SAR_SPECS);
		}
#undef CMD
		nla_nest_end(msg, nl_cmds);
		CMD(not_in_the_nest, TESTMODE);
}
'''


class Advertised(unittest.TestCase):
    def test_unsplit_then_split_in_source_order_each_once(self):
        self.assertEqual(advertised.commands(SRC), [
            'NL80211_CMD_NEW_INTERFACE', 'NL80211_CMD_SET_INTERFACE', 'NL80211_CMD_SET_WIPHY_NETNS',
            'NL80211_CMD_CRIT_PROTOCOL_START', 'NL80211_CMD_SET_SAR_SPECS'])

    def test_fails_closed(self):
        for bad in (SRC.replace('nl80211_add_commands_unsplit(struct', 'nl80211_renamed(struct'),
                    SRC.replace('nla_nest_end(msg, nl_cmds);', ''),
                    SRC.replace('i = nl80211_add_commands_unsplit(rdev, msg);', '')):
            with self.assertRaises(advertised.ParseError):
                advertised.commands(bad)

    def test_check_names_the_difference(self):
        doc = advertised.document(SRC.encode(), 'v6.12')
        self.assertEqual(doc['advertised_source']['file'], 'net/wireless/nl80211.c')
        self.assertEqual(advertised.check(doc, dict(doc)), [])
        stale = dict(doc, advertised_commands=doc['advertised_commands'][:3])
        e = advertised.check(doc, stale)
        self.assertTrue(any('NL80211_CMD_CRIT_PROTOCOL_START' in x and 'missing' in x for x in e), e)
        moved = dict(doc, advertised_source=dict(doc['advertised_source'], tag='v6.1'))
        self.assertTrue(any('advertised_source' in x for x in advertised.check(doc, moved)))


if __name__ == '__main__':
    unittest.main()
