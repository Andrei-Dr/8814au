// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of rtw_gas_req_holds_scan(): usage gas_req_test
 * A received GAS initial request holds off scans only where an exchange of
 * user space that it can belong to is open (include/rtw_gas_req.h).
 */
#include <stdbool.h>
#include <stdio.h>

#include "rtw_gas_req.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/* the cases by name: who receives the request */
static void test_named(void)
{
	/* a station, associated or not, with no remain-on-channel: no hold */
	CHECK(!rtw_gas_req_holds_scan(false, false, false));
	/* a P2P device listening, or a DPP configurator waiting off channel */
	CHECK(rtw_gas_req_holds_scan(true, false, false));
	/* an access point (hostapd's GAS server) or a P2P group owner */
	CHECK(rtw_gas_req_holds_scan(false, true, false));
	/* a P2P group client */
	CHECK(rtw_gas_req_holds_scan(false, false, true));
}

/* every combination: a hold exactly when one of the three states is on */
static void test_all(void)
{
	unsigned int m;

	for (m = 0; m < 8; m++) {
		bool roch = m & 1, ap = m & 2, client = m & 4;

		CHECK(rtw_gas_req_holds_scan(roch, ap, client) == (roch || ap || client));
	}
}

int main(void)
{
	test_named();
	test_all();

	printf("gas-req-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
