/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Walking what a management frame carries behind its fixed fields.
 *
 * The body of a beacon, a probe or an association frame is a run of
 * elements: an ID byte, a length byte, that many bytes. Vendor elements
 * (Wi-Fi Protected Setup, Wi-Fi Direct, Wi-Fi Display) carry a run of
 * attributes of their own, with a 16-bit length. Every one of these lengths
 * comes from the air.
 *
 * The walks here hand out an element or attribute only if all of it lies
 * inside the buffer they were given, and stop at the first one that does
 * not: nothing behind a broken length can be trusted to be where it says.
 * All arithmetic is 32 bit on lengths of at most 16, so nothing wraps and
 * every walk ends. Copies out take the size of the destination.
 *
 * Like the other RX parser headers this one uses no driver or kernel API,
 * so that tools/rx-parser-test can compile and exercise it in user space.
 */
#ifndef __RTW_RX_IE_H__
#define __RTW_RX_IE_H__

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/string.h>
#else
#include "rxparse_host.h"
#endif

struct rtw_ie_iter {
	const u8 *pos;
	u32 remain;
};

struct rtw_ie {
	const u8 *start;	/* the ID byte */
	const u8 *data;		/* len bytes */
	u8 id;
	u8 len;
};

static inline void rtw_ie_iter_init(struct rtw_ie_iter *it, const u8 *buf, u32 len)
{
	it->pos = buf;
	it->remain = buf ? len : 0;
}

/* the next element that lies wholly inside the buffer: 1, or 0 when there is none */
static inline int rtw_ie_next(struct rtw_ie_iter *it, struct rtw_ie *ie)
{
	u32 len;

	if (it->remain < 2)
		return 0;
	len = it->pos[1];
	if (len > it->remain - 2)
		return 0;

	ie->start = it->pos;
	ie->data = it->pos + 2;
	ie->id = it->pos[0];
	ie->len = (u8)len;
	it->pos += 2 + len;
	it->remain -= 2 + len;
	return 1;
}

/*
 * The first element with this ID whose body starts with the oui_len bytes
 * at oui (none asked for with oui NULL): 1 and *ie, or 0.
 */
static inline int rtw_ie_find(const u8 *buf, u32 len, u8 id, const u8 *oui, u32 oui_len, struct rtw_ie *ie)
{
	struct rtw_ie_iter it;

	rtw_ie_iter_init(&it, buf, len);
	while (rtw_ie_next(&it, ie)) {
		if (ie->id != id)
			continue;
		if (oui && (ie->len < oui_len || memcmp(ie->data, oui, oui_len)))
			continue;
		return 1;
	}
	return 0;
}

/*
 * 1 when a run of elements holds an RSN element or the WPA one (the vendor
 * element 00-50-F2 of type 1): the elements of a network with WPA or WPA2
 * selected, whatever they go on to say.
 */
#define RTW_EID_RSN		48
#define RTW_EID_VENDOR		221

static inline int rtw_ies_have_wpa(const u8 *buf, u32 len)
{
	static const u8 wpa_oui_type[4] = { 0x00, 0x50, 0xf2, 0x01 };
	struct rtw_ie ie;

	return rtw_ie_find(buf, len, RTW_EID_RSN, NULL, 0, &ie)
	       || rtw_ie_find(buf, len, RTW_EID_VENDOR, wpa_oui_type, sizeof(wpa_oui_type), &ie);
}

/*
 * 1 when a buffer of len bytes starts with a whole element: its ID and
 * length bytes and the body the length byte states. An element that was
 * saved as handed over is copied on by that length byte, which need not
 * agree with how much was saved.
 */
static inline int rtw_ie_whole(const u8 *buf, u32 len)
{
	return buf && len >= 2 && 2u + buf[1] <= len;
}

/*
 * 1 when a run of len bytes is whole elements end to end: none of them
 * states more bytes than are left, and nothing is left behind the last.
 */
static inline int rtw_ies_whole(const u8 *buf, u32 len)
{
	struct rtw_ie_iter it;
	struct rtw_ie ie;

	if (!buf)
		return len == 0;
	rtw_ie_iter_init(&it, buf, len);
	while (rtw_ie_next(&it, &ie))
		;
	return it.remain == 0;
}

/*
 * 1 when a body of len bytes starts with the n bytes at prefix: an OUI, or
 * an OUI with the type and subtype behind it. A vendor element need not be
 * as long as what it is compared with.
 */
static inline int rtw_ie_body_starts(const u8 *body, u32 len, const u8 *prefix, u32 n)
{
	return len >= n && !memcmp(body, prefix, n);
}

/*
 * The bytes of body an element of the joined AP's beacon must have for the
 * handler update_beacon_info() hands it to, which reads them without
 * asking: the primary channel and the byte with the secondary channel
 * offset and the width of an HT operation element (61), the one byte of an
 * operating mode notification (199). The other handlers look at the length
 * themselves.
 */
static inline u8 rtw_bcn_ie_min_len(u8 id)
{
	switch (id) {
	case 61:
		return 2;
	case 199:
		return 1;
	default:
		return 0;
	}
}

/*
 * The four EDCA parameter records of a WMM parameter element, as a station
 * takes them from its AP. rec: the 16 bytes behind the element's QoS info
 * and reserved byte; each record is the ACI/AIFSN byte, the ECWmin/ECWmax
 * byte and a TXOP limit of two bytes. The test of mac80211's
 * ieee80211_sta_wmm_params(): a record whose ECWmin is 0 or above its ECWmax
 * makes the set unusable, and so does a set that leaves an access category
 * without a record (two records name the same one). 1 when the set is
 * usable. An AIFSN below 2 does not make it unusable: it is used as 2
 * (rtw_wmm_aifsn()). The TXOP limit is taken as sent.
 */
static inline int rtw_wmm_edca_usable(const u8 *rec)
{
	unsigned int i, seen = 0;

	for (i = 0; i < 4; i++) {
		u8 ecw_min = rec[4 * i + 1] & 0x0f, ecw_max = rec[4 * i + 1] >> 4;

		if (ecw_min == 0 || ecw_min > ecw_max)
			return 0;
		seen |= 1u << ((rec[4 * i] >> 5) & 0x03);
	}
	return seen == 0x0f;
}

/*
 * The AIFSN a station uses for an EDCA record of its AP (aci_aifsn: the
 * record's first byte): the one sent, but at least 2, as mac80211 uses it.
 */
static inline u8 rtw_wmm_aifsn(u8 aci_aifsn)
{
	u8 aifsn = aci_aifsn & 0x0f;

	return aifsn < 2 ? 2 : aifsn;
}

/*
 * The AIFS in microseconds of an AIFSN, a slot time and a SIFS: a SIFS and
 * AIFSN slots after it. The EDCA register holds it in 8 bits, so a longer
 * one is the longest the register holds, 255, not what is left of it in 8
 * bits (the sum modulo 256, which can be shorter than any AIFS allowed).
 */
static inline u8 rtw_wmm_aifs_us(u8 aifsn, u8 slot, u8 sifs)
{
	u32 us = (u32)aifsn * slot + sifs;

	return us > 255 ? 255 : us;
}

/*
 * The width of a station's link while the link lasts.
 *
 * A join settles the link's channel, its width and, for a 40 MHz link, the
 * side its secondary channel is on (the offset). The AP may then run its BSS
 * 20 MHz wide for a while, and say so in the HT operation element of its
 * beacons, and go back to 40 MHz later. A station follows that both ways,
 * and never beyond what its join settled: narrower when the element says
 * 20 MHz, back to the association's width when the element names the
 * association's own pair of channels again.
 *
 * The numbers are the driver's (enum channel_width, HAL_PRIME_CHNL_OFFSET_*),
 * and the caller checks at build time that they are.
 */
#define RTW_HT_OP_MAX_LEN	22	/* the body of an HT operation element */
#define RTW_LINK_BW_20		0
#define RTW_LINK_BW_40		1
#define RTW_LINK_BW_80		2
#define RTW_LINK_OFFSET_NONE	0	/* no secondary channel */
#define RTW_LINK_OFFSET_LOWER	1	/* the primary channel is the lower one of the pair */
#define RTW_LINK_OFFSET_UPPER	2	/* the primary channel is the upper one */

#define RTW_BW_FOLLOW_KEEP	0	/* the link stays as it is */
#define RTW_BW_FOLLOW_NARROW	1	/* the link becomes 20 MHz wide, with no offset */
#define RTW_BW_FOLLOW_WIDEN	2	/* the link may go back to the association's width and offset */

/*
 * What the HT operation element of a beacon of the joined AP asks of the
 * link. body, len: the element's body, of which the primary channel and the
 * byte behind it are read. can40: this adapter may use 40 MHz on the link's
 * band. link_ch, link_bw: the link's channel and width now. assoc_ch,
 * assoc_bw, assoc_offset: what the join settled; a caller whose link has no
 * association to go back to (an ad hoc network) passes a width of 20 MHz.
 *
 * KEEP for an element that is not one (shorter than the two bytes, longer
 * than an HT operation element) and for a link 80 MHz wide or wider, whose
 * width the VHT elements say. An element counts as 40 MHz when it has the
 * width bit and names a secondary channel, and the adapter may use 40 MHz;
 * as 20 MHz otherwise. NARROW when it is narrower than the link. WIDEN only
 * for a link that is narrower than the element, was joined 40 MHz wide, is
 * still on the channel it was joined on, and only when the element names
 * that channel and the side the join's secondary channel is on: a link is
 * never made wider than it was joined, and never moved to another pair of
 * channels. A 40 MHz link whose AP names the other side stays as it is.
 */
static inline int rtw_sta_bw_follow(const u8 *body, u32 len, int can40, u8 link_ch, u8 link_bw,
				    u8 assoc_ch, u8 assoc_bw, u8 assoc_offset)
{
	u8 bw = RTW_LINK_BW_20, offset = RTW_LINK_OFFSET_NONE;

	if (len < 2 || len > RTW_HT_OP_MAX_LEN || link_bw >= RTW_LINK_BW_80)
		return RTW_BW_FOLLOW_KEEP;

	if ((body[1] & 0x04) && can40) {
		switch (body[1] & 0x03) {
		case 1:
			bw = RTW_LINK_BW_40;
			offset = RTW_LINK_OFFSET_LOWER;
			break;
		case 3:
			bw = RTW_LINK_BW_40;
			offset = RTW_LINK_OFFSET_UPPER;
			break;
		default:
			break;
		}
	}

	if (bw < link_bw)
		return RTW_BW_FOLLOW_NARROW;
	if (bw > link_bw && assoc_bw == RTW_LINK_BW_40 && link_ch == assoc_ch
	    && body[0] == assoc_ch && offset == assoc_offset)
		return RTW_BW_FOLLOW_WIDEN;
	return RTW_BW_FOLLOW_KEEP;
}

/*
 * Whether the step a WIDEN queued still has a link to widen when its turn
 * comes. asked: the last element looked at still asked for it (one that
 * says 20 MHz again takes the question back). linked_sta: this is still an
 * associated station with its AP's entry. link_ch, link_bw: the link now.
 * assoc_ch, assoc_bw: what the join settled. pair_in_plan: the channel set
 * in force has both channels of the association's pair, asked when the step
 * runs: the set may have changed since the join, and a change looks at the
 * width a link has then, which was 20 MHz.
 */
static inline int rtw_sta_bw_widen_due(int asked, int linked_sta, u8 link_ch, u8 link_bw,
				       u8 assoc_ch, u8 assoc_bw, int pair_in_plan)
{
	return asked && linked_sta && link_bw == RTW_LINK_BW_20 && assoc_bw == RTW_LINK_BW_40
	       && link_ch == assoc_ch && pair_in_plan;
}

/*
 * Whether a widened link has to tune the radio: the radio stands on the
 * link's channel, narrower than the link or as wide on the other side. A
 * radio that is away (a scan's channel, a remain-on-channel) is left alone,
 * its way back tunes the link's width; and nothing here ever tunes a radio
 * down.
 */
static inline int rtw_sta_bw_tune_due(u8 radio_ch, u8 radio_bw, u8 radio_offset, u8 ch, u8 bw, u8 offset)
{
	return radio_ch == ch && (radio_bw < bw || (radio_bw == bw && radio_offset != offset));
}

/*
 * Whether what the interfaces share carries a link of this channel, width
 * and offset. shared: how many interfaces share it (none: there is nothing
 * the radio could be tuned to for them all); shared_ch, shared_bw,
 * shared_offset: what they share. It carries the link when it is on the
 * link's channel, at least as wide, with the secondary channel on the link's
 * side. The radio is tuned to what is shared, by the step and on every way
 * back to the link's channel, so a link it does not carry is not widened.
 */
static inline int rtw_sta_bw_carried(int shared, u8 shared_ch, u8 shared_bw, u8 shared_offset, u8 ch, u8 bw, u8 offset)
{
	return shared && shared_ch == ch && shared_bw >= bw && shared_offset == offset;
}

/*
 * Beacon data as user space hands it over to start or change a BSS: the 12
 * bytes of timestamp, beacon interval and capability, then the elements.
 * 1 when it holds those 12 bytes, is no longer than max_len (what the
 * network it is staged in holds) and its SSID element, the first one, is no
 * longer than max_ssid; else 0. The lengths are user space's: nl80211 checks
 * that the elements are well formed, not how long each one is, and a legacy
 * caller that subtracts a header of its own can hand in a negative length.
 */
static inline int rtw_bcn_data_ok(const u8 *buf, int len, u32 max_len, u32 max_ssid)
{
	struct rtw_ie ie;

	if (len < 12 || (u32)len > max_len)
		return 0;
	if (rtw_ie_find(buf + 12, (u32)len - 12, 0, NULL, 0, &ie) && ie.len > max_ssid)
		return 0;
	return 1;
}

/*
 * An element put among the ones a beacon starts with, which stand in the
 * order of their IDs (SSID 0, supported rates 1, DS parameter set 3, CF
 * parameter set 4, TIM 5): in place of the first element with its ID, else
 * in front of the first one with a higher ID, else behind the last whole
 * element. Not every beacon carries all of them (one on 5 GHz need not have
 * a DS parameter set), so the place is found by walking the elements, not
 * by adding up the lengths of the ones expected in front. The bytes behind
 * the place move.
 *
 * ies holds len bytes of elements and has room for max; elem is the whole
 * element, its n bytes include the ID and length bytes. The new length of
 * the elements, or 0 when the result would not fit or elem is not exactly
 * one element: nothing is written then.
 */
static inline u32 rtw_bcn_ie_put(u8 *ies, u32 len, u32 max, const u8 *elem, u32 n)
{
	struct rtw_ie_iter it;
	struct rtw_ie ie;
	u32 off, old = 0;

	if (!ies || len > max || !rtw_ie_whole(elem, n) || 2u + elem[1] != n)
		return 0;

	if (rtw_ie_find(ies, len, elem[0], NULL, 0, &ie)) {
		off = (u32)(ie.start - ies);
		old = 2u + ie.len;
	} else {
		rtw_ie_iter_init(&it, ies, len);
		do {
			off = (u32)(it.pos - ies);
		} while (rtw_ie_next(&it, &ie) && ie.id < elem[0]);
	}
	if (len - old + n > max)
		return 0;

	memmove(ies + off + n, ies + off + old, len - off - old);
	memcpy(ies + off, elem, n);
	return len - old + n;
}

/*
 * The first element with this ID taken out of len bytes of elements: the
 * bytes behind it move up. The new length, which is len when there is no
 * such element.
 */
static inline u32 rtw_bcn_ie_del(u8 *ies, u32 len, u8 id)
{
	struct rtw_ie ie;
	u32 off, n;

	if (!rtw_ie_find(ies, len, id, NULL, 0, &ie))
		return len;

	off = (u32)(ie.start - ies);
	n = 2u + ie.len;
	memmove(ies + off, ies + off + n, len - off - n);
	return len - n;
}

/*
 * The TIM element the driver puts in a beacon it stages (rtw_set_tim_ie()):
 * its length when no station is asleep, the least it ever takes.
 */
#define RTW_BCN_TIM_MIN_LEN	6

/*
 * The room an element the driver adds to a beacon user space hands over may
 * take, for elements of len bytes at ies with room for max: max less what
 * the TIM the driver puts in afterwards needs on top of what the beacon has.
 * The TIM takes the place of one the beacon brings, else it adds
 * RTW_BCN_TIM_MIN_LEN bytes; an element added in that room leaves the TIM
 * room wherever it had room before.
 */
static inline u32 rtw_bcn_room_keep_tim(const u8 *ies, u32 len, u32 max)
{
	struct rtw_ie ie;
	u32 tim = RTW_BCN_TIM_MIN_LEN;

	if (rtw_ie_find(ies, len, 5, NULL, 0, &ie))
		tim = 2u + ie.len >= tim ? 0 : tim - (2u + ie.len);
	return max > tim ? max - tim : 0;
}

/*
 * Which elements a line about a beacon with no room for them was printed
 * for, on one adapter: one line per element per period. The period starts
 * with its first line.
 */
struct rtw_bcn_log {
	u32 since;		/* the tick the period started */
	u16 n;			/* the elements printed in it */
	u8 done[256 / 8];	/* which ones, by ID */
};

/*
 * 1 when the line for element id is due at tick now (periods of period
 * ticks, the counter may wrap): it counts as printed then. A zeroed state
 * prints the first line of every element. The state is a log filter only:
 * two callers that race on it print a line twice or not at all.
 */
static inline int rtw_bcn_log_due(struct rtw_bcn_log *l, u8 id, u32 now, u32 period)
{
	if (l->n && now - l->since >= period) {
		memset(l->done, 0, sizeof(l->done));
		l->n = 0;
	}
	if (l->done[id >> 3] & (1u << (id & 7)))
		return 0;
	if (!l->n++)
		l->since = now;
	l->done[id >> 3] |= (u8)(1u << (id & 7));
	return 1;
}


/* attributes inside a vendor element: how their header is laid out */
enum rtw_attr_kind {
	RTW_ATTR_WPS,	/* ID 2 bytes, length 2 bytes, both big endian */
	RTW_ATTR_P2P,	/* ID 1 byte, length 2 bytes little endian */
	RTW_ATTR_WFD,	/* ID 1 byte, length 2 bytes big endian */
};

struct rtw_attr {
	const u8 *start;	/* the attribute header */
	const u8 *data;		/* len bytes */
	u32 len;
	u32 total;		/* header and data */
	u16 id;
};

/* the next attribute that lies wholly inside the buffer: 1, or 0 when there is none */
static inline int rtw_attr_next(struct rtw_ie_iter *it, enum rtw_attr_kind kind, struct rtw_attr *a)
{
	u32 hdr = kind == RTW_ATTR_WPS ? 4 : 3, len;
	const u8 *p = it->pos;

	if (it->remain < hdr)
		return 0;
	switch (kind) {
	case RTW_ATTR_WPS:
		a->id = (u16)((p[0] << 8) | p[1]);
		len = ((u32)p[2] << 8) | p[3];
		break;
	case RTW_ATTR_P2P:
		a->id = p[0];
		len = p[1] | ((u32)p[2] << 8);
		break;
	default:
		a->id = p[0];
		len = ((u32)p[1] << 8) | p[2];
		break;
	}
	if (len > it->remain - hdr)
		return 0;

	a->start = p;
	a->data = p + hdr;
	a->len = len;
	a->total = hdr + len;
	it->pos += hdr + len;
	it->remain -= hdr + len;
	return 1;
}

/* the first attribute with this ID: 1 and *a, or 0 */
static inline int rtw_attr_find(const u8 *buf, u32 len, enum rtw_attr_kind kind, u16 id, struct rtw_attr *a)
{
	struct rtw_ie_iter it;

	rtw_ie_iter_init(&it, buf, len);
	while (rtw_attr_next(&it, kind, a))
		if (a->id == id)
			return 1;
	return 0;
}

/*
 * The first byte of an attribute's content, or absent when there is no
 * attribute or it is empty: a status, an intent, a flags byte. The getters
 * hand out a content pointer for an attribute of length 0 too; it then
 * points at whatever follows the attribute, or at the end of the frame.
 */
static inline int rtw_attr_u8(const u8 *data, u32 len, int absent)
{
	return data && len >= 1 ? data[0] : absent;
}

/*
 * A WPS element with bits of its Config Methods cleared, in a copy: dst
 * (dst_size bytes of room) gets the ie_len bytes of the element at ie, and in
 * the copy the two content bytes at cm lose the bits of clear (big endian, as
 * the attribute holds them). cm and cm_len are what the content getter
 * returned for that attribute of this element. Only an attribute of exactly
 * two bytes that lies inside the element is edited, and then the answer is 1;
 * otherwise it is 0 and dst is not written, so the caller hands on the element
 * as it is. The element at ie is never written: it is the caller's.
 */
static inline int rtw_wps_ie_copy_clear_cm(u8 *dst, u32 dst_size, const u8 *ie, u32 ie_len,
					   const u8 *cm, u32 cm_len, u16 clear)
{
	u32 off;

	if (!cm || cm_len != 2 || ie_len < 2 || ie_len > dst_size)
		return 0;
	if (cm < ie || (u32)(cm - ie) > ie_len - 2)
		return 0;
	off = (u32)(cm - ie);
	memcpy(dst, ie, ie_len);
	dst[off] &= ~(u8)(clear >> 8);
	dst[off + 1] &= ~(u8)clear;
	return 1;
}

/*
 * The content of a Wi-Fi Direct Notice of Absence attribute: an index, a
 * byte with the CTWindow and the opportunistic power save bit, then
 * descriptors of 13 bytes (count, duration, interval, start time).
 */
#define RTW_P2P_NOA_FIXED	2
#define RTW_P2P_NOA_DESC	13

struct rtw_p2p_noa {
	const u8 *desc;		/* descs descriptors of RTW_P2P_NOA_DESC bytes */
	u32 descs;
	u8 index;
	u8 ctwindow_oppps;
};

/*
 * 1 and *noa when the attribute holds its two fixed bytes, else 0. The
 * descriptors are handed out only when what follows the fixed bytes is a
 * whole number of them, and at most max_descs of them.
 */
static inline int rtw_p2p_noa_parse(const u8 *data, u32 len, u32 max_descs, struct rtw_p2p_noa *noa)
{
	u32 n;

	if (!data || len < RTW_P2P_NOA_FIXED)
		return 0;

	noa->index = data[0];
	noa->ctwindow_oppps = data[1];
	noa->desc = data + RTW_P2P_NOA_FIXED;
	n = (len - RTW_P2P_NOA_FIXED) / RTW_P2P_NOA_DESC;
	if ((len - RTW_P2P_NOA_FIXED) % RTW_P2P_NOA_DESC)
		n = 0;
	noa->descs = n < max_descs ? n : max_descs;
	return 1;
}

/*
 * What a beacon of the joined BSS does to a station's P2P absence schedule
 * (process_p2p_ps_ie()): FOLLOW stores the Notice of Absence it carries and
 * applies it, STOP turns the running schedule off, NONE leaves it as it is.
 * client: the interface has the P2P client role; group: the link is a P2P
 * group one; p2p_ie: the beacon has a P2P element; noa: one of its P2P
 * elements holds a Notice of Absence that parsed; running: a schedule is on.
 *
 * Only a P2P client of its group owner follows the owner's schedule, and
 * the role alone does not say so: every station connect takes the client
 * role once P2P was used on the interface, whatever network it joins. Any
 * other beacon turns a running schedule off: one without a P2P element (an
 * ordinary network's beacons carry none, so no honest beacon of one would
 * ever clear it), one whose P2P element holds no Notice of Absence, and
 * every beacon a station that is not a group client receives.
 */
enum rtw_p2p_ps_bcn {
	RTW_P2P_PS_BCN_NONE,
	RTW_P2P_PS_BCN_FOLLOW,
	RTW_P2P_PS_BCN_STOP,
};

static inline enum rtw_p2p_ps_bcn rtw_p2p_ps_beacon(int client, int group, int p2p_ie, int noa,
						      int running)
{
	if (client && group && p2p_ie && noa)
		return RTW_P2P_PS_BCN_FOLLOW;
	return running ? RTW_P2P_PS_BCN_STOP : RTW_P2P_PS_BCN_NONE;
}

/*
 * How many of the secondary device types a Wi-Fi Direct peer listed (8
 * bytes each) a list of room bytes keeps: the count that goes with the
 * list, whatever count the peer sent.
 */
static inline u32 rtw_p2p_sec_types_kept(u32 listed, u32 room)
{
	return listed < room / 8 ? listed : room / 8;
}

/*
 * One client descriptor of a Wi-Fi Direct Group Info attribute, as a group
 * owner lists its clients in a probe response: a length byte, the device
 * and interface addresses, the device capability, the config methods, the
 * primary device type, the count of secondary device types and the types,
 * then the device name as a WPS attribute (ID 0x1011) when there is one.
 */
struct rtw_p2p_client_desc {
	const u8 *dev_addr;		/* 6 bytes */
	const u8 *if_addr;		/* 6 bytes */
	const u8 *pri_dev_type;		/* 8 bytes */
	const u8 *sec_dev_types;	/* num_sec times 8 bytes */
	const u8 *name;			/* name_len bytes */
	u16 config_methods;
	u16 name_len;
	u8 dev_cap;
	u8 num_sec;
};

#define RTW_P2P_CLIENT_DESC_FIXED	25	/* all of the above but the types and the name */

static inline u32 rtw_p2p_client_desc_len(const struct rtw_p2p_client_desc *c)
{
	return RTW_P2P_CLIENT_DESC_FIXED + 8u * c->num_sec + (c->name_len ? 4u + c->name_len : 0);
}

/*
 * Write the descriptor to dst, which has room bytes: the bytes written, or
 * 0 and nothing written when it does not fit there or its length does not
 * fit the length byte.
 */
static inline u32 rtw_p2p_put_client_desc(u8 *dst, u32 room, const struct rtw_p2p_client_desc *c)
{
	u32 n = rtw_p2p_client_desc_len(c);
	u8 *p = dst;

	if (n > room || n - 1 > 255)
		return 0;

	*p++ = (u8)(n - 1);
	memcpy(p, c->dev_addr, 6);
	p += 6;
	memcpy(p, c->if_addr, 6);
	p += 6;
	*p++ = c->dev_cap;
	*p++ = (u8)(c->config_methods >> 8);
	*p++ = (u8)c->config_methods;
	memcpy(p, c->pri_dev_type, 8);
	p += 8;
	*p++ = c->num_sec;
	if (c->num_sec) {
		memcpy(p, c->sec_dev_types, 8u * c->num_sec);
		p += 8u * c->num_sec;
	}
	if (c->name_len) {
		*p++ = 0x10;
		*p++ = 0x11;
		*p++ = (u8)(c->name_len >> 8);
		*p++ = (u8)c->name_len;
		memcpy(p, c->name, c->name_len);
	}
	return n;
}

/*
 * Copy n bytes of an element or attribute to a destination of dst_size
 * bytes: 1 when they fit, 0 and nothing written when they do not.
 * RTW_IE_DST_UNKNOWN stands for a destination whose size the caller cannot
 * tell (a pointer handed down to it): the copy is then as unchecked as the
 * caller's own knowledge.
 */
#define RTW_IE_DST_UNKNOWN	((size_t)-1)

static inline int rtw_ie_copy_out(u8 *dst, size_t dst_size, const u8 *src, u32 n)
{
	if (n > dst_size)
		return 0;
	memcpy(dst, src, n);
	return 1;
}

/*
 * The room a frame being built has left: the bytes from pframe up to end,
 * 0 when pframe is not before end.
 */
static inline u32 rtw_frame_room(const u8 *pframe, const u8 *end)
{
	return pframe < end ? (u32)(end - pframe) : 0;
}

/*
 * Put the n bytes at src (an element, whole) at *pframe of a frame that must
 * not be written at or past end: *pframe moves behind them and n is
 * returned when they fit; 0 and nothing written, *pframe where it was, when
 * they do not, or n is 0. A block that does not fit does not keep a later,
 * smaller one out: the caller goes on with the next.
 */
static inline u32 rtw_ie_put_room(u8 **pframe, const u8 *end, const u8 *src, u32 n)
{
	if (!n || n > rtw_frame_room(*pframe, end))
		return 0;
	memcpy(*pframe, src, n);
	*pframe += n;
	return n;
}

/*
 * The third frame of a shared-key authentication answers the challenge the
 * second one sent only if it came under WEP and decrypted with a key this
 * side holds (decrypted: the Privacy bit was set and the ICV checked out),
 * and carries the challenge element with exactly the chg_len bytes sent.
 * body: what follows the 802.11 header, len bytes: the IV, the algorithm,
 * sequence and status, the elements, the ICV. The ICV is not an element.
 */
#define RTW_AUTH_WEP_IV_LEN	4
#define RTW_AUTH_FIXED_LEN	6	/* algorithm, sequence, status */
#define RTW_AUTH_WEP_ICV_LEN	4
#define RTW_EID_CHALLENGE	16

static inline int rtw_auth_challenge_answered(int decrypted, const u8 *body, u32 len,
					      const u8 *chg, u32 chg_len)
{
	struct rtw_ie ie;

	if (!decrypted || len < RTW_AUTH_WEP_IV_LEN + RTW_AUTH_FIXED_LEN + RTW_AUTH_WEP_ICV_LEN)
		return 0;
	if (!rtw_ie_find(body + RTW_AUTH_WEP_IV_LEN + RTW_AUTH_FIXED_LEN,
			 len - RTW_AUTH_WEP_IV_LEN - RTW_AUTH_FIXED_LEN - RTW_AUTH_WEP_ICV_LEN,
			 RTW_EID_CHALLENGE, NULL, 0, &ie))
		return 0;
	return ie.len == chg_len && memcmp(ie.data, chg, chg_len) == 0;
}

/*
 * An SAE join authenticates in user space (an external authentication): the
 * driver asks for it, hands the SAE frames both ways and is told the outcome
 * as a status. nl80211 has the driver go on to associate once that status
 * is a success, and nothing else is waited for. User space may set the
 * PMKSA it derived afterwards or not at all (a supplicant built without a
 * PMKSA cache never does), and the association request that follows an SAE
 * authentication does not carry its PMKID either way.
 *
 * sae_join: the join asked user space for this external authentication (not
 * the connect's auth type: a join with a PMKSA for the BSS authenticates
 * with Open System by itself and asks for none). status: the status user
 * space reported for the external authentication, not used yet (all 16
 * bits of it). linking: a join is running. auth_stage: that join is in its
 * authentication stage.
 */
static inline int rtw_sae_assoc_due(int sae_join, u16 status, int linking, int auth_stage)
{
	return sae_join && status == 0 && linking && auth_stage;
}

/*
 * User space reports the status of an external authentication with the
 * BSSID of the request it answers: the one the driver named when it asked.
 * A status that names another BSSID answers an earlier request, of a join
 * that has ended since (it timed out while user space was still at it). It
 * says nothing about the join that runs now, for which no authentication
 * was made, and must not move it. Asked where the status arrives and again
 * where it is acted on, on the command thread: a join to another BSS may
 * have started in between.
 */
static inline int rtw_sae_status_for_request(const u8 *status_bssid, const u8 *request_bssid)
{
	return memcmp(status_bssid, request_bssid, 6) == 0;
}

/*
 * The other outcome: user space reports a status that is no success (a
 * wrong password, a commit the AP refused). nl80211 has the driver end the
 * connect then. The join is over at once, with that status as its result,
 * and does not sit in its authentication stage until the join timer gives
 * up on it. Same inputs as rtw_sae_assoc_due(); the two never both hold.
 */
static inline int rtw_sae_join_failed(int sae_join, u16 status, int linking, int auth_stage)
{
	return sae_join && status != 0 && linking && auth_stage;
}

/*
 * The elements of a connect request that go into the association request
 * as user space wrote them, because the driver builds none of their kind:
 * the RSN extension element (it announces SAE hash-to-element, and the AP
 * compares it with the one in message 2 of the 4-way handshake) and the
 * Diffie-Hellman parameter of OWE (without it there is no OWE). Copies
 * them to dst in the order found and returns their length, or -1 and an
 * unspecified dst when they do not fit in dst_size.
 */
#define RTW_EID_RSNX			244
#define RTW_EID_EXTENSION		255
#define RTW_EID_EXT_OWE_DH_PARAM	32
/*
 * Room for an RSN extension element and the public key of the largest
 * curve (P-521: 71 bytes as an element), and small enough that the
 * association request stays inside its transmit buffer whatever else the
 * request carries.
 */
#define RTW_ASSOC_REQ_USER_IE_MAX	128

static inline int rtw_ie_is_assoc_req_user_ie(const struct rtw_ie *ie)
{
	if (ie->id == RTW_EID_RSNX)
		return 1;
	return ie->id == RTW_EID_EXTENSION && ie->len >= 1 && ie->data[0] == RTW_EID_EXT_OWE_DH_PARAM;
}

static inline int rtw_assoc_req_user_ies(const u8 *ies, u32 len, u8 *dst, size_t dst_size)
{
	struct rtw_ie_iter it;
	struct rtw_ie ie;
	size_t n = 0;

	rtw_ie_iter_init(&it, ies, len);
	while (rtw_ie_next(&it, &ie)) {
		if (!rtw_ie_is_assoc_req_user_ie(&ie))
			continue;
		if (!rtw_ie_copy_out(dst + n, dst_size - n, ie.start, 2 + (u32)ie.len))
			return -1;
		n += 2 + (size_t)ie.len;
	}
	return (int)n;
}

#endif /* __RTW_RX_IE_H__ */
