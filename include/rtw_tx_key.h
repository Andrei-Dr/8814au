/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The transmit side of a pairwise key hand-over: the decisions, without the
 * driver around them, so that tools/rx-parser-test can run them on a host.
 *
 * A data frame is bound to its key when it enters TX: the cipher, the
 * packet number, a copy of the key for software encryption, and whether the
 * MAC encrypts it. It is sent later. A frame the MAC encrypts meets its key
 * only in the chip, so between the two moments the security CAM entry must
 * still hold the key the number was drawn for.
 *
 * One byte per station says where it stands (sta_xmit_priv.tx_key_gen):
 * bit 0 is the hold, set while a hand-over lets the frames of the old key
 * out and refuses new ones; bits 7..1 count the times the key the MAC may
 * be asked for has changed or left the CAM. A frame carries the byte it
 * was bound under. A frame marked for the MAC whose count is not the
 * station's is stale: its number belongs to a key the CAM no longer holds,
 * and it is dropped. A frame encrypted in software carries its own key and
 * number and is never stale.
 */
#ifndef __RTW_TX_KEY_H__
#define __RTW_TX_KEY_H__

#include "rtw_rx_pn.h"

#define RTW_TX_KEY_HOLD		0x01
#define RTW_TX_KEY_DRAIN_MS	200	/* the longest a hand-over waits for old frames to leave */

/* new frames of the station are refused */
static inline int rtw_tx_key_held(u8 gen)
{
	return gen & RTW_TX_KEY_HOLD;
}

static inline u8 rtw_tx_key_hold(u8 gen)
{
	return gen | RTW_TX_KEY_HOLD;
}

static inline u8 rtw_tx_key_release(u8 gen)
{
	return gen & (u8)~RTW_TX_KEY_HOLD;
}

/* the key left the CAM, or another one is about to be written: a hold stays as it is */
static inline u8 rtw_tx_key_bump(u8 gen)
{
	return (u8)(gen + 2);
}

/*
 * The owner flag is cleared (the entry is about to be cleared or the table
 * wiped). Only a flag that was set had frames marked for the MAC behind it.
 */
static inline u8 rtw_tx_key_out_of_hw(u8 gen, int was_in_hw)
{
	return was_in_hw ? rtw_tx_key_bump(gen) : gen;
}

/* the software key and number are switched: frames are taken again, under a new count */
static inline u8 rtw_tx_key_switch(u8 gen)
{
	return rtw_tx_key_release(rtw_tx_key_bump(gen));
}

/*
 * At serialization: sta_gen is the station's byte now, frame_gen the one
 * the frame was bound under. During the hold of its own count a frame still
 * leaves: that is what the hold waits for.
 */
static inline int rtw_tx_key_frame_stale(u8 sta_gen, u8 frame_gen, int encrypt, int sw_encrypt)
{
	if (!((sta_gen ^ frame_gen) & (u8)~RTW_TX_KEY_HOLD))
		return 0;
	return encrypt && !sw_encrypt;
}

/*
 * A set-key command wrote the CAM. It may hand the key to the MAC for TX
 * only if no hand-over started since the command copied the key bytes
 * (cmd_gen: the station's byte then): otherwise the CAM holds a key the
 * software side has left already.
 */
static inline int rtw_tx_key_cmd_current(u8 sta_gen, u8 cmd_gen)
{
	return !rtw_tx_key_held(sta_gen) && sta_gen == cmd_gen;
}

/*
 * The same for a command that says which association it was made for
 * (has_session; same_session: the station's entry is still in it). The
 * entry's byte starts over with every association, and two associations
 * that went through the same steps hold the same byte: the byte alone
 * would let a command of the association before hand its key to the MAC
 * for the one after. A command that does not say (a default key written
 * directly) goes by the byte, as before.
 */
static inline int rtw_tx_key_cmd_takes(u8 sta_gen, u8 cmd_gen, int has_session, int same_session)
{
	if (has_session && !same_session)
		return 0;
	return rtw_tx_key_cmd_current(sta_gen, cmd_gen);
}

/*
 * Whether a hand-over must let old frames out first: only when a key goes
 * (replaced or removed) that the MAC may be using for frames on their way.
 */
static inline int rtw_tx_key_drain_wanted(enum rtw_key_handover kind, int key_in_hw)
{
	return key_in_hw && (kind == RTW_KEY_REPLACE || kind == RTW_KEY_REMOVE);
}

/*
 * Before a station's pairwise entry is cleared from the CAM (cam_entry: the
 * CAM holds one for its address): whether frames the MAC may still encrypt
 * with it must leave first. A station that is still there says it: a key
 * that was in the MAC had frames marked for it, a cleared flag means a
 * hand-over let them out already or none were marked. A station that is
 * gone says nothing, so they are waited for. The wait starts at AIR.
 */
static inline int rtw_tx_key_clear_drain_wanted(int cam_entry, int sta_found, int was_in_hw)
{
	return cam_entry && (!sta_found || was_in_hw);
}

/*
 * AP side, after a station's pairwise key is set (has_key) or removed:
 * whether its data frames are refused, only EAPOL passing. In a BSS that
 * uses 802.1X keys a station without a key is refused, as a station that
 * has just associated is: nothing goes to it in the clear.
 */
static inline int rtw_tx_key_ap_blocked(int has_key, int uses_8021x)
{
	return !has_key && uses_8021x;
}

/*
 * The drain, one look at a time. QUEUES: wait until the station's own
 * queues are empty, with the CAM still holding the old key. AIR: wait until
 * no data transfer is in flight and the chip's queues are empty; every
 * dequeue is blocked once a look finds work. A key that is removed owes its
 * queued frames nothing and starts at AIR. The outcome is DONE, or TIMEOUT
 * at the bound (counted; what is still queued is stale and dropped, and
 * what is in a transfer or the chip leaves under whatever key the CAM holds
 * when the MAC sends it: rtw_tx_key_first_pn()), or STOP when the device
 * is gone or the driver stops: nothing more will be sent.
 *
 * The station's count moves when the wait leaves QUEUES (for AIR, at the
 * bound or at a stop), or with the hold when the wait starts at AIR. From
 * then on every frame still bound under the old count is stale, queued or
 * released from a power-save queue later, whether or not the dequeue is
 * ever blocked. Only a look made after that move can find the air empty.
 */
enum rtw_tx_drain {
	RTW_TX_DRAIN_QUEUES,
	RTW_TX_DRAIN_AIR,
	RTW_TX_DRAIN_DONE,
	RTW_TX_DRAIN_TIMEOUT,
	RTW_TX_DRAIN_STOP,
};

static inline enum rtw_tx_drain rtw_tx_key_drain_start(enum rtw_key_handover kind)
{
	return kind == RTW_KEY_REPLACE ? RTW_TX_DRAIN_QUEUES : RTW_TX_DRAIN_AIR;
}

static inline int rtw_tx_key_drain_over(enum rtw_tx_drain phase)
{
	return phase != RTW_TX_DRAIN_QUEUES && phase != RTW_TX_DRAIN_AIR;
}

static inline enum rtw_tx_drain rtw_tx_key_drain_step(enum rtw_tx_drain phase, unsigned int sta_queued,
						      unsigned int bufs_out, unsigned int chip_queued,
						      unsigned int elapsed_ms, int stopping)
{
	if (rtw_tx_key_drain_over(phase))
		return phase;
	if (stopping)
		return RTW_TX_DRAIN_STOP;
	if (phase == RTW_TX_DRAIN_QUEUES && !sta_queued)
		phase = RTW_TX_DRAIN_AIR;
	if (phase == RTW_TX_DRAIN_AIR && !bufs_out && !chip_queued)
		return RTW_TX_DRAIN_DONE;
	if (elapsed_ms >= RTW_TX_KEY_DRAIN_MS)
		return RTW_TX_DRAIN_TIMEOUT;
	return phase;
}

/* the look that took the wait from "from" to "to" moves the station's count */
static inline int rtw_tx_key_drain_moves_count(enum rtw_tx_drain from, enum rtw_tx_drain to)
{
	return from == RTW_TX_DRAIN_QUEUES && to != RTW_TX_DRAIN_QUEUES;
}

/*
 * After the count moved: a frame may have been serialized under the old
 * count between the look and the move. A DONE of that look does not count;
 * the wait looks at the air again.
 */
static inline enum rtw_tx_drain rtw_tx_key_drain_after_move(enum rtw_tx_drain phase)
{
	return phase == RTW_TX_DRAIN_DONE ? RTW_TX_DRAIN_AIR : phase;
}

/*
 * The transmit number a pairwise key starts from when a hand-over writes it
 * (a first key, a replacement or a removal): the caller's (seq), or the
 * station's own (old_pn, sta_info.dot11txpn: the last number it drew, under
 * whatever key it had) when that is higher. The IV macros increment before
 * use, so the key's first number is one above the value returned.
 *
 * Frames of an earlier key that were still in a transfer or in the chip
 * when a wait reached its bound (a hand-over's, a clear's, or the one
 * before the whole table is wiped) leave under whatever key the CAM holds
 * when the MAC sends them, possibly a key written later. A station that
 * keeps its entry never draws a CCMP or TKIP number twice, under any of its
 * keys, so those frames carry numbers no later key of it draws, and nothing
 * that follows sits below them in the peer's replay counter. That holds
 * however the wait ended. WEP's 24-bit number carries over too; it wraps
 * and has no replay check.
 *
 * A station entry that is given back and allocated again is zeroed, and a
 * disconnect followed by a new association does that (cfg80211's connect
 * while linked and the driver's roaming included), as does an AP's station
 * that is deleted and added again. So the numbers carry over through a
 * floor kept for the interface (rtw_tx_key_pn_floor()): it is raised to the
 * number of every entry that is given back, after the entry has stopped
 * drawing (rtw_tx_key_sta_end()), and a new entry starts from it. The first
 * key of the new entry then numbers above everything an earlier entry sent,
 * whichever peer that was for.
 */
static inline u64 rtw_tx_key_first_pn(u64 seq, u64 old_pn)
{
	return old_pn > seq ? old_pn : seq;
}

/* the interface's floor once an entry that had drawn up to pn is given back: it never goes down */
static inline u64 rtw_tx_key_pn_floor(u64 floor, u64 pn)
{
	return pn > floor ? pn : floor;
}

/* the station's byte as a hand-over whose wait starts at start begins: held, and moved if the wait starts at AIR */
static inline u8 rtw_tx_key_hold_for(u8 gen, enum rtw_tx_drain start)
{
	gen = rtw_tx_key_hold(gen);
	return rtw_tx_key_drain_moves_count(RTW_TX_DRAIN_QUEUES, start) ? rtw_tx_key_bump(gen) : gen;
}

#endif /* __RTW_TX_KEY_H__ */
