/* SPDX-License-Identifier: GPL-2.0 */
/*
 * One request for a station's transmit counters, the firmware reports that
 * answer it, and the rules for when a station is asked. No driver around
 * it: tools/sta-info-test runs it on the build host.
 *
 * The firmware counts, per MAC ID, the frames it sent that were acknowledged,
 * the frames it gave up on and the retransmissions. It reports them only
 * when asked, in two reports: one with the MAC ID and the acknowledged and
 * failed counts, one with the retry count and no MAC ID. Each count is
 * 16 bits wide and covers the time since the previous request for that MAC
 * ID, so the driver adds every answer to a running total.
 *
 * A report is taken only while a request is open, the counts only for the
 * MAC ID that was asked about, and each kind once per request. So a counts
 * report that arrives late, after its request was given up, is never added
 * to another station's totals: it is kept aside, with its MAC ID, for the
 * station it names. A late retry report cannot be told from the next
 * request's own. It is dropped if no request is open when it comes, and
 * after a request that closed without its retry report no station of the
 * device is asked for RTW_TXRPT_SETTLE_MS, so that it comes to no request.
 *
 * The caller serializes the requests and keeps the report handlers out
 * while it calls rtw_txrpt_open(), rtw_txrpt_close() and
 * rtw_txrpt_take_late().
 *
 * Needs u8, u16, u32, u64 and bool from the includer.
 */
#ifndef __RTW_TXRPT_REQ_H_
#define __RTW_TXRPT_REQ_H_

#define RTW_TXRPT_GOT_COUNTS	0x01	/* acknowledged and failed */
#define RTW_TXRPT_GOT_RETRY	0x02
#define RTW_TXRPT_GOT_ALL	(RTW_TXRPT_GOT_COUNTS | RTW_TXRPT_GOT_RETRY)

/* how long the two reports of one request are waited for */
#define RTW_TXRPT_WAIT_MS	60
/* a reader's query asks about a station at most this often */
#define RTW_TXRPT_MIN_GAP_MS	1000
/* after a request whose reports did not both come, anyone asks this often */
#define RTW_TXRPT_BACKOFF_MS	5000
/* nobody asks this long after a request that closed without its retry report */
#define RTW_TXRPT_SETTLE_MS	250

/*
 * The driver asks on its own, so that no count passes 65535 between two
 * requests whoever reads, or does not read, the totals.
 *
 * The bound is the number of MPDUs the air can carry, because every count
 * (acknowledged, given up, retransmitted) is at most the number of MPDUs
 * transmitted. The densest traffic is one A-MPDU after the other inside a
 * transmit opportunity:
 *
 *   MPDUs per A-MPDU             64   (the block ack window)
 *   smallest aggregated MPDU     64 bytes (QoS header 26, LLC/SNAP 8, an IP
 *                                header 20, FCS 4, delimiter 4, padding)
 *   fastest rate                 1733.3 Mbit/s (VHT 80 MHz, 4 streams, MCS 9,
 *                                short guard interval): 6240 bits a symbol
 *   64 x 64 bytes                32768 bits: 6 symbols of 3.6 us = 21.6 us
 *   VHT preamble, 4 streams      52 us
 *   SIFS, block ack, SIFS        16 + 32 + 16 us
 *
 * That is 137.6 us for 64 MPDUs, about 465,000 MPDUs a second, or 65535 in
 * 140.9 ms. No real link comes near it (full-size frames at that rate are
 * about 108,000 a second), but nothing in the driver bounds the frame size.
 *
 * A request is not free: asking every 100 ms cost a station about 5 % of a
 * download that the CPU limits, and the firmware's counts covered fewer of
 * the frames the more often it was asked. So the round looks every
 * RTW_TXRPT_POLL_MS but
 * asks about a station only once it has handed RTW_TXRPT_POLL_FRAMES frames
 * to the chip since its last request (rtw_txrpt_poll_due()):
 *
 *  - Acknowledged and given-up frames: at most the frames handed over. The
 *    look before the one that asks saw fewer than the limit, and until the
 *    request is out the air carries at most RTW_TXRPT_POLL_AIR more, the
 *    bound above for one period: 16383 + 46512 = 62895. That leaves 105 ms
 *    from look to request at the bound, 5 ms more than the period, and 455
 *    ms at 108,000 frames a second.
 *  - Retransmissions are not bounded by the frames handed over. The limit
 *    comes down with the retry rate of the station's last answer, assuming
 *    it at most doubles until the next: rtw_txrpt_poll_limit(). A link that
 *    retransmits little keeps the full limit; one that retransmits every
 *    frame several times is asked every few hundred frames, down to every
 *    look, which is what the round did for every station before. A link
 *    whose retry rate jumps by more than that between two answers can pass
 *    65535 retransmissions once; the answer after it brings the limit down.
 *
 * At a download's acknowledgment rate that is a request every few seconds
 * instead of ten a second, and about two a second at 30,000 frames a second
 * of upload. A station that handed fewer frames than the limit is not
 * asked by the round at all; whoever reads its counters asks for it then.
 *
 * A request that brought one of its two reports does not stop the round: the
 * firmware answers, so the station is asked again at the next round (after
 * RTW_TXRPT_SETTLE_MS if the retry report is the missing one). After a
 * request that brought nothing, or could not be handed over, the round
 * leaves the station alone for RTW_TXRPT_BACKOFF_MS as a reader does. The
 * bound does not hold across such pauses (each is counted as a timeout), nor
 * while the firmware is in power save. The stations are asked one after the
 * other, so it holds for each of several busy stations only while a round
 * over all of them fits in the period.
 */
#define RTW_TXRPT_POLL_MS	100
/* the pause between two rounds when a round took the whole period */
#define RTW_TXRPT_POLL_MIN_MS	10
/* frames handed to the chip since a station's last request before the round asks again */
#define RTW_TXRPT_POLL_FRAMES	16384
/* the most MPDUs the air carries in one RTW_TXRPT_POLL_MS: 64 every 137.6 us, rounded up */
#define RTW_TXRPT_POLL_AIR	46512
/* what a count may reach before the look that asks, with RTW_TXRPT_POLL_AIR still to come */
#define RTW_TXRPT_POLL_ROOM	(65535 - RTW_TXRPT_POLL_AIR)

/* what a request leads to: rtw_txrpt_outcome() */
#define RTW_TXRPT_O_TIMEOUT	0x01	/* count it as a timeout */
#define RTW_TXRPT_O_BACKOFF	0x02	/* ask this station after RTW_TXRPT_BACKOFF_MS */
#define RTW_TXRPT_O_SETTLE	0x04	/* ask nobody for RTW_TXRPT_SETTLE_MS */
#define RTW_TXRPT_O_DEAD	0x08	/* no sign of the firmware: the round backs off too */

struct rtw_txrpt_req {
	u8 open;	/* a request waits for its reports */
	u8 macid;	/* the MAC ID it asked about */
	u8 got;		/* RTW_TXRPT_GOT_* */
	u16 ok;
	u16 fail;
	u16 retry;
	/* the counts report of the last request that closed without one */
	u8 late_wait;	/* it may still come, for late_macid */
	u8 late_have;	/* it came: late_ok, late_fail */
	u8 late_macid;
	u16 late_ok;
	u16 late_fail;
};

/* what one request brought: a count whose report did not come is 0 */
struct rtw_txrpt_res {
	u16 ok;
	u16 fail;
	u16 retry;
};

/*
 * May a station be asked now?
 * @asked: it was asked before, @since_ask_ms ago
 * @gave_up: and that request's reports did not both come
 * @dead: and it brought no report at all, or could not be handed over
 * @poll: the driver's own round asks, not a reader
 * @settling: a request of the device closed without its retry report,
 *            @since_settle_ms ago
 */
static inline bool rtw_txrpt_may_ask(bool asked, bool gave_up, bool dead,
				     bool poll, u32 since_ask_ms,
				     bool settling, u32 since_settle_ms)
{
	u32 gap;

	if (settling && since_settle_ms < RTW_TXRPT_SETTLE_MS)
		return false;
	if (!asked)
		return true;
	if (poll)
		return since_ask_ms >= (dead ? RTW_TXRPT_BACKOFF_MS : 0);
	if (gave_up)
		gap = RTW_TXRPT_BACKOFF_MS;
	else
		gap = RTW_TXRPT_MIN_GAP_MS;

	return since_ask_ms >= gap;
}

/*
 * How long to wait for the reports: not at all for a request that was not
 * handed to the firmware, which has no answer.
 */
static inline u32 rtw_txrpt_wait_ms(bool sent)
{
	return sent ? RTW_TXRPT_WAIT_MS : 0;
}

/*
 * Does a reader that finds the request lock taken wait for it? A reader's
 * query (a station query or dump, the tx_stat proc file) needs no
 * privilege, and the caller of a station query holds the wiphy lock while
 * the driver waits. So it waits only to ask itself: @can_ask, the firmware
 * counts for the station and the device can be asked now, and @may,
 * rtw_txrpt_may_ask() for a reader, decided again once the lock is held.
 * Otherwise it reads the station's kept totals at once.
 */
static inline bool rtw_txrpt_reader_waits(bool can_ask, bool may)
{
	(void)can_ask;
	(void)may;

	return true;
}

/*
 * What follows from a closed request. One that was not sent is not a
 * timeout, but the station is backed off all the same: handing a command to
 * a firmware that does not take it costs about 100 ms each time. One that
 * was not sent or brought no report shows no sign of the firmware.
 */
static inline u8 rtw_txrpt_outcome(bool sent, u8 got)
{
	u8 out;

	if (got == RTW_TXRPT_GOT_ALL)
		return 0;

	out = RTW_TXRPT_O_BACKOFF;
	if (sent) {
		out |= RTW_TXRPT_O_TIMEOUT;
		if (!(got & RTW_TXRPT_GOT_RETRY))
			out |= RTW_TXRPT_O_SETTLE;
	}
	if (!sent || !got)
		out |= RTW_TXRPT_O_DEAD;

	return out;
}

/*
 * Is the station an answer is about to be added to still the one that was
 * asked about? Its address must lead to the same entry, with the same MAC
 * ID, and its statistics must not have been started again meanwhile (each
 * start gives them a new @epoch): an entry that was freed and allocated
 * again, or a peer that associated again, does not inherit the counts.
 */
static inline bool rtw_txrpt_same_sta(bool same_entry, u8 macid_asked,
				      u8 macid_now, u32 epoch_asked,
				      u32 epoch_now)
{
	return same_entry && macid_asked == macid_now
	       && epoch_asked == epoch_now;
}

/*
 * Which of a station's totals are valid (RTW_TXRPT_GOT_*): each kind once a
 * report of that kind was added. A total without one is not reported as 0.
 */
static inline u8 rtw_txrpt_valid(u8 valid, u8 got)
{
	return valid | (got & RTW_TXRPT_GOT_ALL);
}

/*
 * How many frames a station may hand to the chip between two requests of
 * the round. @frames and @retry are what the last answer that brought both
 * reports said: frames acknowledged or given up, and retransmissions. With
 * no retransmissions in it (or no answer yet) the limit is the full one,
 * under which the frame counts stay in 16 bits. Otherwise the retry count
 * must stay in 16 bits too if the link retransmits up to twice as often as
 * it did: limit x 2 x @retry / @frames within RTW_TXRPT_POLL_ROOM. Never 0:
 * a station that retransmits without end is asked at every look.
 *
 * Both counts come from 16-bit reports (@frames is the sum of two), and are
 * cut to that here, so the product below stays in 32 bits: no 64-bit
 * division, which a 32-bit kernel does not link.
 */
static inline u32 rtw_txrpt_poll_limit(u32 frames, u32 retry)
{
	u32 limit;

	if (!retry)
		return RTW_TXRPT_POLL_FRAMES;
	if (frames > 2 * 65535)
		frames = 2 * 65535;
	if (retry > 65535)
		retry = 65535;
	limit = RTW_TXRPT_POLL_ROOM * frames / (2 * retry);
	if (limit > RTW_TXRPT_POLL_FRAMES)
		limit = RTW_TXRPT_POLL_FRAMES;
	if (limit < 1)
		limit = 1;
	return (u32)limit;
}

/*
 * Does the driver's round ask about a station? Once it has handed @limit
 * frames to the chip since its last request (@tx_pkts then:
 * @tx_pkts_asked). A count that is behind the one asked at means the
 * statistics started again: asked.
 */
static inline bool rtw_txrpt_poll_due(u64 tx_pkts, u64 tx_pkts_asked, u32 limit)
{
	return tx_pkts - tx_pkts_asked >= limit;
}

/* the pause before the next round, after one that took @round_ms */
static inline u32 rtw_txrpt_poll_delay_ms(u32 round_ms)
{
	if (round_ms >= RTW_TXRPT_POLL_MS - RTW_TXRPT_POLL_MIN_MS)
		return RTW_TXRPT_POLL_MIN_MS;

	return RTW_TXRPT_POLL_MS - round_ms;
}

static inline void rtw_txrpt_open(struct rtw_txrpt_req *req, u8 macid)
{
	req->macid = macid;
	req->got = 0;
	req->ok = 0;
	req->fail = 0;
	req->retry = 0;
	req->open = 1;
}

/*
 * The report with the acknowledged and failed counts of @macid.
 * Returns true when it completes the open request.
 */
static inline bool rtw_txrpt_on_counts(struct rtw_txrpt_req *req, u8 macid,
				       u16 ok, u16 fail)
{
	if (!req->open || macid != req->macid
	    || (req->got & RTW_TXRPT_GOT_COUNTS)) {
		/* not the open request's: the one a closed request waits for? */
		if (req->late_wait && !req->late_have
		    && macid == req->late_macid) {
			req->late_ok = ok;
			req->late_fail = fail;
			req->late_have = 1;
		}
		return false;
	}

	req->ok = ok;
	req->fail = fail;
	req->got |= RTW_TXRPT_GOT_COUNTS;

	return req->got == RTW_TXRPT_GOT_ALL;
}

/*
 * The report with the retry count; it does not say whose.
 * Returns true when it completes the open request.
 */
static inline bool rtw_txrpt_on_retry(struct rtw_txrpt_req *req, u16 retry)
{
	if (!req->open || (req->got & RTW_TXRPT_GOT_RETRY))
		return false;

	req->retry = retry;
	req->got |= RTW_TXRPT_GOT_RETRY;

	return req->got == RTW_TXRPT_GOT_ALL;
}

/*
 * End the request, complete or given up. @sent: it was handed to the
 * firmware. One that was not has no retry report of its own, so one that
 * came while it was open is another request's, late, and is dropped; counts
 * that came name its MAC ID and are that station's either way. Returns RTW_TXRPT_GOT_* for the reports that came and their
 * counts in @res; a retry report after this is dropped until the next
 * rtw_txrpt_open(), and a counts report for this MAC ID is kept for
 * rtw_txrpt_take_late() if the request was sent and closed without one.
 */
static inline u8 rtw_txrpt_close(struct rtw_txrpt_req *req, bool sent,
				 struct rtw_txrpt_res *res)
{
	u8 got = req->got;	/* nothing is taken while no request is open */

	if (!sent)
		got &= RTW_TXRPT_GOT_COUNTS;

	res->ok = (got & RTW_TXRPT_GOT_COUNTS) ? req->ok : 0;
	res->fail = (got & RTW_TXRPT_GOT_COUNTS) ? req->fail : 0;
	res->retry = (got & RTW_TXRPT_GOT_RETRY) ? req->retry : 0;
	if (sent && !(got & RTW_TXRPT_GOT_COUNTS) && !req->late_have) {
		req->late_wait = 1;
		req->late_macid = req->macid;
	}
	req->open = 0;
	req->got = 0;

	return got;
}

/*
 * The counts report that came after its request was closed, once: true with
 * the MAC ID it names and its counts.
 */
static inline bool rtw_txrpt_take_late(struct rtw_txrpt_req *req, u8 *macid,
				       struct rtw_txrpt_res *res)
{
	if (!req->late_have)
		return false;

	*macid = req->late_macid;
	res->ok = req->late_ok;
	res->fail = req->late_fail;
	res->retry = 0;
	req->late_have = 0;
	req->late_wait = 0;

	return true;
}

#endif /* __RTW_TXRPT_REQ_H_ */
