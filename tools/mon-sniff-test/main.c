// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of what a monitor vif receives beside a station, and of what the
 * station still gets. It compiles the header the module is built from
 * (include/rtw_mon_sniff.h) and runs its rules over their inputs.
 *
 * What it holds:
 *   - a vif receives every frame beside an interface in monitor mode, what
 *     the opened receive filter lets in beside a station, and nothing beside
 *     an AP or any other mode;
 *   - the receive filter is opened only for a vif that is up, beside
 *     stations only, with no interface in monitor mode, not in MP mode, and
 *     with the hardware up;
 *   - the MAC's BSSID check on beacons is opened only while no station is
 *     linked or linking and no TSF update is under way;
 *   - the software filter hands the station what the MAC would have handed
 *     it: frames to it or to a group address, the control and management
 *     subtypes of its own filter maps, beacons and probe responses of its
 *     own BSS under the BSSID check, data of its own BSS while linked or
 *     linking, group data only while it takes that; never a frame to
 *     another receiver, a four-address frame, or a frame shorter than its
 *     header (an ACK of 10 bytes is read as 10 bytes: every frame here lies
 *     in a buffer of exactly its length, under ASan);
 *   - after the overlay closes, the software filter stays on until a
 *     deadline, hands the vif nothing, and the deadline is right across a
 *     wrap of the tick counter and is never the value that means "none";
 *   - in monitor mode nothing is filtered or copied here, whatever the state.
 */
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rtw_mon_sniff.h"

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

static const u8 me[6] = { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const u8 ap[6] = { 0x00, 0xaa, 0xbb, 0xcc, 0xdd, 0x01 };
static const u8 ap2[6] = { 0x00, 0xaa, 0xbb, 0xcc, 0xdd, 0x02 };	/* another BSS */
static const u8 peer[6] = { 0x00, 0x66, 0x77, 0x88, 0x99, 0x0a };	/* another station */
static const u8 bc[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static const u8 mc[6] = { 0x01, 0x00, 0x5e, 0x00, 0x00, 0xfb };

#define CHK_BOTH (RTW_MON_SNIFF_DATA_CHK | RTW_MON_SNIFF_BCN_CHK)

/* a station linked to ap, with the filter maps a station has */
static struct rtw_mon_sniff_sta linked(void)
{
	struct rtw_mon_sniff_sta s = {
		.mac = me, .bssid = ap, .link = true, .bmc_data = true,
		.map0 = 0xffff, .map1 = 1u << 10 /* PS-Poll */, .flags = RTW_MON_SNIFF_OPEN | CHK_BOTH,
	};

	return s;
}

/*
 * The verdict on a frame of @len bytes: frame control @fc0, @fc1, then up to
 * four addresses (NULL: zeros), the rest zero. The frame lies in a buffer of
 * exactly @len bytes, so a read past it is ASan's to report.
 */
static bool takes(const struct rtw_mon_sniff_sta *s, u8 fc0, u8 fc1, const u8 *a1, const u8 *a2,
		  const u8 *a3, u32 len)
{
	u8 full[64] = { 0 };
	u8 *f;
	bool r;

	full[0] = fc0;
	full[1] = fc1;
	if (a1)
		memcpy(full + 4, a1, 6);
	if (a2)
		memcpy(full + 10, a2, 6);
	if (a3)
		memcpy(full + 16, a3, 6);
	if (len > sizeof(full))
		abort();
	f = malloc(len ? len : 1);
	if (!f)
		abort();
	memcpy(f, full, len);
	r = rtw_mon_sniff_sta_takes(f, len, s);
	free(f);
	return r;
}

#define FC_ASSOC_REQ	0x00
#define FC_PROBE_REQ	0x40
#define FC_PROBE_RSP	0x50
#define FC_BEACON	0x80
#define FC_DEAUTH	0xc0
#define FC_ACTION	0xd0
#define FC_BAR		0x84
#define FC_BA		0x94
#define FC_PSPOLL	0xa4
#define FC_RTS		0xb4
#define FC_CTS		0xc4
#define FC_ACK		0xd4
#define FC_DATA		0x08
#define FC_QOS_DATA	0x88
#define FC_NULL		0x48
#define TODS		0x01
#define FROMDS		0x02
#define PROT		0x40

static void test_vif_rx(void)
{
	CHECK(rtw_mon_vif_rx_of(true, false) == RTW_MON_VIF_RX_ALL, "monitor mode: every frame");
	CHECK(rtw_mon_vif_rx_of(true, true) == RTW_MON_VIF_RX_ALL, "monitor mode wins");
	CHECK(rtw_mon_vif_rx_of(false, true) == RTW_MON_VIF_RX_STA, "beside a station");
	CHECK(rtw_mon_vif_rx_of(false, false) == RTW_MON_VIF_RX_NONE, "beside an AP: nothing");
}

static void test_want(void)
{
	unsigned int v;
	int wanted = 0;

	/* vif_up, sta, monitor, mp, hw_ready */
	CHECK(rtw_mon_sniff_want(true, true, false, false, true), "a vif up beside a station");
	CHECK(!rtw_mon_sniff_want(false, true, false, false, true), "no vif, or one that is down");
	CHECK(!rtw_mon_sniff_want(true, false, false, false, true), "beside an AP");
	CHECK(!rtw_mon_sniff_want(true, true, true, false, true), "an interface in monitor mode");
	CHECK(!rtw_mon_sniff_want(true, true, false, true, true), "MP mode");
	CHECK(!rtw_mon_sniff_want(true, true, false, false, false), "the hardware is down");
	for (v = 0; v < 32; v++)
		wanted += rtw_mon_sniff_want(v & 1, v & 2, v & 4, v & 8, v & 16);
	CHECK(wanted == 1, "%d of 32 states want the overlay", wanted);
}

static void test_bcn_open(void)
{
	CHECK(rtw_mon_sniff_bcn_open(0, 0, false), "no station linked or linking");
	CHECK(!rtw_mon_sniff_bcn_open(1, 0, false), "a station is linked");
	CHECK(!rtw_mon_sniff_bcn_open(0, 1, false), "a station is linking");
	CHECK(!rtw_mon_sniff_bcn_open(0, 0, true), "the TSF is being updated");
	CHECK(!rtw_mon_sniff_bcn_open(2, 0, false), "two stations linked");
}

static void test_chk(void)
{
	unsigned int f;

	for (f = 0; f < 8; f++) {
		CHECK(rtw_mon_sniff_chk(f, false, false) == (f & RTW_MON_SNIFF_OPEN), "flags %u: none", f);
		CHECK(rtw_mon_sniff_chk(f, true, false) == ((f & RTW_MON_SNIFF_OPEN) | RTW_MON_SNIFF_DATA_CHK),
		      "flags %u: data", f);
		CHECK(rtw_mon_sniff_chk(f, false, true) == ((f & RTW_MON_SNIFF_OPEN) | RTW_MON_SNIFF_BCN_CHK),
		      "flags %u: beacons", f);
		CHECK(rtw_mon_sniff_chk(f, true, true) == ((f & RTW_MON_SNIFF_OPEN) | CHK_BOTH), "flags %u: both", f);
	}
}

static void test_drain(void)
{
	static const unsigned long nows[] = { 0, 1, 1000, ULONG_MAX / 2, ULONG_MAX - 300, ULONG_MAX - 62,
					      ULONG_MAX - 61, ULONG_MAX - 1, ULONG_MAX };
	const unsigned long span = 62;
	unsigned long until;
	size_t i;

	for (i = 0; i < ARRAY_SIZE(nows); i++) {
		until = rtw_mon_sniff_drain_until(nows[i], span);
		CHECK(until != 0, "now %lu: the deadline is the value that means none", nows[i]);
		CHECK(until - nows[i] >= span && until - nows[i] <= span + 1, "now %lu: deadline %lu", nows[i], until);
		CHECK(!rtw_mon_sniff_drained(nows[i], until), "now %lu: drained at once", nows[i]);
		CHECK(!rtw_mon_sniff_drained(nows[i] + span - 1, until), "now %lu: drained early", nows[i]);
		CHECK(!rtw_mon_sniff_drained(until, until), "now %lu: drained at the deadline", nows[i]);
		CHECK(rtw_mon_sniff_drained(until + 1, until), "now %lu: not drained behind the deadline", nows[i]);
		CHECK(rtw_mon_sniff_drained(until + 100000, until), "now %lu: not drained long after", nows[i]);
	}
}

static void test_rx_mode(void)
{
	unsigned int f;

	for (f = 0; f < 8; f++) {
		enum rtw_mon_sniff_rx open = (f & RTW_MON_SNIFF_OPEN) ? RTW_MON_SNIFF_RX_COPY : RTW_MON_SNIFF_RX_OFF;

		/* monitor mode: the monitor path has the frame, whatever the state */
		CHECK(rtw_mon_sniff_rx_mode(f, false, true) == RTW_MON_SNIFF_RX_OFF, "flags %u, monitor", f);
		CHECK(rtw_mon_sniff_rx_mode(f, true, true) == RTW_MON_SNIFF_RX_OFF, "flags %u, monitor, draining", f);
		CHECK(rtw_mon_sniff_rx_mode(f, false, false) == open, "flags %u", f);
		/* open again while an earlier close still drains: the overlay wins, the vif gets its copy */
		CHECK(rtw_mon_sniff_rx_mode(f, true, false) ==
		      ((f & RTW_MON_SNIFF_OPEN) ? RTW_MON_SNIFF_RX_COPY : RTW_MON_SNIFF_RX_DRAIN),
		      "flags %u, draining", f);
	}
}

static void test_ctrl(void)
{
	struct rtw_mon_sniff_sta s = linked();

	/* the control frames the overlay lets in: none is the station's by its own map */
	CHECK(!takes(&s, FC_ACK, 0, me, NULL, NULL, 10), "an ACK to the station");
	CHECK(!takes(&s, FC_CTS, 0, me, NULL, NULL, 10), "a CTS to the station");
	CHECK(!takes(&s, FC_RTS, 0, me, peer, NULL, 16), "an RTS to the station");
	CHECK(!takes(&s, FC_BA, 0, me, ap, NULL, 28), "a block ack to the station");
	CHECK(!takes(&s, FC_BAR, 0, me, ap, NULL, 20), "a block ack request without the map's bit");
	/* PS-Poll is in a station's map */
	CHECK(takes(&s, FC_PSPOLL, 0, me, peer, NULL, 16), "a PS-Poll to the station");
	CHECK(!takes(&s, FC_PSPOLL, 0, peer, me, NULL, 16), "a PS-Poll to another receiver");
	CHECK(!takes(&s, FC_PSPOLL, 0, me, peer, NULL, 15), "a PS-Poll cut short");

	/* block ack requests are switched on in the map (HW_VAR_ENABLE_RX_BAR) */
	s.map1 |= 1u << 8;
	CHECK(takes(&s, FC_BAR, 0, me, ap, NULL, 20), "a block ack request with the map's bit");
	CHECK(!takes(&s, FC_BAR, 0, me, ap, NULL, 19), "a block ack request cut short");
	CHECK(!takes(&s, FC_BAR, 0, peer, ap, NULL, 20), "a block ack request to another station");
	CHECK(!takes(&s, FC_BA, 0, me, ap, NULL, 28), "a block ack: the bit beside the request's");
	s.map1 &= ~(1u << 8);
	CHECK(!takes(&s, FC_BAR, 0, me, ap, NULL, 20), "a block ack request, switched off again");

	/* an ACK is 10 bytes, with the map's bit the station's; 9 bytes are no frame */
	s.map1 = 0xffff;
	CHECK(takes(&s, FC_ACK, 0, me, NULL, NULL, 10), "an ACK to the station, all control frames taken");
	CHECK(takes(&s, FC_CTS, 0, me, NULL, NULL, 10), "a CTS to the station, all control frames taken");
	CHECK(!takes(&s, FC_ACK, 0, peer, NULL, NULL, 10), "an ACK to another station");
	CHECK(!takes(&s, FC_ACK, 0, me, NULL, NULL, 9), "an ACK of 9 bytes");
	CHECK(!takes(&s, FC_CTS, 0, me, NULL, NULL, 4), "a CTS of 4 bytes");
	CHECK(!takes(&s, FC_ACK, 0, me, NULL, NULL, 0), "no bytes");
	s.map1 = 0;
	CHECK(!takes(&s, FC_PSPOLL, 0, me, peer, NULL, 16), "a PS-Poll with an empty map");
}

static void test_mgmt(void)
{
	struct rtw_mon_sniff_sta s = linked();

	/* beacons: the BSSID check lets only the station's own BSS through */
	CHECK(takes(&s, FC_BEACON, 0, bc, ap, ap, 36), "the beacon of the station's AP");
	CHECK(!takes(&s, FC_BEACON, 0, bc, ap2, ap2, 36), "the beacon of another BSS while linked");
	CHECK(!takes(&s, FC_BEACON, 0, bc, ap, ap, 35), "a beacon cut short");
	CHECK(takes(&s, FC_PROBE_RSP, 0, me, ap, ap, 36), "a probe response of the station's AP");
	CHECK(!takes(&s, FC_PROBE_RSP, 0, me, ap2, ap2, 36), "a probe response of another BSS while linked");
	CHECK(!takes(&s, FC_PROBE_RSP, 0, peer, ap, ap, 36), "a probe response to another station");

	/* unlinked under the check: the MAC matched no BSSID, so none passes */
	s.link = false;
	CHECK(!takes(&s, FC_BEACON, 0, bc, ap, ap, 36), "a beacon while unlinked, under the check");
	CHECK(!takes(&s, FC_BEACON, 0, bc, ap2, ap2, 36), "another beacon while unlinked, under the check");

	/* a scan takes the check off: every beacon and probe response is the station's */
	s.flags &= ~(unsigned int)RTW_MON_SNIFF_BCN_CHK;
	CHECK(takes(&s, FC_BEACON, 0, bc, ap2, ap2, 36), "a beacon during a scan, unlinked");
	CHECK(takes(&s, FC_PROBE_RSP, 0, me, ap2, ap2, 36), "a probe response during a scan, unlinked");
	s.link = true;
	CHECK(takes(&s, FC_BEACON, 0, bc, ap2, ap2, 36), "another BSS's beacon during a scan, linked");
	CHECK(!takes(&s, FC_PROBE_RSP, 0, peer, ap2, ap2, 36), "a probe response to another station during a scan");

	/* the other management frames go by the receiver address and the map */
	s = linked();
	CHECK(takes(&s, FC_PROBE_REQ, 0, bc, peer, bc, 24), "a broadcast probe request");
	CHECK(takes(&s, FC_DEAUTH, 0, me, ap2, ap2, 26), "a deauthentication to the station, from anyone");
	CHECK(!takes(&s, FC_DEAUTH, 0, peer, ap, ap, 26), "a deauthentication to another station");
	CHECK(takes(&s, FC_ACTION, 0, me, peer, ap, 25), "an action frame to the station");
	CHECK(!takes(&s, FC_ASSOC_REQ, 0, ap, peer, ap, 28), "an association request to the AP");
	CHECK(!takes(&s, FC_DEAUTH, 0, me, mc, ap, 26), "a management frame from a group address");
	CHECK(!takes(&s, FC_DEAUTH, 0, me, ap, ap, 25), "a deauthentication without its reason");
	CHECK(!takes(&s, FC_PROBE_REQ, 0, bc, peer, bc, 23), "a management frame shorter than its header");
	s.map0 &= ~(1u << 4);
	CHECK(!takes(&s, FC_PROBE_REQ, 0, bc, peer, bc, 24), "a probe request with its bit off in the map");
	CHECK(takes(&s, FC_DEAUTH, 0, me, ap, ap, 26), "a deauthentication beside that bit");
	s.map0 = 0xffff & ~(1u << 8);
	CHECK(!takes(&s, FC_BEACON, 0, bc, ap, ap, 36), "the AP's beacon with its bit off in the map");
}

static void test_data(void)
{
	struct rtw_mon_sniff_sta s = linked();

	CHECK(takes(&s, FC_DATA, FROMDS, me, ap, peer, 24), "data from the AP to the station");
	CHECK(takes(&s, FC_QOS_DATA, FROMDS, me, ap, peer, 26), "QoS data from the AP to the station");
	CHECK(takes(&s, FC_NULL, FROMDS, me, ap, ap, 24), "a null frame from the AP");
	CHECK(takes(&s, FC_QOS_DATA, FROMDS | PROT, me, ap, peer, 34), "protected data from the AP");
	CHECK(!takes(&s, FC_QOS_DATA, FROMDS | PROT, me, ap, peer, 33), "protected data without room for its IV");
	CHECK(!takes(&s, FC_QOS_DATA, FROMDS, me, ap, peer, 25), "QoS data cut short");
	CHECK(!takes(&s, FC_DATA, FROMDS, me, ap, peer, 23), "data shorter than its header");

	/* what the overlay lets in */
	CHECK(!takes(&s, FC_DATA, FROMDS, peer, ap, me, 24), "the AP's data to another station");
	CHECK(!takes(&s, FC_DATA, TODS, ap, peer, bc, 24), "another station's data to the AP");
	CHECK(!takes(&s, FC_DATA, FROMDS, me, ap2, peer, 24), "data of another BSS to the station's address");
	CHECK(!takes(&s, FC_DATA, FROMDS, bc, ap2, peer, 24), "group data of another BSS");
	CHECK(!takes(&s, FC_DATA, TODS | FROMDS, me, ap, peer, 30), "a four-address frame to the station");
	CHECK(!takes(&s, FC_DATA, TODS, me, peer, bc, 24), "a frame to the DS with the station as its BSSID");
	CHECK(takes(&s, FC_DATA, 0, me, peer, ap, 24), "a direct frame in the station's BSS");
	CHECK(!takes(&s, FC_DATA, 0, me, peer, ap2, 24), "a direct frame in another BSS");

	/* group data: of the own BSS, and only while the station takes it */
	CHECK(takes(&s, FC_DATA, FROMDS, bc, ap, peer, 24), "broadcast data of the station's BSS");
	CHECK(takes(&s, FC_DATA, FROMDS, mc, ap, peer, 24), "multicast data of the station's BSS");
	s.bmc_data = false;
	CHECK(!takes(&s, FC_DATA, FROMDS, bc, ap, peer, 24), "broadcast data the station does not take");
	CHECK(takes(&s, FC_DATA, FROMDS, me, ap, peer, 24), "unicast data beside that");

	/* no data without a link, whatever the BSSID */
	s = linked();
	s.link = false;
	CHECK(!takes(&s, FC_DATA, FROMDS, me, ap, peer, 24), "data while unlinked");
	CHECK(!takes(&s, FC_DATA, FROMDS, bc, ap, peer, 24), "group data while unlinked");
	s.flags &= ~(unsigned int)RTW_MON_SNIFF_DATA_CHK;
	CHECK(!takes(&s, FC_DATA, FROMDS, me, ap, peer, 24), "data while unlinked, without the check");

	/* without the check on data (the station's logic took it off) every BSS's data to the station passes */
	s.link = true;
	CHECK(takes(&s, FC_DATA, FROMDS, me, ap2, peer, 24), "data of another BSS without the check");
	CHECK(!takes(&s, FC_DATA, FROMDS, peer, ap2, me, 24), "data to another station without the check");
	CHECK(!takes(&s, FC_DATA, TODS | FROMDS, me, ap, peer, 30), "a four-address frame without the check");

	/* a data frame from a group address is forged */
	s = linked();
	CHECK(!takes(&s, FC_DATA, 0, me, mc, ap, 24), "data from a group address");
}

/*
 * Every frame control byte, every direction, every length up to a full
 * header: a frame to another receiver is never the station's, nor one of a
 * version or type the driver does not handle, and nothing reads past the
 * frame (ASan).
 */
static void test_sweep(void)
{
	struct rtw_mon_sniff_sta all = linked();
	unsigned int fc0, fc1, len;

	all.map0 = 0xffff;
	all.map1 = 0xffff;
	all.flags = RTW_MON_SNIFF_OPEN;
	for (fc0 = 0; fc0 < 256; fc0++) {
		for (fc1 = 0; fc1 < 4; fc1++) {
			for (len = 0; len <= 40; len++) {
				CHECK(!takes(&all, fc0, fc1, peer, ap, ap, len),
				      "fc %02x %02x len %u to another receiver", fc0, fc1, len);
				if ((fc0 & 0x03) || (fc0 & 0x0c) == 0x0c || len < 10)
					CHECK(!takes(&all, fc0, fc1, me, ap, ap, len),
					      "fc %02x %02x len %u: not a frame the driver handles", fc0, fc1, len);
				(void)takes(&all, fc0, fc1, me, ap, ap, len);
				(void)takes(&all, fc0, fc1, bc, ap, ap, len);
			}
		}
	}
}

/*
 * The overlay as the driver runs it, on a model of the MAC's own filter: a
 * frame passes the MAC, and then the software filter decides for the
 * station. Over an open, a close and the drain behind it, the station's
 * path gets a frame exactly when the station's own filter (the MAC's,
 * without the overlay) takes it, and the vif gets a copy only while the
 * overlay is open.
 */
struct model {
	unsigned int flags;
	unsigned long drain;	/* 0: none */
	unsigned long now;
};

/* what becomes of a frame: bit 0 the station's path, bit 1 the vif */
static unsigned int model_rx(struct model *m, const struct rtw_mon_sniff_sta *sta, bool monitor,
			     u8 fc0, u8 fc1, const u8 *a1, const u8 *a2, const u8 *a3, u32 len)
{
	struct rtw_mon_sniff_sta s = *sta;
	bool draining = false, mine;

	if (!(m->flags & RTW_MON_SNIFF_OPEN) && m->drain) {
		if (rtw_mon_sniff_drained(m->now, m->drain))
			m->drain = 0;
		else
			draining = true;
	}
	s.flags = m->flags;
	switch (rtw_mon_sniff_rx_mode(m->flags, draining, monitor)) {
	case RTW_MON_SNIFF_RX_OFF:
		return 1;
	case RTW_MON_SNIFF_RX_COPY:
		mine = takes(&s, fc0, fc1, a1, a2, a3, len);
		return (mine ? 1 : 0) | 2;
	default:
		mine = takes(&s, fc0, fc1, a1, a2, a3, len);
		return mine ? 1 : 0;
	}
}

static void test_model(void)
{
	struct rtw_mon_sniff_sta sta = linked();
	struct model m = { .flags = CHK_BOTH, .drain = 0, .now = ULONG_MAX - 10 };

	/* closed: the MAC filters, whatever arrives is the station's */
	CHECK(model_rx(&m, &sta, false, FC_DATA, FROMDS, me, ap, peer, 24) == 1, "closed: the station's data");

	/* open */
	m.flags = rtw_mon_sniff_chk(RTW_MON_SNIFF_OPEN, true, true);
	CHECK(model_rx(&m, &sta, false, FC_DATA, FROMDS, me, ap, peer, 24) == 3, "open: the station's data, and a copy");
	CHECK(model_rx(&m, &sta, false, FC_DATA, FROMDS, peer, ap, me, 24) == 2, "open: another station's data, vif only");
	CHECK(model_rx(&m, &sta, false, FC_ACK, 0, peer, NULL, NULL, 10) == 2, "open: an ACK to another station");
	CHECK(model_rx(&m, &sta, false, FC_BEACON, 0, bc, ap, ap, 36) == 3, "open: the AP's beacon");

	/* a scan takes the station's checks off: the software filter follows the recorded wish */
	m.flags = rtw_mon_sniff_chk(m.flags, true, false);
	CHECK(model_rx(&m, &sta, false, FC_BEACON, 0, bc, ap2, ap2, 36) == 3, "open, scanning: another BSS's beacon");
	m.flags = rtw_mon_sniff_chk(m.flags, true, true);
	CHECK(model_rx(&m, &sta, false, FC_BEACON, 0, bc, ap2, ap2, 36) == 2, "open, scan done: another BSS's beacon");

	/* the interface enters monitor mode with the overlay still open: the monitor path has every frame */
	CHECK(model_rx(&m, &sta, true, FC_DATA, FROMDS, peer, ap, me, 24) == 1, "open, monitor mode");

	/* close: the deadline first, then the state; the tick counter wraps inside the window */
	m.drain = rtw_mon_sniff_drain_until(m.now, 62);
	m.flags &= ~(unsigned int)RTW_MON_SNIFF_OPEN;
	CHECK(model_rx(&m, &sta, false, FC_DATA, FROMDS, peer, ap, me, 24) == 0, "draining: a frame let in before the close");
	CHECK(model_rx(&m, &sta, false, FC_DATA, FROMDS, me, ap, peer, 24) == 1, "draining: the station's data, no copy");
	m.now += 30;	/* wrapped */
	CHECK(model_rx(&m, &sta, false, FC_ACK, 0, peer, NULL, NULL, 10) == 0, "draining across the wrap");
	CHECK(model_rx(&m, &sta, true, FC_ACK, 0, peer, NULL, NULL, 10) == 1, "draining, monitor mode: the monitor path");

	/* open again inside the window: the overlay wins over the drain */
	m.flags |= RTW_MON_SNIFF_OPEN;
	CHECK(model_rx(&m, &sta, false, FC_DATA, FROMDS, peer, ap, me, 24) == 2, "open again while draining");
	m.drain = rtw_mon_sniff_drain_until(m.now, 62);
	m.flags &= ~(unsigned int)RTW_MON_SNIFF_OPEN;

	/* behind the deadline: off, and the deadline is gone for good */
	m.now += 64;
	CHECK(model_rx(&m, &sta, false, FC_DATA, FROMDS, peer, ap, me, 24) == 1, "drained: the frame goes on as it came");
	CHECK(m.drain == 0, "the deadline stays behind the window");
	m.now += ULONG_MAX / 2 + 5;
	CHECK(model_rx(&m, &sta, false, FC_DATA, FROMDS, peer, ap, me, 24) == 1, "half a wrap later: still off");
}

int main(void)
{
	test_vif_rx();
	test_want();
	test_bcn_open();
	test_chk();
	test_drain();
	test_rx_mode();
	test_ctrl();
	test_mgmt();
	test_data();
	test_sweep();
	test_model();

	if (failures) {
		printf("mon-sniff-test: %d FAILED\n", failures);
		return 1;
	}
	printf("mon-sniff-test: ok\n");
	return 0;
}
