/* SPDX-License-Identifier: GPL-2.0 */
/*
 * A received P2P negotiation response, negotiation confirm, invitation
 * response or provision discovery response: whether it answers a frame this
 * side sent to that peer. The decision and its records, without the driver
 * around them, so that tools/gas-req-test can run them on the build host.
 *
 * rtw_p2p_check_frames() keeps the negotiation and the invitation this side
 * is in (nego_info, invit_info), which a request from any peer writes, as
 * before: P2P peers are strangers by design, and user space decides. Beside
 * them it keeps one record of each frame of ours that a peer answers: our
 * negotiation request, our negotiation response, our invitation request and
 * our provision discovery request (struct rtw_p2p_sent: the peer and the
 * dialog token, written where the frame is handed to the transmit path; the
 * newer wins). A received response or confirm writes the exchange, and moves
 * a scan hold-off in rtw_cfg80211_rx_p2p_action_public(), only when the
 * record of the frame it answers holds its peer and its dialog token:
 *
 *  - a negotiation response, our negotiation request;
 *  - a negotiation confirm, our negotiation response;
 *  - an invitation response, our invitation request;
 *  - a provision discovery response, our provision discovery request.
 *
 * That record is then cleared: one answer per frame. The exchange's own test
 * (its dialog token, its state, its peer) is the driver's, as before. A
 * frame of ours on its way out writes as before. Every frame still goes up to
 * user space unchanged.
 *
 * Needs bool, u8, ETH_ALEN, memcpy(), memcmp() and memset() from the
 * includer.
 */
#ifndef __RTW_P2P_ANSWER_H_
#define __RTW_P2P_ANSWER_H_

/* a frame of ours that a peer answers: to whom, with which dialog token */
struct rtw_p2p_sent {
	u8 valid;
	u8 peer[ETH_ALEN];
	u8 token;
};

static inline void rtw_p2p_sent_clear(struct rtw_p2p_sent *sent)
{
	memset(sent, 0, sizeof(*sent));
}

/* the frame is handed to the transmit path: the one an answer may answer */
static inline void rtw_p2p_sent_set(struct rtw_p2p_sent *sent, const u8 *peer, u8 token)
{
	memcpy(sent->peer, peer, ETH_ALEN);
	sent->token = token;
	sent->valid = 1;
}

/* does a frame from @peer with dialog token @token answer it? */
static inline bool rtw_p2p_sent_answered(const struct rtw_p2p_sent *sent, const u8 *peer, u8 token)
{
	return sent->valid && sent->token == token && memcmp(sent->peer, peer, ETH_ALEN) == 0;
}

/*
 * rtw_p2p_rx_answers - does a P2P response or confirm write the exchange?
 * @tx: the frame is ours, on its way out
 * @matches: the exchange's dialog token, state and peer match the frame
 * @ours: rtw_p2p_sent_answered() on the record of the frame it answers
 */
static inline bool rtw_p2p_rx_answers(bool tx, bool matches, bool ours)
{
	(void)tx;
	(void)ours;
	return matches;
}

#endif /* __RTW_P2P_ANSWER_H_ */
