/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Monitor mode: which MPDUs of an A-MPDU get the bandwidth and the signal,
 * and the count of those that got none.
 *
 * The MAC hands a PHY status (signal, bandwidth) to the host with the first
 * MPDU of a PPDU only. The other MPDUs of the same A-MPDU come without one,
 * and nothing in the RX descriptor says which PPDU an MPDU belonged to. So a
 * frame gets the fields it measured itself, and a frame without a PHY status
 * of its own goes out without them and without an A-MPDU status (rtw88 and
 * ath9k report no signal for such a frame either).
 *
 * The rule still keeps what the first MPDU measured and knows the MPDUs
 * that follow with its transmitter, rate and scrambler seed: a match. A
 * match is a guess. When the first MPDU of the next PPDU does not
 * arrive (lost on the air, dropped by the MAC for its FCS, skipped by the
 * walk of a USB transfer), its MPDUs match the PPDU before them whenever the
 * sender used the same rate and seed again, and a sender can arrange that.
 * The fields and the A-MPDU reference of the first MPDU go to a match only
 * where the user asked for the guess (@reuse, the module parameter
 * rtw_mon_ampdu_reuse): then a capture shows signal and bandwidth on every
 * MPDU of an A-MPDU, and a transmitter can put another PPDU's values on its
 * frames.
 *
 * A match has no bound in time. The RX descriptor has a TSFL field, but on
 * this chip in monitor mode it holds one value for every frame (the TSF it
 * is latched from does not run; measured on hardware, and the driver reads
 * the field nowhere: rtl8814a_rx_fill_attrib()). Nothing else the path has
 * dates a frame on the air: the host's clock dates its delivery, which a USB
 * transfer and the receive tasklet put behind the air by a delay that varies
 * with the load. So the A-MPDUs before and after a lost first MPDU match when the
 * sender repeated rate and seed, however far apart they were, until another
 * frame ends the first: one more reason a match is a guess.
 *
 * An aggregated MPDU with a good FCS, without a PHY status of its own, that
 * is no match is an orphan: its A-MPDU's first MPDU did not reach this path
 * (lost on the air, dropped by the MAC for its FCS, skipped by the walk of a
 * USB transfer). It goes out without the fields whatever the user asked.
 * Orphans that follow each other with one transmitter, rate and seed are
 * taken for one A-MPDU, a run. The classes below are what ethtool -S counts
 * (rx_mon_ampdu_*): raw counts, every ratio is the reader's.
 *
 * The channel is no part of a match or a run. The chip names no channel
 * with a frame (the channel number of the PHY status reads 0), so a frame's
 * channel is the one the path was on when the frame's USB transfer completed
 * (rtw_mon_rx_ch()): a channel change (a hopping capture) that comes while
 * the transfer waits for its walk no longer moves its frames to the new
 * channel. What is left is a change between a frame's reception and the
 * completion of its transfer, so a first MPDU and an MPDU received with it
 * can still differ when their A-MPDU is split over two transfers. The MPDUs
 * of one PPDU share a channel: an A-MPDU keeps its first MPDU's, and a match
 * that takes the first MPDU's fields (@reuse) takes that channel too.
 *
 * The bytes of an MPDU with an FCS error (delivered where an interface asked
 * for those) prove nothing, but its RX descriptor still names its PPDU: rate
 * and seed. On the PPDU of the A-MPDU before it, it ends
 * neither that A-MPDU nor a run of orphans, whatever its address 2 says; on
 * another PPDU it ends both. A first MPDU with an FCS error opens its
 * A-MPDU (its PHY status is the PPDU's) with an address no MPDU has proven
 * yet: a match proves it, and until then a good MPDU of that PPDU with
 * another address, or none, is neither a match nor an orphan. So an A-MPDU
 * whose first MPDU arrived is never counted as one whose first MPDU did not.
 *
 * An adapter holds one state for each interface that can take its monitor
 * frames (enum rtw_mon_ampdu_if), each holding what that interface's capture
 * holds (rtw_mon_ampdu_step_all()). They have one writer, the monitor
 * delivery path (fill_radiotap_hdr()), one step per frame in the order of
 * delivery. A new monitor session starts them afresh (rtw_mon_ampdu_begin()).
 *
 * Like the RX parser headers this one uses no driver or kernel API, so that
 * tools/mon-ampdu-test compiles and runs what the module is built from.
 */
#ifndef __RTW_MON_AMPDU_H__
#define __RTW_MON_AMPDU_H__

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdbool.h>
#include "rxparse_host.h"
#endif

#define RTW_MON_AMPDU_CHAINS	4
#define RTW_MON_AMPDU_ALEN	6

/* what a PHY status says of a PPDU, as radiotap takes it */
struct rtw_mon_ampdu_phy {
	u8 bw;
	s8 signal;		/* dBm, combined over the chains */
	u8 chain_mask;		/* chains whose chain_signal is known */
	s8 chain_signal[RTW_MON_AMPDU_CHAINS];
};

/* one frame on its way to radiotap */
struct rtw_mon_ampdu_frame {
	u8 physt;		/* it has a PHY status of its own */
	u8 bw_known;		/* and the decode of that status gave a bandwidth */
	u8 paggr;		/* the RX descriptor calls it an MPDU of an A-MPDU */
	u8 crc_err;		/* its FCS is wrong (delivered because an interface asked) */
	const u8 *ta;		/* transmitter address, NULL if the frame has none */
	u8 ch;			/* the channel the path was on when the frame's USB transfer completed (rtw_mon_rx_ch()) */
	u8 rate;		/* RX descriptor rate code */
	u8 scrambler;		/* scrambler seed: one per PPDU */
	struct rtw_mon_ampdu_phy phy;	/* its own, when physt and bw_known */
};

/* the A-MPDU the frames before this one belonged to */
struct rtw_mon_ampdu {
	u8 valid;		/* phy and the key below are an A-MPDU's first MPDU's */
	u8 unproven;		/* with valid: that MPDU's FCS failed, and no match has proven its transmitter yet */
	u8 phy_known;		/* with valid: that MPDU's PHY status gave a bandwidth, and phy holds what it said */
	u8 orphan;		/* the key below is the last orphan's; never with valid */
	u8 ch;			/* the channel of the A-MPDU (its first MPDU's), or of the last orphan */
	u8 rate;		/* the key: rate, seed, transmitter */
	u8 scrambler;
	u8 ta[RTW_MON_AMPDU_ALEN];
	struct rtw_mon_ampdu_phy phy;
	u32 ref;		/* radiotap A-MPDU reference of that A-MPDU */
	u32 session;		/* the monitor session the state is of (rtw_mon_ampdu_begin()) */
};

/* what the frame's radiotap header gets */
struct rtw_mon_ampdu_out {
	u8 have_phy;		/* phy is known: the frame's own, or with reuse the first MPDU's it matches (where that one had them) */
	u8 in_ampdu;		/* ref is its A-MPDU's: a first MPDU, or with reuse a match */
	struct rtw_mon_ampdu_phy phy;	/* all zero unless have_phy */
	u32 ref;
	u8 ch;			/* the channel radiotap gives: the frame's own, or with reuse a match's A-MPDU's */
};

/* what became of the frame */
enum rtw_mon_ampdu_class {
	RTW_MON_AMPDU_OWN,	/* its own PHY status; it opens no A-MPDU */
	RTW_MON_AMPDU_HEAD,	/* its own PHY status, and it opens an A-MPDU */
	RTW_MON_AMPDU_HIT,	/* no PHY status, FCS good: it matches the A-MPDU before it */
	RTW_MON_AMPDU_HIT_BAD,	/* the same with an FCS error */
	RTW_MON_AMPDU_ORPHAN_NEW,	/* an orphan, the first of a run */
	RTW_MON_AMPDU_ORPHAN,	/* an orphan, a further one of the run */
	RTW_MON_AMPDU_NOBW,	/* a PHY status whose decode gave no bandwidth, and it opens no A-MPDU: no fields */
	RTW_MON_AMPDU_SINGLE,	/* not aggregated and without a PHY status: no fields */
	RTW_MON_AMPDU_NONE,	/* aggregated, FCS error, no PHY status, no match: no fields */
	RTW_MON_AMPDU_UNPROVEN,	/* aggregated, FCS good, no PHY status, of the PPDU of a first MPDU whose FCS failed, without its address: no fields */
	RTW_MON_AMPDU_HEAD_NOBW,	/* a PHY status whose decode gave no bandwidth, and it opens an A-MPDU: no fields */
};

/* the counters of ethtool -S, in the order of their rows (rtw_ethtool_stats.h) */
enum rtw_mon_ampdu_cnt {
	RTW_MON_AMPDU_CNT_HEAD,		/* rx_mon_ampdu_head */
	RTW_MON_AMPDU_CNT_HIT,		/* rx_mon_ampdu_hit */
	RTW_MON_AMPDU_CNT_ORPHAN,	/* rx_mon_ampdu_orphan */
	RTW_MON_AMPDU_CNT_ORPHAN_BURST,	/* rx_mon_ampdu_orphan_burst */
	RTW_MON_AMPDU_CNT_PHYST_NOBW,	/* rx_mon_physt_nobw (debug build) */
	RTW_MON_AMPDU_CNT_NOPHYST_SINGLE,	/* rx_mon_nophyst_single (debug build) */
	RTW_MON_AMPDU_CNT_NUM
};

/* the interfaces of an adapter that take its monitor frames, each with a state of its own */
enum rtw_mon_ampdu_if {
	RTW_MON_AMPDU_IF,	/* the adapter's own interface: ethtool -S counts what it takes */
	RTW_MON_AMPDU_VIF,	/* the monitor interface added to it */
	RTW_MON_AMPDU_IFS
};

/* the counters whose rows only a debug build has: a build without the rows does not move them */
#define RTW_MON_AMPDU_CNT_DEBUG	((1u << RTW_MON_AMPDU_CNT_PHYST_NOBW) | (1u << RTW_MON_AMPDU_CNT_NOPHYST_SINGLE))

static inline bool rtw_mon_ampdu_ta_eq(const u8 *a, const u8 *b)
{
	unsigned int i;

	for (i = 0; i < RTW_MON_AMPDU_ALEN; i++) {
		if (a[i] != b[i])
			return false;
	}
	return true;
}

/*
 * does @f carry the key @st holds? A frame without a transmitter address
 * carries none. The channel is no part of it (see the top of this file).
 */
static inline bool rtw_mon_ampdu_key_eq(const struct rtw_mon_ampdu *st, const struct rtw_mon_ampdu_frame *f)
{
	return f->ta && st->rate == f->rate &&
	       st->scrambler == f->scrambler && rtw_mon_ampdu_ta_eq(st->ta, f->ta);
}

/*
 * is @f of the PPDU the key @st holds names? What the RX descriptor says of
 * the PPDU: an FCS error in the MPDU's own bytes does not touch it.
 */
static inline bool rtw_mon_ampdu_ppdu_eq(const struct rtw_mon_ampdu *st, const struct rtw_mon_ampdu_frame *f)
{
	return f->rate == st->rate && f->scrambler == st->scrambler;
}

static inline void rtw_mon_ampdu_key_set(struct rtw_mon_ampdu *st, const struct rtw_mon_ampdu_frame *f)
{
	unsigned int i;

	st->ch = f->ch;
	st->rate = f->rate;
	st->scrambler = f->scrambler;
	if (f->ta) {
		for (i = 0; i < RTW_MON_AMPDU_ALEN; i++)
			st->ta[i] = f->ta[i];
	}
}

/*
 * rtw_mon_ampdu_begin - the state for a frame of monitor session @session
 * @st: the interface's state
 * @session: the session number, which every boundary of a session changes
 *
 * Call it before every step. A session (a mode change, down and up, a reset
 * of the driver's state) begins with no A-MPDU and no run of orphans: what
 * the last frames of the one before left is no proof of anything in it. The
 * A-MPDU reference goes on, so that no two A-MPDUs of a capture share one.
 */
static inline void rtw_mon_ampdu_begin(struct rtw_mon_ampdu *st, u32 session)
{
	if (st->session != session) {
		st->session = session;
		st->valid = 0;
		st->orphan = 0;
	}
}

/*
 * rtw_mon_ampdu_step - take one frame through the rule
 * @st: the interface's state
 * @f: the frame
 * @reuse: a match gets the fields of the first MPDU it matches
 * @out: gets what the frame's radiotap header takes from the rule
 *
 * Call it once for every frame the monitor path delivers, in order.
 */
static inline enum rtw_mon_ampdu_class
rtw_mon_ampdu_step(struct rtw_mon_ampdu *st, const struct rtw_mon_ampdu_frame *f, bool reuse,
		   struct rtw_mon_ampdu_out *out)
{
	enum rtw_mon_ampdu_class c;
	unsigned int i;

	out->have_phy = 0;
	out->in_ampdu = 0;
	out->ch = f->ch;
	out->phy.bw = 0;
	out->phy.signal = 0;
	out->phy.chain_mask = 0;
	for (i = 0; i < RTW_MON_AMPDU_CHAINS; i++)
		out->phy.chain_signal[i] = 0;

	if (f->physt) {
		/*
		 * The frame's own; an aggregated one with a transmitter opens an
		 * A-MPDU. One whose PHY status gave no bandwidth opens it all the
		 * same (its first MPDU arrived), and it and its matches go
		 * without the fields.
		 */
		if (f->bw_known) {
			out->have_phy = 1;
			out->phy = f->phy;
		}
		st->phy = out->phy;
		st->phy_known = out->have_phy;
		rtw_mon_ampdu_key_set(st, f);
		/*
		 * An FCS error may have damaged its transmitter address, or taken
		 * it (the frame control no longer names one). Its PHY status is
		 * still the PPDU's: it opens its A-MPDU, with an address a match
		 * has to prove, and none of the key before it.
		 */
		if (f->crc_err && !f->ta) {
			for (i = 0; i < RTW_MON_AMPDU_ALEN; i++)
				st->ta[i] = 0;
		}
		st->valid = f->paggr && (f->ta || f->crc_err);
		st->unproven = f->crc_err;
		st->orphan = 0;
		c = f->bw_known ? RTW_MON_AMPDU_OWN : RTW_MON_AMPDU_NOBW;
		if (st->valid) {
			st->ref++;
			out->in_ampdu = 1;
			c = f->bw_known ? RTW_MON_AMPDU_HEAD : RTW_MON_AMPDU_HEAD_NOBW;
		}
	} else if (!f->physt && f->paggr && st->valid && rtw_mon_ampdu_key_eq(st, f)) {
		/* a match: counted as one either way, given the fields only on request; it proves the address */
		st->unproven = 0;
		if (reuse) {
			out->have_phy = st->phy_known;
			out->in_ampdu = 1;
			out->phy = st->phy;
			out->ch = st->ch;
		}
		c = f->crc_err ? RTW_MON_AMPDU_HIT_BAD : RTW_MON_AMPDU_HIT;
	} else if (!f->physt && f->paggr && st->valid && rtw_mon_ampdu_ppdu_eq(st, f) && (f->crc_err || st->unproven)) {
		/*
		 * Of the PPDU of the A-MPDU before it, as its RX descriptor says,
		 * and no match only by bytes that prove nothing: its own (an FCS
		 * error), or the first MPDU's address (that one's FCS failed).
		 * It ends nothing, and it is no orphan: its first MPDU arrived.
		 */
		c = f->crc_err ? RTW_MON_AMPDU_NONE : RTW_MON_AMPDU_UNPROVEN;
	} else {
		/* a new PPDU, or a good MPDU of another transmitter: the A-MPDU before it has ended */
		st->valid = 0;
		if (!f->paggr) {
			st->orphan = 0;
			c = RTW_MON_AMPDU_SINGLE;
		} else if (f->crc_err) {
			/* its bytes prove nothing: no orphan; its descriptor ends a run of them where it names a new PPDU */
			if (!rtw_mon_ampdu_ppdu_eq(st, f))
				st->orphan = 0;
			c = RTW_MON_AMPDU_NONE;
		} else {
			c = (st->orphan && rtw_mon_ampdu_key_eq(st, f)) ? RTW_MON_AMPDU_ORPHAN : RTW_MON_AMPDU_ORPHAN_NEW;
			/* an orphan without a transmitter address is a run of its own */
			rtw_mon_ampdu_key_set(st, f);
			st->orphan = f->ta != NULL;
		}
	}
	out->ref = st->ref;
	return c;
}

/*
 * rtw_mon_ampdu_undelivered - the frame just stepped did not reach the interfaces
 * @st: the interface's state
 * @c: the class rtw_mon_ampdu_step() gave it
 *
 * Call it for a frame the path dropped after the step (no memory for its
 * radiotap header, the adapter stopping); such a frame is counted nowhere.
 * What it proved of the air stands: a new PPDU began. But the capture does
 * not hold it: the followers of a first MPDU that was dropped are orphans,
 * and a run of orphans whose first was dropped opens with the next one.
 */
static inline void rtw_mon_ampdu_undelivered(struct rtw_mon_ampdu *st, enum rtw_mon_ampdu_class c)
{
	if (c == RTW_MON_AMPDU_HEAD || c == RTW_MON_AMPDU_HEAD_NOBW)
		st->valid = 0;
	else if (c == RTW_MON_AMPDU_ORPHAN_NEW)
		st->orphan = 0;
}

/*
 * rtw_mon_ampdu_step_all - take one frame through the rule for each interface
 * @st: the adapter's states, RTW_MON_AMPDU_IFS of them (enum rtw_mon_ampdu_if)
 * @session: as for rtw_mon_ampdu_begin()
 * @f: the frame
 * @to: the interfaces that take the frame, bit n for interface n
 * @reuse: as for rtw_mon_ampdu_step()
 * @out: gets what each interface's radiotap header takes from the rule
 * @c: gets the class each interface's state gave the frame
 *
 * Call it once for every frame the monitor path delivers, in order. Every
 * state sees every frame and holds what its own interface's capture holds:
 * a frame an interface does not take (an FCS error it did not ask for, an
 * interface that is down or absent) is one dropped after the step for it
 * (rtw_mon_ampdu_undelivered()), whose PPDU still began on the air. So two
 * interfaces with different FCS flags each get the matches of the first
 * MPDUs they hold, and a vif that comes up or goes down needs no boundary:
 * it finds no A-MPDU it did not see begin. A first MPDU opens its A-MPDU on
 * every state alike (the step decides that from the frame alone), so an
 * A-MPDU has one reference whichever interfaces hold it, and the headers of
 * the interfaces differ only where their states do.
 */
static inline void rtw_mon_ampdu_step_all(struct rtw_mon_ampdu *st, u32 session, const struct rtw_mon_ampdu_frame *f,
					  unsigned int to, bool reuse, struct rtw_mon_ampdu_out *out, enum rtw_mon_ampdu_class *c)
{
	unsigned int i;

	for (i = 0; i < RTW_MON_AMPDU_IFS; i++) {
		rtw_mon_ampdu_begin(&st[i], session);
		c[i] = rtw_mon_ampdu_step(&st[i], f, reuse, &out[i]);
		if (!(to & (1u << i)))
			rtw_mon_ampdu_undelivered(&st[i], c[i]);
	}
}

/* do two interfaces get one radiotap header from the rule? */
static inline bool rtw_mon_ampdu_out_eq(const struct rtw_mon_ampdu_out *a, const struct rtw_mon_ampdu_out *b)
{
	unsigned int i;

	if (a->have_phy != b->have_phy || a->in_ampdu != b->in_ampdu || a->ref != b->ref || a->ch != b->ch ||
	    a->phy.bw != b->phy.bw || a->phy.signal != b->phy.signal || a->phy.chain_mask != b->phy.chain_mask)
		return false;
	for (i = 0; i < RTW_MON_AMPDU_CHAINS; i++) {
		if (a->phy.chain_signal[i] != b->phy.chain_signal[i])
			return false;
	}
	return true;
}

/* the counters a frame of class @c moves: bit n for enum rtw_mon_ampdu_cnt n */
static inline unsigned int rtw_mon_ampdu_counted(enum rtw_mon_ampdu_class c)
{
	switch (c) {
	case RTW_MON_AMPDU_HEAD:
		return 1u << RTW_MON_AMPDU_CNT_HEAD;
	case RTW_MON_AMPDU_HEAD_NOBW:
		return (1u << RTW_MON_AMPDU_CNT_HEAD) | (1u << RTW_MON_AMPDU_CNT_PHYST_NOBW);
	case RTW_MON_AMPDU_HIT:
		return 1u << RTW_MON_AMPDU_CNT_HIT;
	case RTW_MON_AMPDU_ORPHAN_NEW:
		return (1u << RTW_MON_AMPDU_CNT_ORPHAN) | (1u << RTW_MON_AMPDU_CNT_ORPHAN_BURST);
	case RTW_MON_AMPDU_ORPHAN:
		return 1u << RTW_MON_AMPDU_CNT_ORPHAN;
	case RTW_MON_AMPDU_NOBW:
		return 1u << RTW_MON_AMPDU_CNT_PHYST_NOBW;
	case RTW_MON_AMPDU_SINGLE:
		return 1u << RTW_MON_AMPDU_CNT_NOPHYST_SINGLE;
	default:
		return 0;
	}
}

/*
 * The channel a frame is described with (struct rtw_mon_ampdu_frame, ch):
 * @xfer_ch, the channel the path was on when the frame's USB transfer
 * completed, or 0 for a transfer nobody noted one for, and @now_ch, the one
 * it is on as the frame is delivered. The transfer's is the nearer to the
 * frame's reception; without one the frame gets the channel of its delivery.
 */
static inline u8 rtw_mon_rx_ch(u8 xfer_ch, u8 now_ch)
{
	return xfer_ch ? xfer_ch : now_ch;
}

/* Was the channel changed between the completion of the frame's transfer and its delivery? */
static inline bool rtw_mon_rx_ch_moved(u8 xfer_ch, u8 now_ch)
{
	return xfer_ch && xfer_ch != now_ch;
}

#endif /* __RTW_MON_AMPDU_H__ */
