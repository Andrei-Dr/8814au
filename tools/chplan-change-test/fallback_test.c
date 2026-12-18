// SPDX-License-Identifier: GPL-2.0
/*
 * The channel a switch goes to when it cannot follow the announced one and no
 * AP interface picks one (rtw_dfs_ch_switch_fallback_ch(), core/rtw_cmd.c),
 * run on the host with the driver's own choice of a channel
 * (rtw_choose_shortest_waiting_ch()) and its rule of the set
 * (rtw_chset_chbw_can_beacon(), rtw_chset_ch_rule()), cut out of
 * core/rtw_mlme_ext.c. What must hold: the pick is a channel of the set that
 * lets us transmit on it first, is no radar channel and is not in its
 * non-occupancy time; 36 or 1 when it qualifies, else the first one that
 * does, of that band first; 0 only when none does. A passive first pick does
 * not keep the switch from an active channel further on.
 */
#include "fallback_shim.h"
#include "chf_extract.h"
#include "choose_extract.h"
#include "switchfb_extract.h"

struct dvobj_priv *test_dvobj;
static int failures, checks;

#define P(ch) { ch, SCAN_PASSIVE }
#define A(ch) { ch, SCAN_ACTIVE }

static u8 pick(u8 wireless_mode, const RT_CHANNEL_INFO *set, int n, const u8 *non_ocp)
{
	static struct dvobj_priv d;

	memset(&d, 0, sizeof(d));
	memcpy(d.rfctl.channel_set, set, n * sizeof(*set));
	if (non_ocp)
		memcpy(d.rfctl.non_ocp, non_ocp, n);
	d.regsty.wireless_mode = wireless_mode;
	test_dvobj = &d;
	return rtw_dfs_ch_switch_fallback_ch(&d);
}

static void expect(const char *what, u8 got, u8 want)
{
	checks++;
	if (got != want) {
		printf("FAIL %s: picked %u, want %u\n", what, got, want);
		failures++;
	}
}

int main(void)
{
	const u8 g5 = WIRELESS_11_5AC, g24 = WIRELESS_11BG_24N | WIRELESS_11_5AC;

	{
		RT_CHANNEL_INFO s[] = { P(36), P(40), A(52), A(149), A(153) };

		expect("5 GHz only, 36 and 40 passive, 149 active", pick(g5, s, 5, NULL), 149);
	}
	{
		RT_CHANNEL_INFO s[] = { P(36), A(52), A(100), P(149) };

		expect("5 GHz only, every channel passive or radar", pick(g5, s, 4, NULL), 0);
	}
	{
		RT_CHANNEL_INFO s[] = { A(1), A(6), A(36) };

		expect("2.4 GHz, 1 active", pick(g24, s, 3, NULL), 1);
	}
	{
		RT_CHANNEL_INFO s[] = { P(1), A(6), A(11), A(36) };

		expect("2.4 GHz, 1 passive: the first active 2.4 GHz channel", pick(g24, s, 4, NULL), 6);
	}
	{
		RT_CHANNEL_INFO s[] = { P(1), P(6), P(11), A(36) };

		expect("2.4 GHz all passive: 5 GHz", pick(g24, s, 4, NULL), 36);
	}
	{
		RT_CHANNEL_INFO s[] = { A(36), A(149) };

		expect("5 GHz only, 36 active", pick(g5, s, 2, NULL), 36);
	}
	{
		RT_CHANNEL_INFO s[] = { A(36), A(44) };
		u8 n[] = { 1, 0 };

		expect("5 GHz only, 36 in its non-occupancy time", pick(g5, s, 2, n), 44);
	}
	{
		RT_CHANNEL_INFO s[] = { A(1), P(36) };

		expect("5 GHz only, the plan's active channel is 2.4 GHz", pick(g5, s, 2, NULL), 0);
	}
	{
		RT_CHANNEL_INFO s[] = { P(36), A(149) };
		u8 ch = 0, bw, offset;

		/* the flag is what passes over 36: without it the choice keeps it */
		pick(g5, s, 2, NULL);
		checks++;
		if (!rtw_choose_shortest_waiting_ch(&test_dvobj->rfctl, 0, CHANNEL_WIDTH_20, &ch, &bw, &offset,
						    RTW_CHF_DFS | RTW_CHF_2G, 36, 1, 0) || ch != 36) {
			printf("FAIL the choice without RTW_CHF_NO_IR: picked %u, want 36\n", ch);
			failures++;
		}
	}

	printf("fallback test: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
