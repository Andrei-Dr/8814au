/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Frames the injection entry refuses as invalid and the module parameter
 * rtw_inject_raw lets through, one bit for each rule it relaxes, decided
 * without the driver around it: tools/inject-raw-test runs this on the build
 * host.
 *
 * The parameter is for testing other stations with frames a conforming
 * sender never transmits. It relaxes only what the frame says, never what
 * keeps the driver inside its buffers: a radiotap header the parser cannot
 * walk, a frame cut off inside the FCS it says it carries, a frame of no
 * bytes at all and a frame longer than the room one frame has in a
 * management buffer are refused whatever the parameter says. So is a rate
 * the descriptor has no code for, a stream count the rate identifier
 * tables have no entry for, more streams than the adapter has TX chains
 * and a frame wider than the channel the radio is tuned to: the bits for
 * rates are read by rtw_inject_resolve_rate(), each at the one refusal
 * it lifts. Nor does it relax where and when the radio transmits: every
 * frame is refused while the radio is on a channel the channel plan in
 * force lacks (the entry tests that before it reads the parameter's bits),
 * and nothing here touches the chip's carrier sense.
 *
 * Needs bool from the includer.
 */
#ifndef __RTW_INJECT_RAW_H_
#define __RTW_INJECT_RAW_H_

/* frames shorter than the shortest valid one, down to RTW_INJECT_RAW_MIN_FRAME_LEN */
#define RTW_INJECT_RAW_SHORT		0x1

/*
 * VHT rates on the 2.4 GHz band, where the standard defines none. The chip
 * has a descriptor code and a TX power for them on either band.
 */
#define RTW_INJECT_RAW_VHT_2G		0x2

/*
 * The VHT combinations of MCS, width and streams the standard's rate tables
 * leave out: MCS 9 at 20 MHz with 1, 2 or 4 streams (4 is still refused on
 * the 8814A: three TX chains), MCS 6 at 80 MHz with 3.
 * The descriptor names them like any other VHT rate.
 */
#define RTW_INJECT_RAW_VHT_MCS		0x4

/*
 * Shortest valid frame: frame control, duration and the receiver address
 * (an ACK or a CTS without its FCS).
 */
#define RTW_INJECT_MIN_FRAME_LEN	10
/* shortest frame with RTW_INJECT_RAW_SHORT: one byte, the least a descriptor can announce as a frame */
#define RTW_INJECT_RAW_MIN_FRAME_LEN	1

/*
 * rtw_inject_len_ok - may an injected frame of this length be sent?
 * @len: the 802.11 frame without the radiotap header and without the FCS
 *       its sender left on it
 * @max: the room one frame has in a management buffer
 * @raw: the module parameter
 *
 * The upper bound is the buffer's and is never relaxed.
 */
static inline bool rtw_inject_len_ok(unsigned int len, unsigned int max, unsigned int raw)
{
	unsigned int min = (raw & RTW_INJECT_RAW_SHORT) ?
			   RTW_INJECT_RAW_MIN_FRAME_LEN : RTW_INJECT_MIN_FRAME_LEN;

	return len >= min && len <= max;
}

#endif /* __RTW_INJECT_RAW_H_ */
