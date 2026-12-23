/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_RX_TRUST_H__
#define __RTW_RX_TRUST_H__

/*
 * Which received data frames may change what the RX path keeps about a peer.
 *
 * What is kept for the frames still to come decides what happens to them:
 * the sequence number last received from the peer makes the next frame with
 * that number a duplicate, the reorder window of a block ack session drops
 * what arrives behind it, and a fragment that does not continue the MSDU
 * being reassembled ends it. So only a frame that is known to come from the
 * peer may change any of them. The transmitter address proves nothing: anyone
 * can write it into a frame, and the MAC acknowledges such a frame like any
 * other. On a link with a key a frame comes from the peer when it was
 * protected with the key and passed decryption, and it is new when its
 * packet number is not behind: a recorded frame sent again decrypts as well
 * as it did the first time, and its sequence number is not covered by the
 * integrity check, so the sender of the copy picks it freely.
 *
 * A link without a key has nothing to tell its frames by: all are trusted.
 *
 * Like the other RX parser headers this one uses no driver or kernel API,
 * so that a user-space test can compile and exercise it.
 */
enum rtw_rx_trust {
	RTW_RX_TRUSTED = 0,
	RTW_RX_UNVOUCHED,	/* not protected, on a link that has a key for it: anyone's */
	RTW_RX_STALE,		/* protected, with a packet number that is behind: a copy */
};

/*
 * is_protected: the frame was protected and passed decryption. key_set:
 * there is a key for this kind of frame (pairwise for a unicast receiver
 * address, group otherwise). stale: its packet number is behind on its key
 * and TID (never so without a packet number). The delivery gate
 * (rtw_rx_msdu_gate()) refuses an unvouched frame too, unless it is the key
 * handshake, and the replay check a stale one: this says so when the frame
 * arrives, before it can do harm on its way there.
 */
static inline enum rtw_rx_trust rtw_rx_trust(int is_protected, int key_set, int stale)
{
	if (!is_protected)
		return key_set ? RTW_RX_UNVOUCHED : RTW_RX_TRUSTED;
	return stale ? RTW_RX_STALE : RTW_RX_TRUSTED;
}

/*
 * The sequence control field, number and fragment, of the last frame
 * received in one class of frames (TID or none, unicast or group) from one
 * transmitter. Kept twice: what the peer sent, and what anyone could have.
 * Each holds a value only once a frame was remembered in it (has_peer,
 * has_anyone): every sequence control, 0xffff (number 4095, fragment 15)
 * included, is one a frame can carry, so none can stand for "nothing".
 */
struct rtw_rx_dup {
	u16 peer;	/* of the frames the link's key vouches for: all of them, on a link without a key */
	u16 anyone;	/* of the frames it does not vouch for */
	u8 has_peer;	/* peer holds a frame's */
	u8 has_anyone;	/* anyone holds a frame's */
};

/* nothing received yet */
static inline void rtw_rx_dup_init(struct rtw_rx_dup *m)
{
	m->peer = 0;
	m->anyone = 0;
	m->has_peer = 0;
	m->has_anyone = 0;
}

/*
 * Duplicate detection: whether a frame is a retransmission of the one that
 * was received last in its class (its acknowledgment was lost), to be
 * dropped.
 *
 * A duplicate carries the Retry bit and the sequence control of the frame
 * before it. The Retry bit is part of the rule: the first transmission of a
 * frame is never a duplicate, whatever is remembered.
 *
 * An unvouched frame is held against the unvouched frames before it and
 * remembered among them only: the key handshake runs unprotected and its
 * retransmissions are duplicates like any other, but nothing such a frame
 * carries can make a frame of the peer a duplicate. A stale frame is
 * compared, so that the retransmission of a frame already delivered is
 * still a duplicate and not a replay, but it is not remembered: the number
 * it carries is the choice of whoever sent it.
 */
static inline int rtw_rx_dup(struct rtw_rx_dup *m, enum rtw_rx_trust trust, int retry, u16 seq_ctrl)
{
	u16 *last = trust == RTW_RX_UNVOUCHED ? &m->anyone : &m->peer;
	u8 *has = trust == RTW_RX_UNVOUCHED ? &m->has_anyone : &m->has_peer;

	if (retry && *has && *last == seq_ctrl)
		return 1;
	if (trust != RTW_RX_STALE) {
		*last = seq_ctrl;
		*has = 1;
	}
	return 0;
}

/*
 * Whether a frame takes part in the block ack session of its TID: moves the
 * reorder window, waits in its queue. An unvouched frame does not, whatever
 * number it carries: it is delivered past the session, to the gate. A stale
 * frame does: the window's own rule refuses it there as a replay, counted,
 * or drops it as old when it is the late copy of a frame of the session.
 */
static inline int rtw_rx_in_session(enum rtw_rx_trust trust)
{
	return trust != RTW_RX_UNVOUCHED;
}

/*
 * Whether a fragment may come near the MSDU of its transmitter that is being
 * reassembled. queued_trusted: there is one, and it began with a trusted
 * fragment: it is the peer's. Only a trusted fragment may continue or
 * replace such an MSDU; any other is refused and leaves it as it is. Where
 * nothing waits, or what waits is not trusted itself (the key handshake,
 * fragmented, while the link already has its key; a recorded MSDU sent
 * again), there is nothing of the peer's to guard, and what is put together
 * there is judged when it is delivered, as any MSDU is.
 */
static inline int rtw_rx_frag_joins(enum rtw_rx_trust trust, int queued_trusted)
{
	return trust == RTW_RX_TRUSTED || !queued_trusted;
}

/*
 * Whether a protected fragment is a copy of a fragment of the peer's MSDU
 * being reassembled, asked where the queued MSDU is trusted and the fragment
 * has the same key and packet number slot. A copy is trusted like the
 * original: nothing of that MSDU has been delivered, so its packet number is
 * not behind on the key, and without Retry it is no duplicate. Let in, a
 * copy of the first fragment abandons the MSDU, and a copy of a later one
 * does not continue it and ends it.
 *
 * What gives a copy away is its packet number. The peer numbers the
 * fragments of an MSDU one after the other and every later frame of the slot
 * above them, so a number at or below the last queued fragment's (tail_pn)
 * has been used by this MSDU already. Under CCMP the fragment number is
 * authenticated and each fragment's packet number is the one after the
 * previous fragment's: a later fragment (first 0) with the next number that
 * does not continue the MSDU (continues 0) is the next fragment sent under
 * another sequence number, and the real one is still to come. TKIP numbers
 * only rise, and such a fragment is left to the queue.
 *
 * A copy is refused as a replay and the queue stays as it is.
 */
static inline int rtw_rx_frag_copy(int ccmp, u64 tail_pn, u64 pn, int first, int continues)
{
	if (pn <= tail_pn)
		return 1;
	return ccmp && !first && pn == tail_pn + 1 && !continues;
}

/*
 * Whether a received action frame goes to the handler of its category, by
 * who sent it (OnAction()). The transmitter address proves as little here as
 * it does for data frames, and the handlers of these categories looked the
 * transmitter up in the station table and acted on whatever entry they found
 * there.
 *
 * On an infrastructure station (a P2P client included) five categories have
 * one sender, the AP of the link or of the link being made: spectrum
 * management (0: a channel switch announcement moves the station to another
 * channel), block ack (3: the reordering window and the aggregation kept for
 * a peer), HT (7), SA Query (8) and VHT (21: the operating mode kept for a
 * peer). A frame of these from any other station that had an entry was taken
 * as the AP's would have been. The station takes them only from the BSSID of
 * its link, and while it has no link and is making none, from nobody. A TDLS
 * peer, which sends the block ack, HT and VHT frames of its direct link
 * itself, is the exception for those three; a channel switch announcement or
 * an SA Query frame is no TDLS peer's to send.
 *
 * Every other category, and every other role, is as it was: an ad hoc member
 * hears these frames from every member of its network and an AP from each of
 * its stations, and the public, Wi-Fi Direct and vendor categories are
 * anyone's to send.
 *
 * infra_sta: the vif is an infrastructure station. linked: it has a link or
 * is making one. category: the first byte of the frame's body. from_bssid:
 * the transmitter is the BSSID of that link. tdls_peer: the transmitter is a
 * TDLS peer. 1: the frame goes on to its handler; 0: it is dropped.
 */
static inline int rtw_rx_action_sender_ok(int infra_sta, int linked, u8 category, int from_bssid, int tdls_peer)
{
	switch (category) {
	case 0:		/* spectrum management */
	case 8:		/* SA Query */
		tdls_peer = 0;	/* no TDLS peer sends these */
		break;
	case 3:		/* block ack */
	case 7:		/* HT */
	case 21:	/* VHT */
		break;
	default:
		return 1;
	}
	if (!infra_sta || tdls_peer)
		return 1;
	return linked && from_bssid;
}

#endif /* __RTW_RX_TRUST_H__ */
