// SPDX-License-Identifier: GPL-2.0
/*
 * What may be handed to the stack (include/rtw_rx_msdu.h): the gate every
 * MSDU passes (802.1X port, protection, the EAPOL exception and its
 * limits), what an access point sends back to the air, and the walk over
 * the subframes of an A-MSDU.
 */
#include "t.h"
#include "rtw_rx_msdu.h"

static const u8 own[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 };
static const u8 other[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x09 };
static const u8 bcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static const u8 pae[6] = { 0x01, 0x80, 0xc2, 0x00, 0x00, 0x03 };
static const u8 llc[6] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00 };

static enum rtw_rx_gate gate(const u8 *da, u16 proto, int port_open, int prot, int key_set)
{
	u8 e[14], *h;
	enum rtw_rx_gate g;

	memcpy(e, da, 6);
	memcpy(e + 6, other, 6);
	e[12] = (u8)(proto >> 8);
	e[13] = (u8)proto;
	h = t_exact(e, 14);	/* the gate reads an Ethernet header and nothing behind it */
	g = rtw_rx_msdu_gate(h, own, port_open, prot, key_set);
	t_exact_free(h, 14);
	return g;
}

static void test_gate(struct t_rng *r)
{
	unsigned int i;

	/* EAPOL to this station or to the PAE group address: always, encrypted or not, port open or not */
	for (i = 0; i < 8; i++) {
		CHECK(gate(own, 0x888e, i & 1, i & 2, i & 4) == RTW_RX_GATE_PASS, "EAPOL to this station refused (case %u)", i);
		CHECK(gate(pae, 0x888e, i & 1, i & 2, i & 4) == RTW_RX_GATE_PASS, "EAPOL to the PAE group address refused (case %u)", i);
		/* and to nobody else: not to another station (an AP would forward it), not to a group */
		CHECK(gate(other, 0x888e, i & 1, i & 2, i & 4) == RTW_RX_GATE_EAPOL_DA, "EAPOL to another station passed (case %u)", i);
		CHECK(gate(bcast, 0x888e, i & 1, i & 2, i & 4) == RTW_RX_GATE_EAPOL_DA, "EAPOL to broadcast passed (case %u)", i);
	}

	/* anything else needs the port open ... */
	CHECK(gate(own, 0x0800, 0, 1, 1) == RTW_RX_GATE_PORT, "protected data passed a closed port");
	CHECK(gate(own, 0x0800, 0, 0, 0) == RTW_RX_GATE_PORT, "data passed a closed port");
	CHECK(gate(bcast, 0x0806, 0, 0, 1) == RTW_RX_GATE_PORT, "broadcast passed a closed port");
	/* ... and protection when there is a key for it */
	CHECK(gate(own, 0x0800, 1, 0, 1) == RTW_RX_GATE_PLAIN, "plaintext data passed on a link with a key");
	CHECK(gate(bcast, 0x0806, 1, 0, 1) == RTW_RX_GATE_PLAIN, "plaintext broadcast passed on a link with a key");
	CHECK(gate(own, 0x0800, 1, 1, 1) == RTW_RX_GATE_PASS, "protected data refused");
	CHECK(gate(own, 0x0800, 1, 0, 0) == RTW_RX_GATE_PASS, "data refused on an open link");
	CHECK(gate(other, 0x0800, 1, 1, 1) == RTW_RX_GATE_PASS, "protected data for another station (AP forwarding) refused");
	/* a length field (frame without an LLC/SNAP header) is no EtherType */
	CHECK(gate(other, 0x0040, 1, 0, 1) == RTW_RX_GATE_PLAIN, "plaintext 802.3 length frame passed");
	/* a neighbor of the EAPOL type gets no exception */
	CHECK(gate(own, 0x888f, 1, 0, 1) == RTW_RX_GATE_PLAIN && gate(own, 0x88c7, 1, 0, 1) == RTW_RX_GATE_PLAIN
	      && gate(own, 0x8e88, 1, 0, 1) == RTW_RX_GATE_PLAIN, "another EtherType got the EAPOL exception");

	/* against the rule written out once more */
	for (i = 0; i < 20000; i++) {
		static const u8 *const das[] = { own, other, bcast, pae };
		static const u16 protos[] = { 0x888e, 0x0800, 0x0806, 0x86dd, 0x888f, 0x0000 };
		const u8 *da = das[t_below(r, ARRAY_SIZE(das))];
		u16 proto = protos[t_below(r, ARRAY_SIZE(protos))];
		int open = (int)t_below(r, 2), prot = (int)t_below(r, 2), key = (int)t_below(r, 2);
		enum rtw_rx_gate want;

		if (proto == 0x888e)
			want = (da == own || da == pae) ? RTW_RX_GATE_PASS : RTW_RX_GATE_EAPOL_DA;
		else if (!open)
			want = RTW_RX_GATE_PORT;
		else if (!prot && key)
			want = RTW_RX_GATE_PLAIN;
		else
			want = RTW_RX_GATE_PASS;
		CHECK(gate(da, proto, open, prot, key) == want, "gate: proto %04x open %d protected %d key %d", proto, open, prot, key);
	}
}

/*
 * The gate as the driver asks it for a frame from one station entry: the
 * port from the entry's flag where the link uses key management, the key
 * from rtw_rx_key_expected().
 */
struct link {
	int ap_keyed;	/* this interface runs the BSS, with key management */
	int keyed;	/* the link's authentication is key management */
	int blocked;	/* the entry's 802.1X port flag */
	int cipher;	/* the entry (or the interface it follows) has a cipher for the frame */
};

static enum rtw_rx_gate gate_link(const struct link *l, const u8 *da, u16 proto, int prot)
{
	return gate(da, proto, !(l->keyed && l->blocked), prot, rtw_rx_key_expected(l->cipher, l->ap_keyed));
}

static void test_gate_link(void)
{
	/* an AP with WPA2: entries as they stand at each step of a station's way in */
	static const struct link never_assoc = { 1, 1, 0, 0 };	/* authenticated only, or made by anything but an association: flag and cipher as allocated */
	static const struct link never_assoc_closed = { 1, 1, 1, 0 };	/* the same with its port closed at the authentication */
	static const struct link own_entry = { 1, 1, 0, 0 };	/* the AP's own entry: no association, no key, ever */
	static const struct link assoc_no_key = { 1, 1, 1, 0 };	/* associated, the handshake runs (and a WPS enrollee, which gets no key) */
	static const struct link assoc_key = { 1, 1, 0, 1 };	/* the pairwise key is in place */
	static const struct link key_removed = { 1, 1, 1, 0 };	/* the key taken out again */
	/* the others */
	static const struct link ap_open = { 0, 0, 0, 0 };
	static const struct link ap_wep = { 0, 0, 0, 1 };	/* the interface's cipher */
	static const struct link sta_open = { 0, 0, 0, 0 };
	static const struct link sta_wpa_no_key = { 0, 1, 1, 1 };
	static const struct link sta_wpa_key = { 0, 1, 0, 1 };
	static const struct link sta_keyed_no_cipher = { 0, 1, 0, 0 };	/* a station side's link follows its own settings, as before */

	/* no key and no association: nothing but the handshake, whatever the entry's flag says */
	CHECK(gate_link(&never_assoc, other, 0x0806, 0) == RTW_RX_GATE_PLAIN, "plaintext ARP of an entry that never associated was forwarded on a WPA2 AP");
	CHECK(gate_link(&never_assoc, own, 0x0800, 0) == RTW_RX_GATE_PLAIN, "plaintext data of an entry that never associated passed on a WPA2 AP");
	CHECK(gate_link(&never_assoc, bcast, 0x0806, 0) == RTW_RX_GATE_PLAIN, "plaintext broadcast of an entry that never associated passed on a WPA2 AP");
	CHECK(gate_link(&never_assoc_closed, other, 0x0806, 0) == RTW_RX_GATE_PORT, "data passed the port closed at the authentication");
	CHECK(gate_link(&own_entry, other, 0x0800, 0) == RTW_RX_GATE_PLAIN, "plaintext data in the name of the AP's own entry passed on a WPA2 AP");
	CHECK(gate_link(&own_entry, own, 0x86dd, 0) == RTW_RX_GATE_PLAIN, "plaintext data in the name of the AP's own entry reached the AP's stack");

	/* associated, before the key: the handshake and nothing else */
	CHECK(gate_link(&assoc_no_key, own, 0x888e, 0) == RTW_RX_GATE_PASS, "EAPOL of the first handshake (or of WPS) refused");
	CHECK(gate_link(&assoc_no_key, pae, 0x888e, 0) == RTW_RX_GATE_PASS, "EAPOL to the PAE group address refused before the key");
	CHECK(gate_link(&assoc_no_key, other, 0x888e, 0) == RTW_RX_GATE_EAPOL_DA, "EAPOL to another station forwarded before the key");
	CHECK(gate_link(&assoc_no_key, own, 0x0800, 0) == RTW_RX_GATE_PORT, "data passed before the key");
	CHECK(gate_link(&assoc_no_key, other, 0x0806, 0) == RTW_RX_GATE_PORT, "data forwarded before the key");

	/* with the key: protected data, and EAPOL either way (a rekey is protected, a station that starts over is not) */
	CHECK(gate_link(&assoc_key, other, 0x0800, 1) == RTW_RX_GATE_PASS, "protected data of a station with its key refused");
	CHECK(gate_link(&assoc_key, own, 0x0800, 0) == RTW_RX_GATE_PLAIN, "plaintext data passed behind the key");
	CHECK(gate_link(&assoc_key, own, 0x888e, 1) == RTW_RX_GATE_PASS, "EAPOL of a rekey refused");
	CHECK(gate_link(&assoc_key, own, 0x888e, 0) == RTW_RX_GATE_PASS, "unprotected EAPOL refused behind the key");
	CHECK(gate_link(&key_removed, own, 0x0800, 0) == RTW_RX_GATE_PORT, "data passed after the key was taken out");

	/* an open AP and a WEP AP, as they were */
	CHECK(gate_link(&ap_open, other, 0x0800, 0) == RTW_RX_GATE_PASS, "data refused on an open AP");
	CHECK(gate_link(&ap_open, own, 0x0806, 0) == RTW_RX_GATE_PASS, "data to the AP refused on an open AP");
	CHECK(gate_link(&ap_wep, other, 0x0800, 0) == RTW_RX_GATE_PLAIN, "plaintext data passed on a WEP AP");
	CHECK(gate_link(&ap_wep, other, 0x0800, 1) == RTW_RX_GATE_PASS, "WEP data refused on a WEP AP");

	/* station mode, as it was */
	CHECK(gate_link(&sta_open, own, 0x0800, 0) == RTW_RX_GATE_PASS, "data refused on an open link");
	CHECK(gate_link(&sta_wpa_no_key, own, 0x888e, 0) == RTW_RX_GATE_PASS, "the AP's EAPOL refused before the key");
	CHECK(gate_link(&sta_wpa_no_key, own, 0x0800, 0) == RTW_RX_GATE_PORT, "data passed a station's closed port");
	CHECK(gate_link(&sta_wpa_key, own, 0x0800, 1) == RTW_RX_GATE_PASS, "protected data from the AP refused");
	CHECK(gate_link(&sta_wpa_key, bcast, 0x0806, 0) == RTW_RX_GATE_PLAIN, "plaintext broadcast passed on a station's link with a key");
	CHECK(gate_link(&sta_keyed_no_cipher, own, 0x0800, 0) == RTW_RX_GATE_PASS, "a station side's link was asked an AP's question");

	/* the question itself: a cipher, or an AP's BSS with key management */
	CHECK(rtw_rx_key_expected(0, 0) == 0 && rtw_rx_key_expected(1, 0) == 1
	      && rtw_rx_key_expected(0, 1) == 1 && rtw_rx_key_expected(1, 1) == 1, "rtw_rx_key_expected()");
}

/* --- A-MSDU --- */

struct sub {
	u8 da[6], sa[6];
	u16 len;
	u8 pay;		/* payload byte value */
};

/* subframes as a transmitter lays them out; pad_last: padding behind the last one too */
static u32 build(u8 *buf, const struct sub *s, unsigned int n, int pad_last)
{
	u32 pos = 0;
	unsigned int i;

	for (i = 0; i < n; i++) {
		memcpy(buf + pos, s[i].da, 6);
		memcpy(buf + pos + 6, s[i].sa, 6);
		buf[pos + 12] = (u8)(s[i].len >> 8);
		buf[pos + 13] = (u8)s[i].len;
		memset(buf + pos + 14, s[i].pay, s[i].len);
		pos += 14u + s[i].len;
		if (i + 1 < n || pad_last)
			while (pos & 3)
				buf[pos++] = 0xee;
	}
	return pos;
}

/* walk an exact-size copy; returns the number of subframes, or -1 if the A-MSDU is refused */
static int walk(const u8 *body, u32 len, struct rtw_rx_subframe *out, unsigned int max, u8 **keep)
{
	u8 *b = t_exact(body, len);
	struct rtw_rx_amsdu it;
	struct rtw_rx_subframe sf;
	enum rtw_rx_amsdu_res res;
	unsigned int n = 0, guard = 0;

	rtw_rx_amsdu_start(&it, b, len);
	while ((res = rtw_rx_amsdu_next(&it, &sf)) == RTW_RX_AMSDU_OK) {
		/* every span the walk hands out lies inside the A-MSDU */
		CHECK(sf.da >= b && sf.da + 6 <= b + len && sf.sa == sf.da + 6 && sf.data == sf.da + 14
		      && sf.data + sf.len <= b + len, "subframe %u outside the A-MSDU", n);
		t_touch(sf.da, 14u + sf.len);
		if (n < max)
			out[n] = sf;
		n++;
		if (++guard > len + 2) {
			CHECK(0, "the walk does not end");
			break;
		}
	}
	/* the verdict is final */
	CHECK(rtw_rx_amsdu_next(&it, &sf) == res, "the walk changed its mind after the end");
	if (keep)
		*keep = b;
	else
		t_exact_free(b, len);
	return res == RTW_RX_AMSDU_END ? (int)n : -1;
}

static void test_amsdu_fixed(void)
{
	u8 buf[512];
	struct rtw_rx_subframe sf[8];
	struct sub s[3] = {
		{ { 2, 0, 0, 0, 0, 1 }, { 2, 0, 0, 0, 0, 2 }, 40, 0x11 },
		{ { 2, 0, 0, 0, 0, 1 }, { 2, 0, 0, 0, 0, 3 }, 9, 0x22 },
		{ { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff }, { 2, 0, 0, 0, 0, 4 }, 61, 0x33 },
	};
	u8 *keep;
	u32 len, cut;
	int n;
	unsigned int i;

	memset(buf, 0x5a, sizeof(buf));
	/* nothing in it */
	CHECK(walk(buf, 0, sf, 8, NULL) == 0, "an empty A-MSDU is not empty");

	/* three subframes, the last without padding and with it */
	for (i = 0; i < 2; i++) {
		len = build(buf, s, 3, (int)i);
		n = walk(buf, len, sf, 8, &keep);
		CHECK(n == 3, "three subframes read as %d (padding behind the last: %u)", n, i);
		if (n == 3) {
			CHECK(sf[0].len == 40 && sf[1].len == 9 && sf[2].len == 61, "subframe lengths wrong");
			CHECK(!memcmp(sf[1].da, s[1].da, 6) && !memcmp(sf[1].sa, s[1].sa, 6), "subframe addresses wrong");
			CHECK(sf[0].data[0] == 0x11 && sf[1].data[8] == 0x22 && sf[2].data[60] == 0x33, "subframe payload wrong");
		}
		t_exact_free(keep, len);
	}

	/* cut anywhere inside: refused as a whole, never read past the cut */
	len = build(buf, s, 3, 0);
	for (cut = 1; cut < len; cut++) {
		n = walk(buf, cut, sf, 8, NULL);
		/* a cut behind a subframe (with none, some or all of its padding) is a shorter, valid A-MSDU */
		if (cut == 54 || cut == 55 || cut == 56 || cut == 79 || cut == 80)
			CHECK(n == (cut < 79 ? 1 : 2), "cut at a subframe boundary (%u): %d subframes", cut, n);
		else
			CHECK(n == -1, "A-MSDU cut at %u accepted with %d subframes", cut, n);
	}

	/* bytes behind the last subframe that are neither its padding nor a subframe */
	len = build(buf, s, 2, 1);
	for (i = 1; i < 14; i++) {
		memset(buf + len, 0, i);
		CHECK(walk(buf, len + i, sf, 8, NULL) == -1, "%u stray bytes behind the last subframe accepted", i);
	}

	/* a length that reaches past the end */
	len = build(buf, s, 2, 0);
	buf[56 + 13]++;
	CHECK(walk(buf, len, sf, 8, NULL) == -1, "subframe longer than the A-MSDU accepted");
	len = build(buf, s, 1, 0);
	buf[12] = 0xff;
	buf[13] = 0xff;
	CHECK(walk(buf, len, sf, 8, NULL) == -1, "subframe of 65535 bytes accepted in a 54-byte A-MSDU");

	/* a subframe without a payload is a subframe (the caller decides what it is worth) */
	s[1].len = 0;
	len = build(buf, s, 3, 0);
	n = walk(buf, len, sf, 8, &keep);
	CHECK(n == 3 && sf[1].len == 0, "empty subframe not walked");
	t_exact_free(keep, len);
	s[1].len = 9;

	/*
	 * The injection: an ordinary MSDU (LLC/SNAP header, EtherType, IP
	 * packet) whose QoS field was changed to say A-MSDU. Its LLC/SNAP
	 * header then reads as the destination of a first subframe; what the
	 * attacker put into the IP packet would be the subframes behind it.
	 */
	memset(buf, 0, 64);
	memcpy(buf, llc, 6);
	buf[6] = 0x08;
	buf[7] = 0x00;
	buf[8] = 0x45;
	buf[12] = 0x00;
	buf[13] = 0x20;		/* reads as a subframe length that fits */
	CHECK(walk(buf, 14 + 32, sf, 8, NULL) == -1, "an MSDU relabeled as A-MSDU was walked");
	/* and in any later subframe */
	memcpy(s[2].da, llc, 6);
	len = build(buf, s, 3, 0);
	CHECK(walk(buf, len, sf, 8, NULL) == -1, "a subframe addressed to the LLC/SNAP header accepted");

	/*
	 * Only the whole header is refused: a destination that differs from
	 * it in any one byte is an address like any other, aa:aa:03:xx:xx:xx
	 * (a locally administered unicast address) included, in the first
	 * subframe and in a later one.
	 */
	memcpy(s[2].da, bcast, 6);
	for (i = 0; i < 6; i++) {
		unsigned int k;

		for (k = 0; k < 2; k++) {
			memcpy(s[2 * k].da, llc, 6);
			s[2 * k].da[i] ^= i < 3 ? 0x40 : 0x01 << i;
			len = build(buf, s, 3, 0);
			n = walk(buf, len, sf, 8, &keep);
			CHECK(n == 3 && !memcmp(sf[2 * k].da, s[2 * k].da, 6),
			      "subframe %u to an address that differs from LLC/SNAP in byte %u refused", 2 * k, i);
			t_exact_free(keep, len);
			memcpy(s[2 * k].da, k ? bcast : own, 6);
		}
	}
}

static void test_amsdu_random(unsigned long iters, struct t_rng *r)
{
	static u8 buf[4096];
	struct sub s[12];
	struct rtw_rx_subframe sf[12];
	unsigned long it;
	unsigned int n, i;
	u8 *keep;
	u32 len;
	int got;

	for (it = 0; it < iters; it++) {
		/* what a transmitter builds is read back exactly */
		n = 1 + t_below(r, ARRAY_SIZE(s));
		for (i = 0; i < n; i++) {
			unsigned int k;

			for (k = 0; k < 6; k++) {
				s[i].da[k] = (u8)t_rand(r);
				s[i].sa[k] = (u8)t_rand(r);
			}
			if (!memcmp(s[i].da, llc, 6))
				s[i].da[0] = 0x02;
			s[i].len = (u16)t_below(r, 200);
			s[i].pay = (u8)t_rand(r);
		}
		len = build(buf, s, n, (int)t_below(r, 2));
		got = walk(buf, len, sf, ARRAY_SIZE(sf), &keep);
		CHECK(got == (int)n, "%u subframes built, %d read", n, got);
		for (i = 0; got == (int)n && i < n; i++)
			CHECK(sf[i].len == s[i].len && !memcmp(sf[i].da, s[i].da, 6) && !memcmp(sf[i].sa, s[i].sa, 6)
			      && (s[i].len == 0 || (sf[i].data[0] == s[i].pay && sf[i].data[s[i].len - 1] == s[i].pay)),
			      "subframe %u of %u read back wrong", i, n);
		t_exact_free(keep, len);

		/* and anything at all is walked without leaving the buffer (the sanitizer and walk() watch) */
		len = t_below(r, 300);
		for (i = 0; i < len; i++)
			buf[i] = (u8)t_rand(r);
		if (len >= 14 && t_below(r, 2)) {	/* make a first subframe plausible */
			buf[12] = 0;
			buf[13] = (u8)t_below(r, len);
		}
		walk(buf, len, sf, ARRAY_SIZE(sf), NULL);
	}
}

static void test_subframe_addr(void)
{
	struct rtw_rx_subframe sf;
	u8 hdr[14];

	memcpy(hdr, own, 6);
	memcpy(hdr + 6, other, 6);
	sf.da = hdr;
	sf.sa = hdr + 6;
	/* no expectation: anything */
	CHECK(rtw_rx_subframe_addr_ok(&sf, NULL, NULL), "subframe refused without an address rule");
	/* a station: for itself or for a group, from anyone behind the AP */
	CHECK(rtw_rx_subframe_addr_ok(&sf, own, NULL), "subframe to this station refused");
	CHECK(!rtw_rx_subframe_addr_ok(&sf, other, NULL), "subframe to another station accepted");
	memcpy(hdr, bcast, 6);
	CHECK(rtw_rx_subframe_addr_ok(&sf, own, NULL), "group-addressed subframe refused");
	/* an AP: from the station that sent the A-MSDU, to anyone */
	CHECK(rtw_rx_subframe_addr_ok(&sf, NULL, other), "subframe from the transmitter refused");
	CHECK(!rtw_rx_subframe_addr_ok(&sf, NULL, own), "subframe with a source that is not the transmitter accepted");
	/* both */
	memcpy(hdr, own, 6);
	CHECK(rtw_rx_subframe_addr_ok(&sf, own, other) && !rtw_rx_subframe_addr_ok(&sf, own, own)
	      && !rtw_rx_subframe_addr_ok(&sf, other, other), "both address rules not applied together");
}

/*
 * What an access point sends back to the air (rtw_rx_ap_may_forward()), for
 * the frame of len bytes that starts with this Ethernet header, with the
 * interface's isolation flag iso. The frame is all the function is given: a
 * buffer that ends where the frame ends.
 */
static int fwd_iso(const u8 *da, u16 proto, u32 len, int iso)
{
	static const u8 sender[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x05 };
	u8 e[48], *h;
	int f;

	memset(e, 0, sizeof(e));
	memcpy(e, da, 6);
	memcpy(e + 6, sender, 6);
	e[12] = (u8)(proto >> 8);
	e[13] = (u8)proto;
	h = t_exact(e, len);
	f = rtw_rx_ap_may_forward(h, len, own, iso);
	t_exact_free(h, len);
	return f;
}

/* an interface whose owner asked for no isolation: every answer of the rule before the flag */
static int fwd(const u8 *da, u16 proto, u32 len)
{
	return fwd_iso(da, proto, len, 0);
}

static void test_ap_forward(u64 seed)
{
	static const u8 *const das[] = { own, other, bcast, pae };
	static const char *const da_names[] = { "the AP itself", "another station", "broadcast", "the PAE group address" };
	static const u16 protos[] = { 0x0800, 0x0806, 0x86dd, 0x0040 };
	/* not 802.1X: one byte of its type with another beside it, its two bytes the other way around, its neighbors */
	static const u16 near[] = { 0x88c7, 0x8800, 0x008e, 0x8e8e, 0x8e88, 0x888f, 0x888d };
	static const u16 any[] = { 0x888e, 0x0800, 0x0806, 0x86dd, 0x0040, 0x88c7, 0x008e, 0x8e88, 0x888f };
	struct t_rng r = { (seed ? seed : 0x9e3779b97f4a7c15ULL) ^ 0x5851f42d4c957f2dULL };
	u8 e[14];
	unsigned int i, j;
	u32 len;

	if (!r.s)
		r.s = 1;

	/* a frame for another station or for a group goes back to the air, one for the AP itself does not */
	for (i = 0; i < ARRAY_SIZE(protos); i++) {
		for (len = 14; len <= 46; len += 32) {
			CHECK(!fwd(own, protos[i], len), "a frame for the AP itself forwarded (type %04x, %u bytes)", protos[i], len);
			CHECK(fwd(other, protos[i], len), "a frame for another station not forwarded (type %04x, %u bytes)", protos[i], len);
			CHECK(fwd(bcast, protos[i], len), "a broadcast frame not forwarded (type %04x, %u bytes)", protos[i], len);
			CHECK(fwd(pae, protos[i], len), "a frame for a group address not forwarded (type %04x, %u bytes)", protos[i], len);
		}
	}

	/*
	 * 802.1X is between one station and the authenticator, and the gate
	 * takes it from a station that has no key yet: it never goes back to
	 * the air, whomever it is addressed to
	 */
	for (len = 14; len <= 46; len += 32) {
		CHECK(!fwd(pae, 0x888e, len), "802.1X to the PAE group address forwarded (%u bytes)", len);
		CHECK(!fwd(other, 0x888e, len), "802.1X to another station forwarded (%u bytes)", len);
		CHECK(!fwd(bcast, 0x888e, len), "802.1X to broadcast forwarded (%u bytes)", len);
		CHECK(!fwd(own, 0x888e, len), "802.1X to the AP itself forwarded (%u bytes)", len);
	}
	/* and no other type is held back with it */
	for (i = 0; i < ARRAY_SIZE(near); i++) {
		CHECK(fwd(pae, near[i], 14) && fwd(other, near[i], 14) && fwd(bcast, near[i], 14),
		      "type %04x held back as 802.1X is", near[i]);
		CHECK(!fwd(own, near[i], 14), "type %04x for the AP itself forwarded", near[i]);
	}

	/* too short to hold an Ethernet header: for nobody, and nothing behind its end is read */
	for (len = 0; len < 14; len++)
		for (j = 0; j < ARRAY_SIZE(das); j++) {
			CHECK(!fwd(das[j], 0x0800, len), "a frame of %u bytes for %s forwarded", len, da_names[j]);
			CHECK(!fwd(das[j], 0x888e, len), "an 802.1X frame of %u bytes for %s forwarded", len, da_names[j]);
		}
	/* the length given decides, not the bytes that happen to stand behind it */
	memcpy(e, other, 6);
	memcpy(e + 6, own, 6);
	e[12] = 0x08;
	e[13] = 0x00;
	CHECK(!rtw_rx_ap_may_forward(e, 13, own, 0), "a frame one byte short of an Ethernet header forwarded");
	CHECK(rtw_rx_ap_may_forward(e, 14, own, 0), "a frame of an Ethernet header and nothing more not forwarded");

	/*
	 * The owner of the access point asked that its stations not reach each
	 * other through it: nothing goes back to the air, neither a frame for
	 * another station nor one for a group, whatever its type and length.
	 * Any value but 0 is a request for isolation.
	 */
	{
		static const int isos[] = { 1, 2, 0xff, -1 };
		unsigned int k;

		for (k = 0; k < ARRAY_SIZE(isos); k++) {
			for (len = 14; len <= 46; len += 32) {
				CHECK(!fwd_iso(other, 0x0800, len, isos[k]), "isolation %d: a frame for another station forwarded (%u bytes)", isos[k], len);
				CHECK(!fwd_iso(bcast, 0x0800, len, isos[k]), "isolation %d: a broadcast frame forwarded (%u bytes)", isos[k], len);
				CHECK(!fwd_iso(pae, 0x0800, len, isos[k]), "isolation %d: a frame for a group address forwarded (%u bytes)", isos[k], len);
			}
			for (i = 0; i < ARRAY_SIZE(any); i++)
				for (j = 0; j < ARRAY_SIZE(das); j++)
					for (len = 0; len < 48; len++)
						CHECK(!fwd_iso(das[j], any[i], len, isos[k]),
						      "isolation %d: type %04x, %u bytes, for %s forwarded", isos[k], any[i], len, da_names[j]);
		}
		/* asked for none: the answers without the flag, frame for frame */
		for (i = 0; i < ARRAY_SIZE(any); i++)
			for (j = 0; j < ARRAY_SIZE(das); j++)
				for (len = 0; len < 48; len++)
					CHECK(fwd_iso(das[j], any[i], len, 0) == (len >= 14 && any[i] != 0x888e && das[j] != own),
					      "no isolation: type %04x, %u bytes, for %s answered otherwise than without the flag", any[i], len, da_names[j]);
		CHECK(!rtw_rx_ap_may_forward(e, 14, own, 1), "isolation: a frame of an Ethernet header and nothing more forwarded");
	}

	/* against the rule written out once more, with the flag either way */
	for (i = 0; i < 20000; i++) {
		u16 proto = any[t_below(&r, ARRAY_SIZE(any))];
		int iso = (int)t_below(&r, 2);
		int want;

		j = t_below(&r, ARRAY_SIZE(das));
		len = t_below(&r, 48);
		want = !iso && len >= 14 && proto != 0x888e && das[j] != own;
		CHECK(fwd_iso(das[j], proto, len, iso) == want, "forward: type %04x, %u bytes, for %s, isolation %d", proto, len, da_names[j], iso);
	}
}

/*
 * Whether the interface whose address is self hands the frame of len bytes
 * that starts with this Ethernet header to the stack with self as
 * destination (rtw_rx_pae_to_own()). As above, the buffer ends where the
 * frame ends.
 */
static int pae_own(const u8 *da, u16 proto, u32 len, const u8 *self)
{
	static const u8 sender[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x05 };
	u8 e[48], *h;
	int f;

	memset(e, 0, sizeof(e));
	memcpy(e, da, 6);
	memcpy(e + 6, sender, 6);
	e[12] = (u8)(proto >> 8);
	e[13] = (u8)proto;
	h = t_exact(e, len);
	f = rtw_rx_pae_to_own(h, len, self);
	t_exact_free(h, len);
	return f;
}

static void test_pae_dest(u64 seed)
{
	/* the group addresses of the same block, and the PAE group address with one bit or byte changed */
	static const u8 stp[6] = { 0x01, 0x80, 0xc2, 0x00, 0x00, 0x00 };
	static const u8 pae_02[6] = { 0x01, 0x80, 0xc2, 0x00, 0x00, 0x02 };
	static const u8 pae_04[6] = { 0x01, 0x80, 0xc2, 0x00, 0x00, 0x04 };
	static const u8 lldp[6] = { 0x01, 0x80, 0xc2, 0x00, 0x00, 0x0e };
	static const u8 pae_local[6] = { 0x03, 0x80, 0xc2, 0x00, 0x00, 0x03 };
	static const u8 pae_unicast[6] = { 0x00, 0x80, 0xc2, 0x00, 0x00, 0x03 };
	static const u8 pae_byte4[6] = { 0x01, 0x80, 0xc2, 0x00, 0x01, 0x03 };
	static const u8 pae_byte1[6] = { 0x01, 0x81, 0xc2, 0x00, 0x00, 0x03 };
	static const u8 ipv4_mc[6] = { 0x01, 0x00, 0x5e, 0x00, 0x00, 0x01 };
	/* the addresses of an access point, a station and a P2P group owner, and one a byte or a bit away */
	static const u8 sta_addr[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x21 };
	static const u8 go_addr[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x22 };
	static const u8 own_byte0[6] = { 0x03, 0x00, 0x00, 0x00, 0x00, 0x01 };
	static const u8 own_byte5[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x03 };
	static const u8 *const das[] = { pae, own, other, bcast, stp, pae_02, pae_04, lldp, pae_local,
					 pae_unicast, pae_byte4, pae_byte1, ipv4_mc, sta_addr, go_addr, own_byte0,
					 own_byte5 };
	static const char *const da_names[] = { "the PAE group address", "the AP's address", "another station",
						"broadcast", "the bridge group address", "01:80:c2:00:00:02",
						"01:80:c2:00:00:04", "01:80:c2:00:00:0e",
						"the PAE group address with the local bit",
						"the PAE group address without the group bit", "01:80:c2:00:01:03",
						"01:81:c2:00:00:03", "an IPv4 group address", "the station's address",
						"the group owner's address", "the AP's address with the group bit",
						"the AP's address with bit 1 of byte 5" };
	/* no role is asked: each interface is only its address */
	static const u8 *const selves[] = { own, sta_addr, go_addr };
	static const char *const self_names[] = { "an access point", "a station", "a P2P group owner" };
	/* 802.1X, pre-authentication, and types one byte or one bit away from 802.1X */
	static const u16 protos[] = { 0x888e, 0x88c7, 0x0800, 0x0806, 0x86dd, 0x8e88, 0x888f, 0x888d,
				      0x008e, 0x8800, 0x088e, 0x988e };
	struct t_rng r = { (seed ? seed : 0x9e3779b97f4a7c15ULL) ^ 0x2545f4914f6cdd1dULL };
	unsigned int i, j, k;
	u8 e[14];
	u32 len;

	if (!r.s)
		r.s = 1;

	/* every role: 802.1X for the PAE group address goes up for the interface's own address, at every length */
	for (k = 0; k < ARRAY_SIZE(selves); k++)
		for (len = 14; len < 48; len++)
			CHECK(pae_own(pae, 0x888e, len, selves[k]),
			      "%s: 802.1X for the PAE group address goes up with its group destination (%u bytes)",
			      self_names[k], len);

	/* every role: 802.1X for the interface's own address is left as it is */
	for (k = 0; k < ARRAY_SIZE(selves); k++)
		for (len = 0; len < 48; len++)
			CHECK(!pae_own(selves[k], 0x888e, len, selves[k]),
			      "%s: 802.1X for its own address changed (%u bytes)", self_names[k], len);

	/* the rule, frame for frame: 802.1X for any destination but the interface's own goes up for its own */
	for (k = 0; k < ARRAY_SIZE(selves); k++)
		for (i = 0; i < ARRAY_SIZE(protos); i++)
			for (j = 0; j < ARRAY_SIZE(das); j++)
				for (len = 0; len < 48; len++)
					CHECK(pae_own(das[j], protos[i], len, selves[k]) ==
					      (len >= 14 && protos[i] == 0x888e && memcmp(das[j], selves[k], 6) != 0),
					      "%s: type %04x, %u bytes, for %s: destination changed otherwise than for 802.1X not for itself",
					      self_names[k], protos[i], len, da_names[j]);

	/* the length given decides, not the bytes that happen to stand behind it */
	memcpy(e, pae, 6);
	memcpy(e + 6, own, 6);
	e[12] = 0x88;
	e[13] = 0x8e;
	CHECK(!rtw_rx_pae_to_own(e, 13, own), "802.1X one byte short of an Ethernet header: destination changed");
	CHECK(rtw_rx_pae_to_own(e, 14, own), "802.1X of an Ethernet header and nothing more: destination not changed");

	/* against the rule written out once more: any address, the frame's destination near it half of the time */
	for (i = 0; i < 20000; i++) {
		u8 da[6], self[6];
		u16 proto = t_below(&r, 2) ? 0x888e : protos[t_below(&r, ARRAY_SIZE(protos))];
		int want;

		for (j = 0; j < 6; j++)
			self[j] = (u8)t_below(&r, 256);
		if (t_below(&r, 2)) {
			/* the interface's own address or the PAE group address, or one bit of it flipped */
			unsigned int at = t_below(&r, 6);
			u8 flip = t_below(&r, 2) ? (u8)(1u << t_below(&r, 8)) : 0;

			memcpy(da, t_below(&r, 2) ? self : pae, 6);
			da[at] ^= flip;
		} else {
			for (j = 0; j < 6; j++)
				da[j] = (u8)t_below(&r, 256);
		}
		len = t_below(&r, 48);
		want = len >= 14 && proto == 0x888e && memcmp(da, self, 6) != 0;
		CHECK(pae_own(da, proto, len, self) == want,
		      "PAE destination: type %04x, %u bytes, for %02x:%02x:%02x:%02x:%02x:%02x, interface %02x:%02x:%02x:%02x:%02x:%02x",
		      proto, len, da[0], da[1], da[2], da[3], da[4], da[5],
		      self[0], self[1], self[2], self[3], self[4], self[5]);
	}
}

void test_msdu(unsigned long iters, u64 seed)
{
	struct t_rng r = { seed ? seed : 0x9e3779b97f4a7c15ULL };

	test_gate(&r);
	test_gate_link();
	test_ap_forward(seed);
	test_pae_dest(seed);
	test_amsdu_fixed();
	test_subframe_addr();
	test_amsdu_random(iters / 4 + 2000, &r);
}
