// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of the cfg80211 PMKSA operations, cut out of
 * os_dep/linux/ioctl_cfg80211.c whole (gen/ops_extract.h): what each does
 * with a request as nl80211 hands it over, the fields a request may leave
 * out included. nl80211 names a PMKSA by SSID and FILS cache identifier as
 * well as by BSSID, and from Linux 6.8 on a delete by BSSID need not carry a
 * PMKID. The log lines are evaluated as at a log level that prints them
 * (rtw_drv_log_level is a writable module parameter). See the Makefile.
 */
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;

#define _TRUE			1
#define _FALSE			0
#define ETH_ALEN		6
#define _FW_LINKED		0x00000001
#define NL80211_AUTHTYPE_SAE	4

struct wiphy {
	int unused;
};

struct mlme_priv {
	int fw_state;
};

typedef struct {
	struct mlme_priv mlmepriv;
	bool sae;
} _adapter;

struct net_device {
	_adapter priv;
};

/* the fields of the kernel's struct cfg80211_pmksa the driver may read */
struct cfg80211_pmksa {
	const u8 *bssid;
	const u8 *pmkid;
	const u8 *pmk;
	size_t pmk_len;
	const u8 *ssid;
	size_t ssid_len;
	const u8 *cache_id;
};

#define rtw_netdev_priv(dev)		(&(dev)->priv)
#define FUNC_NDEV_FMT			"%s"
#define FUNC_NDEV_ARG(ndev)		__func__
#define MAC_FMT				"%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC_ARG(x)			((u8 *)(x))[0], ((u8 *)(x))[1], ((u8 *)(x))[2], ((u8 *)(x))[3], ((u8 *)(x))[4], ((u8 *)(x))[5]
#include "key_fmt.h"

static char t_log[512];

/* every argument of a log line is read, as when the line is printed; a test's lines add up */
static void t_info(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(t_log + strlen(t_log), sizeof(t_log) - strlen(t_log), fmt, ap);
	va_end(ap);
}
#define RTW_INFO(...)	t_info(__VA_ARGS__)

static int check_fwstate(struct mlme_priv *mlme, int state)
{
	return (mlme->fw_state & state) ? _TRUE : _FALSE;
}

static bool rtw_sec_chk_auth_type(_adapter *adapter, int type)
{
	return type == NL80211_AUTHTYPE_SAE && adapter->sae;
}

static int _rtw_memcmp(const void *a, const void *b, size_t n)
{
	return memcmp(a, b, n) ? _FALSE : _TRUE;
}

static unsigned int t_stored, t_sae_assoc, t_deleted, t_flushed;
static u8 t_bssid[ETH_ALEN], t_pmkid[16];
static int t_del_index;

static void _rtw_set_pmksa(struct net_device *ndev, u8 *bssid, u8 *pmkid)
{
	(void)ndev;
	t_stored++;
	memcpy(t_bssid, bssid, sizeof(t_bssid));
	memcpy(t_pmkid, pmkid, sizeof(t_pmkid));
}

static void rtw_cfg80211_sae_assoc_when_done(_adapter *adapter)
{
	(void)adapter;
	t_sae_assoc++;
}

static int rtw_sec_pmksa_del(_adapter *adapter, const u8 *bssid)
{
	(void)adapter;
	t_deleted++;
	memcpy(t_bssid, bssid, sizeof(t_bssid));
	return t_del_index;
}

static void rtw_sec_pmksa_flush(_adapter *adapter)
{
	(void)adapter;
	t_flushed++;
}

#include "ops_extract.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			if (t_failures <= 20) \
				fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static const u8 bssid[ETH_ALEN] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const u8 zero_bssid[ETH_ALEN];
static const u8 pmkid[16] = {
	0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
	0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf,
};
static const u8 ssid[] = "net";
static const u8 cache_id[2] = { 0x12, 0x34 };

static struct wiphy wiphy;
static struct net_device ndev;

static void reset(int fw_state, bool sae)
{
	memset(&ndev, 0, sizeof(ndev));
	ndev.priv.mlmepriv.fw_state = fw_state;
	ndev.priv.sae = sae;
	t_stored = t_sae_assoc = t_deleted = t_flushed = 0;
	memset(t_bssid, 0, sizeof(t_bssid));
	memset(t_pmkid, 0, sizeof(t_pmkid));
	t_log[0] = '\0';
	t_del_index = 0;
}

static int log_names_bssid(void)
{
	return strstr(t_log, "02:11:22:33:44:55") != NULL;
}

static void test_set(void)
{
	struct cfg80211_pmksa p = { .bssid = bssid, .pmkid = pmkid };

	reset(_FW_LINKED, false);
	CHECK(cfg80211_rtw_set_pmksa(&wiphy, &ndev, &p) == 0);
	CHECK(t_stored == 1 && t_sae_assoc == 1);
	CHECK(!memcmp(t_bssid, bssid, sizeof(bssid)) && !memcmp(t_pmkid, pmkid, sizeof(pmkid)));
	CHECK(log_names_bssid());

	/* not linked: kept only for an SAE join */
	reset(0, false);
	CHECK(cfg80211_rtw_set_pmksa(&wiphy, &ndev, &p) == -EINVAL);
	CHECK(t_stored == 0 && t_sae_assoc == 0);
	reset(0, true);
	CHECK(cfg80211_rtw_set_pmksa(&wiphy, &ndev, &p) == 0);
	CHECK(t_stored == 1 && t_sae_assoc == 1);

	p.bssid = zero_bssid;
	reset(_FW_LINKED, false);
	CHECK(cfg80211_rtw_set_pmksa(&wiphy, &ndev, &p) == -EINVAL);
	CHECK(t_stored == 0);
}

/* a PMKSA named by SSID and FILS cache identifier: nothing is kept for it */
static void test_set_no_bssid(void)
{
	struct cfg80211_pmksa p = {
		.pmkid = pmkid, .ssid = ssid, .ssid_len = 3, .cache_id = cache_id,
	};

	reset(_FW_LINKED, false);
	CHECK(cfg80211_rtw_set_pmksa(&wiphy, &ndev, &p) == -EOPNOTSUPP);
	CHECK(t_stored == 0 && t_sae_assoc == 0);
}

/* nl80211 refuses a set without a PMKID; the driver keeps none without one either */
static void test_set_no_pmkid(void)
{
	struct cfg80211_pmksa p = { .bssid = bssid };

	reset(_FW_LINKED, false);
	CHECK(cfg80211_rtw_set_pmksa(&wiphy, &ndev, &p) == -EINVAL);
	CHECK(t_stored == 0 && t_sae_assoc == 0);
}

static void test_del(void)
{
	struct cfg80211_pmksa p = { .bssid = bssid, .pmkid = pmkid };

	reset(_FW_LINKED, false);
	t_del_index = 3;
	CHECK(cfg80211_rtw_del_pmksa(&wiphy, &ndev, &p) == 0);
	CHECK(t_deleted == 1 && !memcmp(t_bssid, bssid, sizeof(bssid)));

	reset(_FW_LINKED, false);
	t_del_index = -1;
	CHECK(cfg80211_rtw_del_pmksa(&wiphy, &ndev, &p) == -EINVAL);
	CHECK(t_deleted == 1);
}

/* nl80211_del_pmksa() of Linux 6.8 on: a delete by BSSID with no PMKID */
static void test_del_no_pmkid(void)
{
	struct cfg80211_pmksa p = { .bssid = bssid };

	reset(_FW_LINKED, false);
	t_del_index = 0;
	CHECK(cfg80211_rtw_del_pmksa(&wiphy, &ndev, &p) == 0);
	CHECK(t_deleted == 1 && !memcmp(t_bssid, bssid, sizeof(bssid)));
	CHECK(log_names_bssid());
}

/* by SSID and FILS cache identifier, or (SAE/OWE offload) by SSID alone */
static void test_del_no_bssid(void)
{
	struct cfg80211_pmksa fils = {
		.pmkid = pmkid, .ssid = ssid, .ssid_len = 3, .cache_id = cache_id,
	};
	struct cfg80211_pmksa by_ssid = { .ssid = ssid, .ssid_len = 3 };

	reset(_FW_LINKED, false);
	CHECK(cfg80211_rtw_del_pmksa(&wiphy, &ndev, &fils) == -EOPNOTSUPP);
	CHECK(cfg80211_rtw_del_pmksa(&wiphy, &ndev, &by_ssid) == -EOPNOTSUPP);
	CHECK(t_deleted == 0);
}

static void test_flush(void)
{
	reset(_FW_LINKED, false);
	CHECK(cfg80211_rtw_flush_pmksa(&wiphy, &ndev) == 0);
	CHECK(t_flushed == 1);
}

int main(void)
{
	test_set();
	test_set_no_bssid();
	test_set_no_pmkid();
	test_del();
	test_del_no_pmkid();
	test_del_no_bssid();
	test_flush();

	printf("pmksa ops: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
