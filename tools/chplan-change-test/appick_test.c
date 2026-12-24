// SPDX-License-Identifier: GPL-2.0
/*
 * The channel an AP interface picks for itself (rtw_ap_choose_chbw(),
 * core/rtw_ap.c): at a start whose own channel the channel set in force
 * refuses, and when the interface has to leave the channel it is on and
 * nobody says where to. Run on the host with the driver's own choice of a
 * channel (rtw_choose_shortest_waiting_ch()) and its rule of the set
 * (rtw_chset_chbw_can_beacon(), rtw_chset_ch_rule()), cut out of
 * core/rtw_mlme_ext.c, as the default build compiles them.
 *
 * What must hold: what the driver picks is one the set in force lets the
 * device transmit on first, over the whole width picked. A passive channel
 * is passed over, and so is a width that covers one. When nothing is left,
 * nothing is picked and nothing is written: the caller keeps the channel it
 * has.
 *
 * The last three cases name a channel. No caller of the default build does:
 * a channel comes to the pick named only in a build with DFS master support,
 * through other calls of the choice than the one compiled here, and already
 * asked that question at its narrowed width (rtw_ap_ch_specific_chk()). The
 * cases hold the function's own answer through the default build's call:
 * the width around a named channel is the pick's own choice like any other,
 * so a wider width that covers a passive channel is passed over and the
 * channel is picked at the narrower one; and the pick answers with no
 * channel the set only listens on, a named one included.
 *
 * Behind them, the decision that asks the pick (rtw_ap_chbw_decision(), with
 * the question it asks a named channel first, rtw_ap_ch_specific_chk()): it
 * says by an answer of its own whether its pick found no channel. A start
 * goes by that answer and never by the channel handed back, which is 0 also
 * when nothing is to be tuned.
 */
#include "appick_shim.h"
#include "chf_extract.h"
#include "choose_extract.h"
#include "apchoose_extract.h"

/* what the decision writes to the interfaces once a channel is decided: not this test's */
static u8 rtw_ap_update_chbw_by_ifbmp(struct dvobj_priv *dvobj, u8 ifbmp
	, u8 cur_ie_ch[], u8 cur_ie_bw[], u8 cur_ie_offset[]
	, u8 dec_ch[], u8 dec_bw[], u8 dec_offset[]
	, const char *caller)
{
	(void)dvobj;
	(void)ifbmp;
	(void)cur_ie_ch;
	(void)cur_ie_bw;
	(void)cur_ie_offset;
	(void)dec_ch;
	(void)dec_bw;
	(void)dec_offset;
	(void)caller;
	return 0;
}

#include "apdecide_extract.h"

static int failures, checks;

#define P(ch) { ch, SCAN_PASSIVE }
#define A(ch) { ch, SCAN_ACTIVE }
#define NONE 0xee	/* what the caller's three values hold before the pick */

struct picked { bool any; u8 ch, bw, offset; };

static struct picked choose(const RT_CHANNEL_INFO *set, int n, u8 sel_ch, u8 max_bw, u8 cur_ch)
{
	static struct dvobj_priv d;
	struct picked p = { false, NONE, NONE, NONE };

	memset(&d, 0, sizeof(d));
	memcpy(d.rfctl.channel_set, set, n * sizeof(*set));
	p.any = rtw_ap_choose_chbw(&d, sel_ch, max_bw, cur_ch, &p.ch, &p.bw, &p.offset, 0, "test");
	return p;
}

static void expect(const char *what, struct picked got, bool any, u8 ch, u8 bw, u8 offset)
{
	checks++;
	if (got.any != any || got.ch != ch || got.bw != bw || got.offset != offset) {
		printf("FAIL %s: %s, channel %u width %u side %u; want %s, channel %u width %u side %u\n", what,
		       got.any ? "picked" : "no pick", got.ch, got.bw, got.offset,
		       any ? "picked" : "no pick", ch, bw, offset);
		failures++;
	}
}

struct decided { bool no_pick, steady; u8 ch; };

/*
 * One interface decides its channel: the staged beacon names @ie_ch at
 * 20 MHz; @req_ch is 0 at a start, a channel a change names, or REQ_CH_NONE
 * for a change nobody names one for. Run twice, the caller's answer set
 * either way before: the decision writes it whichever it was.
 */
static struct decided decide(const RT_CHANNEL_INFO *set, int n, u8 ie_ch, s16 req_ch, bool scan_on)
{
	static struct dvobj_priv d;
	struct decided r = { false, true, 0 };
	int preset;

	for (preset = 0; preset < 2; preset++) {
		u8 ch = 0, bw = NONE, offset = NONE, allow = NONE;
		bool no_pick = preset;

		memset(&d, 0, sizeof(d));
		memcpy(d.rfctl.channel_set, set, n * sizeof(*set));
		d.iface_nums = 1;
		d.padapters[0] = &d;
		shim_ie_ch = ie_ch;
		shim_ie_bw = CHANNEL_WIDTH_20;
		shim_ie_offset = HAL_PRIME_CHNL_OFFSET_DONT_CARE;
		shim_scan_on = scan_on;
		rtw_ap_chbw_decision(&d, BIT(0), 0, req_ch, REQ_BW_NONE, REQ_OFFSET_NONE, &ch, &bw, &offset, &allow, &no_pick);
		if (preset && (no_pick != r.no_pick || ch != r.ch))
			r.steady = false;
		r.no_pick = no_pick;
		r.ch = ch;
	}
	return r;
}

static void expect_decided(const char *what, struct decided got, bool no_pick, u8 ch)
{
	checks++;
	if (!got.steady || got.no_pick != no_pick || got.ch != ch) {
		printf("FAIL %s: %s%s, channel %u handed back; want %s, channel %u\n", what,
		       got.steady ? "" : "the answer follows what the caller held before, last: ",
		       got.no_pick ? "the pick found none" : "no pick failed", got.ch,
		       no_pick ? "the pick found none" : "no pick failed", ch);
		failures++;
	}
}

int main(void)
{
	const u8 w20 = CHANNEL_WIDTH_20, w40 = CHANNEL_WIDTH_40;
	const u8 none = HAL_PRIME_CHNL_OFFSET_DONT_CARE, lower = HAL_PRIME_CHNL_OFFSET_LOWER;

	{
		RT_CHANNEL_INFO s[] = { A(36), A(40), A(149), A(153) };

		expect("every channel active: the first pair, at its width",
		       choose(s, 4, 0, w40, 36), true, 36, w40, lower);
	}
	{
		RT_CHANNEL_INFO s[] = { P(36), P(40), A(52), A(56) };

		expect("the only channels that are no radar channels are passive: nothing is picked, nothing is written",
		       choose(s, 4, 0, w40, 36), false, NONE, NONE, NONE);
	}
	{
		RT_CHANNEL_INFO s[] = { P(36), A(52) };

		expect("the same at 20 MHz", choose(s, 2, 0, w20, 36), false, NONE, NONE, NONE);
	}
	{
		RT_CHANNEL_INFO s[] = { P(36), P(40), A(149), A(153) };

		expect("a passive pair first, an active pair behind it: the active pair",
		       choose(s, 4, 0, w40, 36), true, 149, w40, lower);
	}
	{
		RT_CHANNEL_INFO s[] = { A(36), P(40), A(52) };

		expect("an active channel whose pair covers a passive one: the channel at 20 MHz",
		       choose(s, 3, 0, w40, 36), true, 36, w20, none);
	}
	{
		RT_CHANNEL_INFO s[] = { P(1), A(6), A(11) };

		expect("2.4 GHz, 1 passive: the first active channel", choose(s, 3, 0, w20, 1), true, 6, w20, none);
	}
	/* a named channel: the function's own answer, no caller of this build names one (see above) */
	{
		RT_CHANNEL_INFO s[] = { A(36), P(40), A(149), A(153) };

		expect("a named channel, a passive channel inside the wider width: the named channel at the narrower width",
		       choose(s, 4, 36, w40, 36), true, 36, w20, none);
	}
	{
		RT_CHANNEL_INFO s[] = { A(36), A(40), P(149) };

		expect("a named channel whose pair is active: that channel at its width, and no other",
		       choose(s, 3, 36, w40, 149), true, 36, w40, lower);
	}
	{
		RT_CHANNEL_INFO s[] = { P(36), A(149) };

		/* its caller asked the set about the named channel before it came here (rtw_ap_ch_specific_chk()) */
		expect("a named channel the set only listens on: no pick, and no other channel is taken for it",
		       choose(s, 2, 36, w20, 36), false, NONE, NONE, NONE);
	}

	/*
	 * The decision's own answer (rtw_ap_chbw_decision()): whether its pick
	 * found no channel. The channel it hands back says less: 0 there means
	 * only that nothing is to be tuned.
	 */
	{
		RT_CHANNEL_INFO s[] = { A(36), A(149) };

		expect_decided("a start on a channel the set lets the device beacon on: that channel",
			       decide(s, 2, 36, 0, false), false, 36);
		expect_decided("the same start while a scan has the radio: no channel is handed back, and the pick did not fail",
			       decide(s, 2, 36, 0, true), false, 0);
	}
	{
		RT_CHANNEL_INFO s[] = { P(36), A(149) };

		expect_decided("a start on a channel the set only listens on, an active one beside it: the pick's channel",
			       decide(s, 2, 36, 0, false), false, 149);
		expect_decided("a change of channel to a named channel the set only listens on: nothing is handed back, and no pick failed",
			       decide(s, 2, 149, 36, false), false, 0);
	}
	{
		RT_CHANNEL_INFO s[] = { P(36), P(40), A(52) };

		expect_decided("a start on a channel the set only listens on, nothing else but a radar channel: the pick found none",
			       decide(s, 3, 36, 0, false), true, 0);
		expect_decided("a change of channel nobody names a channel for, on that set: the pick found none",
			       decide(s, 3, 36, REQ_CH_NONE, false), true, 0);
	}
	{
		RT_CHANNEL_INFO s[] = { P(1), P(6) };

		expect_decided("a start on a channel the set lacks, every channel of the set passive: the pick found none",
			       decide(s, 2, 149, 0, false), true, 0);
	}

	printf("ap pick test: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
