/* SPDX-License-Identifier: GPL-2.0 */
/*
 * A monitor vif beside a station: what the vif receives, and what the
 * station still gets.
 *
 * The monitor vif (iw phy ... interface add ... type monitor) has no receiver
 * of its own. While the adapter's interface is in monitor mode it gets a
 * frame of each one that interface receives. While the interface is a
 * station, the MAC filters for the station: frames to other receivers,
 * control frames and the data of other BSSs never reach the host. So while a
 * vif is up beside a station the receive filter is opened (the overlay:
 * every unicast address, every control, management and data frame, data of
 * every BSS), the vif gets a copy of each frame that arrives, and the
 * station's own filter is applied in software, on the header of each frame,
 * before the station's receive path: that path gets exactly the frames the
 * MAC would have handed it without the vif, and a frame the overlay alone
 * let in never reaches it, so the station answers nothing it would not have
 * answered.
 *
 * What the overlay does not open:
 *   - frames with an FCS or ICV error: the receive filter of a station never
 *     takes them, and the vif's fcsfail flag asks for nothing here
 *     (rtw_mon_flags.h);
 *   - beacons and probe responses of other BSSs while the station is linked
 *     or linking: the MAC's BSSID check on them (RCR_CBSSID_BCN) stays, the
 *     station's TSF follows the beacons that pass it. Unlinked, the check is
 *     opened and the software filter keeps them from the station as the MAC
 *     did;
 *   - any other mode of the interface (AP, ad hoc, mesh): the vif only
 *     transmits there.
 *
 * When the overlay closes (the vif goes down or away, the interface leaves
 * station mode) the MAC's filter is the station's again, but frames it let
 * in before are still on their way up. For a short time after the close the
 * software filter stays on and drops what the station would not have got;
 * nothing is copied any more.
 *
 * The rules are in a header of their own so that the host test in
 * tools/mon-sniff-test compiles what the module is built from. It uses no
 * driver or kernel API beyond the frame parser's (rtw_rx_frame.h).
 */
#ifndef __RTW_MON_SNIFF_H__
#define __RTW_MON_SNIFF_H__

#ifndef __KERNEL__
#include <stdbool.h>
#endif
#include "rtw_rx_frame.h"

/*
 * The overlay's state (hal_data.mon_sniff). OPEN: the overlay is in the MAC.
 * The two checks are the station's own wish, whatever the overlay made of
 * it: the BSSID checks the receive filter would hold without the overlay,
 * which the software filter then applies.
 */
#define RTW_MON_SNIFF_OPEN	0x1
#define RTW_MON_SNIFF_DATA_CHK	0x2	/* data frames of the station's BSS only (RCR_CBSSID_DATA) */
#define RTW_MON_SNIFF_BCN_CHK	0x4	/* beacons and probe responses of its BSS only (RCR_CBSSID_BCN) */

/* what a monitor vif receives, by the mode of the adapter's interface */
enum rtw_mon_vif_rx {
	RTW_MON_VIF_RX_NONE,	/* nothing: it only transmits */
	RTW_MON_VIF_RX_STA,	/* beside a station: what the overlay opens */
	RTW_MON_VIF_RX_ALL,	/* monitor mode: every frame */
};

static inline enum rtw_mon_vif_rx rtw_mon_vif_rx_of(bool monitor, bool sta)
{
	if (monitor)
		return RTW_MON_VIF_RX_ALL;
	return sta ? RTW_MON_VIF_RX_STA : RTW_MON_VIF_RX_NONE;
}

/*
 * Is the overlay wanted? Only for a vif that is up (@vif_up) beside
 * interfaces that are all stations (@sta), none of them in monitor mode
 * (@monitor: the receive filter is open then, and the vif gets its frames
 * from that path), not in MP mode (@mp), and with the hardware up and the
 * station's filter in the MAC (@hw_ready).
 */
static inline bool rtw_mon_sniff_want(bool vif_up, bool sta, bool monitor, bool mp, bool hw_ready)
{
	return vif_up && sta && !monitor && !mp && hw_ready;
}

/*
 * May the overlay open the MAC's BSSID check on beacons? Never while a
 * station is linked (@ld) or linking (@lg), or while the TSF is being
 * updated from the beacons of its BSS (@tsf_periodic): the station's
 * timing rests on that check.
 */
static inline bool rtw_mon_sniff_bcn_open(unsigned int ld, unsigned int lg, bool tsf_periodic)
{
	return !ld && !lg && !tsf_periodic;
}

/* the state after the station's logic worked out the BSSID checks it wants (@data, @bcn) */
static inline unsigned int rtw_mon_sniff_chk(unsigned int flags, bool data, bool bcn)
{
	flags &= ~(unsigned int)(RTW_MON_SNIFF_DATA_CHK | RTW_MON_SNIFF_BCN_CHK);
	if (data)
		flags |= RTW_MON_SNIFF_DATA_CHK;
	if (bcn)
		flags |= RTW_MON_SNIFF_BCN_CHK;
	return flags;
}

/*
 * The time the software filter stays on after the overlay closed, as a
 * deadline in the units of @now (jiffies). Never 0: 0 says that nothing is
 * draining.
 */
static inline unsigned long rtw_mon_sniff_drain_until(unsigned long now, unsigned long span)
{
	return (now + span) | 1;
}

/* Is the deadline @until behind @now? Right across a wrap of the counter. */
static inline bool rtw_mon_sniff_drained(unsigned long now, unsigned long until)
{
	return (long)(now - until) > 0;
}

/* what the receive path does with a frame */
enum rtw_mon_sniff_rx {
	RTW_MON_SNIFF_RX_OFF,	/* no overlay: the frame goes on as it came */
	RTW_MON_SNIFF_RX_COPY,	/* overlay open: the vif gets a copy, the station what its filter takes */
	RTW_MON_SNIFF_RX_DRAIN,	/* just closed: the station gets what its filter takes, the vif nothing */
};

/*
 * @flags: the overlay's state. @draining: it closed and the deadline has
 * not passed. @monitor: the interface is in monitor (or MP) mode now, on
 * its way there or back: the monitor path hands every frame on and answers
 * none, so nothing is filtered or copied here.
 */
static inline enum rtw_mon_sniff_rx rtw_mon_sniff_rx_mode(unsigned int flags, bool draining, bool monitor)
{
	if (monitor)
		return RTW_MON_SNIFF_RX_OFF;
	if (flags & RTW_MON_SNIFF_OPEN)
		return RTW_MON_SNIFF_RX_COPY;
	return draining ? RTW_MON_SNIFF_RX_DRAIN : RTW_MON_SNIFF_RX_OFF;
}

/* the station whose filter is applied in software */
struct rtw_mon_sniff_sta {
	const u8 *mac;		/* its address */
	const u8 *bssid;	/* of the AP it is linked or linking to */
	bool link;		/* linked or linking */
	bool bmc_data;		/* it takes group-addressed data (adapter_allow_bmc_data_rx()) */
	u16 map0;		/* its own REG_RXFLTMAP0: management subtypes */
	u16 map1;		/* its own REG_RXFLTMAP1: control subtypes */
	unsigned int flags;	/* RTW_MON_SNIFF_*_CHK */
};

static inline bool rtw_mon_sniff_addr_eq(const u8 *a, const u8 *b)
{
	int i;

	for (i = 0; i < 6; i++) {
		if (a[i] != b[i])
			return false;
	}
	return true;
}

/*
 * Would the MAC have handed this frame of @len bytes to the station without
 * the overlay? Where the two could differ this errs toward "no": such a
 * frame goes to the vif only.
 *
 *   - a frame the parser does not take as whole (shorter than the header of
 *     its type, a version or type the driver does not handle): no. An ACK
 *     or a CTS is 10 bytes; nothing is read past what the parser found;
 *   - receiver address neither the station's nor a group address: no;
 *   - control: the subtypes of the station's REG_RXFLTMAP1;
 *   - management: the subtypes of its REG_RXFLTMAP0; a beacon or a probe
 *     response under the BSSID check only from the BSS the station is linked
 *     or linking to;
 *   - data: only while linked or linking, never with four addresses, under
 *     the BSSID check only of its BSS, and group-addressed only while the
 *     station takes that.
 */
static inline bool rtw_mon_sniff_sta_takes(const u8 *f, u32 len, const struct rtw_mon_sniff_sta *s)
{
	struct rtw_rx_hdr h;
	const u8 *bssid;
	bool group;

	if (rtw_rx_hdr_parse(f, len, &h) != RTW_RX_HDR_OK)
		return false;

	group = (f[4] & 0x01) != 0;
	if (!group && !rtw_mon_sniff_addr_eq(f + 4, s->mac))
		return false;

	switch (h.type) {
	case RTW_RX_FTYPE_CTRL:
		return ((s->map1 >> (h.stype >> 4)) & 1) != 0;

	case RTW_RX_FTYPE_MGMT:
		if (!((s->map0 >> (h.stype >> 4)) & 1))
			return false;
		/* beacon, probe response */
		if ((h.stype == 0x80 || h.stype == 0x50) && (s->flags & RTW_MON_SNIFF_BCN_CHK))
			return s->link && rtw_mon_sniff_addr_eq(f + 16, s->bssid);
		return true;

	default: /* data: the parser leaves no other type */
		if (!s->link || (h.to_ds && h.from_ds))
			return false;
		if (group && !s->bmc_data)
			return false;
		if (s->flags & RTW_MON_SNIFF_DATA_CHK) {
			bssid = rtw_rx_frame_bssid(f, len);
			return bssid && rtw_mon_sniff_addr_eq(bssid, s->bssid);
		}
		return true;
	}
}

#endif /* __RTW_MON_SNIFF_H__ */
