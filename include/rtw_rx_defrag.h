/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Reassembly of fragmented MSDUs: which fragment may join the MSDU queued
 * for a station, and what joining them may write.
 *
 * A station's fragments wait on its defrag queue until the last one
 * arrives (recvframe_chk_defrag()), and are then copied behind the first in
 * that fragment's buffer (recvframe_defrag()). A fragment joins only the
 * MSDU it belongs to: the same transmitter, frame type, sequence number and
 * protection, the next fragment number, one key with packet numbers that
 * follow each other, and within a timeout. Mixing fragments of different
 * frames (or keys) is how the fragmentation and aggregation attacks of 2021
 * forge frames. The copies stay inside the first fragment's buffer.
 *
 * Like the other RX parser headers this one uses no driver or kernel API,
 * so that a user-space test (tools/rx-body-test) can run it.
 */
#ifndef __RTW_RX_DEFRAG_H__
#define __RTW_RX_DEFRAG_H__

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/string.h>
#else
#include "rxparse_host.h"
#endif
#include "rtw_rx_pn.h"	/* rtw_rx_pn_frag_follows() */

/* every fragment of an MSDU must arrive within this time of the first (as mac80211) */
#define RTW_RX_DEFRAG_TIMEOUT_MS	2000

/*
 * The body an MSDU joined from fragments may have: an 802.11 MSDU of 2304
 * bytes plus a TKIP MIC. Fragments are joined in the first fragment's
 * buffer, which bounds every copy anyway (1664 bytes for a first fragment of
 * up to 1650, os_dep/linux/recv_linux.c); the cap only bites when the first
 * fragment itself is larger.
 */
#define RTW_RX_DEFRAG_MAX_BODY		(2304 + 8)

/* what tells the fragments of one MSDU from those of others */
struct rtw_rx_frag {
	const u8 *ta;		/* transmitter address, 6 bytes */
	const void *key;	/* the RX key state that decrypted it; NULL: none */
	u64 pn;			/* its packet number under that key */
	u16 seq;		/* sequence number */
	u8 frag;		/* fragment number */
	u8 ftype;		/* frame type bits */
	u8 privacy;		/* the Protected Frame bit */
	u8 encrypt;		/* the cipher */
	u8 ccmp;		/* the cipher is CCMP: packet numbers are consecutive */
};

/*
 * Whether fragment f is the next one of the MSDU whose last queued
 * fragment is tail, ms milliseconds after its first fragment arrived.
 *
 * ms is unsigned: rtw_get_passing_time_ms() is s32 in one build and u32 in
 * the other (DBG_SYSTIME), and an elapsed time that came out negative, a
 * clock that went back or a difference past 2^31 ms, is no time within the
 * timeout in either.
 */
static inline int rtw_rx_frag_follows(const struct rtw_rx_frag *tail, const struct rtw_rx_frag *f, u32 ms)
{
	return f->frag == tail->frag + 1
		&& f->seq == tail->seq
		&& f->privacy == tail->privacy
		&& f->encrypt == tail->encrypt
		&& f->key == tail->key
		&& (!tail->key || rtw_rx_pn_frag_follows(tail->ccmp, tail->pn, f->pn))
		&& f->ftype == tail->ftype
		&& memcmp(f->ta, tail->ta, 6) == 0
		&& ms <= RTW_RX_DEFRAG_TIMEOUT_MS;
}

/*
 * Whether the fragment with number frag and sequence number seq is the one
 * the join expects next: number curfrag, of the MSDU with sequence number
 * msdu_seq. The queue only ever holds such a run; the join checks again.
 */
static inline int rtw_rx_defrag_in_order(u8 curfrag, u16 msdu_seq, u8 frag, u16 seq)
{
	return frag == curfrag && seq == msdu_seq;
}

/* how long the MSDU joined in a first fragment with this header and IV may grow, both included */
static inline u32 rtw_rx_defrag_max_len(u32 hdrlen, u32 iv_len)
{
	return hdrlen + iv_len + RTW_RX_DEFRAG_MAX_BODY;
}

/*
 * Append the body of the next fragment (len bytes at data) to the MSDU
 * being joined, which has have bytes and room more free behind them at
 * tail, and may reach max_len. 0, and nothing written, when it does not
 * fit.
 */
static inline int rtw_rx_defrag_append(u8 *tail, u32 room, u32 have, u32 max_len, const u8 *data, u32 len)
{
	if (len > room || have + len > max_len)
		return 0;
	memcpy(tail, data, len);
	return 1;
}

/*
 * A protected MSDU is checked for replay with its first fragment's packet
 * number and commits its last one (the fragments' numbers follow each
 * other, rtw_rx_frag_follows()). 0 when the two lie farther apart than the
 * span can say; else 1 with *span set.
 */
static inline int rtw_rx_defrag_pn_span(u64 first, u64 last, u16 *span)
{
	if (last - first > 0xffff)
		return 0;
	*span = (u16)(last - first);
	return 1;
}

/*
 * The room fragments have on an adapter's defrag queues. A fragment waits
 * there in a receive frame of the adapter's pool, the one every received
 * frame of every station comes from, until the rest of its MSDU arrives or
 * the MSDU ends; one that never ends would hold its frames for good. So the
 * queues of all stations together hold at most a share of the pool, and at
 * that share a queue past the time limit is dropped (rtw_rx_defrag_expired()),
 * and a fragment the link's key vouches for may take the place of the oldest
 * queue that began with one it does not vouch for (rtw_rx_defrag_room(),
 * rtw_rx_defrag_victim()). Below the share nothing changes for anyone.
 */

/* the share of a pool of pool receive frames the defrag queues may hold */
#define RTW_RX_DEFRAG_SHARE(pool)	((pool) / 4)

/* whether a queue whose first fragment arrived ms milliseconds ago is past the limit: no fragment would join it */
static inline int rtw_rx_defrag_expired(u32 ms)
{
	return ms > RTW_RX_DEFRAG_TIMEOUT_MS;
}

/* whether parked frames on the queues fill the share */
static inline int rtw_rx_defrag_full(u32 parked, u32 share)
{
	return parked >= share;
}

enum rtw_rx_defrag_room {
	RTW_RX_DEFRAG_PARK,	/* there is room: the fragment waits */
	RTW_RX_DEFRAG_EVICT,	/* the oldest queue that began untrusted goes, then the fragment waits */
	RTW_RX_DEFRAG_REFUSE,	/* no room: the fragment is refused, and its MSDU with it */
};

/*
 * What a fragment that is to wait gets, with parked frames on the queues
 * (after the queues past the limit went), trusted: the link's key vouches
 * for it (rtw_rx_trust()), and untrusted_waits: a queue that began with a
 * fragment it does not vouch for waits. A queue that began trusted is never
 * given up for another fragment inside the limit, yet gets no room: while the
 * share is held, an MSDU in progress, trusted or not, is lost at a fragment
 * not its last; without a key every fragment is trusted and none is evicted.
 */
static inline enum rtw_rx_defrag_room rtw_rx_defrag_room(u32 parked, u32 share, int trusted, int untrusted_waits)
{
	if (!rtw_rx_defrag_full(parked, share))
		return RTW_RX_DEFRAG_PARK;
	if (trusted && untrusted_waits)
		return RTW_RX_DEFRAG_EVICT;
	return RTW_RX_DEFRAG_REFUSE;
}

/*
 * Walking the queues for the one to give up: whether a queue whose first
 * fragment arrived ms milliseconds ago, and which began trusted
 * (queued_trusted) or not, is the one to take, over the one taken so far
 * (have) whose first arrived have_ms ago. Only one that began untrusted,
 * and of those the oldest.
 */
static inline int rtw_rx_defrag_victim(int queued_trusted, u32 ms, int have, u32 have_ms)
{
	return !queued_trusted && (!have || ms > have_ms);
}

#endif /* __RTW_RX_DEFRAG_H__ */
