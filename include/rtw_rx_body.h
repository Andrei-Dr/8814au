/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The lengths behind the parser: what the RX path reads in the body of a
 * frame once it is decrypted and reassembled, and how much of it there has
 * to be first.
 *
 * Each rule here is the length test of one reader in the driver, apart from
 * the frame and station structures it reads them out of, so that a
 * user-space test (tools/rx-body-test) can run it on buffers of exactly the
 * length it allows. The readers call these and nothing else for the test.
 *
 * Like the other RX parser headers this one uses no driver or kernel API.
 */
#ifndef __RTW_RX_BODY_H__
#define __RTW_RX_BODY_H__

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/string.h>
#else
#include "rxparse_host.h"
#endif
#include "rtw_rx_frame.h"	/* rtw_rx_mgmt_fixed_len() */
#include "rtw_sta_session.h"	/* rtw_sta_session_same() */

/* --- EAPOL (parsing_eapol_packet()) --- */

#define RTW_EAPOL_HDR_LEN		4	/* version, type, body length */
#define RTW_EAPOL_KEY_END		99	/* 802.1X header and key descriptor, to the key data length */
#define RTW_EAPOL_KEY_INFO_OFF		5	/* key information, big endian */
#define RTW_EAPOL_KEY_DATA_LEN_OFF	97	/* key data length, big endian */
#define RTW_EAPOL_KEY_INFO_KEY_TYPE	0x0008	/* pairwise */
#define RTW_EAPOL_KEY_INFO_ACK		0x0080
#define RTW_EAPOL_KEY_INFO_MIC		0x0100

enum rtw_eapol_kind {
	RTW_EAPOL_SHORT = 0,	/* too short for what its type says it is */
	RTW_EAPOL_START,	/* EAPOL-Start without a body */
	RTW_EAPOL_EAP,		/* an EAP packet */
	RTW_EAPOL_GROUP_1,	/* WPA group key handshake */
	RTW_EAPOL_GROUP_2,
	RTW_EAPOL_4WAY_1,	/* 4-way handshake */
	RTW_EAPOL_4WAY_2,
	RTW_EAPOL_4WAY_3,
	RTW_EAPOL_4WAY_4,
};

/*
 * Which message an EAPOL packet of len bytes at p is, read as the driver
 * logs it: every packet that is neither an EAPOL-Start without a body nor
 * an EAP packet is taken for a key frame, whose descriptor has to be there
 * up to its key data length. Nothing past len is read.
 */
static inline enum rtw_eapol_kind rtw_eapol_kind(const u8 *p, u32 len)
{
	u16 info, data_len;

	if (len < RTW_EAPOL_HDR_LEN)
		return RTW_EAPOL_SHORT;
	if (p[1] == 1 && p[2] == 0 && p[3] == 0)
		return RTW_EAPOL_START;
	if (p[1] == 0)
		return RTW_EAPOL_EAP;
	if (len < RTW_EAPOL_KEY_END)
		return RTW_EAPOL_SHORT;

	info = ((u16)p[RTW_EAPOL_KEY_INFO_OFF] << 8) | p[RTW_EAPOL_KEY_INFO_OFF + 1];
	data_len = ((u16)p[RTW_EAPOL_KEY_DATA_LEN_OFF] << 8) | p[RTW_EAPOL_KEY_DATA_LEN_OFF + 1];

	if (!(info & RTW_EAPOL_KEY_INFO_KEY_TYPE))
		return info & RTW_EAPOL_KEY_INFO_ACK ? RTW_EAPOL_GROUP_1 : RTW_EAPOL_GROUP_2;
	if (info & RTW_EAPOL_KEY_INFO_MIC) {
		if (data_len == 0)
			return RTW_EAPOL_4WAY_4;
		return info & RTW_EAPOL_KEY_INFO_ACK ? RTW_EAPOL_4WAY_3 : RTW_EAPOL_4WAY_2;
	}
	return RTW_EAPOL_4WAY_1;
}

/* --- IPv4 and TCP headers of an Ethernet frame (rtw_st_ctl_rx()) --- */

#define RTW_BODY_ETH_HLEN	14
#define RTW_BODY_IPV4_HLEN	20	/* without options */
#define RTW_BODY_TCP_HLEN	20	/* without options */

/*
 * Where the TCP header of the Ethernet frame of len bytes at eth starts:
 * the frame carries IPv4 and TCP, and holds the IP header as long as its
 * IHL says and the fixed TCP header behind that. 0 when it is not such a
 * frame or does not hold both headers. An IHL below 5 (20 bytes) is no
 * IPv4 header: what it would put the TCP header on is the IP header.
 *
 * Only a packet whose version is 4, and only the first fragment of a
 * datagram (fragment offset 0; More Fragments may be set): behind the IP
 * header of any later fragment is the middle of the TCP segment, not its
 * header.
 */
static inline u32 rtw_rx_ipv4_tcp_off(const u8 *eth, u32 len)
{
	const u8 *ip = eth + RTW_BODY_ETH_HLEN;
	u32 ihl, tot_len;

	if (len < RTW_BODY_ETH_HLEN + RTW_BODY_IPV4_HLEN || eth[12] != 0x08 || eth[13] != 0x00)
		return 0;
	if ((ip[0] >> 4) != 4)
		return 0;
	/* fragment offset: the low 5 bits of byte 6 and byte 7 (DF and MF are the bits above) */
	if ((ip[6] & 0x1f) != 0 || ip[7] != 0)
		return 0;
	if (ip[9] != 6)
		return 0;
	ihl = (u32)(ip[0] & 0x0f) * 4;
	if (ihl < RTW_BODY_IPV4_HLEN)
		return 0;
	/*
	 * The datagram (its total length) holds both headers, and the frame
	 * holds the datagram: what follows it in the frame (Ethernet padding, a
	 * trailer) is no part of it, and a first fragment too short for the TCP
	 * header has none to read. This also keeps the TCP header in the frame.
	 */
	tot_len = ((u32)ip[2] << 8) | ip[3];
	if (tot_len < ihl + RTW_BODY_TCP_HLEN || RTW_BODY_ETH_HLEN + tot_len > len)
		return 0;
	return RTW_BODY_ETH_HLEN + ihl;
}

/* --- TKIP: the Michael MIC (recvframe_chkmic()) --- */

#define RTW_BODY_TKIP_MIC_LEN	8

/*
 * The bytes the Michael MIC of a decrypted TKIP frame of len bytes covers:
 * the body behind the header (hdrlen) and IV, up to the MIC, which takes
 * the 8 bytes before the ICV. 0 when the frame is too short to hold the
 * MIC; else 1, with *data_len set, and the MIC at body + *data_len.
 */
static inline int rtw_rx_tkip_mic_body(u32 len, u32 hdrlen, u32 iv_len, u32 icv_len, u32 *data_len)
{
	if (len < hdrlen + iv_len + icv_len + RTW_BODY_TKIP_MIC_LEN)
		return 0;
	*data_len = len - hdrlen - iv_len - icv_len - RTW_BODY_TKIP_MIC_LEN;
	return 1;
}

/* what becomes of a TKIP frame once its MIC is computed */
enum rtw_rx_mic_verdict {
	RTW_RX_MIC_TAKE,	/* the MIC is right: the frame goes on */
	RTW_RX_MIC_GONE,	/* its association ended on the way: dropped, nothing reported */
	RTW_RX_MIC_BAD,		/* wrong MIC, or its key not in place: dropped */
	RTW_RX_MIC_REPORT,	/* wrong MIC, a failure for TKIP countermeasures: dropped and reported */
	RTW_RX_MIC_REKEY,	/* wrong MIC while a replacement key waits for the hardware: dropped, not reported */
};

/*
 * The verdict on a TKIP frame whose MIC was computed with the key of the
 * station it was validated with. mic_ok: the MIC is right. now: that
 * station's session, read after the last read of its MIC key; then: the
 * session recorded when the frame was bound to the station
 * (recv_frame_hdr.sta_session). keyed: the key the MIC was computed with
 * is in place, read with the MIC key (a group frame without its group key
 * is refused before). replacing: a key that replaces the one in place (a
 * pairwise key, or the group key of the frame's key ID) waits for its
 * set-key command (struct rtw_rx_key pending), read with the MIC key.
 * decrypted: the MAC decrypted the frame.
 * key_current: not a group-addressed frame under a key index other than
 * the one in use.
 *
 * A join zeroes the pairwise key of a station that associates again in
 * place, and its handshake installs the new one later. In between, the MAC
 * can still decrypt the frames of the key before with the one it holds, and
 * their MIC would be computed with a MIC key of zeroes: a failure for every
 * such frame, or a frame taken under a key anyone knows. A frame whose key
 * is not in place is dropped whatever its MIC says and never reported.
 *
 * The pool entry of a station that left is zeroed and handed out again,
 * MIC key and all, and a station that associates again in place gets a new
 * key; neither keeps the RX path out. A frame of an association that is
 * over is checked with another association's key, or a half-zeroed one: it
 * is dropped whatever its MIC says, and its MIC failure, which would count
 * toward TKIP countermeasures (two in 60 s close the link), is never
 * reported. The session moves before the entry is zeroed or handed out
 * again, and a join that keeps the entry ends it while it zeroes the
 * pairwise key (rtw_sta_pairwise_key_forget()), so a read of the key that
 * saw either is followed by a read of the session that sees it moved.
 *
 * A key that replaces one, a pairwise key or a group key rekeyed into the
 * key ID in use, reaches the MIC key at its hand-over, and the MAC only
 * with its set-key command, later. In between, a frame the
 * MAC decrypted under the key before has its MIC computed with the new MIC
 * key and fails. Software cannot tell such a frame from a forged one (a
 * frame software decrypted is marked decrypted as well), so while the
 * replacement waits a wrong MIC is a rekey drop and is never reported. A
 * right MIC is a frame of the new key, and is taken.
 */
static inline enum rtw_rx_mic_verdict rtw_rx_tkip_mic_verdict(int mic_ok, u32 now, u32 then, int keyed,
							      int replacing, int decrypted, int key_current)
{
	if (!rtw_sta_session_same(now, then))
		return RTW_RX_MIC_GONE;
	if (!keyed)
		return RTW_RX_MIC_BAD;
	if (mic_ok)
		return RTW_RX_MIC_TAKE;
	if (replacing)
		return RTW_RX_MIC_REKEY;
	return decrypted && key_current ? RTW_RX_MIC_REPORT : RTW_RX_MIC_BAD;
}

/* what becomes of a unicast CCMP or TKIP frame (data or management) at decryption */
enum rtw_rx_pairwise_verdict {
	RTW_RX_PAIRWISE_TAKE,		/* it goes on */
	RTW_RX_PAIRWISE_NO_KEY,		/* its station's pairwise key is not in place: dropped */
	RTW_RX_PAIRWISE_GONE,		/* its association ended while software decrypted it: dropped */
};

/*
 * The verdict on a unicast CCMP or TKIP frame of a station, once it is
 * decrypted. keyed: the station's pairwise key is in place (struct
 * rtw_rx_key installed), read after the session recorded when the frame was
 * bound to the station, and before any byte of the key. sw: software
 * decrypted the frame with that key; 0 when the MAC did, or when nothing was
 * decrypted because keyed is 0. now: the station's session, read after the
 * last byte of the key; then: the session recorded at the bind.
 *
 * Software decrypts a unicast frame with the key RX took over for the
 * station (sw_key). Until a key is in place those bytes are zeroes: before
 * the first key of an association is handed over, and from the moment a
 * join that keeps the entry zeroes it (rtw_sta_pairwise_key_forget()) to the
 * handshake's key. A frame encrypted under a key of zeroes is one anyone can
 * make, so it is dropped whatever decryption said, and so is a frame the MAC
 * decrypted then: its key, if any, is not this association's.
 *
 * A key is put in place with the RX walk held (rtw_rx_key_install(),
 * rtw_rx_key_install_sta()): keyed and the key's bytes change in one step
 * between two walks, so a frame that reads keyed set reads that key whole,
 * and this is the one place that asks.
 *
 * The zeroing does not keep the RX walk out. It ends the session before its
 * first byte and begins it again after its last, so a frame bound before or
 * during it whose key read saw a zeroed byte reads a session that moved, and
 * a frame bound after it reads no key in place.
 */
static inline enum rtw_rx_pairwise_verdict rtw_rx_pairwise_verdict(int keyed, int sw, u32 now, u32 then)
{
	if (!keyed)
		return RTW_RX_PAIRWISE_NO_KEY;
	if (sw && !rtw_sta_session_same(now, then))
		return RTW_RX_PAIRWISE_GONE;
	return RTW_RX_PAIRWISE_TAKE;
}

/* --- 802.11 to Ethernet (wlanhdr_to_ethhdr()) --- */

#define RTW_BODY_SNAP_LEN	6	/* LLC (3 bytes) and SNAP OUI (3 bytes) */
#define RTW_BODY_ETH_P_AARP	0x80f3
#define RTW_BODY_ETH_P_IPX	0x8137

enum rtw_rx_llc {
	RTW_RX_LLC_SHORT = -1,	/* no room for an LLC/SNAP header and an EtherType */
	RTW_RX_LLC_KEEP = 0,	/* not translated: the whole body follows an 802.3 length */
	RTW_RX_LLC_STRIP = 1,	/* RFC 1042 or bridge tunnel: replaced by an Ethernet header */
};

/*
 * How the MSDU at body_off of a data frame of len bytes (behind the
 * header, IV and mesh control; the ICV already off) becomes an Ethernet
 * frame. Its first 8 bytes are read, an LLC/SNAP header and an EtherType,
 * as mac80211 asks for them too: a shorter body is RTW_RX_LLC_SHORT and
 * nothing of it is read. RFC 1042 encapsulation is stripped except for
 * IPX and AppleTalk ARP (which bridge tunnel encapsulation carries, also
 * stripped), as in IEEE 802.1H.
 */
static inline enum rtw_rx_llc rtw_rx_llc_kind(const u8 *frame, u32 len, u32 body_off)
{
	static const u8 rfc1042[RTW_BODY_SNAP_LEN] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00 };
	static const u8 bridge_tunnel[RTW_BODY_SNAP_LEN] = { 0xaa, 0xaa, 0x03, 0x00, 0x00, 0xf8 };
	const u8 *llc;
	u16 type;

	if (len < body_off + RTW_BODY_SNAP_LEN + 2)
		return RTW_RX_LLC_SHORT;

	llc = frame + body_off;
	type = ((u16)llc[RTW_BODY_SNAP_LEN] << 8) | llc[RTW_BODY_SNAP_LEN + 1];
	if ((!memcmp(llc, rfc1042, RTW_BODY_SNAP_LEN) && type != RTW_BODY_ETH_P_IPX && type != RTW_BODY_ETH_P_AARP)
	    || !memcmp(llc, bridge_tunnel, RTW_BODY_SNAP_LEN))
		return RTW_RX_LLC_STRIP;
	return RTW_RX_LLC_KEEP;
}

/* --- protected management frames (validate_mgmt_protect()) --- */

/*
 * The body of a protected management frame of len bytes of subtype stype
 * (subtype bits in place), once its CCMP header (iv_len) and MIC (icv_len)
 * are off: 0 when the frame does not hold them and the fixed fields of its
 * subtype behind them, else 1 with *data_len set. The parser checked the
 * fixed fields against the encrypted length; the handlers read them from
 * the decrypted one.
 */
static inline int rtw_rx_mgmt_prot_body(u32 len, u32 hdrlen, u32 iv_len, u32 icv_len, u8 stype, u32 *data_len)
{
	if (len < hdrlen + iv_len + icv_len + rtw_rx_mgmt_fixed_len(stype))
		return 0;
	*data_len = len - hdrlen - iv_len - icv_len;
	return 1;
}

#endif /* __RTW_RX_BODY_H__ */
