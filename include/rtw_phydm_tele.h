/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The 2 s dynamic tick, for readers: what phydm had already computed when
 * the tick ended, copied once there and nowhere else.
 *
 * The watchdog runs every 2 s in every mode, a monitor-only adapter
 * included, and on every tick phydm updates the false alarms, carrier
 * detections and CRC32 outcomes per PHY type of the period, the receive
 * gain (DIG), the noise histogram (NHM), the channel load (CLM) and the
 * carrier frequency offset it tracked. Of those, only four DIG values reach
 * ethtool -S today. This record is the copy of the rest: filling it reads
 * no register, waits for nothing and sits on no RX or TX path, so a reader
 * costs one ioctl and no reader costs anything beyond the tick that ran
 * anyway.
 *
 * Values are raw: phydm's own units and its own period, no scaling and no
 * division (a 32-bit build divides no 64-bit value in the driver). A rate,
 * a share or a dBm is what a reader works out. tick says which tick a
 * reading came after and tick_ms when that tick ran, so a reader can tell
 * freshness and a gap from the two values of a pair of reads.
 *
 * The scalars are atomic64_t: the tick writes them and ethtool -S reads
 * them, on 32-bit hosts and on more than one CPU; each value a reader gets
 * is the value of some one tick, never a mix of two. A pair (tick, one
 * field) read across the boundary of a tick can still be one tick apart:
 * nothing here is a transaction, and tick never decreases. The NHM bins,
 * thresholds and configuration are a set a reader must take whole, so they
 * sit under a seqcount the reader retries on; the stamps inside that set
 * say which report the set belongs to.
 *
 * The false-alarm, CCA and CRC32 counts are of the last period and are
 * replaced at every tick, as dig_fa, dig_cca and dig_bcn already are. The
 * histogram and the load are the last report each mechanism holds, valid
 * for their own period, not for the tick's; nhm_stamp and clm_stamp say
 * which report a set is and wrap at 256. The DIG values themselves are
 * unchanged (the dig_* rows read them from phydm as before); the copy
 * carries the ones the DIG rows have no counterpart for.
 *
 * The writer fills this from struct dm_struct; the reader copies it out
 * with the seqcount retry. Both are in hal/hal_dm.c, where the phydm
 * headers are in scope; the record itself needs only the kernel types.
 */
#ifndef __RTW_PHYDM_TELE_H__
#define __RTW_PHYDM_TELE_H__

#include <linux/atomic.h>
#include <linux/seqlock.h>

#define RTW_TELE_NHM_BINS	12	/* NHM_RPT_NUM (hal/phydm/phydm_ccx.h) */
#define RTW_TELE_NHM_THS	11	/* NHM_TH_NUM */
#define RTW_TELE_CFO_PATHS	4	/* PHYDM_MAX_RF_PATH */

/* the record: written by the tick, read by ethtool -S (see above) */
struct rtw_phydm_tele {
	atomic64_t	tick;		/* ticks copied since this device's phydm init */
	atomic64_t	tick_ms;	/* jiffies_to_msecs(jiffies) of the last copy */

	/* the false-alarm counters of the last period, per PHY type */
	atomic64_t	fa_cck;		/* false alarms on a CCK preamble */
	atomic64_t	fa_ofdm;	/* false alarms on an OFDM preamble */
	atomic64_t	cca_cck;	/* carrier detections with a CCK preamble */
	atomic64_t	cca_ofdm;	/* carrier detections with an OFDM preamble */
	atomic64_t	crc_ok_cck;	/* CCK PHY words whose CRC32 passed */
	atomic64_t	crc_err_cck;	/* CCK PHY words whose CRC32 failed */
	atomic64_t	crc_ok_ofdm;	/* non-aggregated OFDM/HT/VHT PHY words, CRC32 passed */
	atomic64_t	crc_err_ofdm;	/* the same, CRC32 failed */
	atomic64_t	crc_ok_ht;	/* HT PHY words, CRC32 passed (aggregated and not) */
	atomic64_t	crc_err_ht;	/* the same, CRC32 failed */
	atomic64_t	crc_ok_ht_agg;	/* the HT part of that which was aggregated */
	atomic64_t	crc_err_ht_agg;	/* the aggregated HT part that failed */
	atomic64_t	crc_ok_vht;	/* VHT PHY words, CRC32 passed */
	atomic64_t	crc_err_vht;	/* VHT PHY words, CRC32 failed */
	atomic64_t	crc_ok_all;	/* every PHY word, CRC32 passed */
	atomic64_t	crc_err_all;	/* every PHY word, CRC32 failed */
	atomic64_t	edcca;		/* the energy-detect thresholds in force, per the baseband's own flag */

	/* the channel load (CLM): the last report CLM holds */
	atomic64_t	clm_ratio;	/* 1 % per unit: the share of the period the channel was busy */
	atomic64_t	clm_result;	/* busy time of that report, in units of 4 us */
	atomic64_t	clm_period;	/* that report's period, in units of 4 us */

	/* the carrier frequency offset: what CFO tracking accumulated last */
	atomic64_t	cfo[RTW_TELE_CFO_PATHS];	/* the tracking tail, signed: 2.5 kHz per unit per report, a whole path with no link reads 0 */
	atomic64_t	cfo_frames;	/* frames whose CFO was averaged into that value; 0 while unlinked */
	atomic64_t	cfo_cnt[RTW_TELE_CFO_PATHS];	/* reports summed into cfo[path]: the average of one path is cfo*2.5 kHz over this */

	/* the noise histogram (NHM): the last report, one set read together under env_seq */
	seqcount_t	env_seq;	/* writer: the tick; reader: retries until a set is stable */
	u8		nhm_bin[RTW_TELE_NHM_BINS];	/* noise share per bin: 255 is 100 % */
	u8		nhm_th[RTW_TELE_NHM_THS];	/* the comparison level of each bin, on the doubled-gain scale */
	u16		nhm_period;	/* that report's period, in units of 4 us */
	u8		nhm_igi;	/* the receive gain that report was measured at */
	u8		nhm_ratio;	/* 1 % per unit: the share above the level that gain could not overcome */
	u16		nhm_sum;	/* the report's raw sum over the bins */
	u8		nhm_stamp;	/* which NHM report this set is (counts up, wraps at 256) */
	u8		clm_stamp;	/* which CLM report clm_* is (counts up, wraps at 256) */
	u8		nhm_incl_cca;	/* whether the bins count carrier-detected time */
	u8		nhm_incl_txon;	/* whether the bins count our own transmit time */
	u8		nhm_divider;	/* how the bins were scaled: enum nhm_divider_opt_all */
};

/* a reading of the record: one tick's values, plain, for whoever shows them */
struct rtw_phydm_tele_read {
	u64	tick;
	u64	tick_ms;

	u32	fa_cck;
	u32	fa_ofdm;
	u32	cca_cck;
	u32	cca_ofdm;
	u32	crc_ok_cck;
	u32	crc_err_cck;
	u32	crc_ok_ofdm;
	u32	crc_err_ofdm;
	u32	crc_ok_ht;
	u32	crc_err_ht;
	u32	crc_ok_ht_agg;
	u32	crc_err_ht_agg;
	u32	crc_ok_vht;
	u32	crc_err_vht;
	u32	crc_ok_all;
	u32	crc_err_all;
	u8	edcca;

	u32	clm_ratio;
	u32	clm_result;
	u32	clm_period;

	s32	cfo[RTW_TELE_CFO_PATHS];	/* the tracking tail, signed: 2.5 kHz per unit per report */
	u32	cfo_frames;
	u32	cfo_cnt[RTW_TELE_CFO_PATHS];	/* reports summed into cfo[]: the average is cfo*2.5 kHz over this */

	u8	nhm_bin[RTW_TELE_NHM_BINS];
	u8	nhm_th[RTW_TELE_NHM_THS];
	u32	nhm_period;
	u8	nhm_igi;
	u8	nhm_ratio;
	u32	nhm_sum;
	u8	nhm_stamp;
	u8	clm_stamp;
	u8	nhm_incl_cca;
	u8	nhm_incl_txon;
	u8	nhm_divider;
};

struct dm_struct;

/* zero the record and set up its seqcount: at the device's phydm init */
void rtw_phydm_tele_init(struct rtw_phydm_tele *t);

/*
 * Copy what phydm holds now into the record, as the tick's last act: no
 * register read, no division, nothing that waits. Call it only after
 * phydm_watchdog(), where phydm has just finished computing for this tick.
 */
void rtw_phydm_tele_fill(struct rtw_phydm_tele *t, struct dm_struct *phydm);

/* read the record out, the NHM set taken whole under the seqcount */
void rtw_phydm_tele_copy(const struct rtw_phydm_tele *t, struct rtw_phydm_tele_read *out);

#endif /* __RTW_PHYDM_TELE_H__ */
