/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The dynamic tick, for readers: what phydm had already computed when the
 * tick ended, copied once there and nowhere else.
 *
 * The watchdog runs every 2 s in every mode, a monitor-only adapter
 * included (RTW_DYNAMIC_CHECK_MS, include/rtw_mlme.h), and on every tick
 * phydm updates the false alarms, carrier detections and CRC32 outcomes per
 * PHY type of the period, the noise histogram (NHM), the channel load
 * (CLM) and the carrier frequency offset it averaged. Of those, only four
 * DIG values reach ethtool -S today. This record is the copy of the rest:
 * filling it reads no register, waits for nothing and sits on no RX or TX
 * path, so a reader costs one ioctl and no reader costs anything beyond the
 * tick that ran anyway.
 *
 * Values are raw: phydm's own units and its own period, no scaling and no
 * division (a 32-bit build divides no 64-bit value in the driver). A rate,
 * a share or a kHz is what a reader works out. tick says which tick a
 * reading came after and tick_ns when that tick ran, in nanoseconds of
 * CLOCK_BOOTTIME so a reader holding its own CLOCK_BOOTTIME clock can tell
 * how old the record is; period_ms is the tick's own period, written once
 * at setup and never re-zeroed, so a reader needs no compile-time constant
 * and never reads it as 0.
 *
 * The whole record is one seqlock section. The writer is the tick, on the
 * command thread; the re-zero at every phydm init runs from process
 * context and may meet the tick there, so the writers are two and the
 * section is a seqlock_t, not a bare seqcount: write_seqlock() serializes
 * them and disables preemption, which a seqcount_t writer must do itself
 * and this one would get wrong the moment the host preempts. A reader
 * takes the whole record under read_seqbegin()/read_seqretry(): it never
 * waits on the writer and never sees a mix of two ticks. tick is written
 * last, so a reader that straddles nothing reads the newest thing last.
 *
 * The record is set up once, where the device's HAL data is allocated
 * (rtw_hal_data_init): it gets its seqlock and its period there, so a
 * reader before the first hardware init reads a zeroed record, never an
 * uninitialized seqlock or a period of 0. phydm starts with the hardware:
 * on the first open, and on every open, IPS leave or resume that runs
 * after the chip was powered down - an open that leaves the chip powered
 * does not re-init it. A phydm init re-zeroes the values inside a normal
 * write section, bumps inits and clears ticked, and keeps tick and
 * tick_ns: a fresh phydm
 * starts counting periods where the old one left off, so tick never jumps
 * back, and a reader tells the re-init from the inits change and the
 * cleared ticked. Until the next tick fills them in, the value fields are
 * the zeroes of a phydm that has not measured yet, not some tick's
 * numbers: ticked says which of the two a reading is, and age still names
 * the tick that last wrote.
 *
 * The fill skips the whole copy when the phydm watchdog is disabled: it
 * computed nothing this tick. When only the false-alarm statistics are
 * off in the ability mask, the freeze is narrower than the tick:
 * phydm_false_alarm_counter_statistics is the one function that refreshes
 * the FA/CCA/CRC counts and the only caller of the dbg-port read behind
 * the EDCCA flag, so exactly those rows stay at their last fresh values -
 * flagged so by fa_fresh, which every fill writes - while NHM, CLM and
 * CFO, computed by functions the mask does not gate, keep updating and
 * the tick still runs.
 *
 * The false-alarm, CCA and CRC32 counts are of the last period and are
 * replaced at every tick, as dig_fa, dig_cca and dig_bcn already are. The
 * histogram and the load are the last report each mechanism holds, valid
 * for their own period, not for the tick's; nhm_stamp and clm_stamp say
 * which report a set is and wrap at 256. cfo_khz is the average phydm
 * itself worked out for its last tracked period, in kHz and signed - a
 * negative value is two's complement in the u64 ethtool carries (the
 * manifest says which rows are signed). A field phydm has for another
 * chip and not for this one is in no row at all.
 *
 * The writer fills this from struct dm_struct; the reader copies it out
 * with the seqlock retry. Both are in hal/hal_dm.c, where the phydm
 * headers are in scope; the record itself needs only the kernel types.
 */
#ifndef __RTW_PHYDM_TELE_H__
#define __RTW_PHYDM_TELE_H__

#include <linux/seqlock.h>

#define RTW_TELE_NHM_BINS	12	/* NHM_RPT_NUM (hal/phydm/phydm_ccx.h) */
#define RTW_TELE_NHM_THS	11	/* NHM_TH_NUM */

/* the record: written by the tick, read by ethtool -S (see above) */
struct rtw_phydm_tele {
	seqlock_t	seq;	/* one section over every field below */

	u64		tick_ns;	/* CLOCK_BOOTTIME of the last copy, ns; kept across phydm inits */
	u32		period_ms;	/* the tick's period: RTW_DYNAMIC_CHECK_MS, written at setup, never re-zeroed */
	u64		inits;		/* phydm re-inits since setup: bumped by the reset, never cleared */
	u8		ticked;		/* 0 between a phydm init and the next fill: the value fields are the init's zeroes, not a tick's numbers */
	u8		fa_fresh;	/* 1 when the last fill copied the FA/CCA/CRC counts and the EDCCA flag: ODM_BB_FA_CNT off keeps them at their last fresh values while the other rows keep updating */

	/* the false-alarm counters of the last period, per PHY type */
	u32		fa_cck;		/* false alarms on a CCK preamble */
	u32		fa_ofdm;	/* false alarms on an OFDM preamble */
	u32		cca_cck;	/* carrier detections with a CCK preamble */
	u32		cca_ofdm;	/* carrier detections with an OFDM preamble */
	u32		crc_ok_cck;	/* CCK PHY words whose CRC32 passed */
	u32		crc_err_cck;	/* CCK PHY words whose CRC32 failed */
	u32		crc_ok_ofdm;	/* legacy OFDM PHY words (not HT, not VHT), CRC32 passed */
	u32		crc_err_ofdm;	/* the same, CRC32 failed */
	u32		crc_ok_ht;	/* HT PHY words, CRC32 passed (aggregated and not) */
	u32		crc_err_ht;	/* the same, CRC32 failed */
	u32		crc_ok_vht;	/* VHT PHY words, CRC32 passed */
	u32		crc_err_vht;	/* VHT PHY words, CRC32 failed */
	u32		crc_ok_all;	/* every PHY word, CRC32 passed: the sum of the four types */
	u32		crc_err_all;	/* every PHY word, CRC32 failed: the sum of the four types */
	u8		edcca;		/* the baseband's energy-detect indication bit as the last fresh read of it showed it: the dbg-port read runs only inside the false-alarm statistics function */

	/* the channel load (CLM): the last report CLM holds */
	u32		clm_ratio;	/* 1 % per unit: the share of the period the channel was busy */
	u32		clm_result;	/* busy time of that report, in units of 4 us */
	u32		clm_period;	/* that report's period, in units of 4 us */
	u8		clm_stamp;	/* which CLM report that is (counts up, wraps at 256) */

	/* the carrier frequency offset: what phydm averaged for its last tracked period */
	s32		cfo_khz;	/* signed: the kHz average of phydm's own last computation */
	u8		cfo_crystal_cap;	/* the crystal capacity CFO tracking last tuned to */
	u8		cfo_adjusted;	/* CFO tracking's adjust state now: 1 while it adjusts, 0 when the offset sits at or under its stop threshold, 1 again at init: not a latch */

	/* the noise histogram (NHM): the last report, one set read together */
	u8		nhm_bin[RTW_TELE_NHM_BINS];	/* noise share per bin: 255 is 100 % */
	u8		nhm_th[RTW_TELE_NHM_THS];	/* the comparison level of each bin, on the doubled-gain scale */
	u16		nhm_period;	/* that report's period, in units of 4 us */
	u8		nhm_igi;	/* the receive gain that report was measured at */
	u8		nhm_ratio;	/* 1 % per unit: the share above the level that gain could not overcome */
	u16		nhm_sum;	/* the report's raw sum over the bins */
	u8		nhm_stamp;	/* which NHM report this set is (counts up, wraps at 256) */
	u8		nhm_incl_cca;	/* whether the bins count carrier-detected time */
	u8		nhm_incl_txon;	/* whether the bins count our own transmit time */
	u8		nhm_divider;	/* how the bins were scaled: enum nhm_divider_opt_all */

	u64		tick;		/* ticks copied since this adapter was probed: written last */
};

/* a reading of the record: one tick's values, plain, for whoever shows them */
struct rtw_phydm_tele_read {
	u64	tick;
	u64	tick_ns;
	u32	period_ms;
	u64	inits;
	u8	ticked;
	u8	fa_fresh;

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
	u32	crc_ok_vht;
	u32	crc_err_vht;
	u32	crc_ok_all;
	u32	crc_err_all;
	u8	edcca;

	u32	clm_ratio;
	u32	clm_result;
	u32	clm_period;
	u8	clm_stamp;

	s32	cfo_khz;	/* signed: phydm's own kHz average of its last tracked period */
	u8	cfo_crystal_cap;
	u8	cfo_adjusted;

	u8	nhm_bin[RTW_TELE_NHM_BINS];
	u8	nhm_th[RTW_TELE_NHM_THS];
	u32	nhm_period;
	u8	nhm_igi;
	u8	nhm_ratio;
	u32	nhm_sum;
	u8	nhm_stamp;
	u8	nhm_incl_cca;
	u8	nhm_incl_txon;
	u8	nhm_divider;
};

struct dm_struct;

/*
 * One-time setup of the record, where the device's HAL data is allocated:
 * the record itself arrives zeroed with it; this sets the seqlock up and
 * writes the period the tick runs on, which nothing ever re-zeroes.
 */
void rtw_phydm_tele_setup(struct rtw_phydm_tele *t);

/*
 * Fresh-zero the values for a new phydm, inside a write section so a
 * reader takes either the old record or the zeroed one whole: tick and
 * tick_ns keep their values, inits counts up, ticked and fa_fresh clear.
 * Called at every phydm init, which can meet the tick's writer.
 */
void rtw_phydm_tele_reset(struct rtw_phydm_tele *t);

/*
 * Copy what phydm holds now into the record, as the tick's last act: no
 * register read, no division, nothing that waits. Call it only after
 * phydm_watchdog(), where phydm has just finished computing for this tick;
 * it returns without publishing when phydm skipped this tick - watchdog
 * disabled, or the false-alarm statistics off, which is what recomputes
 * the count rows (a record published without new numbers would claim an
 * age it does not have).
 */
void rtw_phydm_tele_fill(struct rtw_phydm_tele *t, struct dm_struct *phydm);

/* read the record out: the whole thing, retried until one pass sees no write */
void rtw_phydm_tele_copy(const struct rtw_phydm_tele *t, struct rtw_phydm_tele_read *out);

#endif /* __RTW_PHYDM_TELE_H__ */
