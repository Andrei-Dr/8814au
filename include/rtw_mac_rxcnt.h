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
 * Today this is the raw reading of the debug dump (rtw_dump_mac_rx_counters()):
 * 16 bits of a counter, no total kept.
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

/* the register value that selects SEL, from the value REG it holds: today the low 4 bits of the selector only */
static inline u32 rtw_mac_rxcnt_select(u32 reg, u8 sel)
{
	return (reg & 0x0FFFFFFF) | ((u32)(sel & 0xF) << 28);
}

/* one counter's running total */
struct rtw_mac_rxcnt_acc {
	u64	total;
	u32	last;
	u8	based;
};

/* a reading REG of the counter, whose width is MASK: today the reading itself */
static inline void rtw_mac_rxcnt_add(struct rtw_mac_rxcnt_acc *a, u32 reg, u32 mask)
{
	(void)mask;
	a->total = reg & 0xFFFF;
}

/* the counter was reset or the reader stopped looking: today nothing */
static inline void rtw_mac_rxcnt_rebase(struct rtw_mac_rxcnt_acc *a)
{
	(void)a;
}

#endif /* __RTW_MAC_RXCNT_H__ */
