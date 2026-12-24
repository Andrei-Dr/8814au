// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of the ethtool -S table, include/rtw_ethtool_stats.h. It expands
 * the table the ways the module does (os_dep/linux/os_intfs.c, rtw_recv.h),
 * for one of the eight builds the table's three options can make, and checks
 * what the expansion itself cannot refuse.
 *
 * The compiler already refuses, here as in the module: a name twice. The
 * module's build also refuses a word of a column that the table does not
 * define and a name longer than an ethtool string; this test reads those two
 * at run time, so a broken row fails with its name.
 *
 * What this adds:
 *   - a name is made of a-z, 0-9 and _ only;
 *   - the reasons a received packet did not reach the stack are the first
 *     statistics, every drop reason and then every skip reason, so that a
 *     statistic's place is its reason's number; a reason's name is its ID in
 *     lowercase; each is a counter read by its own reason from the receive
 *     side of the interface that is asked, with the scope interface or
 *     primary (audit.sh holds which, by where the source counts it);
 *   - each field of struct rtw_rx_urb_stats is a counter of the device named
 *     rx_urb_<field> and read from that field;
 *   - a flag is a gauge;
 *   - the domain of the rows whose cause is easy to take for another: what
 *     the peers did to a transmission is air and the exchange of its reports
 *     is firmware; an ICV error is the key's, not the channel's; what the
 *     driver did because of the channel is air and what it set by its own
 *     rule is policy.
 *
 * "--dump" prints the rows of this build, one per line, tab separated: name,
 * kind, scope, unit, domain, value.
 */
#include <stdio.h>
#include <string.h>

/* the table asks for rtw_recv.h to have decided two of its options; this test decides all three */
#define RTW_RECV_STAT_OPTIONS_DECIDED
#ifndef TEST_OPTIONS
#error "TEST_OPTIONS: bit 0 CONFIG_RTW_RX_URB_RECOVERY, bit 1 CONFIG_PROC_DEBUG, bit 2 CONFIG_RTW_RX_AGG_ADAPTIVE"
#endif
#if TEST_OPTIONS & 1
#define CONFIG_RTW_RX_URB_RECOVERY
#endif
#if TEST_OPTIONS & 2
#define CONFIG_PROC_DEBUG
#endif
#if TEST_OPTIONS & 4
#define CONFIG_RTW_RX_AGG_ADAPTIVE
#endif

#define ETH_GSTRING_LEN 32
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* as os_intfs.c: the place of each statistic */
enum stat {
#define RTW_STAT(name, kind, scope, unit, domain, value) STAT_##name,
#include "rtw_ethtool_stats.h"
	STAT_NUM
};

/*
 * What os_intfs.c refuses with a division by zero, read here at run time
 * (test_words(), test_names()) so that a broken row ends in a FAIL line that
 * names it: a word of a column that the table does not define, a name longer
 * than an ethtool string. A word the table defines expands to its value; one
 * it does not define stays its own name.
 */
#define STAT_STR(x) #x
#define STAT_WORD(x) STAT_STR(x)

struct row_words {
	const char *kind, *scope, *unit, *domain;
};

static const struct row_words row_words[] = {
#define RTW_STAT(name, kind, scope, unit, domain, value) \
	[STAT_##name] = { STAT_WORD(RTW_STAT_KIND_##kind), STAT_WORD(RTW_STAT_SCOPE_##scope), \
			  STAT_WORD(RTW_STAT_UNIT_##unit), STAT_WORD(RTW_STAT_DOMAIN_##domain) },
#include "rtw_ethtool_stats.h"
};

struct row {
	const char *name, *kind, *scope, *unit, *domain, *value;
};

static const struct row rows[] = {
#define RTW_STAT(name, kind, scope, unit, domain, value) [STAT_##name] = { #name, #kind, #scope, #unit, #domain, #value },
#include "rtw_ethtool_stats.h"
};

/* as rtw_recv.h: the reasons' numbers */
enum reason {
#define RTW_STAT(name, kind, scope, unit, domain, value)
#define RTW_STAT_RX_DROP(id, name, scope, unit, domain) RTW_RX_DROP_##id,
#include "rtw_ethtool_stats.h"
	RTW_RX_DROP_NUM,
	RTW_RX_SKIP_BASE = RTW_RX_DROP_NUM - 1,
#define RTW_STAT(name, kind, scope, unit, domain, value)
#define RTW_STAT_RX_SKIP(id, name, scope, unit, domain) RTW_RX_SKIP_##id,
#include "rtw_ethtool_stats.h"
	RTW_RX_REASON_NUM
};

/* each reason row as it is written: its number, its ID, the name it gives, the read it must get */
struct reason_row {
	int reason;
	const char *id, *name, *stat, *value;
};

static const struct reason_row reasons[] = {
#define RTW_STAT(name, kind, scope, unit, domain, value)
#define RTW_STAT_RX_DROP(id, name, scope, unit, domain) \
	{ RTW_RX_DROP_##id, #id, #name, "rx_drop_" #name, "rtw_rx_drop_read(rx, RTW_RX_DROP_" #id ")" },
#define RTW_STAT_RX_SKIP(id, name, scope, unit, domain) \
	{ RTW_RX_SKIP_##id, #id, #name, "rx_skip_" #name, "rtw_rx_drop_read(rx, RTW_RX_SKIP_" #id ")" },
#include "rtw_ethtool_stats.h"
};

/* as rtw_recv.h: the fields of struct rtw_rx_urb_stats; none in a build without the option */
struct urb_row {
	const char *stat, *value;
};

static const struct urb_row urb_fields[] = {
#define RTW_STAT(name, kind, scope, unit, domain, value)
#define RTW_STAT_RX_URB(name, unit, domain) { "rx_urb_" #name, "ATOMIC_READ(&dev_rx->rx_urb_stats." #name ")" },
#include "rtw_ethtool_stats.h"
	{ NULL, NULL }
};

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
		failures++; \
		printf("FAIL %s:%d: ", __func__, __LINE__); \
		printf(__VA_ARGS__); \
		printf("\n"); \
	} \
} while (0)

static const struct row *find(const char *name)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(rows); i++)
		if (rows[i].name && !strcmp(rows[i].name, name))
			return &rows[i];
	return NULL;
}

static void test_names(void)
{
	unsigned int i;

	CHECK(ARRAY_SIZE(rows) == STAT_NUM, "%u rows for %u places", (unsigned int)ARRAY_SIZE(rows), (unsigned int)STAT_NUM);
	for (i = 0; i < ARRAY_SIZE(rows); i++) {
		const char *n = rows[i].name;

		CHECK(n && *n, "place %u has no name", i);
		if (!n)
			continue;
		CHECK(strspn(n, "abcdefghijklmnopqrstuvwxyz0123456789_") == strlen(n), "%s: a name is made of a-z, 0-9 and _", n);
		CHECK(strlen(n) < ETH_GSTRING_LEN, "%s: longer than an ethtool string", n);
	}
}

static void test_reasons(void)
{
	unsigned int i, k;

	CHECK(ARRAY_SIZE(reasons) == RTW_RX_REASON_NUM, "%u reason rows for %u reasons", (unsigned int)ARRAY_SIZE(reasons),
	      (unsigned int)RTW_RX_REASON_NUM);
	CHECK(RTW_RX_DROP_NUM > 0 && RTW_RX_REASON_NUM > RTW_RX_DROP_NUM, "the table has %d drop reasons and %d skip reasons",
	      (int)RTW_RX_DROP_NUM, (int)RTW_RX_REASON_NUM - (int)RTW_RX_DROP_NUM);
	for (i = 0; i < ARRAY_SIZE(reasons) && i < ARRAY_SIZE(rows); i++) {
		const struct reason_row *r = &reasons[i];
		const struct row *s = &rows[i];

		/* the rows in the order they are written are the reasons in the order of their numbers */
		CHECK(r->reason == (int)i, "%s is reason %d and the table's row %u: a skip reason among the drop reasons", r->stat,
		      r->reason, i);
		/* and they are the first statistics, in that order */
		CHECK(!strcmp(s->name, r->stat), "statistic %u is %s, not %s: the reasons come first, in the order of their numbers",
		      i, s->name, r->stat);
		for (k = 0; r->id[k] && r->name[k]; k++)
			if ((r->id[k] >= 'A' && r->id[k] <= 'Z' ? r->id[k] - 'A' + 'a' : r->id[k]) != r->name[k])
				break;
		CHECK(!r->id[k] && !r->name[k], "%s: the name of reason %s is its ID in lowercase", r->stat, r->id);
		s = find(r->stat);
		CHECK(s, "%s: no such statistic", r->stat);
		if (!s)
			continue;
		CHECK(!strcmp(s->kind, "counter"), "%s is a %s, not a counter", s->name, s->kind);
		/* never the device's: an interface reads its own count of a reason, the primary one the walk's too */
		CHECK(!strcmp(s->scope, "interface") || !strcmp(s->scope, "primary"),
		      "%s has the scope %s: a reason is counted on an interface (interface) or on the first one (primary)", s->name, s->scope);
		CHECK(!strcmp(s->value, r->value), "%s is read by %s, not by %s", s->name, s->value, r->value);
	}
}

static void test_urb(void)
{
	unsigned int i;

#ifndef CONFIG_RTW_RX_URB_RECOVERY
	CHECK(!urb_fields[0].stat, "URB counters in a build without CONFIG_RTW_RX_URB_RECOVERY");
#else
	CHECK(urb_fields[0].stat, "no URB counter in a build with CONFIG_RTW_RX_URB_RECOVERY");
#endif
	for (i = 0; urb_fields[i].stat; i++) {
		const struct row *s = find(urb_fields[i].stat);

		CHECK(s, "%s: no such statistic", urb_fields[i].stat);
		if (!s)
			continue;
		CHECK(!strcmp(s->kind, "counter") && !strcmp(s->scope, "device"), "%s is a %s of the %s, not a counter of the device",
		      s->name, s->kind, s->scope);
		/* the loop stops at the table's terminator, so every row it names is a
		 * real one; what the compiler cannot see is that a named row also
		 * carries its read expression, which strcmp refuses to take as
		 * NULL. a row without one is the failure, not a comparison */
		CHECK(urb_fields[i].value && !strcmp(s->value, urb_fields[i].value), "%s is read by %s, not by %s", s->name, s->value,
		      urb_fields[i].value ? urb_fields[i].value : "(no read expression)");
	}
}

/* a word the table defines expands to a value other than 0; one it does not define keeps its name */
static int word_defined(const char *value)
{
	return strncmp(value, "RTW_STAT_", strlen("RTW_STAT_")) && strcmp(value, "0");
}

static void test_words(void)
{
	unsigned int i;

	CHECK(ARRAY_SIZE(row_words) == ARRAY_SIZE(rows), "%u rows of words for %u rows",
	      (unsigned int)ARRAY_SIZE(row_words), (unsigned int)ARRAY_SIZE(rows));
	for (i = 0; i < ARRAY_SIZE(rows) && i < ARRAY_SIZE(row_words); i++) {
		const struct row *r = &rows[i];
		const struct row_words *w = &row_words[i];

		if (!r->name || !w->kind)
			continue;
		CHECK(word_defined(w->kind), "%s: the kind %s is not a word of the table", r->name, r->kind);
		CHECK(word_defined(w->scope), "%s: the scope %s is not a word of the table", r->name, r->scope);
		CHECK(word_defined(w->unit), "%s: the unit %s is not a word of the table", r->name, r->unit);
		CHECK(word_defined(w->domain), "%s: the domain %s is not a word of the table", r->name, r->domain);
		if (!strcmp(r->unit, "flag"))
			CHECK(!strcmp(r->kind, "gauge"), "%s: a flag is a gauge, not a %s", r->name, r->kind);
	}
}

/*
 * The domain of the rows where the cause is not the nearest word. A row that
 * is not in this build (an option) is not checked here; the build with every
 * option has them all.
 */
static void test_domains(void)
{
	static const struct {
		const char *name, *domain, *why;
	} want[] = {
		{ "rx_skip_crc_err", "air", "the frame arrived damaged" },
		{ "rx_skip_icv_err", "policy", "the frame arrived whole (its FCS passed): the key is the cause, as for rx_skip_decrypt" },
		{ "rx_skip_decrypt", "policy", "integrity check, or no key" },
		{ "tx_acked", "air", "what the peers did; the firmware only counted it" },
		{ "tx_retries", "air", "what the peers did not acknowledge; the firmware only counted it" },
		{ "tx_failed", "air", "what the peers did not acknowledge; the firmware only counted it" },
		{ "tx_report_requests", "firmware", "the exchange with the firmware" },
		{ "tx_report_timeouts", "firmware", "the firmware's reports did not come" },
		{ "ra_reg_rssi_unknown", "host", "the driver registered the peer before it measured a frame of it" },
		{ "h2c_sent", "firmware", "the driver's exchange with the firmware" },
		{ "h2c_drop_busy", "firmware", "the firmware did not take its mailbox" },
		{ "h2c_drop_removed", "usb", "the device went away" },
		{ "h2c_wait_ns_max", "firmware", "the wait for the firmware's mailbox" },
		{ "sta_tim_wake", "air", "the driver acted because the AP held frames" },
		{ "sta_flow_wake", "air", "the driver acted because a flow went silent" },
		{ "dig_bcn_loss", "air", "the driver acted because beacons were missing" },
		{ "dig_igi", "policy", "a setting the driver's own rule chose" },
		{ "nhm_igi", "policy", "the gain a histogram report was measured at: the driver's own rule chose it" },
		{ "nhm_ratio", "air", "what the channel carried during the report" },
		{ "ra_reports", "firmware", "the driver's exchange with the firmware" },
		{ "ra_per", "air", "the loss on the air the firmware measured" },
		{ "ra_rsn_rate_back", "policy", "the rate control's decisions" },
		{ "ra_nss1", "policy", "the rate control's decisions" },
		{ "ra_bw80", "policy", "the rate control's decisions" },
		{ "edcca_on", "policy", "a mechanism in force, not an event" },
		{ "phydm_tick", "host", "the driver's own tick, not the air" },
		{ "ch_switch_count", "policy", "changes of a setting the user or the driver's own rule chose" },
		{ "ch_switch_ns_total", "host", "the time of the driver's own work" },
		{ "cfo_khz", "air", "what the received frames' offset says about the air" },
		{ "rx_agg_state", "policy", "a setting the driver's own rule chose" },
		{ "rx_agg_switches", "policy", "changes of a setting the driver's own rule chose" },
		{ "rx_agg_xfers", "usb", "bulk-in transfers" },
		{ "rx_agg_full", "usb", "bulk-in transfers" },
		{ "mac_rx_ok_vht", "air", "what the MAC received from the channel" },
		{ "mac_rx_crc_err_ofdm", "air", "the frame arrived damaged" },
		{ "mac_rx_fifo_drop", "usb", "the frames were not taken off the bus in time" },
		{ "mac_rx_reads", "host", "the driver's own reads of the counters" },
	};
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(want); i++) {
		const struct row *s = find(want[i].name);

#if TEST_OPTIONS == 7
		CHECK(s, "%s: no such statistic in the build with every option", want[i].name);
#endif
		if (s)
			CHECK(!strcmp(s->domain, want[i].domain), "%s has the domain %s, not %s: %s", s->name, s->domain, want[i].domain,
			      want[i].why);
	}
}

int main(int argc, char **argv)
{
	unsigned int i, urb = 0;

	if (argc > 1 && !strcmp(argv[1], "--dump")) {
		for (i = 0; i < ARRAY_SIZE(rows); i++)
			printf("%s\t%s\t%s\t%s\t%s\t%s\n", rows[i].name, rows[i].kind, rows[i].scope, rows[i].unit, rows[i].domain,
			       rows[i].value);
		return 0;
	}

	test_names();
	test_reasons();
	test_urb();
	test_words();
	test_domains();

	while (urb_fields[urb].stat)
		urb++;
	if (failures) {
		printf("ethtool-stats-test: options %d: %d checks failed\n", TEST_OPTIONS, failures);
		return 1;
	}
	printf("ethtool-stats-test: options %d: %u statistics, %u reasons, %u URB counters: ok\n", TEST_OPTIONS,
	       (unsigned int)STAT_NUM, (unsigned int)RTW_RX_REASON_NUM, urb);
	return 0;
}
