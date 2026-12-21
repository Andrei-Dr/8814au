// SPDX-License-Identifier: GPL-2.0
/*
 * Bounds of the phydm LA capture: the copy of the chip's ADC samples out of
 * the TX buffer may never write past the caller's buffer, whatever the chip
 * reports as its finish address (a failed USB read answers 0), and a repeat
 * count asked for may never nest the capture deeper than one. It compiles
 * the real hal/phydm/phydm_la_bound.h and the real capture functions cut
 * out of hal/phydm/phydm_adc_sampling.c, with a scripted register space.
 * Every buffer is a heap object of its exact length so the address sanitizer
 * sees any overrun.
 */
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t s64;
/* include/basic_types.h: typedef unsigned char boolean */
typedef unsigned char boolean;

#include "la_shim.h"
#include "phydm_adc_sampling.h"
#include "phydm_la_bound.h"

/* as phydm_adc_sampling.c sees it: only the fields the cut functions use */
struct dm_struct {
	u32 support_ic_type;
	struct rt_adcsmp adcsmp;
};

/* the calls the capture makes around itself */
static unsigned long sh_prev_run;

static void phydm_la_set_mac_trigger_time(void *dm_void, u32 time_us)
{
	char stack_mark;

	(void)dm_void;
	(void)time_us;
	/* one entry per capture run: a repeat that nests another run inside
	 * the outer phydm_la_adc_smp_start begins one frame deeper every
	 * time, a repeat that loops begins each run at the same depth; the
	 * stack address is what tells the two apart (kept as an integer:
	 * a file-scope pointer to it is a dangling pointer to gcc) */
	if (sh_prev_run && (unsigned long)&stack_mark < sh_prev_run)
		shim_depth++;
	else
		shim_depth = 1;
	if (shim_depth > shim_max_depth)
		shim_max_depth = shim_depth;
	sh_prev_run = (unsigned long)&stack_mark;
	shim_runs++;
}

static void phydm_la_set_bb(void *dm_void)
{
	(void)dm_void;
}

static void phydm_la_set_bb_dbg_port(void *dm_void, boolean fake)
{
	(void)dm_void;
	(void)fake;
}

static void phydm_la_set_mac_iq_dump(void *dm_void, boolean fake)
{
	(void)dm_void;
	(void)fake;
}

static void phydm_la_set_trig_src(void *dm_void, u8 mode)
{
	(void)dm_void;
	(void)mode;
}

static void phydm_release_bb_dbg_port(void *dm_void)
{
	(void)dm_void;
	shim_release_calls++;
}

/* the real one: the capture is over, the state goes back to idle */
void phydm_la_stop(void *dm_void)
{
	struct dm_struct *dm = (struct dm_struct *)dm_void;

	dm->adcsmp.adc_smp_state = ADCSMP_STATE_IDLE;
}

static boolean phydm_la_buffer_allocate(void *dm_void)
{
	struct dm_struct *dm = (struct dm_struct *)dm_void;
	struct rt_adcsmp_string *buf = &dm->adcsmp.adc_smp_buf;

	if (buf->length == 0) {
		buf->octet = calloc(buf->buffer_size, 1);
		if (!buf->octet)
			return 0;
		buf->length = buf->buffer_size;
	}
	return 1;
}

#include "la_extract.h"

static unsigned long t_checks, t_failures;

/* no case may run the test into a spin: a hung run is a red run, and the
 * alarm names the case that hung (a broken vendor repeat really can run
 * for hours) */
static const char *g_case = "startup";

static void on_alarm(int sig)
{
	char msg[128];
	int n = snprintf(msg, sizeof(msg), "HUNG: case '%s' did not finish\n",
			 g_case);

	(void)sig;
	if (n > 0)
		(void)!write(STDERR_FILENO, msg, (size_t)n);
	_exit(1);
}

static void run_case(const char *name, void (*fn)(void))
{
	g_case = name;
	printf("== %s\n", name);
	fflush(stdout);
	fn();
	g_case = "between cases";
}

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			if (t_failures++ < 20) { \
				fprintf(stderr, "%s:%d: %s: ", __FILE__, __LINE__, #cond); \
				fprintf(stderr, __VA_ARGS__); \
				fputc('\n', stderr); \
			} \
		} \
	} while (0)

/* the 8814A geometry of phydm_la_set_buff_mode(): a 0x10000 buffer at the
 * top of the TX buffer, ring [0x30000, 0x40000), 0x2000 samples */
#define GEOM_BUFSIZE	0x10000u
#define GEOM_START	0x30000u
#define GEOM_END	0x40000u
#define GEOM_SMPMAX	0x2000u

/* what the driver reads out of register 0x7c0 on the 8814A: the finish
 * address in 8-byte units, 15 bits, and the round-up flag in bit 31 */
#define RAW_REPORT(finish, round_up) \
	((u32)((((u32)(finish) & 0x7fffu) << 16) | ((round_up) ? 0x80000000u : 0u)))

/* what phydm_la_access_tx_pkt_buf stores for a sample read from ring slot
 * s: octet[idx] gets data_h, read at addr + 4, octet[idx + 1] data_l read
 * at addr + 0 (the shim answers +4 with the 0xd000 word, +0 with 0xc000) */
#define SLOT_HIGH(s)	(0xd0000000u + (u32)(s))
#define SLOT_LOW(s)	(0xc0000000u + (u32)(s))

/* the ring slot of the i-th sample of a copy that starts at byte address a0 */
static u32 slot_at(u32 a0, u32 i)
{
	u32 ring = GEOM_END - GEOM_START;
	u32 addr = GEOM_START + (a0 - GEOM_START + 8 * i) % ring;

	return addr >> 3;
}

/* the capture's world: one dm with an 8814A and a buffer of exactly
 * `length` bytes (its own heap object); frees the previous one */
static struct dm_struct g_dm;
static u32 *g_octet;

static void rig(u32 length, u32 smp_max)
{
	struct rt_adcsmp *smp = &g_dm.adcsmp;

	free(g_octet);
	memset(&g_dm, 0, sizeof(g_dm));
	shim_reset();
	sh_prev_run = 0;
	g_dm.support_ic_type = ODM_RTL8814A;
	g_octet = calloc(length / 4, 4);
	if (!g_octet) {
		fprintf(stderr, "out of memory\n");
		exit(2);
	}
	smp->adc_smp_buf.octet = g_octet;
	smp->adc_smp_buf.length = length;
	smp->adc_smp_buf.buffer_size = GEOM_BUFSIZE;
	smp->adc_smp_buf.start_pos = GEOM_START;
	smp->adc_smp_buf.end_pos = GEOM_END;
	smp->smp_number_max = smp_max;
	smp->adc_smp_state = ADCSMP_STATE_SET;
	smp->la_dump_mode = LA_BB_ADC_DUMP;
	smp->txff_page = 0xffffffff;
}

static void rig_done(void)
{
	free(g_octet);
	g_octet = NULL;
}

/* the copy refused its report: nothing read, nothing written, and the one
 * line that says why */
static void expect_refused(u32 length)
{
	u32 i;

	CHECK(g_dm.adcsmp.smp_number == 0, "smp_number = %u",
	      g_dm.adcsmp.smp_number);
	CHECK(shim_tx_reads == 0, "%u TX-buffer reads", shim_tx_reads);
	CHECK(sh_pr_seen[0] == 1, "%u pr_debug lines say the report was out "
	      "of range", sh_pr_seen[0]);
	for (i = 0; i < length / 4; i++)
		if (g_octet[i]) {
			CHECK(0, "octet[%u] = 0x%08x after a refused copy",
			      i, g_octet[i]);
			break;
		}
}

/* the copy ran `n` samples from byte address a0: exact counts, exact
 * content, every read in the window, last write inside the buffer */
static void expect_copied(u32 n, u32 a0, u32 length)
{
	u32 i;

	CHECK(g_dm.adcsmp.smp_number == n, "smp_number = %u, want %u",
	      g_dm.adcsmp.smp_number, n);
	CHECK(shim_tx_reads == 2 * n, "%u TX-buffer reads, want %u",
	      shim_tx_reads, 2 * n);
	CHECK(shim_txadd_min >= R_0x8000 && shim_txadd_max < (R_0x8000 + 0x1000),
	      "reads outside the 0x8000 window: [0x%x, 0x%x]",
	      shim_txadd_min, shim_txadd_max);
	for (i = 0; i < n && i < 42 && 2 * i + 1 < length / 4; i++) {
		u32 slot = slot_at(a0, i);

		CHECK(g_octet[2 * i] == SLOT_HIGH(slot) &&
		      g_octet[2 * i + 1] == SLOT_LOW(slot),
		      "sample %u = %08x%08x, want %08x%08x (slot %x)", i,
		      g_octet[2 * i], g_octet[2 * i + 1], SLOT_HIGH(slot),
		      SLOT_LOW(slot), slot);
	}
	if (n) {
		u32 slot = slot_at(a0, n - 1);

		CHECK(2 * (n - 1) + 1 < length / 4,
		      "last sample %u wrote past the buffer", n - 1);
		if (2 * (n - 1) + 1 < length / 4)
			CHECK(g_octet[2 * (n - 1)] == SLOT_HIGH(slot) &&
			      g_octet[2 * (n - 1) + 1] == SLOT_LOW(slot),
			      "last sample = %08x%08x, want %08x%08x (slot %x)",
			      g_octet[2 * (n - 1)], g_octet[2 * (n - 1) + 1],
			      SLOT_HIGH(slot), SLOT_LOW(slot), slot);
	}
	/* the word after the last sample is still the zero the function
	 * wrote first: the copy stopped where it was told to */
	if (2 * n + 1 < length / 4)
		CHECK(g_octet[2 * n] == 0 && g_octet[2 * n + 1] == 0,
		      "octet[%u] written past sample %u", 2 * n, n - 1);
}

/* a. the register read failed and answers 0: no sample may be copied */
static void test_failed_read(void)
{
	rig(GEOM_BUFSIZE, GEOM_SMPMAX);
	shim_reg7c0 = 0;
	phydm_la_get_tx_pkt_buf(&g_dm);
	expect_refused(GEOM_BUFSIZE);
	rig_done();
}

/* b. reports outside the ring, with and without the round-up flag: the same
 * refusal. At the 8814A geometry the 15-bit report cannot reach above
 * end_pos, so below start_pos (the failed read's 0 included) is what the
 * ring check turns away. */
static void test_out_of_ring(void)
{
	static const u32 outside[] = { 0x0000, 0x2fff, 0x5fff };
	size_t k;
	u32 ru;

	for (ru = 0; ru <= 1; ru++) {
		for (k = 0; k < sizeof(outside) / sizeof(outside[0]); k++) {
			rig(GEOM_BUFSIZE, GEOM_SMPMAX);
			shim_reg7c0 = RAW_REPORT(outside[k], ru);
			phydm_la_get_tx_pkt_buf(&g_dm);
			expect_refused(GEOM_BUFSIZE);
			rig_done();
		}
	}
}

/* c. a report inside the ring: exactly the samples between start and the
 * report, and a report on the start slot is an empty capture, not a refusal */
static void test_in_ring(void)
{
	rig(GEOM_BUFSIZE, GEOM_SMPMAX);
	shim_reg7c0 = RAW_REPORT(0x6200, 0);
	phydm_la_get_tx_pkt_buf(&g_dm);
	expect_copied(0x200, GEOM_START, GEOM_BUFSIZE);

	shim_reset();
	memset(g_octet, 0, GEOM_BUFSIZE);
	shim_reg7c0 = RAW_REPORT(0x6000, 0);
	phydm_la_get_tx_pkt_buf(&g_dm);
	CHECK(g_dm.adcsmp.smp_number == 0, "empty capture smp_number = %u",
	      g_dm.adcsmp.smp_number);
	CHECK(shim_tx_reads == 0, "%u reads for an empty capture",
	      shim_tx_reads);
	CHECK(sh_pr_seen[0] == 0, "an empty capture was refused");
	rig_done();
}

/* b. the round-up flag with the report on the last, second-to-last and
 * first slots: addr = (finish + 2) << 3 lands on end_pos or past it for
 * the first two, so the first read must be wrapped into the ring */
static void test_round_up_wrap(void)
{
	struct {
		u32 finish;	/* the reported slot */
		u32 first;	/* slot the first sample must come from */
	} cases[] = {
		{ 0x7fff, 0x6001 },	/* addr = end_pos + 8 -> start + 8 */
		{ 0x7ffe, 0x6000 },	/* addr = end_pos     -> start     */
		{ 0x6000, 0x6002 },	/* addr inside the ring, no wrap    */
	};
	size_t k;

	for (k = 0; k < sizeof(cases) / sizeof(cases[0]); k++) {
		rig(GEOM_BUFSIZE, GEOM_SMPMAX);
		shim_reg7c0 = RAW_REPORT(cases[k].finish, 1);
		phydm_la_get_tx_pkt_buf(&g_dm);
		expect_copied(GEOM_SMPMAX,
			      GEOM_START + 8 * (cases[k].first - 0x6000u),
			      GEOM_BUFSIZE);
		CHECK(g_octet[0] == SLOT_HIGH(cases[k].first),
		      "case %u: first sample from slot %x, want %x",
		      (unsigned)k, g_octet[0] - 0xc0000000u, cases[k].first);
		rig_done();
	}
}

/* d. a buffer smaller than a full capture, and a ring smaller than the
 * buffer: the copy stops at the smaller of the two */
static void test_short_buffer(void)
{
	rig(0x8000, GEOM_SMPMAX);	/* half a capture of buffer */
	shim_reg7c0 = RAW_REPORT(0x7fff, 1);
	phydm_la_get_tx_pkt_buf(&g_dm);
	expect_copied(0x1000, GEOM_START + 8, 0x8000);
	rig_done();

	rig(GEOM_BUFSIZE, 0x1000);	/* ring half the size of the buffer */
	shim_reg7c0 = RAW_REPORT(0x7fff, 1);
	phydm_la_get_tx_pkt_buf(&g_dm);
	expect_copied(0x1000, GEOM_START + 8, GEOM_BUFSIZE);
	rig_done();

	/* a plain report whose span is wider than the ring can hold: the
	 * bound must cut it to smp_number_max, not only to the buffer */
	rig(GEOM_BUFSIZE, 0x1000);
	shim_reg7c0 = RAW_REPORT(0x7fff, 0);
	phydm_la_get_tx_pkt_buf(&g_dm);
	expect_copied(0x1000, GEOM_START, GEOM_BUFSIZE);
	rig_done();
}

/* a report on end_pos itself is outside the half-open ring: at the 8814A
 * geometry the 15-bit report cannot reach it, so the ring is narrowed to
 * [0x30000, 0x38000) where slot 0x7000 reports exactly end_pos */
static void test_ring_end(void)
{
	size_t ru;

	for (ru = 0; ru <= 1; ru++) {
		rig(GEOM_BUFSIZE, GEOM_SMPMAX);
		g_dm.adcsmp.adc_smp_buf.end_pos = 0x38000;
		shim_reg7c0 = RAW_REPORT(0x7000, (u32)ru);
		phydm_la_get_tx_pkt_buf(&g_dm);
		expect_refused(GEOM_BUFSIZE);
		rig_done();
	}

	rig(GEOM_BUFSIZE, GEOM_SMPMAX);
	g_dm.adcsmp.adc_smp_buf.end_pos = 0x38000;
	shim_reg7c0 = RAW_REPORT(0x6fff, 0);	/* the last slot inside */
	phydm_la_get_tx_pkt_buf(&g_dm);
	CHECK(g_dm.adcsmp.smp_number == 0xfff, "smp_number = %u, want 0xfff",
	      g_dm.adcsmp.smp_number);
	CHECK(shim_tx_reads == 2 * 0xfff, "%u reads, want %u", shim_tx_reads,
	      2 * 0xfff);
	CHECK(sh_pr_seen[0] == 0, "the last slot inside the ring was refused");
	rig_done();
}

/* the print guard compares samples with samples: more samples than the
 * buffer holds prints nothing, exactly as many as it holds prints */
static void test_print_guard(void)
{
	char input[6][16];
	char output[128];
	u32 used = 0, out_len = sizeof(output);
	size_t i;

	for (i = 0; i < 6; i++)
		strcpy(input[i], "0");
	strcpy(input[0], "lamode");
	strcpy(input[1], "print");

	rig(0x8000, GEOM_SMPMAX);
	g_dm.adcsmp.smp_number = 0x2000;	/* only 0x1000 samples fit */
	phydm_la_buffer_print(&g_dm, input, &used, output, &out_len);
	CHECK(sh_pr_lines == 0, "%u pr_debug lines printed past the guard",
	      sh_pr_lines);

	shim_reset();
	g_dm.adcsmp.smp_number = 0x1000;	/* the most that fit */
	phydm_la_buffer_print(&g_dm, input, &used, output, &out_len);
	CHECK(sh_pr_seen[1] == 1 && sh_pr_seen[2] == 1,
	      "Dump_Start=%u Dump_End=%u", sh_pr_seen[1], sh_pr_seen[2]);
	rig_done();
}

/* e. the repeat: phydm_la_set() runs the first run plus bound(la_count)
 * repeats, one deep, whatever la_count holds. The parse clamp is held by a
 * source rule; here la_count is set in the struct directly. A case that
 * fails stops the sequence: a broken bound could run for hours. */
static void test_repeat(u32 la_count, u32 want_runs)
{
	unsigned long fails = t_failures;

	rig(GEOM_BUFSIZE, GEOM_SMPMAX);
	g_dm.adcsmp.adc_smp_state = ADCSMP_STATE_IDLE;
	g_dm.adcsmp.la_count = la_count;
	shim_reg7c0 = 0;	/* refused report: a run costs no sample reads */
	phydm_la_set(&g_dm);
	CHECK(shim_runs == want_runs, "la_count %u: %u runs, want %u",
	      la_count, shim_runs, want_runs);
	if (t_failures == fails)
		CHECK(shim_max_depth <= 1, "la_count %u: capture nested %u deep",
		      la_count, shim_max_depth);
	if (t_failures == fails)
		CHECK(shim_release_calls == 1,
		      "la_count %u: dbg port released %u times", la_count,
		      shim_release_calls);
	if (t_failures == fails) {
		CHECK(g_dm.adcsmp.la_count == 0,
		      "la_count %u: %u left after the run", la_count,
		      g_dm.adcsmp.la_count);
		CHECK(g_dm.adcsmp.adc_smp_state == ADCSMP_STATE_IDLE,
		      "la_count %u: state %d after the run", la_count,
		      (int)g_dm.adcsmp.adc_smp_state);
	}
	rig_done();
}

static void case_repeat_0(void) { test_repeat(0, 1); }
static void case_repeat_3(void) { test_repeat(3, 4); }
static void case_repeat_max(void)
{
	test_repeat(PHYDM_LA_COUNT_MAX, PHYDM_LA_COUNT_MAX + 1);
}
static void case_repeat_overflow(void)
{
	test_repeat(0xffffffffu, PHYDM_LA_COUNT_MAX + 1);
}

int main(void)
{
	CHECK(PHYDM_LA_COUNT_MAX == 16, "PHYDM_LA_COUNT_MAX = %d",
	      PHYDM_LA_COUNT_MAX);
	signal(SIGALRM, on_alarm);
	alarm(120);
	run_case("failed_read", test_failed_read);
	run_case("out_of_ring", test_out_of_ring);
	run_case("in_ring", test_in_ring);
	run_case("round_up_wrap", test_round_up_wrap);
	run_case("short_buffer", test_short_buffer);
	run_case("ring_end", test_ring_end);
	run_case("print_guard", test_print_guard);
	run_case("repeat_0", case_repeat_0);
	run_case("repeat_3", case_repeat_3);
	run_case("repeat_max", case_repeat_max);
	run_case("repeat_overflow", case_repeat_overflow);
	rig_done();
	printf("%lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
