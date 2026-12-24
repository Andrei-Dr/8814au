/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the PHY status of a received frame says about the frame's quality,
 * beyond its power: the signal-to-noise ratio of each receive path, the error
 * vector magnitude of each spatial stream (of the signal field for a legacy
 * OFDM frame) and the carrier frequency offset the receiver estimated on
 * paths A and B, from the short training field and from the end of the
 * frame. The chip reports them with every PHY status of an OFDM, HT or VHT
 * frame; a monitor capture gets them only where the user asked
 * (rtw_mon_phy_quality), behind the frame's radiotap fields
 * (rtw_rx_radiotap.h).
 *
 * The values are the chip's bytes, not converted: a conversion would have to
 * round, and a reader can scale. As the vendor's parser of this status reads
 * them (phydm_rx_physts_1st_type()): the ratio in steps of 0.5 dB, the error
 * vector magnitude in steps of 0.5 dB (negative: the further below 0, the
 * better), the offset in steps of 312.5 kHz / 128, signed.
 *
 * A value is given only where it is a measurement, and each has its bit in
 * @valid: a path that is switched off measured nothing; a stream the frame's
 * rate does not have has no error vector, and the chip marks one it did not
 * measure with -128; a CCK frame's status has none of these fields, and a
 * frame without a PHY status of its own (every MPDU of an A-MPDU but the
 * first) has none either. A reader must not take a value whose bit is clear.
 *
 * No driver state: tools/rx-quality-test runs this on the build host.
 */
#ifndef __RTW_RX_QUALITY_H__
#define __RTW_RX_QUALITY_H__

#ifdef __KERNEL__
#include <linux/types.h>
#include <linux/string.h>
#else
#include <stdbool.h>
#include "rxparse_host.h"
#endif

#define RTW_RX_QUAL_PATHS	4	/* receive paths, and spatial streams */
#define RTW_RX_QUAL_CFO_PATHS	2	/* the status has an offset for paths A and B only */

/*
 * Where the values lie in the PHY status (struct phy_status_rpt_8812; the
 * walk of a transfer ties each offset to the struct at build time). The
 * ratio of paths C and D is where the 8814A's parser reads it.
 */
#define RTW_RX_QUAL_OFF_CFO_SHORT	5	/* cfosho[2] */
#define RTW_RX_QUAL_OFF_CFO_TAIL	9	/* cfotail[2] */
#define RTW_RX_QUAL_OFF_EVM_AB		13	/* rxevm[2] */
#define RTW_RX_QUAL_OFF_SNR_AB		15	/* rxsnr[2] */
#define RTW_RX_QUAL_OFF_EVM_CD		19	/* rxevm_cd[2] */
#define RTW_RX_QUAL_OFF_SNR_CD		21	/* csi_current[2] */
#define RTW_RX_QUAL_OFF_SIG_EVM		25	/* sigevm */
#define RTW_RX_QUAL_PHYST_LEN		26	/* the bytes of a PHY status read here */

#define RTW_RX_QUAL_NO_EVM	(-128)	/* the chip's mark of an error vector it did not measure */

/* RX descriptor rate codes: CCK 0..3, OFDM 4..11, HT MCS0..31, VHT 1..4 SS MCS0..9 */
#define RTW_RX_QUAL_RATE_CCK_LAST	0x03
#define RTW_RX_QUAL_RATE_OFDM_LAST	0x0b
#define RTW_RX_QUAL_RATE_HT_LAST	0x2b
#define RTW_RX_QUAL_RATE_VHT_LAST	0x53

/* the bits of @valid */
#define RTW_RX_QUAL_V_SNR		0	/* + path: 0..3 */
#define RTW_RX_QUAL_V_EVM		4	/* + stream: 4..7 */
#define RTW_RX_QUAL_V_SIG_EVM		8
#define RTW_RX_QUAL_V_CFO_SHORT		9	/* + path: 9, 10 */
#define RTW_RX_QUAL_V_CFO_TAIL		11	/* + path: 11, 12 */

struct rtw_rx_qual {
	u16 valid;				/* bit RTW_RX_QUAL_V_*: the value is a measurement */
	s8 snr[RTW_RX_QUAL_PATHS];		/* per receive path, 0.5 dB */
	s8 evm[RTW_RX_QUAL_PATHS];		/* per spatial stream, 0.5 dB */
	s8 sig_evm;				/* of the signal field of a legacy OFDM frame, 0.5 dB */
	s8 cfo_short[RTW_RX_QUAL_CFO_PATHS];	/* paths A and B, 312.5 kHz / 128 */
	s8 cfo_tail[RTW_RX_QUAL_CFO_PATHS];	/* paths A and B, 312.5 kHz / 128 */
};

/*
 * Does the walk of a transfer read the values of its frames? Only where the
 * user asked (@on) and an interface takes monitor frames: the adapter's own
 * in monitor mode (@monitor) or a monitor vif that is up (@vif). A station
 * or an access point alone has no reader for them.
 *
 * NOT WIRED YET: this says what the driver does today, which is to go by the
 * user's choice alone.
 */
static inline bool rtw_rx_qual_wanted(bool on, bool monitor, bool vif)
{
	(void)monitor;
	(void)vif;
	return on;
}

/* the spatial streams of a rate code, 0 for one that has no stream of its own to measure (CCK, legacy OFDM) or is none */
static inline unsigned int rtw_rx_qual_streams(u8 rate)
{
	if (rate <= RTW_RX_QUAL_RATE_OFDM_LAST || rate > RTW_RX_QUAL_RATE_VHT_LAST)
		return 0;
	if (rate <= RTW_RX_QUAL_RATE_HT_LAST)
		return (rate - RTW_RX_QUAL_RATE_OFDM_LAST - 1) / 8u + 1;
	return (rate - RTW_RX_QUAL_RATE_HT_LAST - 1) / 10u + 1;
}

/*
 * rtw_rx_qual_decode - the quality values of one frame
 * @physt: the frame's PHY status, RTW_RX_QUAL_PHYST_LEN bytes or more, or
 *         NULL for a frame without one
 * @rate: the frame's rate code (RX descriptor)
 * @rx_paths: bit i set if receive path i is on
 * @q: gets the values and the mask of those that are measurements; all of it
 *     is written, so nothing of the frame before is left
 */
static inline void rtw_rx_qual_decode(const u8 *physt, u8 rate, u8 rx_paths, struct rtw_rx_qual *q)
{
	static const u8 snr_off[RTW_RX_QUAL_PATHS] = {
		RTW_RX_QUAL_OFF_SNR_AB, RTW_RX_QUAL_OFF_SNR_AB + 1, RTW_RX_QUAL_OFF_SNR_CD, RTW_RX_QUAL_OFF_SNR_CD + 1 };
	static const u8 evm_off[RTW_RX_QUAL_PATHS] = {
		RTW_RX_QUAL_OFF_EVM_AB, RTW_RX_QUAL_OFF_EVM_AB + 1, RTW_RX_QUAL_OFF_EVM_CD, RTW_RX_QUAL_OFF_EVM_CD + 1 };
	unsigned int streams = rtw_rx_qual_streams(rate);
	unsigned int i;
	u16 valid = 0;
	s8 v;

	memset(q, 0, sizeof(*q));
	if (!physt || rate <= RTW_RX_QUAL_RATE_CCK_LAST || rate > RTW_RX_QUAL_RATE_VHT_LAST)
		return;

	for (i = 0; i < RTW_RX_QUAL_PATHS; i++) {
		if (!(rx_paths & (1u << i)))
			continue;
		q->snr[i] = (s8)physt[snr_off[i]];
		valid |= (u16)(1u << (RTW_RX_QUAL_V_SNR + i));
	}

	for (i = 0; i < streams; i++) {
		v = (s8)physt[evm_off[i]];
		if (v == RTW_RX_QUAL_NO_EVM)
			continue;
		q->evm[i] = v;
		valid |= (u16)(1u << (RTW_RX_QUAL_V_EVM + i));
	}
	if (rate <= RTW_RX_QUAL_RATE_OFDM_LAST) {
		v = (s8)physt[RTW_RX_QUAL_OFF_SIG_EVM];
		if (v != RTW_RX_QUAL_NO_EVM) {
			q->sig_evm = v;
			valid |= (u16)(1u << RTW_RX_QUAL_V_SIG_EVM);
		}
	}

	for (i = 0; i < RTW_RX_QUAL_CFO_PATHS; i++) {
		if (!(rx_paths & (1u << i)))
			continue;
		q->cfo_short[i] = (s8)physt[RTW_RX_QUAL_OFF_CFO_SHORT + i];
		q->cfo_tail[i] = (s8)physt[RTW_RX_QUAL_OFF_CFO_TAIL + i];
		valid |= (u16)((1u << (RTW_RX_QUAL_V_CFO_SHORT + i)) | (1u << (RTW_RX_QUAL_V_CFO_TAIL + i)));
	}
	q->valid = valid;
}

#endif /* __RTW_RX_QUALITY_H__ */
