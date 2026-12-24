// SPDX-License-Identifier: GPL-2.0
/*
 * The software transmit stamps of injected frames, include/rtw_inject_tstamp.h
 * included as the driver includes it: a frame is held only when its socket
 * asked for a stamp, frames are stamped in the order they were placed, once
 * each, only after their transfer was submitted, every reference taken is
 * let go of whether the submit succeeded or not, and a buffer holds nothing
 * once its list was taken.
 */
#include "shim.h"
#include "rtw_inject_tstamp.h"

unsigned long checks, failures;
int stamp_log[MAX_LOG];
int nstamps;

static unsigned long long rnd_state;

static unsigned int rnd(void)
{
	rnd_state = rnd_state * 6364136223846793005ULL + 1442695040888963407ULL;
	return (unsigned int)(rnd_state >> 33);
}

#define MAX_FRAMES	64

static struct sock sk = { 1 };

/* a frame as the driver has it when it places it: one reference, its own; a list pointer left from before */
static void frame(struct sk_buff *skb, int id, bool has_sk, u8 flags)
{
	memset(skb, 0, sizeof(*skb));
	skb->id = id;
	skb->users = 1;
	skb->sk = has_sk ? &sk : NULL;
	skb->shinfo.tx_flags = flags;
	skb->next = (struct sk_buff *)(unsigned long)0x5a5a5a5a;
}

static bool wants(const struct sk_buff *skb)
{
	return skb->sk && (skb->shinfo.tx_flags & SKBTX_SW_TSTAMP);
}

/*
 * One buffer's life: n frames placed, each wanting a stamp or not, the
 * driver letting go of its own reference behind each placement, as
 * rtw_monitor_xmit_one() does; then the list taken at the submit and either
 * stamped (the submit succeeded) or dropped (it failed, or the buffer went
 * back to its pool without one).
 */
static void one_buffer(unsigned int n, bool submitted, bool free_after)
{
	static const u8 flag_forms[] = { 0, SKBTX_SW_TSTAMP, SKBTX_HW_TSTAMP, SKBTX_SW_TSTAMP | SKBTX_IN_PROGRESS,
					 SKBTX_HW_TSTAMP | SKBTX_IN_PROGRESS };
	struct sk_buff skbs[MAX_FRAMES], *head = NULL, *list, *p;
	int want_order[MAX_FRAMES], nwant = 0, i;
	unsigned int k;

	nstamps = 0;
	for (k = 0; k < n; k++) {
		frame(&skbs[k], (int)k, rnd() % 4 != 0, flag_forms[rnd() % sizeof(flag_forms)]);
		rtw_inject_tstamp_hold(&head, &skbs[k]);
		if (wants(&skbs[k])) {
			want_order[nwant++] = (int)k;
			/* held: one reference more, at the end of the list */
			CHECK(skbs[k].users == 2);
			CHECK(skbs[k].next == NULL);
		} else {
			/* not held: untouched */
			CHECK(skbs[k].users == 1);
			CHECK(skbs[k].next == (struct sk_buff *)(unsigned long)0x5a5a5a5a);
			skbs[k].next = NULL;
		}
		/* the driver's own reference, let go of once the frame is in the buffer */
		dev_kfree_skb_any(&skbs[k]);
		CHECK(skbs[k].freed == !wants(&skbs[k]));
	}

	/* the list holds the frames that want a stamp, in the order they were placed */
	for (p = head, i = 0; p; p = p->next, i++)
		CHECK(i < nwant && p->id == want_order[i]);
	CHECK(i == nwant);
	/* nothing is stamped before the submit */
	CHECK(nstamps == 0);

	list = rtw_inject_tstamp_take(&head);
	CHECK(head == NULL);
	CHECK(rtw_inject_tstamp_take(&head) == NULL);
	if (submitted)
		rtw_inject_tstamp_sent(list);
	else
		rtw_inject_tstamp_drop(list);
	/* a buffer that goes back to its pool afterwards has nothing left to let go of */
	if (free_after)
		rtw_inject_tstamp_drop(rtw_inject_tstamp_take(&head));

	/* stamped once each, in order, when the transfer went out; never when it did not */
	CHECK(nstamps == (submitted ? nwant : 0));
	for (i = 0; i < nwant && i < nstamps && i < MAX_LOG; i++)
		CHECK(stamp_log[i] == want_order[i]);
	/* every reference let go of: each frame freed, off every list */
	for (k = 0; k < n; k++) {
		CHECK(skbs[k].freed);
		CHECK(skbs[k].users == 0);
		CHECK(skbs[k].next == NULL);
		CHECK(skbs[k].stamps == (submitted && wants(&skbs[k]) ? 1 : 0));
	}
}

/* each condition of a frame that wants a stamp alone */
static void test_wanted(void)
{
	struct sk_buff skb;

	frame(&skb, 0, true, SKBTX_SW_TSTAMP);
	CHECK(rtw_inject_tstamp_wanted(&skb));
	frame(&skb, 0, false, SKBTX_SW_TSTAMP);
	CHECK(!rtw_inject_tstamp_wanted(&skb));
	frame(&skb, 0, true, 0);
	CHECK(!rtw_inject_tstamp_wanted(&skb));
	/* a hardware stamp asked for is not a software one */
	frame(&skb, 0, true, SKBTX_HW_TSTAMP | SKBTX_IN_PROGRESS);
	CHECK(!rtw_inject_tstamp_wanted(&skb));
}

int main(int argc, char **argv)
{
	unsigned long iters = argc > 1 ? strtoul(argv[1], NULL, 0) : 20000, i;
	unsigned int n;

	rnd_state = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;

	test_wanted();
	for (n = 0; n <= 8; n++) {
		one_buffer(n, true, false);
		one_buffer(n, false, false);
		one_buffer(n, true, true);
	}
	for (i = 0; i < iters; i++)
		one_buffer(rnd() % (MAX_FRAMES + 1), rnd() % 2, rnd() % 2);

	printf("inject_tstamp_test: %lu checks, %lu failures\n", checks, failures);
	return failures ? 1 : 0;
}
