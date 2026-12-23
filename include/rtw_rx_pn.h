/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Replay protection: the packet number of a protected frame and the numbers
 * a key still accepts.
 *
 * A transmitter numbers every frame it protects with a key, counting up. A
 * receiver keeps, per key, the smallest number it would still accept and
 * refuses everything below it: a frame recorded off the air and sent again
 * carries a number the key has already seen. The numbers of one key arrive
 * in order per traffic class only (the transmitter queues by priority), so
 * the state is kept per slot: one for each TID, one for data frames without
 * a QoS field and one for management frames.
 *
 * Nothing here knows when to ask. The RX path asks once a frame has passed
 * its integrity check and is about to be delivered in order, and commits the
 * number then; a number committed before the integrity check would let a
 * forged frame move the state.
 *
 * Like the other RX parser headers this one uses no driver or kernel API,
 * so that tools/rx-parser-test can compile and exercise it in user space.
 */
#ifndef __RTW_RX_PN_H__
#define __RTW_RX_PN_H__

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include "rxparse_host.h"
#endif

#define RTW_RX_PN_SLOT_NONQOS	16	/* data frames without a QoS control field */
#define RTW_RX_PN_SLOT_MGMT	17	/* protected management frames */
#define RTW_RX_PN_SLOTS		18

/* per key */
struct rtw_rx_pn {
	u64 next[RTW_RX_PN_SLOTS];	/* the smallest packet number still acceptable */
};

/*
 * The 48-bit packet number of a CCMP header (8 bytes behind the 802.11
 * header): PN0 PN1, a reserved byte, the key ID byte, PN2 .. PN5.
 */
static inline u64 rtw_rx_pn_ccmp(const u8 *h)
{
	return (u64)h[0] | ((u64)h[1] << 8) | ((u64)h[4] << 16) | ((u64)h[5] << 24)
		| ((u64)h[6] << 32) | ((u64)h[7] << 40);
}

/* the 48-bit sequence counter of a TKIP header: TSC1, the WEP seed, TSC0, the key ID byte, TSC2 .. TSC5 */
static inline u64 rtw_rx_pn_tkip(const u8 *h)
{
	return (u64)h[2] | ((u64)h[0] << 8) | ((u64)h[4] << 16) | ((u64)h[5] << 24)
		| ((u64)h[6] << 32) | ((u64)h[7] << 40);
}

/* the reverse of rtw_rx_pn_ccmp(): a CCMP header with the extended IV bit and this key ID */
static inline void rtw_rx_pn_put_ccmp(u8 *h, u64 pn, u8 keyid)
{
	h[0] = (u8)pn;
	h[1] = (u8)(pn >> 8);
	h[2] = 0;
	h[3] = (u8)(0x20 | ((keyid & 3) << 6));
	h[4] = (u8)(pn >> 16);
	h[5] = (u8)(pn >> 24);
	h[6] = (u8)(pn >> 32);
	h[7] = (u8)(pn >> 40);
}

/* the slot of a data frame: its TID, or the one slot of all non-QoS data */
static inline unsigned int rtw_rx_pn_slot(int qos, unsigned int tid)
{
	return qos ? (tid & 0xf) : RTW_RX_PN_SLOT_NONQOS;
}

/*
 * A key was installed, with the receive sequence counter it came with (0 if
 * none): the last number its transmitter has used so far, so the first one
 * acceptable is the next. CCMP numbers start at 1. A TKIP transmitter may
 * start a new key at 0, so a TKIP key without a sequence counter takes 0.
 */
static inline u64 rtw_rx_pn_first(int tkip, u64 rsc)
{
	return (tkip && rsc == 0) ? 0 : rsc + 1;
}

static inline void rtw_rx_pn_reset(struct rtw_rx_pn *st, int tkip, u64 rsc)
{
	u64 next = rtw_rx_pn_first(tkip, rsc);
	unsigned int i;

	for (i = 0; i < RTW_RX_PN_SLOTS; i++)
		st->next[i] = next;
}

/* whether a frame with this packet number is not a replay */
static inline int rtw_rx_pn_fresh(const struct rtw_rx_pn *st, unsigned int slot, u64 pn)
{
	return pn >= st->next[slot];
}

/*
 * A frame with this packet number passed its integrity check and is being
 * delivered. After the last number of the 48-bit space nothing is fresh.
 */
static inline void rtw_rx_pn_commit(struct rtw_rx_pn *st, unsigned int slot, u64 pn)
{
	st->next[slot] = pn + 1;
}

/*
 * The largest packet number the key has accepted in any slot, 0 if none:
 * what a single counter (firmware that receives while the host sleeps) has
 * to start from.
 */
static inline u64 rtw_rx_pn_highest(const struct rtw_rx_pn *st)
{
	u64 max = 0;
	unsigned int i;

	for (i = 0; i < RTW_RX_PN_SLOTS; i++)
		if (st->next[i] > max)
			max = st->next[i];
	return max ? max - 1 : 0;
}

/*
 * Whether a fragment with packet number pn may follow one with prev in the
 * same MSDU. CCMP: the numbers of an MSDU's fragments are consecutive
 * (IEEE 802.11-2020 12.5.3.4.4 d); anything else is a fragment spliced in
 * from another MSDU. TKIP: only increasing, its MIC covers the whole MSDU.
 */
static inline int rtw_rx_pn_frag_follows(int ccmp, u64 prev, u64 pn)
{
	return ccmp ? pn == prev + 1 : pn > prev;
}

/*
 * What a key that user space hands over is to the key in place.
 *
 * The numbers of a key are counted once. A key that is handed over a second
 * time (a handshake message that was sent again, or recorded and replayed,
 * makes user space do that) is the same key: its replay state must not go
 * back, or every frame recorded since the first time is fresh again, and its
 * transmit number must not start over, or two frames go out under one key
 * with one number. So the bytes decide, not the call: the same cipher and
 * the same bytes as the key in place change nothing at all.
 */
enum rtw_key_handover {
	RTW_KEY_FIRST,		/* no key in place */
	RTW_KEY_REINSTALL,	/* the key in place, handed over again */
	RTW_KEY_REPLACE,	/* another key than the one in place */
	RTW_KEY_REMOVE,		/* the key is taken away */
};

/* whether two keys are the same len bytes; the time taken does not depend on where they differ */
static inline int rtw_key_bytes_same(const u8 *a, const u8 *b, unsigned int len)
{
	u8 diff = 0;
	unsigned int i;

	for (i = 0; i < len; i++)
		diff |= (u8)(a[i] ^ b[i]);
	return diff == 0;
}

/*
 * in_place: the slot holds a key of this association, of cipher_in_place.
 * has_key: what is handed over is a key (not "none"), of cipher.
 * same_bytes: rtw_key_bytes_same() of all the key material of the two.
 */
static inline enum rtw_key_handover rtw_key_handover_kind(int in_place, int cipher_in_place,
							  int has_key, int cipher, int same_bytes)
{
	if (!has_key)
		return RTW_KEY_REMOVE;
	if (!in_place)
		return RTW_KEY_FIRST;
	if (cipher_in_place == cipher && same_bytes)
		return RTW_KEY_REINSTALL;
	return RTW_KEY_REPLACE;
}

/*
 * RX replay state of one key: the pairwise key of a station, or the group
 * key with one key ID. pn is the state of the key that is in place.
 *
 * A key that replaces another reaches the software paths at once and the
 * hardware later, from the command thread, and frames the hardware decrypted
 * with the old key are still on their way through the RX path then. Their
 * packet numbers are far above anything the new key will send for a long
 * time: one of them committed into the new key's state makes every frame of
 * the new key a replay. So the new state is not put in place when the key is
 * handed over (rtw_rx_key_set), but when the set-key command that carries
 * the replacement has written the hardware key and the RX path holds no
 * frame of the old one (rtw_rx_key_switch_finish). In between the
 * replacement waits here, named by a generation number the command carries:
 * the same key written again after a hardware reset, or a command a later
 * replacement has overtaken, switches nothing.
 *
 * The slot of management frames is the exception. They are decrypted in
 * software, with the key as it is handed over, so their slot changes keys
 * at that moment and the later switch leaves it alone.
 *
 * The RX path can only vouch for the frames it holds. A frame the hardware
 * decrypted with the old key may still be in the chip or on the bus when the
 * state switches, and nothing in its descriptor says which key decrypted it.
 * Its packet number does, most of the time: the numbers of a key count up
 * from the key's first one, so for a guard time after the switch a frame the
 * hardware decrypted is taken for the new key's only if its number lies in
 * the window the new key can have reached by then, RTW_RX_KEY_GUARD_PNS
 * numbers from its first; any other is a leftover of the old key and is
 * dropped on arrival (rtw_rx_key_leftover). The counter is the key's, not a
 * traffic class's, so the window is anchored on the key and not on a slot.
 * A frame the hardware left encrypted is exempt: software verifies it with
 * the key in place, which only a frame of that key passes.
 *
 * What the window cannot tell apart, and which way each case fails:
 *  - an old key that had used fewer numbers than the window is wide: its
 *    leftovers lie inside the window. One that is accepted makes the frames
 *    of the new key in its slot replays until the new key's counter has
 *    passed it. That is a bound in packet numbers, not in time. Someone who
 *    recorded an early frame of the old key can aim for it: one replayed
 *    frame is delivered;
 *  - a peer that sends more than the window's width between taking the new
 *    key into use and the end of the guard time: its frames beyond the
 *    window are dropped until the guard time is over;
 *  - a leftover that arrives after the guard time is taken for the new
 *    key's, as every leftover would be without the guard.
 *
 *  - while the hardware key is written, and for a moment after, every frame
 *    of the key is dropped on arrival, the ones the new key protects as
 *    well: 20 to 30 ms of good frames for each replacement.
 *
 * Contexts. A key is handed over, and its replacement started and finished,
 * in process context, serialized by the caller (one mutex), and each of the
 * three keeps the RX walk out while it writes. So every field but pn.next[]
 * is written either with the walk held or by the walk itself (the arrival of
 * a frame), never by two contexts at once, and the walk never reads a
 * half-written number. pn.next[] is also written by whoever delivers a
 * frame: the walk, a reorder timer, the switch.
 */
struct rtw_rx_key {
	struct rtw_rx_pn pn;
	u64 pending_rsc;	/* receive sequence counter of the waiting replacement */
	u64 first;		/* guard time: the first packet number of the key in place */
	u64 guard_end;		/* guard time: the tick it ends at */
	u8 installed;		/* a key is in place */
	u8 gen;			/* generation of the last replacement, never 0 */
	u8 pending;		/* a replacement waits for its set-key command */
	u8 pending_tkip;
	u8 rekeying;		/* the hardware key is being replaced */
	u8 guard;		/* leftovers of the replaced key may still arrive */
	/*
	 * A pairwise key only: the key and the TKIP MIC key software decrypts
	 * and verifies with, as of the last hand-over. Written with the walk
	 * held, in the step that drops the station's queued fragments, so a
	 * fragment in the queue and the next one to arrive were decrypted
	 * with the same key.
	 */
	u8 sw_key[16];
	u8 sw_mic[8];
};

/*
 * How many packet numbers from its first one a new key can have used when
 * its guard time ends: more than a second of the densest stream of frames an
 * 802.11ac link carries, and what the peer sent while the set-key command
 * waited for its turn.
 */
#define RTW_RX_KEY_GUARD_PNS	(1ULL << 17)

/*
 * A key was handed over, with the receive sequence counter it came with (0
 * if none). The first key starts its state at once: there is no older key
 * whose frames could still arrive. A key that replaces one waits. A cipher
 * without packet numbers (has_pn 0: WEP, or the key taken away) leaves no
 * state. Neither of the two has a replacement under way: one that a set-key
 * command had started, and that the hand-over of "no key" then took away,
 * must not leave the key blocked for the next first key.
 */
static inline void rtw_rx_key_set(struct rtw_rx_key *key, int has_pn, int tkip, u64 rsc)
{
	if (!has_pn) {
		key->installed = 0;
		key->pending = 0;
		key->rekeying = 0;
		key->guard = 0;
	} else if (!key->installed) {
		rtw_rx_pn_reset(&key->pn, tkip, rsc);
		key->first = key->pn.next[0];
		key->installed = 1;
		key->rekeying = 0;
		key->guard = 0;
	} else {
		key->pn.next[RTW_RX_PN_SLOT_MGMT] = rtw_rx_pn_first(tkip, rsc);
		key->pending_rsc = rsc;
		key->pending_tkip = (u8)!!tkip;
		if (++key->gen == 0)
			key->gen = 1;
		key->pending = 1;
	}
}

/* what a set-key command built now carries: the generation of the waiting replacement, 0 if none waits */
static inline u8 rtw_rx_key_cmd_gen(const struct rtw_rx_key *key)
{
	return key->pending ? key->gen : 0;
}

/* whether the command that carries gen is the one the waiting replacement waits for */
static inline int rtw_rx_key_switch_due(const struct rtw_rx_key *key, u8 gen)
{
	return gen && key->pending && key->gen == gen;
}

/*
 * The command that carries gen is about to write the hardware key. Until
 * rtw_rx_key_switch_finish() a frame that arrives protected with this key
 * may have been decrypted with either key, or with half of each.
 */
static inline void rtw_rx_key_switch_start(struct rtw_rx_key *key, u8 gen)
{
	if (rtw_rx_key_switch_due(key, gen))
		key->rekeying = 1;
}

/* whether frames protected with this key are to be dropped on arrival */
static inline int rtw_rx_key_blocked(const struct rtw_rx_key *key)
{
	return key->rekeying;
}

/*
 * The hardware has the replacement and the RX path holds no frame of the old
 * key: the new state takes over. Until the tick guard_end, frames the
 * hardware decrypted are told apart by their number (rtw_rx_key_leftover).
 */
static inline void rtw_rx_key_switch_finish(struct rtw_rx_key *key, u64 guard_end)
{
	u64 mgmt = key->pn.next[RTW_RX_PN_SLOT_MGMT];

	rtw_rx_pn_reset(&key->pn, key->pending_tkip, key->pending_rsc);
	key->pn.next[RTW_RX_PN_SLOT_MGMT] = mgmt;
	key->first = rtw_rx_pn_first(key->pending_tkip, key->pending_rsc);
	key->guard_end = guard_end;
	key->guard = 1;
	key->pending = 0;
	key->rekeying = 0;
}

/* whether the key is in the guard time of a replacement, as far as it knows: ask rtw_rx_key_leftover() then */
static inline int rtw_rx_key_guarded(const struct rtw_rx_key *key)
{
	return key->guard;
}

/*
 * The key just handed over is in place as a first key: start its guard time
 * as well. The slot may have held a key until a moment ago (taken away and
 * given again, a station that associates again), and frames the hardware
 * decrypted with that one may still arrive. Does nothing while a replacement
 * waits: its guard time starts at the switch.
 */
static inline void rtw_rx_key_guard_arm(struct rtw_rx_key *key, u64 guard_end)
{
	if (!key->installed || key->pending)
		return;
	key->guard_end = guard_end;
	key->guard = 1;
}

/*
 * Whether a frame that arrives now, protected with this key and carrying
 * packet number pn, is a leftover of the key this one replaced: to be
 * dropped, without touching the state. hw_decrypted: the hardware decrypted
 * it, with whichever key it had then. Ends the guard time when now has
 * reached its end. The comparison of pn is one unsigned subtraction: a number
 * below the first is as far outside the window as one beyond it.
 */
static inline int rtw_rx_key_leftover(struct rtw_rx_key *key, int hw_decrypted, u64 pn, u64 now)
{
	if (!key->guard)
		return 0;
	if (now >= key->guard_end) {
		key->guard = 0;
		return 0;
	}
	return hw_decrypted && pn - key->first >= RTW_RX_KEY_GUARD_PNS;
}

/*
 * Frames that wait for their key. On a WPA-PSK station link, a unicast frame
 * the MAC left encrypted may arrive between the association and the moment
 * the pairwise key is handed over; it is parked and released when the key is
 * there, instead of failing decryption now. Only a frame that software
 * decryption will verify at its release may wait: one the MAC decrypted
 * would be delivered then with nothing checked, and so would one of a cipher
 * the software paths do not verify (verified: TKIP and CCMP).
 */
static inline int rtw_rx_park_wanted(int station, int group, int verified_cipher, int decrypted,
				     int wpa_psk, int key_ready)
{
	return station && !group && verified_cipher && !decrypted && wpa_psk && !key_ready;
}

/*
 * A parked frame keeps what it was validated against: its station, and
 * pointers into it (reorder control, replay state). It goes on only if that
 * station is still the one its transmitter address finds: parked is the
 * station of the validation, hashed the one in the table now (NULL if none).
 */
static inline int rtw_rx_park_release_ok(const void *parked, const void *hashed)
{
	return parked && parked == hashed;
}

/*
 * The key ID a protected frame sent to one station may name. A data frame of
 * CCMP or TKIP, or a management frame (CCMP), sent to one station is
 * protected with the pairwise key of its link, and this driver installs a
 * pairwise key under key ID 0 alone (it does not offer Extended Key ID). Such
 * a frame whose header names another ID is refused, ahead of any decryption:
 * the driver does not check which key the MAC decrypted a data frame with,
 * and software decryption takes the pairwise key whatever the frame names.
 * WEP frames (default keys 0-3) and group-addressed frames (named by their
 * group key's ID, or protected by an integrity element) are not this rule's.
 *
 * pairwise: the frame is sent to one station and is of CCMP or TKIP (a data
 * frame, decryptor()) or a protected management frame (validate_mgmt_protect());
 * keyid: the key ID its header names (bits 6-7 of the fourth byte of a CCMP or
 * TKIP header).
 */
static inline int rtw_rx_keyid_refused(int pairwise, unsigned int keyid)
{
	return pairwise && keyid != 0;
}

#endif /* __RTW_RX_PN_H__ */
