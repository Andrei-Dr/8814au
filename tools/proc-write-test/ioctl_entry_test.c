// SPDX-License-Identifier: GPL-2.0
/*
 * User-space test of rtw_ioctl(), the driver's old-style ioctl entry, cut
 * out of os_dep/linux/ioctl_linux.c (rtw_ioctl_extract.h). What it hands a
 * request to are stubs that say which of them ran.
 *
 * For every number it knows and some it does not: without CAP_NET_ADMIN the
 * answer is -EPERM and nothing ran; with it, the number reaches what it did
 * before.
 */
#include <errno.h>
#include <stdio.h>

struct net_device { int unused; };
struct iw_request_info { unsigned short cmd; unsigned short flags; };
struct iw_point { void *pointer; unsigned short length; unsigned short flags; };
union iwreq_data { char name[16]; struct iw_point data; };
struct ifreq { char ifr_name[16]; union iwreq_data u; };
struct iwreq { char ifr_name[16]; union iwreq_data u; };

#define SIOCDEVPRIVATE 0x89F0
#define SIOCSIWMODE 0x8B06
#define SIOCIWFIRSTPRIV 0x8BE0
#define RTL_IOCTL_WPA_SUPPLICANT (SIOCIWFIRSTPRIV + 30)
#define RTL_IOCTL_HOSTAPD (SIOCIWFIRSTPRIV + 28)
#define CAP_NET_ADMIN 12
#define CAP_NET_RAW 13
#define CONFIG_AP_MODE
#define CONFIG_WIRELESS_EXT

static int may;		/* what the caller holds: CAP_NET_ADMIN or not */

/* the caller holds every capability but, when the test says so, CAP_NET_ADMIN */
static int capable(int cap)
{
	return cap != CAP_NET_ADMIN || may;
}

enum { NONE, SUPPLICANT, HOSTAPD, SET_MODE, PRIVATE, ANDROID };
static int ran;

static int wpa_supplicant_ioctl(struct net_device *dev, struct iw_point *p)
{
	(void)dev; (void)p;
	ran = SUPPLICANT;
	return 100 + SUPPLICANT;
}

static int rtw_hostapd_ioctl(struct net_device *dev, struct iw_point *p)
{
	(void)dev; (void)p;
	ran = HOSTAPD;
	return 100 + HOSTAPD;
}

static int rtw_wx_set_mode(struct net_device *dev, struct iw_request_info *a, union iwreq_data *wrqu, char *b)
{
	(void)dev; (void)a; (void)wrqu; (void)b;
	ran = SET_MODE;
	return 100 + SET_MODE;
}

static int rtw_ioctl_wext_private(struct net_device *dev, struct ifreq *rq)
{
	(void)dev; (void)rq;
	ran = PRIVATE;
	return 100 + PRIVATE;
}

static int rtw_android_priv_cmd(struct net_device *dev, struct ifreq *rq, int cmd)
{
	(void)dev; (void)rq; (void)cmd;
	ran = ANDROID;
	return 100 + ANDROID;
}

#include "rtw_ioctl_extract.h"

int main(void)
{
	static const struct { int cmd; int reaches; } t[] = {
		{ SIOCDEVPRIVATE, PRIVATE },
		{ SIOCDEVPRIVATE + 1, ANDROID },
		{ RTL_IOCTL_WPA_SUPPLICANT, SUPPLICANT },
		{ RTL_IOCTL_HOSTAPD, HOSTAPD },
		{ SIOCSIWMODE, SET_MODE },
		{ SIOCDEVPRIVATE + 2, NONE },
		{ SIOCDEVPRIVATE + 15, NONE },
		{ SIOCIWFIRSTPRIV, NONE },
		{ SIOCIWFIRSTPRIV + 0xB, NONE },
		{ 0, NONE },
		{ -1, NONE },
	};
	struct net_device dev;
	struct ifreq rq = { { 0 }, { { 0 } } };
	unsigned int i;
	int r, failed = 0;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
		may = 0;
		ran = NONE;
		r = rtw_ioctl(&dev, &rq, t[i].cmd);
		if (r != -EPERM || ran != NONE) {
			printf("FAIL 0x%X without CAP_NET_ADMIN: answer %d, reached %d\n", (unsigned int)t[i].cmd, r, ran);
			failed++;
		}
		may = 1;
		ran = NONE;
		r = rtw_ioctl(&dev, &rq, t[i].cmd);
		if (ran != t[i].reaches || r != (t[i].reaches == NONE ? -EOPNOTSUPP : 100 + t[i].reaches)) {
			printf("FAIL 0x%X with CAP_NET_ADMIN: answer %d, reached %d, not %d\n", (unsigned int)t[i].cmd, r, ran,
			       t[i].reaches);
			failed++;
		}
	}
	if (failed) {
		printf("ioctl_entry_test: %d checks failed\n", failed);
		return 1;
	}
	printf("ioctl_entry_test: %u numbers: refused without CAP_NET_ADMIN before anything ran, handed on with it\n", i);
	return 0;
}
