/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The MAC's own receive counters (REG_RXERR_RPT), as running totals.
 *
 * The MAC counts the frames it received whole and with an FCS error per PHY
 * type, and the frames it dropped because its receive FIFO was full. One
 * register shows one counter at a time: a selector picks it and the low bits
 * read it. The counters run on in the chip and wrap; a reader that keeps the
 * last reading of each adds the difference to a 64-bit total, so the totals
 * stay right across wraps for as long as the reader looks more often than a
 * counter wraps.
 *
 * The selectors are the ones the generic debug dump has always used on this
 * generation (rtw_dump_mac_rx_counters()), which are also what the headers
 * of the 8822B, 8821C and 8814B name; hal_com_reg.h's list (RXERR_TYPE_*)
 * is of an earlier generation. The VHT counters take a fifth selector bit,
 * which this generation puts in bit 26. A counter's width is
 * RXERR_COUNTER_MASK, the one the reader reads and the totals wrap at: one
 * constant for both, since a total that wraps at another width than its
 * counter gains or loses a whole lap at every wrap.
 *
 * Selecting and reading only: nothing here resets a counter (bit 27), so the
 * totals and any other reader that only reads them do not disturb each
 * other. A reader that resets them (MP mode, the dump of a
 * DBG_RX_COUNTER_DUMP build) costs each total about a lap at each reset.
 */
#ifndef __RTW_MAC_RXCNT_H__
#define __RTW_MAC_RXCNT_H__

/* the counters: the totals keep the first RTW_MAC_RXCNT_NUM, the debug dump shows them all */
enum rtw_mac_rxcnt {
	RTW_MAC_RXCNT_OK_CCK,
	RTW_MAC_RXCNT_OK_OFDM,
	RTW_MAC_RXCNT_OK_HT,
	RTW_MAC_RXCNT_OK_VHT,
	RTW_MAC_RXCNT_ERR_CCK,
	RTW_MAC_RXCNT_ERR_OFDM,
	RTW_MAC_RXCNT_ERR_HT,
	RTW_MAC_RXCNT_ERR_VHT,
	RTW_MAC_RXCNT_FIFO_DROP,
	RTW_MAC_RXCNT_NUM,
	RTW_MAC_RXCNT_FA_CCK = RTW_MAC_RXCNT_NUM,
	RTW_MAC_RXCNT_FA_OFDM,
	RTW_MAC_RXCNT_FA_HT,
	RTW_MAC_RXCNT_ALL
};

/* the selector of each counter, as the debug dump selects it */
static inline u8 rtw_mac_rxcnt_sel(enum rtw_mac_rxcnt id)
{
	switch (id) {
	case RTW_MAC_RXCNT_OK_CCK:	return 0x3;
	case RTW_MAC_RXCNT_OK_OFDM:	return 0x0;
	case RTW_MAC_RXCNT_OK_HT:	return 0x6;
	case RTW_MAC_RXCNT_OK_VHT:	return 0x10;
	case RTW_MAC_RXCNT_ERR_CCK:	return 0x4;
	case RTW_MAC_RXCNT_ERR_OFDM:	return 0x1;
	case RTW_MAC_RXCNT_ERR_HT:	return 0x7;
	case RTW_MAC_RXCNT_ERR_VHT:	return 0x11;
	case RTW_MAC_RXCNT_FIFO_DROP:	return 0xA;
	case RTW_MAC_RXCNT_FA_CCK:	return 0x5;
	case RTW_MAC_RXCNT_FA_OFDM:	return 0x2;
	case RTW_MAC_RXCNT_FA_HT:	return 0x9;
	default:			return 0xFF;
	}
}

/* bit 4 of a selector, and every bit of the register a selector is written in */
#define RTW_MAC_RXCNT_SEL_4	BIT(26)
#define RTW_MAC_RXCNT_SEL_FIELD	(_RXERR_RPT_SEL(0xFu) | RTW_MAC_RXCNT_SEL_4)

/*
 * The register value that selects SEL, from the value REG it holds: the
 * selector in place, the reset bit 0, the rest of REG as it was. A reading
 * taken under the selection carries it in the same bits.
 */
static inline u32 rtw_mac_rxcnt_select(u32 reg, u8 sel)
{
	reg &= ~(RTW_MAC_RXCNT_SEL_FIELD | RXERR_RPT_RST);
	return reg | _RXERR_RPT_SEL((u32)(sel & 0xF)) | ((sel & 0x10) ? RTW_MAC_RXCNT_SEL_4 : 0);
}

/* one counter's running total */
struct rtw_mac_rxcnt_acc {
	u64	total;
	u32	last;
	u8	based;
};

/*
 * A reading REG of the counter, whose width is MASK (a run of low bits): the
 * first reading without a base is the base, every later one adds how far the
 * counter moved, modulo its width (which leaves the register's other bits
 * out of the count).
 */
static inline void rtw_mac_rxcnt_add(struct rtw_mac_rxcnt_acc *a, u32 reg, u32 mask)
{
	if (a->based)
		a->total += (reg - a->last) & mask;
	a->last = reg;
	a->based = 1;
}

/* the counter was reset, or the reader stopped looking long enough for it to wrap unseen */
static inline void rtw_mac_rxcnt_rebase(struct rtw_mac_rxcnt_acc *a)
{
	a->based = 0;
}

/*
 * The counters a read sequence hands on: OK (bit i for each counter whose
 * reading carried its selection), or none when a transfer of the sequence
 * failed, which the device's count of failed transfers tells from
 * FAILS_BEFORE (taken ahead of the first read) to FAILS_AFTER, or when the
 * device could do no I/O at the end of it (CANNOT_IO). A failed read returns
 * 0, which no check of the value can tell from a reading of the counter
 * whose selector is 0; a counter not handed on starts from a base.
 */
static inline u32 rtw_mac_rxcnt_settle(u32 ok, u32 fails_before, u32 fails_after, int cannot_io)
{
	return fails_before != fails_after || cannot_io ? 0 : ok;
}

#endif /* __RTW_MAC_RXCNT_H__ */
