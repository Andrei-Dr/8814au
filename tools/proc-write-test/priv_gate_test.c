// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of the one place that lets a private ioctl through:
 * rtw_private_call(), rtw_private_gate() and the two tables, cut out of
 * os_dep/linux/ioctl_linux.c (priv_gate_extract.h). The handlers are stubs
 * that say which of them ran.
 *
 * For every number of the table, odd and even, through the entry the kernel
 * calls and through the call the driver's own dispatch makes:
 * - without CAP_NET_ADMIN the answer is -EPERM and no handler has run;
 * - with it, the handler of that number runs, with the caller's arguments;
 * - a number with no handler has no entry in the kernel's table either, and
 *   the dispatch by name refuses it, as it refuses a number outside the table.
 */
#include <errno.h>
#include <stdio.h>

struct net_device { int unused; };
struct iw_request_info { unsigned short cmd; unsigned short flags; };
union iwreq_data { char name[16]; };
typedef int (*iw_handler)(struct net_device *dev, struct iw_request_info *info,
			  union iwreq_data *wrqu, char *extra);

#define SIOCDEVPRIVATE 0x89F0
#define SIOCIWFIRSTPRIV 0x8BE0
#define CAP_NET_ADMIN 12
#define CAP_NET_RAW 13
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define BUILD_BUG_ON(c) _Static_assert(!(c), #c)

static int may;		/* what the caller holds: CAP_NET_ADMIN or not */
static int asked;	/* times CAP_NET_ADMIN was asked for */

/* the caller holds every capability but, when the test says so, CAP_NET_ADMIN */
static int capable(int cap)
{
	if (cap != CAP_NET_ADMIN)
		return 1;
	asked++;
	return may;
}

static int ran = -1;	/* the stub that ran */
static struct net_device *ran_dev;
static struct iw_request_info *ran_info;
static union iwreq_data *ran_wrqu;
static char *ran_extra;

#define HANDLERS(X) \
	X(rtw_wx_write32) X(rtw_wx_read32) X(rtw_mp_ioctl_hdl) X(rtw_wx_priv_null) \
	X(rtw_get_ap_info) X(rtw_set_pid) X(rtw_wps_start) X(rtw_wx_get_sensitivity) \
	X(rtw_wx_set_mtk_wps_probe_ie) X(rtw_wx_set_mtk_wps_ie) X(rtw_wx_set_channel_plan) \
	X(rtw_dbg_port) X(rtw_wx_write_rf) X(rtw_wx_read_rf) X(rtw_priv_set) X(rtw_priv_get) \
	X(rtw_p2p_set) X(rtw_p2p_get) X(rtw_p2p_get2) X(rtw_tdls) X(rtw_tdls_get) \
	X(rtw_pm_set) X(rtw_wx_priv_rrm) X(rtw_mp_efuse_get) X(rtw_test)

#define X(n) ID_##n,
enum { HANDLERS(X) ID_COUNT };
#undef X

#define X(n) \
	static __attribute__((unused)) int n(struct net_device *dev, struct iw_request_info *info, \
					     union iwreq_data *wrqu, char *extra) \
	{ \
		ran = ID_##n; ran_dev = dev; ran_info = info; ran_wrqu = wrqu; ran_extra = extra; \
		return 1000 + ID_##n; \
	}
HANDLERS(X)
#undef X

#include "priv_gate_extract.h"

#define TABLE_SIZE 0x1E

static int failed;

#define CHECK(cond, ...) \
	do { \
		if (!(cond)) { \
			printf("FAIL %s:%d: ", __FILE__, __LINE__); \
			printf(__VA_ARGS__); \
			printf("\n"); \
			failed++; \
		} \
	} while (0)

static void reset(int holds)
{
	may = holds;
	asked = 0;
	ran = -1;
	ran_dev = NULL;
	ran_info = NULL;
	ran_wrqu = NULL;
	ran_extra = NULL;
}

/* one number through one of the two ways in; info is NULL for the dispatch by name */
static int enter(unsigned int n, struct net_device *dev, struct iw_request_info *info,
		 union iwreq_data *wrqu, char *extra)
{
	if (info) {
		info->cmd = SIOCIWFIRSTPRIV + n;
		return rtw_private_handler[n](dev, info, wrqu, extra);
	}
	return rtw_private_call(dev, NULL, SIOCIWFIRSTPRIV + n, wrqu, extra);
}

int main(void)
{
	static const unsigned int outside[] = {
		0, 1, SIOCDEVPRIVATE, SIOCDEVPRIVATE + 1, SIOCIWFIRSTPRIV - 2, SIOCIWFIRSTPRIV - 1,
		SIOCIWFIRSTPRIV + TABLE_SIZE, SIOCIWFIRSTPRIV + TABLE_SIZE + 1, SIOCIWFIRSTPRIV + 0x1F,
		SIOCIWFIRSTPRIV + 0x100, 0x7FFFFFFFU, 0x80000000U, 0xFFFFFFFFU,
	};
	struct net_device dev;
	struct iw_request_info info = { 0, 0 };
	union iwreq_data wrqu;
	char extra[4];
	unsigned int n, i, way, with = 0, without = 0;
	int id, r;

	CHECK(ARRAY_SIZE(rtw_private_impl) == TABLE_SIZE, "the table has %zu numbers, not %d",
	      ARRAY_SIZE(rtw_private_impl), TABLE_SIZE);
	CHECK(ARRAY_SIZE(rtw_private_handler) == ARRAY_SIZE(rtw_private_impl), "the kernel's table has %zu numbers",
	      ARRAY_SIZE(rtw_private_handler));

	for (n = 0; n < ARRAY_SIZE(rtw_private_impl) && n < ARRAY_SIZE(rtw_private_handler); n++) {
		if (rtw_private_impl[n] == NULL) {
			without++;
			CHECK(rtw_private_handler[n] == NULL, "0x%02X has no handler and an entry in the kernel's table", n);
			for (may = 0; may <= 1; may++) {
				reset(may);
				r = rtw_private_call(&dev, NULL, SIOCIWFIRSTPRIV + n, &wrqu, extra);
				CHECK(r == -EOPNOTSUPP && ran == -1, "0x%02X has no handler: by name it answers %d, ran %d", n, r, ran);
			}
			continue;
		}
		with++;
		CHECK(rtw_private_handler[n] == rtw_private_gate, "0x%02X: the kernel's table does not hold the gate", n);
		if (rtw_private_handler[n] == NULL)
			continue;

		/* which stub this number has */
		reset(1);
		rtw_private_impl[n](NULL, NULL, NULL, NULL);
		id = ran;

		for (way = 0; way < 2; way++) {
			struct iw_request_info *pi = way ? NULL : &info;

			reset(0);
			r = enter(n, &dev, pi, &wrqu, extra);
			CHECK(r == -EPERM, "0x%02X way %u without CAP_NET_ADMIN answers %d, not -EPERM", n, way, r);
			CHECK(ran == -1, "0x%02X way %u without CAP_NET_ADMIN: handler %d ran", n, way, ran);
			CHECK(asked == 1, "0x%02X way %u: CAP_NET_ADMIN asked for %d times", n, way, asked);

			reset(1);
			r = enter(n, &dev, pi, &wrqu, extra);
			CHECK(r == 1000 + id && ran == id, "0x%02X way %u with CAP_NET_ADMIN: answer %d, handler %d ran, not %d",
			      n, way, r, ran, id);
			CHECK(ran_dev == &dev && ran_info == pi && ran_wrqu == &wrqu && ran_extra == extra,
			      "0x%02X way %u: the handler did not get the caller's arguments", n, way);
			CHECK(asked == 1, "0x%02X way %u: CAP_NET_ADMIN asked for %d times", n, way, asked);
		}
	}
	CHECK(with >= 24 && without == 4, "%u numbers with a handler, %u without", with, without);

	for (i = 0; i < ARRAY_SIZE(outside); i++) {
		for (may = 0; may <= 1; may++) {
			reset(may);
			r = rtw_private_call(&dev, NULL, outside[i], &wrqu, extra);
			CHECK(r == -EOPNOTSUPP && ran == -1, "0x%X is outside the table: by name it answers %d, ran %d",
			      outside[i], r, ran);
		}
	}

	if (failed) {
		printf("priv_gate_test: %d checks failed\n", failed);
		return 1;
	}
	printf("priv_gate_test: %u private ioctls, odd and even, by both ways in: refused without CAP_NET_ADMIN, "
	       "handler run with it; %u numbers without a handler and %zu outside the table refused\n",
	       with, without, ARRAY_SIZE(outside));
	return 0;
}
