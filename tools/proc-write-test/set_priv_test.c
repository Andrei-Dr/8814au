// SPDX-License-Identifier: GPL-2.0
/*
 * Host test of rtw_wx_set_priv() (os_dep/linux/ioctl_linux.c), the
 * SIOCSIWPRIV handler, as a build that defines CONFIG_ANDROID compiles it:
 * the Android commands by name ("RSSI", "LINKSPEED", "MACADDR", "COUNTRY",
 * ...) answer in the block the handler allocates at the length the caller
 * states. The handler, the command names and rtw_android_cmdstr_to_num() are
 * cut out of their source files whole (set_priv_extract.h).
 *
 * Every command, and a name no table holds, at every stated length from 1
 * to past its text, in a caller's buffer and a handler block of their exact
 * sizes under ASan and UBSan: no byte past either block is read or written,
 * a command is taken only when the caller's text holds its whole name, and
 * what the caller gets back is the reply cut to the length it stated, with
 * its terminator when it fits. The RSSI reply carries an SSID of the full
 * 32 bytes with no terminator behind it.
 */
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int sint;

#define _TRUE	1
#define _FALSE	0
#define __user
#define LINUX_VERSION_CODE	0x060100
#define KERNEL_VERSION(a, b, c)	(((a) << 16) + ((b) << 8) + (c))
#define CONFIG_ANDROID
#define strnicmp	strncasecmp
#define min(a, b)	((a) < (b) ? (a) : (b))
#define min_t(t, a, b)	((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define printk		printf
#define RTW_INFO(...)	printf(__VA_ARGS__)
#define MAC_FMT		"%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC_ARG(x)	((u8 *)(x))[0], ((u8 *)(x))[1], ((u8 *)(x))[2], ((u8 *)(x))[3], ((u8 *)(x))[4], ((u8 *)(x))[5]
#define _VENDOR_SPECIFIC_IE_	221
#define MAX_WPS_IE_LEN		512
#define WEXT_CSCAN_HEADER	"CSCAN S\x01\x00\x00S\x00"
#define WEXT_CSCAN_HEADER_SIZE	12
#define _FW_LINKED	0x0001

struct iw_request_info { u16 cmd; u16 flags; };
struct iw_point { void __user *pointer; u16 length; u16 flags; };
union iwreq_data { struct iw_point data; };

struct ssid_t { u32 SsidLength; u8 Ssid[32]; };
/* what follows the SSID in WLAN_BSSID_EX holds no zero byte here */
struct bssid_ex { struct ssid_t Ssid; u8 behind[8]; };
struct wlan_network { struct bssid_ex network; };
struct mlme_priv {
	struct wlan_network cur_network;
	int fw_state;
	u8 *wps_probe_req_ie;
	u32 wps_probe_req_ie_len;
};
struct recv_priv { s8 rssi; };
typedef struct _adapter {
	struct mlme_priv mlmepriv;
	struct recv_priv recvpriv;
	u16 max_rate;
} _adapter;
struct net_device { u8 dev_addr[6]; _adapter *priv; };

#define rtw_netdev_priv(d)	((d)->priv)

static int check_fwstate(struct mlme_priv *m, int state)
{
	return (m->fw_state & state) ? _TRUE : _FALSE;
}

static u16 rtw_get_cur_max_rate(_adapter *a)
{
	return a->max_rate;
}

static int events;
static void indicate_wx_custom_event(_adapter *a, char *msg)
{
	(void)a;
	(void)msg;
	events++;
}

static char country[16];
static void rtw_set_country(_adapter *a, char *code)
{
	(void)a;
	snprintf(country, sizeof(country), "%s", code);
}

static int rtw_wx_set_scan(struct net_device *dev, struct iw_request_info *info, union iwreq_data *w, char *extra)
{
	(void)dev; (void)info; (void)w; (void)extra;
	return 0;
}

static int _rtw_memcmp(const void *a, const void *b, u32 n)
{
	return memcmp(a, b, n) ? _FALSE : _TRUE;
}

__attribute__((unused)) static void _rtw_memcpy(void *d, const void *s, u32 n)
{
	memcpy(d, s, n);
}

/* the handler's blocks: each freed once, at the size it was allocated */
static void *blk;
static size_t blk_sz;
static int blocks;

static void *rtw_vmalloc(u32 sz)
{
	void *p = malloc(sz);

	if (blocks++) {
		fprintf(stderr, "set_priv: a second block at once\n");
		exit(1);
	}
	blk = p;
	blk_sz = sz;
	return p;
}

static void rtw_vmfree(void *p, u32 sz)
{
	if (p != blk || sz != blk_sz) {
		fprintf(stderr, "set_priv: a block freed at %u bytes, allocated at %zu\n", sz, blk_sz);
		exit(1);
	}
	blocks--;
	free(p);
}

__attribute__((unused)) static void *rtw_malloc(u32 sz)
{
	return malloc(sz);
}

__attribute__((unused)) static void rtw_mfree(void *p, u32 sz)
{
	(void)sz;
	free(p);
}

static size_t user_len;
static long copied;

static unsigned long copy_from_user(void *to, const void __user *from, unsigned long n)
{
	if (n > user_len) {
		fprintf(stderr, "set_priv: %lu bytes copied in from a caller's %zu\n", n, user_len);
		exit(1);
	}
	memcpy(to, from, n);
	return 0;
}

static unsigned long copy_to_user(void __user *to, const void *from, unsigned long n)
{
	if (n > user_len) {
		fprintf(stderr, "set_priv: %lu bytes copied back to a caller's %zu\n", n, user_len);
		exit(1);
	}
	memcpy(to, from, n);
	copied = (long)n;
	return 0;
}

#define _SUCCESS	1
#define _FAIL	0
#define rtw_min(a, b)	((a) < (b) ? (a) : (b))
enum { RTW_MLME_IE_WPS_PROBE_REQ };
/* the driver's copy-in of an element (rtw_mlme_set_ie()); here one static slot, the size of the driver's bound */
static int rtw_mlme_set_ie(struct mlme_priv *m, int which, const u8 *ie, u32 len)
{
	static u8 slot[MAX_WPS_IE_LEN];

	if (which != RTW_MLME_IE_WPS_PROBE_REQ || len > sizeof(slot))
		return _FAIL;
	memcpy(slot, ie, len);
	m->wps_probe_req_ie = slot;
	m->wps_probe_req_ie_len = len;
	return _SUCCESS;
}

#include "set_priv_extract.h"

static int fails;

/*
 * The caller's buffer holds the first len bytes of text (no terminator
 * unless len passes the text). want is the whole reply when the command is
 * taken; a caller whose text does not hold the whole name gets "OK".
 */
static void run(struct net_device *dev, const char *text, size_t namelen, size_t len, const char *want)
{
	union iwreq_data w;
	struct iw_request_info info = { 0, 0 };
	size_t tl = strlen(text);
	char *u = malloc(len);
	const char *exp = len >= namelen ? want : "OK";
	size_t n = min(len, strlen(exp) + 1);

	memset(u, 0, len);
	memcpy(u, text, min(len, tl));
	memset(&w, 0, sizeof(w));
	w.data.pointer = u;
	w.data.length = (u16)len;
	user_len = len;
	copied = -1;
	country[0] = '\0';

	if (rtw_wx_set_priv(dev, &info, &w, NULL) != 0) {
		printf("FAIL %s at %zu: an error\n", text, len);
		fails++;
	} else if (copied != (long)n || memcmp(u, exp, n) != 0) {
		printf("FAIL %s at %zu: got %ld bytes \"%.*s\", want %zu bytes of \"%s\"\n",
		       text, len, copied, (int)(copied > 0 ? copied : 0), u, n, exp);
		fails++;
	}
	if (blocks) {
		printf("FAIL %s at %zu: a block not freed\n", text, len);
		fails++;
	}
	if (!strcmp(text, "COUNTRY US") && len >= tl && strcmp(country, "US")) {
		printf("FAIL %s at %zu: country \"%s\"\n", text, len, country);
		fails++;
	}
	free(u);
}

int main(void)
{
	_adapter ad;
	struct net_device dev = { { 0x00, 0xe0, 0x4c, 0x88, 0x14, 0xa0 }, &ad };
	char rssi[64], mac[64];
	struct { const char *text; size_t namelen; const char *want; } c[] = {
		{ "RSSI", 4, rssi },
		{ "LINKSPEED", 9, "LINKSPEED 6553" },
		{ "MACADDR", 7, mac },
		{ "SCAN-ACTIVE", 11, "OK" },
		{ "SCAN-PASSIVE", 12, "OK" },
		{ "COUNTRY US", 7, "OK" },
		{ "START", 5, "OK" },
		{ "STOP", 4, "OK" },
		{ "NO-SUCH-COMMAND", 0, "OK" },
	};
	size_t i, len, cases = 0;
	int linked;

	memset(&ad, 0, sizeof(ad));
	memset(ad.mlmepriv.cur_network.network.Ssid.Ssid, 'S', 32);
	ad.mlmepriv.cur_network.network.Ssid.SsidLength = 32;
	memset(ad.mlmepriv.cur_network.network.behind, 'Z', sizeof(ad.mlmepriv.cur_network.network.behind));
	ad.recvpriv.rssi = -100;
	ad.max_rate = 65535;
	snprintf(mac, sizeof(mac), "MACADDR = 00:e0:4c:88:14:a0");

	for (linked = 0; linked < 2; linked++) {
		ad.mlmepriv.fw_state = linked ? _FW_LINKED : 0;
		if (linked)
			snprintf(rssi, sizeof(rssi), "%s rssi -100", "SSSSSSSSSSSSSSSSSSSSSSSSSSSSSSSS");
		else
			snprintf(rssi, sizeof(rssi), "OK");
		for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
			for (len = 1; len <= min(strlen(c[i].text), 64) + strlen(c[i].want) + 8; len++) {
				run(&dev, c[i].text, c[i].namelen, len, c[i].want);
				cases++;
			}
		}
	}
	if (fails) {
		printf("set_priv: %d of %zu cases failed\n", fails, cases);
		return 1;
	}
	printf("set_priv: %zu of %zu cases passed\n", cases, cases);
	return 0;
}
