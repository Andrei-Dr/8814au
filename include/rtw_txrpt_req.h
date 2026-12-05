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
 * Needs u8, u16, u32 and bool from the includer.
 */
#ifndef __RTW_TXRPT_REQ_H_
#define __RTW_TXRPT_REQ_H_

#define RTW_TXRPT_GOT_COUNTS	0x01	/* acknowledged and failed */
#define RTW_TXRPT_GOT_RETRY	0x02
#define RTW_TXRPT_GOT_ALL	(RTW_TXRPT_GOT_COUNTS | RTW_TXRPT_GOT_RETRY)

/* how long the two reports of one request are waited for */
#define RTW_TXRPT_WAIT_MS	60
/* a station is asked about at most this often */
#define RTW_TXRPT_MIN_GAP_MS	1000
/* ... and after a request whose reports did not both come, this often */
#define RTW_TXRPT_BACKOFF_MS	5000
/* nobody asks this long after a request that closed without its retry report */
#define RTW_TXRPT_SETTLE_MS	250

/* what a request leads to: rtw_txrpt_outcome() */
#define RTW_TXRPT_O_TIMEOUT	0x01	/* count it as a timeout */
#define RTW_TXRPT_O_BACKOFF	0x02	/* ask this station after RTW_TXRPT_BACKOFF_MS */
#define RTW_TXRPT_O_SETTLE	0x04	/* ask nobody for RTW_TXRPT_SETTLE_MS */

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
 * @settling: a request of the device closed without its retry report,
 *            @since_settle_ms ago
 */
static inline bool rtw_txrpt_may_ask(bool asked, bool gave_up,
				     u32 since_ask_ms, bool settling,
				     u32 since_settle_ms)
{
	u32 gap;

	if (settling && since_settle_ms < RTW_TXRPT_SETTLE_MS)
		return false;
	if (!asked)
		return true;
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
 * What follows from a closed request. One that was not sent is not a
 * timeout, but the station is backed off all the same: handing a command to
 * a firmware that does not take it costs about 100 ms each time.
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
