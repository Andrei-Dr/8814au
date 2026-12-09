// SPDX-License-Identifier: GPL-2.0
/*
 * SIOCSIWPRIV command tests: usage wx_set_priv_test
 *
 * rtw_wx_set_priv() takes a command string of the caller's length (built
 * with CONFIG_ANDROID: START, RSSI, MACADDR, COUNTRY ...) and writes its
 * reply over the request, then copies the reply back up to that length.
 * Whatever the length, from one byte up, and whatever the bytes, the parse
 * must not read past the request and the reply must not be written past
 * the request's block or copied past the caller's buffer.
 *
 * The caller's buffer and every block the handler allocates are heap blocks
 * of their exact size, so a read or write past one is an ASan report.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#define CONFIG_ANDROID
#define _TRUE 1
#define _FALSE 0
#define _FW_LINKED 0x1
#define _VENDOR_SPECIFIC_IE_ 221
#define MAX_WPS_IE_LEN 512
#define LINUX_VERSION_CODE 0x060100
#define KERNEL_VERSION(a, b, c) (((a) << 16) + ((b) << 8) + (c))
#define EFAULT 14
#define EINVAL 22
#define ENOMEM 12
#define min(a, b) ((a) < (b) ? (a) : (b))
#define min_t(type, a, b) ((type)(a) < (type)(b) ? (type)(a) : (type)(b))
#define strnicmp strncasecmp
#define printk printf
#define RTW_INFO(...) do { } while (0)
#define MAC_FMT "%02x:%02x:%02x:%02x:%02x:%02x"
#define MAC_ARG(x) ((u8 *)(x))[0], ((u8 *)(x))[1], ((u8 *)(x))[2], ((u8 *)(x))[3], ((u8 *)(x))[4], ((u8 *)(x))[5]

typedef struct {
	u32 SsidLength;
	u8 Ssid[32];
} NDIS_802_11_SSID;
struct wlan_network {
	struct {
		NDIS_802_11_SSID Ssid;
		u8 next[8];	/* not a NUL: a print of the SSID ends at its length */
	} network;
};
struct mlme_priv {
	u32 fw_state;
	struct wlan_network cur_network;
};
struct recv_priv {
	int rssi;
};
typedef struct {
	struct mlme_priv mlmepriv;
	struct recv_priv recvpriv;
	char country[16];
	int custom_events;
	int scans;
} _adapter;
struct net_device {
	_adapter priv;
	char name[16];
	u8 dev_addr[6];
};
struct iw_point {
	void *pointer;
	u16 length;
	u16 flags;
};
union iwreq_data {
	struct iw_point data;
};
struct iw_request_info {
	int cmd;
};

static _adapter *rtw_netdev_priv(struct net_device *dev)
{
	return &dev->priv;
}
static int check_fwstate(struct mlme_priv *m, u32 state)
{
	return (m->fw_state & state) ? _TRUE : _FALSE;
}
static void indicate_wx_custom_event(_adapter *a, char *msg)
{
	(void)msg;
	a->custom_events++;
}
static u16 rtw_get_cur_max_rate(_adapter *a)
{
	(void)a;
	return 8667;
}
static void rtw_set_country(_adapter *a, const char *code)
{
	snprintf(a->country, sizeof(a->country), "%s", code);
}
static int rtw_wx_set_scan(struct net_device *dev, struct iw_request_info *info, union iwreq_data *w, char *extra)
{
	(void)info; (void)w; (void)extra;
	dev->priv.scans++;
	return 0;
}

/*
 * Every block the handler takes ends where its size ends (the size is kept
 * ahead of it), and the size it is freed with must be the size it was taken
 * with: the kernel's vfree() does not care, but rtw_mfree() accounting does.
 */
static unsigned long t_bad_frees;
static void *rtw_vmalloc(u32 n)
{
	u32 *h = malloc(16 + n);

	if (!h)
		return NULL;
	*h = n;
	return (char *)h + 16;
}
static void rtw_vmfree(void *p, u32 n)
{
	u32 *h = (u32 *)((char *)p - 16);

	if (*h != n)
		t_bad_frees++;
	free(h);
}
#define rtw_malloc rtw_vmalloc
#define rtw_mfree rtw_vmfree
#define _rtw_memcpy(d, s, n) memcpy((d), (s), (n))
static int _rtw_memcmp(const void *a, const void *b, u32 n)
{
	return memcmp(a, b, n) == 0 ? _TRUE : _FALSE;
}
static unsigned long copy_from_user(void *to, const void *from, unsigned long n)
{
	memcpy(to, from, n);
	return 0;
}
static unsigned long copy_to_user(void *to, const void *from, unsigned long n)
{
	memcpy(to, from, n);
	return 0;
}

/* rtw_mlme.c (tools/mlme-ie-test): the 0x8766 request, not sent here, stores a WPS IE */
#define _SUCCESS 1
#define RTW_MLME_IE_WPS_PROBE_REQ 0
static int rtw_mlme_set_ie(struct mlme_priv *mlme, u32 id, const u8 *ie, u32 ie_len)
{
	return _SUCCESS;
}

#include "set_priv_extract.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static struct net_device ndev;

/*
 * Send the first n bytes of the cl bytes of cmd (padded with x past them, no
 * NUL unless the command has one) in a buffer of exactly n bytes; the reply,
 * up to n bytes, lands in out.
 */
static int send_bytes(const char *cmd, size_t cl, int n, char *out)
{
	struct iw_request_info info = { 0 };
	union iwreq_data w;
	char *ubuf = malloc(n);
	int ret, i;

	if (!ubuf)
		exit(2);
	for (i = 0; i < n; i++)
		ubuf[i] = (size_t)i < cl ? cmd[i] : 'x';
	w.data.pointer = ubuf;
	w.data.length = (u16)n;
	w.data.flags = 0;
	ret = rtw_wx_set_priv((struct net_device *)&ndev, &info, &w, NULL);
	if (out) {
		memcpy(out, ubuf, n);
		out[n] = '\0';
	}
	free(ubuf);
	return ret;
}

static int send(const char *cmd, int n, char *out)
{
	return send_bytes(cmd, strlen(cmd), n, out);
}

int main(void)
{
	static const char *const cmds[] = {
		"START", "STOP", "RSSI", "LINKSPEED", "MACADDR", "SCAN-ACTIVE",
		"SCAN-PASSIVE", "COUNTRY", "COUNTRY US", "SOMETHING-ELSE",
	};
	char out[256];
	size_t c;
	int n, linked;

	memcpy(ndev.dev_addr, "\x00\x11\x22\x33\x44\x55", 6);
	/* an SSID of 32 bytes: nothing ends it */
	ndev.priv.mlmepriv.cur_network.network.Ssid.SsidLength = 32;
	memset(ndev.priv.mlmepriv.cur_network.network.Ssid.Ssid, 's', 32);
	memset(ndev.priv.mlmepriv.cur_network.network.next, 'Z', 8);
	ndev.priv.recvpriv.rssi = -40;

	/* every command at every length from 1 to past its longest reply, linked and not */
	for (linked = 0; linked < 2; linked++) {
		ndev.priv.mlmepriv.fw_state = linked ? _FW_LINKED : 0;
		for (c = 0; c < sizeof(cmds) / sizeof(cmds[0]); c++)
			for (n = 1; n <= 64; n++)
				CHECK(send(cmds[c], n, NULL) == 0);
	}

	/* the replies, where the request has room for them */
	ndev.priv.mlmepriv.fw_state = _FW_LINKED;
	CHECK(send("RSSI", 128, out) == 0);
	CHECK(strcmp(out, "ssssssssssssssssssssssssssssssss rssi -40") == 0);
	CHECK(send("MACADDR", 128, out) == 0);
	CHECK(strcmp(out, "MACADDR = 00:11:22:33:44:55") == 0);
	CHECK(send("LINKSPEED", 128, out) == 0);
	CHECK(strcmp(out, "LINKSPEED 866") == 0);

	/* a reply cut to the request's length */
	CHECK(send("MACADDR", 9, out) == 0);
	CHECK(strncmp(out, "MACADDR =", 9) == 0);

	/* the country code is the word after the command, the request's bytes only */
	ndev.priv.country[0] = '\0';
	CHECK(send("COUNTRY US", 10, NULL) == 0);
	CHECK(strcmp(ndev.priv.country, "US") == 0);

	/* a CSCAN request goes to the scan */
	CHECK(send_bytes("CSCAN S\x01\x00\x00S\x00", 12, 12, NULL) == 0);
	CHECK(ndev.priv.scans == 1);

	CHECK(t_bad_frees == 0);

	printf("wx_set_priv_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
