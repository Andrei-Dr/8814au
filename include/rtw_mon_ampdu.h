/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Monitor mode: which MPDUs of an A-MPDU get the bandwidth and the signal,
 * and the count of those that got none.
 *
 * The MAC hands a PHY status (signal, bandwidth) to the host with the first
 * MPDU of a PPDU only. The other MPDUs of the same A-MPDU come without one.
 * The rule keeps what the first one measured and gives it to an MPDU that
 * follows only if transmitter, channel, rate and the PPDU's scrambler seed
 * all match, so that the rest of an A-MPDU whose first MPDU was lost does
 * not take the fields of the A-MPDU before it. A frame that neither has a
 * PHY status nor matches goes out without these fields.
 *
 * An aggregated MPDU with a good FCS that goes out without them is an
 * orphan: its A-MPDU's first MPDU did not reach this path (lost on the air,
 * dropped by the MAC for its FCS, skipped by the walk of a USB transfer).
 * Orphans that follow each other with one transmitter, channel, rate and
 * seed are taken for one A-MPDU, a run. The classes below are what ethtool
 * -S counts (rx_mon_ampdu_*): raw counts, every ratio is the reader's.
 *
 * The state is per interface and has one writer, the monitor delivery path
 * (fill_radiotap_hdr()), one step per frame in the order of delivery.
 *
 * Like the RX parser headers this one uses no driver or kernel API, so that
 * tools/mon-ampdu-test compiles and runs what the module is built from.
 */
#ifndef __RTW_MON_AMPDU_H__
#define __RTW_MON_AMPDU_H__

#ifdef __KERNEL__
#include <linux/types.h>
#else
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
	u8 ch;			/* the channel it was received on */
	u8 rate;		/* RX descriptor rate code */
	u8 scrambler;		/* scrambler seed: one per PPDU */
	struct rtw_mon_ampdu_phy phy;	/* its own, when physt and bw_known */
};

/* the A-MPDU the frames before this one belonged to */
struct rtw_mon_ampdu {
	u8 valid;		/* phy and the key below are an A-MPDU's first MPDU's */
	u8 orphan;		/* the key below is the last orphan's; never with valid */
	u8 ch;			/* the key: channel, rate, seed, transmitter */
	u8 rate;
	u8 scrambler;
	u8 ta[RTW_MON_AMPDU_ALEN];
	struct rtw_mon_ampdu_phy phy;
	u32 ref;		/* radiotap A-MPDU reference of that A-MPDU */
};

/* what the frame's radiotap header gets */
struct rtw_mon_ampdu_out {
	u8 have_phy;		/* phy is known: the frame's own, or its A-MPDU's */
	u8 in_ampdu;		/* MPDU of an A-MPDU whose first MPDU was seen */
	struct rtw_mon_ampdu_phy phy;	/* all zero unless have_phy */
	u32 ref;
};

/* what became of the frame */
enum rtw_mon_ampdu_class {
	RTW_MON_AMPDU_OWN,	/* its own PHY status; it opens no A-MPDU */
	RTW_MON_AMPDU_HEAD,	/* its own PHY status, and it opens an A-MPDU */
	RTW_MON_AMPDU_HIT,	/* no PHY status, FCS good: it takes the one of its A-MPDU */
	RTW_MON_AMPDU_HIT_BAD,	/* the same with an FCS error */
	RTW_MON_AMPDU_ORPHAN_NEW,	/* an orphan, the first of a run */
	RTW_MON_AMPDU_ORPHAN,	/* an orphan, a further one of the run */
	RTW_MON_AMPDU_NOBW,	/* a PHY status whose decode gave no bandwidth: no fields */
	RTW_MON_AMPDU_SINGLE,	/* not aggregated and without a PHY status: no fields */
	RTW_MON_AMPDU_NONE,	/* aggregated, FCS error, no PHY status, no match: no fields */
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

static inline bool rtw_mon_ampdu_ta_eq(const u8 *a, const u8 *b)
{
	unsigned int i;

	for (i = 0; i < RTW_MON_AMPDU_ALEN; i++) {
		if (a[i] != b[i])
			return false;
	}
	return true;
}

/* does @f carry the key @st holds? A frame without a transmitter address carries none. */
static inline bool rtw_mon_ampdu_key_eq(const struct rtw_mon_ampdu *st, const struct rtw_mon_ampdu_frame *f)
{
	return f->ta && st->ch == f->ch && st->rate == f->rate &&
	       st->scrambler == f->scrambler && rtw_mon_ampdu_ta_eq(st->ta, f->ta);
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
 * rtw_mon_ampdu_step - take one frame through the rule
 * @st: the interface's state
 * @f: the frame
 * @out: gets what the frame's radiotap header takes from the rule
 *
 * Call it once for every frame the monitor path delivers, in order.
 */
static inline enum rtw_mon_ampdu_class
rtw_mon_ampdu_step(struct rtw_mon_ampdu *st, const struct rtw_mon_ampdu_frame *f, struct rtw_mon_ampdu_out *out)
{
	enum rtw_mon_ampdu_class c;
	unsigned int i;

	out->have_phy = 0;
	out->in_ampdu = 0;
	out->phy.bw = 0;
	out->phy.signal = 0;
	out->phy.chain_mask = 0;
	for (i = 0; i < RTW_MON_AMPDU_CHAINS; i++)
		out->phy.chain_signal[i] = 0;

	if (f->physt && f->bw_known) {
		/* the frame's own; an aggregated one with a transmitter opens an A-MPDU */
		out->have_phy = 1;
		out->phy = f->phy;
		st->phy = f->phy;
		rtw_mon_ampdu_key_set(st, f);
		st->valid = f->paggr && f->ta;
		st->orphan = 0;
		c = RTW_MON_AMPDU_OWN;
		if (st->valid) {
			st->ref++;
			out->in_ampdu = 1;
			c = RTW_MON_AMPDU_HEAD;
		}
	} else if (!f->physt && f->paggr && st->valid && rtw_mon_ampdu_key_eq(st, f)) {
		out->have_phy = 1;
		out->in_ampdu = 1;
		out->phy = st->phy;
		c = f->crc_err ? RTW_MON_AMPDU_HIT_BAD : RTW_MON_AMPDU_HIT;
	} else {
		/* whatever this frame is, the A-MPDU before it has ended */
		st->valid = 0;
		if (f->physt) {
			st->orphan = 0;
			c = RTW_MON_AMPDU_NOBW;
		} else if (!f->paggr) {
			st->orphan = 0;
			c = RTW_MON_AMPDU_SINGLE;
		} else if (f->crc_err) {
			/* its bytes prove nothing: no orphan, and no end of a run of them */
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

/* the counters a frame of class @c moves: bit n for enum rtw_mon_ampdu_cnt n */
static inline unsigned int rtw_mon_ampdu_counted(enum rtw_mon_ampdu_class c)
{
	switch (c) {
	case RTW_MON_AMPDU_HEAD:
		return 1u << RTW_MON_AMPDU_CNT_HEAD;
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

#endif /* __RTW_MON_AMPDU_H__ */
