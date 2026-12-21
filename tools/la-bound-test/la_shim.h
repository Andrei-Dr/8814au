/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the LA capture functions cut out of phydm_adc_sampling.c need from
 * the driver: the macros they expand, a scripted register space, and stubs
 * for the calls around the capture. Include after the u8..s64 typedefs and
 * before phydm_adc_sampling.h; the Makefile checks every constant against
 * the tree the module is built from.
 */
#ifndef __LA_SHIM_H__
#define __LA_SHIM_H__

/* the host and the chip the module's default build selects (Makefile:1376
 * passes -DDM_ODM_SUPPORT_TYPE=0x04, the CE host; phydm_types.h values) */
#define ODM_AP			0x01
#define ODM_WIN			0x08
#define ODM_CE			0x04
#define DM_ODM_SUPPORT_TYPE	ODM_CE

/* the kernel's truth values (the vendor code assigns true/false to boolean) */
#define true			1
#define false			0

#define PHYDM_LA_MODE_SUPPORT	1

#define BIT(n)			(1U << (n))
#define MASKDWORD		0xffffffff
#define MASKLWORD		0xffffffff

/* the ic identities of phydm_pre_define.h's enum phydm_ic */
#define ODM_RTL8814A		BIT(5)
#define ODM_RTL8822B		BIT(7)
#define ODM_RTL8197F		BIT(12)
#define ODM_RTL8821C		BIT(13)
#define ODM_RTL8814B		BIT(14)
#define ODM_RTL8198F		BIT(15)
#define ODM_RTL8192F		BIT(17)
#define ODM_RTL8822C		BIT(18)
#define ODM_RTL8195B		BIT(19)
#define ODM_RTL8812F		BIT(20)
#define ODM_RTL8197G		BIT(21)

/* the default build of this module carries the 8814A and no other chip
 * (the Makefile's RTL*_SUPPORT switches); the LA capture is compiled in
 * only through CONFIG_RTW_LA_CAPTURE_UNSAFE */
#define RTL8814A_SUPPORT	1
#define RTL8814B_SUPPORT	0
#define RTL8822B_SUPPORT	0
#define RTL8821C_SUPPORT	0
#define RTL8195B_SUPPORT	0
#define RTL8197F_SUPPORT	0
#define RTL8198F_SUPPORT	0
#define RTL8192F_SUPPORT	0

/* the registers the capture touches (phydm_regtable.h) */
#define R_0x0106		0x0106
#define R_0x0140		0x0140
#define R_0x7c0			0x7c0
#define R_0x7f0			0x7f0
#define R_0x8000		0x8000

/* phydm.h's DIFF_2 for the CE host */
#define DIFF_2(_x_, _y_)	((_x_ >= _y_) ? (_x_ - _y_) : (_y_ - _x_))

/* the phydm debug plumbing the cut functions expand */
#define pr_debug(...)		sh_pr_debug(__VA_ARGS__)
#define PDM_SNPF(buf_len, used, buf, buf_free, fmt, ...) \
	((void)(buf_len), (void)(used), (void)(buf), (void)(buf_free))
#define PHYDM_SSCANF(in, base, val) sh_sscanf((in), (base), (val))
#define DCMD_DECIMAL		10
#define DCMD_HEX		16

/* the shim's register space --------------------------------------------- */

/* the value register 0x7c0 answers with: the case scripts it (the driver's
 * read of a failed USB transfer answers 0, which is what the first case
 * gives it) */
static u32 shim_reg7c0;
/* TX-buffer reads (the 0x8000 window), the lowest and highest byte read,
 * and the window page the R_0x0140 select last chose */
static unsigned shim_tx_reads;
static u32 shim_txadd_min, shim_txadd_max;
static u32 shim_page_sel = 0xffffffff;
static unsigned shim_other_reads, shim_write1, shim_setmac;
/* one entry per capture run (phydm_la_set_mac_trigger_time opens every
 * run, phydm_la_stop closes it), and the deepest nesting seen */
static unsigned shim_runs, shim_depth, shim_max_depth;
static unsigned shim_release_calls, shim_delay_ms;
/* pr_debug lines carrying each watched substring */
static const char *const sh_pr_needles[] = { "out of range", "Dump_Start",
					     "Dump_End" };
static unsigned sh_pr_seen[3], sh_pr_lines;

static u32 odm_read_4byte(void *dm, u32 addr)
{
	(void)dm;
	if (addr == R_0x7c0)
		return shim_reg7c0;
	if (addr >= R_0x8000 && addr < (R_0x8000 + 0x1000)) {
		/* the page select puts the ring address behind the window */
		u32 ring = ((shim_page_sel - 0x780) << 12) + (addr - R_0x8000);
		u32 slot = ring >> 3;

		if (ring & 7)
			++shim_other_reads;	/* a read not on a slot edge */
		if (addr < shim_txadd_min)
			shim_txadd_min = addr;
		if (addr > shim_txadd_max)
			shim_txadd_max = addr;
		shim_tx_reads++;
		return (addr & 4) ? 0xd0000000u + slot : 0xc0000000u + slot;
	}
	shim_other_reads++;
	return 0;
}

static u8 odm_read_1byte(void *dm, u32 addr)
{
	(void)dm;
	if (addr == R_0x7c0)
		return (u8)shim_reg7c0;
	shim_other_reads++;
	return 0;
}

static void odm_write_1byte(void *dm, u32 addr, u32 val)
{
	(void)dm;
	(void)addr;
	(void)val;
	shim_write1++;
}

static void odm_set_mac_reg(void *dm, u32 addr, u32 mask, u32 val)
{
	(void)dm;
	(void)mask;
	shim_setmac++;
	if (addr == R_0x0140)
		shim_page_sel = val;
}

#define odm_memory_set(d, dmem, setval, sizemem) memset((dmem), (setval), (sizemem))

static void sh_delay(u32 ms)
{
	(void)ms;
	shim_delay_ms++;
}
#define ODM_delay_ms(ms) sh_delay(ms)

static void sh_pr_debug(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	size_t i;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	sh_pr_lines++;
	for (i = 0; i < sizeof(sh_pr_needles) / sizeof(sh_pr_needles[0]); i++)
		if (strstr(line, sh_pr_needles[i]))
			sh_pr_seen[i]++;
}

static int sh_sscanf(char *in, int base, u32 *val)
{
	*val = (u32)strtoul(in, NULL, base);
	return 1;
}

static u64 phydm_gen_bitmask(u8 mask_num)
{
	return mask_num >= 64 ? ~(u64)0 : ((u64)1 << mask_num) - 1;
}

static s64 phydm_cnvrt_2_sign_64(u64 val, u8 bit_num)
{
	if (bit_num == 0 || bit_num >= 64)
		return (s64)val;
	if (val & ((u64)1 << (bit_num - 1)))
		return (s64)(val | (~(u64)0 << bit_num));
	return (s64)val;
}

/* reset every counter; call before each case */
static void shim_reset(void)
{
	shim_reg7c0 = 0;
	shim_tx_reads = 0;
	shim_txadd_min = 0xffffffff;
	shim_txadd_max = 0;
	shim_page_sel = 0xffffffff;
	shim_other_reads = shim_write1 = shim_setmac = 0;
	shim_runs = shim_depth = shim_max_depth = 0;
	shim_release_calls = shim_delay_ms = 0;
	memset(sh_pr_seen, 0, sizeof(sh_pr_seen));
	sh_pr_lines = 0;
}

#endif /* __LA_SHIM_H__ */
