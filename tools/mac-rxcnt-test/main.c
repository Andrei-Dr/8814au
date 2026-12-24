// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of include/rtw_mac_rxcnt.h: the MAC's receive counters as running
 * totals, and the register value that selects each counter. See the Makefile.
 */
#include <stdint.h>
#include <stdio.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
#define BIT(x) (1U << (x))

/* the register's fields, from the header the driver takes them from */
#include "hal_com_reg.h"
#include "rtw_mac_rxcnt.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

#define W16 0xFFFFu
#define W20 0xFFFFFu

/* a fresh total that took READING as its base */
static struct rtw_mac_rxcnt_acc based_on(u32 reading, u32 mask)
{
	struct rtw_mac_rxcnt_acc a = { 0 };

	rtw_mac_rxcnt_add(&a, reading, mask);
	return a;
}

static void test_base(void)
{
	struct rtw_mac_rxcnt_acc a = { 0 };

	/* the first reading is where the counter stood when the reader began: nothing to add */
	rtw_mac_rxcnt_add(&a, 1234, W20);
	CHECK(a.total == 0);
	/* the same reading again: nothing happened */
	rtw_mac_rxcnt_add(&a, 1234, W20);
	CHECK(a.total == 0);
	/* the counter moved on */
	rtw_mac_rxcnt_add(&a, 1300, W20);
	CHECK(a.total == 66);
	rtw_mac_rxcnt_add(&a, 1300, W20);
	CHECK(a.total == 66);
	rtw_mac_rxcnt_add(&a, 1301, W20);
	CHECK(a.total == 67);
}

static void test_wrap(void)
{
	struct rtw_mac_rxcnt_acc a;

	/* 20 bits: past the top and round */
	a = based_on(0xFFFF0, W20);
	rtw_mac_rxcnt_add(&a, 0x00010, W20);
	CHECK(a.total == 0x20);
	/* to the top exactly, then to zero */
	a = based_on(0xFFFFE, W20);
	rtw_mac_rxcnt_add(&a, 0xFFFFF, W20);
	CHECK(a.total == 1);
	rtw_mac_rxcnt_add(&a, 0x00000, W20);
	CHECK(a.total == 2);
	/* 16 bits: the same, at the narrower width */
	a = based_on(0xFFF0, W16);
	rtw_mac_rxcnt_add(&a, 0x0010, W16);
	CHECK(a.total == 0x20);
	/* a count that is 16 bits wide is not mistaken for a 20-bit wrap */
	a = based_on(0xFFFF, W16);
	rtw_mac_rxcnt_add(&a, 0x0000, W16);
	CHECK(a.total == 1);
	/* a 20-bit counter above 16 bits */
	a = based_on(0x0FFFF, W20);
	rtw_mac_rxcnt_add(&a, 0x10005, W20);
	CHECK(a.total == 6);
}

static void test_mask(void)
{
	struct rtw_mac_rxcnt_acc a;

	/* the register's other bits (the selector on top) are not part of the count */
	a = based_on(0xA0000000u | 100, W20);
	rtw_mac_rxcnt_add(&a, 0x30000000u | 150, W20);
	CHECK(a.total == 50);
	a = based_on(0x00F00000u | 7, W20);
	rtw_mac_rxcnt_add(&a, 0x00000000u | 9, W20);
	CHECK(a.total == 2);
	/* at 16 bits, bits 16 and up are not either */
	a = based_on(0x000F0000u | 10, W16);
	rtw_mac_rxcnt_add(&a, 0x00030000u | 12, W16);
	CHECK(a.total == 2);
}

static void test_rebase(void)
{
	struct rtw_mac_rxcnt_acc a;

	a = based_on(500, W20);
	rtw_mac_rxcnt_add(&a, 600, W20);
	CHECK(a.total == 100);
	/* the chip reset the counter: the next reading is a base again, the total stays */
	rtw_mac_rxcnt_rebase(&a);
	CHECK(a.total == 100);
	rtw_mac_rxcnt_add(&a, 3, W20);
	CHECK(a.total == 100);
	rtw_mac_rxcnt_add(&a, 10, W20);
	CHECK(a.total == 107);
	/* a rebase of a total that never had a base changes nothing */
	a = (struct rtw_mac_rxcnt_acc){ 0 };
	rtw_mac_rxcnt_rebase(&a);
	rtw_mac_rxcnt_add(&a, 40, W20);
	CHECK(a.total == 0);
	rtw_mac_rxcnt_add(&a, 41, W20);
	CHECK(a.total == 1);
}

static void test_total_64(void)
{
	struct rtw_mac_rxcnt_acc a = based_on(0, W20);
	unsigned int i;

	/* a total passes 32 bits: 5000 laps of a counter that is read twice per lap */
	for (i = 0; i < 5000; i++) {
		rtw_mac_rxcnt_add(&a, 0x80000, W20);
		rtw_mac_rxcnt_add(&a, 0x00000, W20);
	}
	CHECK(a.total == 5000ull * 0x100000ull);
	CHECK(a.total > 0xFFFFFFFFull);
}

static void test_select(void)
{
	/* the selector's low 4 bits are the register's top 4 */
	CHECK(rtw_mac_rxcnt_select(0, 0x3) == 0x30000000u);
	CHECK(rtw_mac_rxcnt_select(0xF0000000u, 0x0) == 0);
	CHECK(rtw_mac_rxcnt_select(0x50000000u, 0xA) == 0xA0000000u);
	/* bit 4 of the selector is bit 26 of the register, the switch the debug dump turns for VHT */
	CHECK(rtw_mac_rxcnt_select(0, 0x10) == BIT(26));
	CHECK(rtw_mac_rxcnt_select(0, 0x11) == (BIT(26) | 0x10000000u));
	/* and it is cleared for a selector without it */
	CHECK(rtw_mac_rxcnt_select(BIT(26) | 0x10000000u, 0x1) == 0x10000000u);
	/* a selection never resets the counters: bit 27 is written 0 */
	CHECK(rtw_mac_rxcnt_select(RXERR_RPT_RST, 0x6) == 0x60000000u);
	CHECK((rtw_mac_rxcnt_select(0xFFFFFFFFu, 0x10) & RXERR_RPT_RST) == 0);
	/* the rest of the register is left as it was */
	CHECK(rtw_mac_rxcnt_select(0x03FFFFFFu, 0x5) == (0x50000000u | 0x03FFFFFFu));
	CHECK(rtw_mac_rxcnt_select(0x01234567u, 0x11) == (0x10000000u | BIT(26) | 0x01234567u));
	/* the field the selector lands in is the one hal_com_reg.h names */
	CHECK(rtw_mac_rxcnt_select(0, 0x9) == _RXERR_RPT_SEL(0x9u));
}

static void test_plan(void)
{
	/* the selectors of the debug dump (rtw_dump_mac_rx_counters()), counter by counter */
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_OK_CCK) == 0x3);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_OK_OFDM) == 0x0);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_OK_HT) == 0x6);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_OK_VHT) == 0x10);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_ERR_CCK) == 0x4);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_ERR_OFDM) == 0x1);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_ERR_HT) == 0x7);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_ERR_VHT) == 0x11);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_FIFO_DROP) == 0xA);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_FA_CCK) == 0x5);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_FA_OFDM) == 0x2);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_FA_HT) == 0x9);
	CHECK(rtw_mac_rxcnt_sel(RTW_MAC_RXCNT_ALL) == 0xFF);
	/* the totals keep the counters before the false alarms, which phydm already reports */
	CHECK(RTW_MAC_RXCNT_NUM == 9);
	CHECK(RTW_MAC_RXCNT_ALL == 12);
}

int main(void)
{
	test_base();
	test_wrap();
	test_mask();
	test_rebase();
	test_total_64();
	test_select();
	test_plan();

	printf("%lu of %lu checks failed\n", t_failures, t_checks);
	return t_failures ? 1 : 0;
}
