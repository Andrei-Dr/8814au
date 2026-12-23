// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of the result private ioctl handlers give back, cut out of
 * os_dep/linux/ioctl_linux.c whole (gen/priv_extract.h): an error a handler
 * runs into is the caller's answer, not 0; a block is freed with the size it
 * was allocated with; an argument is read from where the wireless extensions
 * put it. The functions the handlers hand a request on to are stubs that
 * say what they were given. Built twice: with CONFIG_MP_INCLUDED and
 * without. See the Makefile.
 */
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef uint16_t __u16;

#define _TRUE			1
#define _FALSE			0
#define _FAIL			0
/* as include/autoconf.h has them */
#define CONFIG_P2P
#define CONFIG_WFD
#define WPS_MAX_DEVICE_NAME_LEN	32
#define MP_NULL			100
#define ETH_ALEN		6
#define WLAN_SSID_MAXLEN	32
#define P2P_MAX_PERSISTENT_GROUP_NUM	10
#define WL_FUNC_MIRACAST	0x2
#define HAL_PRIME_CHNL_OFFSET_DONT_CARE	0
#define CHANNEL_WIDTH_20	0

enum { LED_CTL_NONE, LED_CTL_START_WPS = 13, LED_CTL_STOP_WPS, LED_CTL_STOP_WPS_FAIL = 16 };
enum { P2P_STATE_NONE = 0, P2P_STATE_IDLE = 1 };

struct iw_request_info {
	u16 cmd;
	u16 flags;
};

struct iw_point {
	void *pointer;
	u16 length;
	u16 flags;
};

union iwreq_data {
	char name[16];
	struct iw_point data;
};

struct profile_info {
	u8 ssidlen;
	u8 ssid[WLAN_SSID_MAXLEN];
	u8 peermac[ETH_ALEN];
};

struct wifidirect_info {
	int p2p_state;
	u8 device_name[WPS_MAX_DEVICE_NAME_LEN];
	u16 device_name_len;
	u8 intent;
	u8 listen_channel;
	u8 operating_channel;
	struct profile_info profileinfo[P2P_MAX_PERSISTENT_GROUP_NUM];
	u8 profileindex;
};

/* as include/wifi.h has them, with CONFIG_APPEND_VENDOR_IE_ENABLE and CONFIG_P2P */
#define BIT(x)				(1U << (x))
#define WLAN_EID_VENDOR_SPECIFIC	221
#define WLAN_MAX_VENDOR_IE_LEN		255
#define WLAN_MAX_VENDOR_IE_NUM		5
#define WIFI_BEACON_VENDOR_IE_BIT	BIT(0)
#define WIFI_PROBEREQ_VENDOR_IE_BIT	BIT(1)
#define WIFI_PROBERESP_VENDOR_IE_BIT	BIT(2)
#define WIFI_ASSOCREQ_VENDOR_IE_BIT	BIT(3)
#define WIFI_ASSOCRESP_VENDOR_IE_BIT	BIT(4)
#define WIFI_P2P_PROBEREQ_VENDOR_IE_BIT	BIT(5)
#define WIFI_P2P_PROBERESP_VENDOR_IE_BIT	BIT(6)
#define WLAN_MAX_VENDOR_IE_MASK_MAX	7

/* the driver's spinlock: a mutex, so that ThreadSanitizer sees what it orders */
typedef pthread_mutex_t _lock;
typedef unsigned long _irqL;
static void _enter_critical(_lock *plock, _irqL *pirqL) { (void)pirqL; pthread_mutex_lock(plock); }
static void _exit_critical(_lock *plock, _irqL *pirqL) { (void)pirqL; pthread_mutex_unlock(plock); }

/*
 * As include/rtw_xmit.h has them for an RTL8814A USB build: the room a frame
 * has in its management xmit buffer from buf_addr, its TX descriptor
 * included, and that buffer; the frame starts TXDESC_OFFSET bytes in (the
 * descriptor and the USB packet offset); a beacon and its descriptor
 * (TXDESC_SIZE) must fit in MAX_BEACON_LEN.
 */
#define XMIT_EXTBUF_ALLOC_SZ	(2048)
#define TXDESC_SIZE		40
#define TXDESC_OFFSET		(TXDESC_SIZE + 8)
#define MAX_BEACON_LEN		512
struct _ADAPTER;
struct xmit_frame {
	u8 *buf_addr;
	struct _ADAPTER *padapter;
};

/* the member of include/rtw_xmit.h the end of a frame's room is read from (rtw_mgnt_frame_end()) */
struct xmit_priv {
	u32 mgnt_frame_room;
};

/* the vendor IE fields of include/rtw_mlme.h, in their order */
struct mlme_priv {
	u32 vendor_ie_mask[WLAN_MAX_VENDOR_IE_NUM];
	u8 vendor_ie[WLAN_MAX_VENDOR_IE_NUM][WLAN_MAX_VENDOR_IE_LEN];
	u32 vendor_ielen[WLAN_MAX_VENDOR_IE_NUM];
	_lock vendor_ie_lock;
};

/* what follows mlmepriv: a write past its end changes it */
#define T_GUARD		0xa5
#define T_GUARD_LEN	1024

typedef struct _ADAPTER {
	int bup;
	int cannot_run;
	struct wifidirect_info wdinfo;
	struct xmit_priv xmitpriv;
	struct mlme_priv mlmepriv;
	u8 guard[T_GUARD_LEN];
} _adapter, *PADAPTER;

struct net_device {
	_adapter priv;
};

#define rtw_netdev_priv(dev)		(&(dev)->priv)
#define RTW_CANNOT_RUN(adapter)		((adapter)->cannot_run)
#define rtw_p2p_chk_state(wdinfo, state)	((wdinfo)->p2p_state == (state))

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

/* every argument of a log line is read, as when the line is printed */
static void t_info(const char *fmt, ...)
{
	char line[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
}
#define RTW_INFO(...)	t_info(__VA_ARGS__)

static void _rtw_memset(void *p, int c, size_t n) { memset(p, c, n); }
static void _rtw_memcpy(void *d, const void *s, size_t n) { memcpy(d, s, n); }
static int _rtw_memcmp(const void *a, const void *b, size_t n)
{
	return memcmp(a, b, n) ? _FALSE : _TRUE;
}

/* The blocks handed out, each with its size: a free must name that size. */
#define T_BLOCKS 8
static struct { void *p; size_t n; } t_block[T_BLOCKS];
static unsigned int t_free_mismatch, t_leaked;

static void *rtw_zmalloc(size_t n)
{
	unsigned int i;

	for (i = 0; i < T_BLOCKS; i++)
		if (!t_block[i].p) {
			t_block[i].p = calloc(1, n);
			t_block[i].n = n;
			return t_block[i].p;
		}
	return NULL;
}

/* not zeroed: a read of a byte the caller did not write is the sanitizer's */
static void *rtw_malloc(size_t n)
{
	unsigned int i;

	for (i = 0; i < T_BLOCKS; i++)
		if (!t_block[i].p) {
			t_block[i].p = malloc(n);
			t_block[i].n = n;
			return t_block[i].p;
		}
	return NULL;
}

static void rtw_mfree(void *p, size_t n)
{
	unsigned int i;

	for (i = 0; i < T_BLOCKS; i++)
		if (t_block[i].p == p) {
			if (t_block[i].n != n)
				t_free_mismatch++;
			free(p);
			t_block[i].p = NULL;
			return;
		}
	t_free_mismatch++;
}

static void blocks_reset(void)
{
	unsigned int i;

	for (i = 0; i < T_BLOCKS; i++)
		if (t_block[i].p) {
			t_leaked++;
			free(t_block[i].p);
			t_block[i].p = NULL;
		}
	t_free_mismatch = 0;
}

/* User space: the one buffer a test lays out; a copy from anywhere else faults. */
static const char *t_user;
static size_t t_user_len;
static unsigned int t_copies;

static unsigned long copy_from_user(void *to, const void *from, unsigned long n)
{
	const char *f = from;

	t_copies++;
	if (!t_user || f < t_user || n > t_user_len || f + n > t_user + t_user_len)
		return n;
	memcpy(to, from, n);
	return 0;
}

static void user_set(const char *buf, size_t len)
{
	t_user = buf;
	t_user_len = len;
	t_copies = 0;
}

static u8 rtw_read8(_adapter *a, u32 addr) { (void)a; (void)addr; return 0x12; }
static u16 rtw_read16(_adapter *a, u32 addr) { (void)a; (void)addr; return 0x1234; }
static u32 rtw_read32(_adapter *a, u32 addr) { (void)a; (void)addr; return 0x12345678; }

static int t_led;
static unsigned int t_leds;
static void rtw_led_control(_adapter *a, int action)
{
	(void)a;
	t_led = action;
	t_leds++;
}

static u8 rtw_test_h2c_cmd(_adapter *a, u8 *buf, u8 len)
{
	(void)a; (void)buf; (void)len;
	return 1;
}

static void rtw_msleep_os(int ms) { (void)ms; }

/* What p2p_set hands a command on to, with what the stub answers. */
static int t_sub_ret;
static unsigned int t_sub_calls;
#define P2P_STUB(name) \
	static int name(struct net_device *dev, struct iw_request_info *info, \
			union iwreq_data *wrqu, char *extra) \
	{ \
		(void)dev; (void)info; (void)wrqu; (void)extra; \
		t_sub_calls++; \
		return t_sub_ret; \
	}
P2P_STUB(rtw_wext_p2p_enable)
P2P_STUB(rtw_p2p_prov_disc)
P2P_STUB(rtw_p2p_connect)
P2P_STUB(rtw_p2p_set_go_nego_ssid)
P2P_STUB(rtw_p2p_got_wpsinfo)
P2P_STUB(rtw_p2p_invite_req)
P2P_STUB(rtw_p2p_set_persistent)
P2P_STUB(rtw_p2p_set_wps_uuid)
P2P_STUB(rtw_p2p_set_sa)
P2P_STUB(rtw_p2p_set_pc)
P2P_STUB(rtw_p2p_set_wfd_device_type)
P2P_STUB(rtw_p2p_set_wfd_enable)
P2P_STUB(rtw_p2p_set_driver_iface)

/* what the handlers cut out with rtw_p2p_set() call */
static int hal_chk_wl_func(_adapter *a, u8 func) { (void)a; return func == WL_FUNC_MIRACAST; }
static int rtw_atoi(u8 *s) { return atoi((const char *)s); }
/* core/rtw_ieee80211.c's: 0xff for a character that is not a hex digit */
static u8 key_char2num(u8 ch)
{
	if (ch >= '0' && ch <= '9')
		return ch - '0';
	if (ch >= 'a' && ch <= 'f')
		return ch - 'a' + 10;
	if (ch >= 'A' && ch <= 'F')
		return ch - 'A' + 10;
	return 0xff;
}
static u8 key_2char2num(u8 hch, u8 lch) { return (u8)((key_char2num(hch) << 4) | key_char2num(lch)); }

/*
 * The kernel's (lib/kstrtox.c): an optional '+', "0x" in base 16, at least
 * one digit, one optional '\n', nothing else; -ERANGE past U32_MAX.
 */
static int kstrtou32(const char *s, unsigned int base, u32 *res)
{
	unsigned long long v = 0;
	const char *d;
	u8 c;

	if (*s == '+')
		s++;
	if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
		s += 2;
	for (d = s; (c = key_char2num(*d)) < base; d++) {
		v = v * base + c;
		if (v > 0xffffffffULL)
			return -ERANGE;
	}
	if (d == s)
		return -EINVAL;
	if (*d == '\n')
		d++;
	if (*d)
		return -EINVAL;
	*res = (u32)v;
	return 0;
}

/* the kernel's (lib/hexdump.c): count bytes from 2 * count hex digits, -EINVAL at a non-digit */
static int hex2bin(u8 *dst, const char *src, size_t count)
{
	while (count--) {
		u8 hi = key_char2num(*src++), lo;

		if (hi == 0xff)
			return -EINVAL;
		lo = key_char2num(*src++);
		if (lo == 0xff)
			return -EINVAL;
		*dst++ = (u8)((hi << 4) | lo);
	}
	return 0;
}
static void set_channel_bwmode(_adapter *a, u8 ch, u8 offset, u8 bw) { (void)a; (void)ch; (void)offset; (void)bw; }

/*
 * The subcommands of rtw_priv_set() and rtw_priv_get() above MP_NULL, with
 * the options that build them: WoWLAN (CONFIG_WOWLAN, CONFIG_AP_WOWLAN) and
 * the indirect SDIO access (CONFIG_SDIO_INDIRECT_ACCESS, an SDIO-only
 * option no build of this USB driver sets), handed on to stubs; the vendor
 * IE ones (CONFIG_APPEND_VENDOR_IE_ENABLE), to their handlers, cut out too.
 */
#define CONFIG_WOWLAN
#define CONFIG_AP_WOWLAN
#define CONFIG_SDIO_INDIRECT_ACCESS
#define CONFIG_APPEND_VENDOR_IE_ENABLE
enum {
	VENDOR_IE_SET = MP_NULL + 1, VENDOR_IE_GET,
	MP_WOW_ENABLE = MP_NULL + 4, MP_WOW_SET_PATTERN, MP_AP_WOW_ENABLE, MP_SD_IREAD, MP_SD_IWRITE,
};
P2P_STUB(rtw_wowlan_ctrl)
P2P_STUB(rtw_wowlan_set_pattern)
P2P_STUB(rtw_ap_wowlan_ctrl)
static int rtw_mp_sd_iread(struct net_device *dev, struct iw_request_info *info, struct iw_point *wrqu, char *extra)
{
	(void)dev; (void)info; (void)wrqu; (void)extra;
	t_sub_calls++;
	return t_sub_ret;
}
static int rtw_mp_sd_iwrite(struct net_device *dev, struct iw_request_info *info, struct iw_point *wrqu, char *extra)
{
	(void)dev; (void)info; (void)wrqu; (void)extra;
	t_sub_calls++;
	return t_sub_ret;
}

#ifdef CONFIG_MP_INCLUDED
static int t_mp_ret;
static unsigned int t_mp_calls;
static int rtw_priv_mp_set(struct net_device *dev, struct iw_request_info *info,
			   union iwreq_data *wdata, char *extra)
{
	(void)dev; (void)info; (void)wdata; (void)extra;
	t_mp_calls++;
	return t_mp_ret;
}
static int rtw_priv_mp_get(struct net_device *dev, struct iw_request_info *info,
			   union iwreq_data *wdata, char *extra)
{
	(void)dev; (void)info; (void)wdata; (void)extra;
	t_mp_calls++;
	return t_mp_ret;
}
#endif

#include "vendor_ie_extract.h"
#include "priv_extract.h"

static struct net_device ndev;
static struct iw_request_info info;

static void dev_reset(void)
{
	static int lock_made;

	if (lock_made)
		pthread_mutex_destroy(&ndev.priv.mlmepriv.vendor_ie_lock);
	memset(&ndev, 0, sizeof(ndev));
	ndev.priv.bup = 1;
	/* as _rtw_init_xmit_priv() writes it */
	ndev.priv.xmitpriv.mgnt_frame_room = XMIT_EXTBUF_ALLOC_SZ;
	pthread_mutex_init(&ndev.priv.mlmepriv.vendor_ie_lock, NULL);
	lock_made = 1;
}

/* "read": the command at wrqu->data.pointer, the reply in extra (16 bytes in the request) */
static int read32(const char *cmd, int in_user, char *reply)
{
	union iwreq_data w;
	char buf[64];
	size_t len = strlen(cmd);
	int ret;

	memcpy(buf, cmd, len);
	user_set(in_user ? buf : NULL, len);
	memset(&w, 0, sizeof(w));
	w.data.pointer = buf;
	w.data.length = (u16)len;
	memset(reply, 0, 16);
	ret = rtw_wx_read32(&ndev, &info, &w, reply);
	CHECK(t_free_mismatch == 0);
	blocks_reset();
	return ret;
}

static void test_read32(void)
{
	char reply[16];

	dev_reset();
	CHECK(read32("4,10", 1, reply) == 0);
	CHECK(!strcmp(reply, "0x12345678"));
	CHECK(read32("1,10", 1, reply) == 0);
	CHECK(!strcmp(reply, "0x12"));
	CHECK(read32("2,10", 1, reply) == 0);
	CHECK(!strcmp(reply, "0x1234"));
	/* a width the handler does not read */
	CHECK(read32("3,10", 1, reply) == -EINVAL);
	CHECK(read32("x", 1, reply) == -EINVAL);
	/* the command is not in the caller's memory */
	CHECK(read32("4,10", 0, reply) == -EFAULT);
	CHECK(read32("", 1, reply) == -EINVAL);
}

/*
 * "wps_start": one int, which fits in the request; the wireless extensions
 * (and _rtw_ioctl_wext_private()) put it there and hand the request over as
 * extra. wrqu->data.pointer is then that int, not an address.
 */
static int wps_start(s32 value, int *led)
{
	union iwreq_data w;
	int ret;

	memset(&w, 0, sizeof(w));
	memcpy(w.name, &value, sizeof(value));
	user_set(NULL, 0);
	t_leds = 0;
	t_led = LED_CTL_NONE;
	ret = rtw_wps_start(&ndev, &info, &w, w.name);
	CHECK(t_copies == 0);
	*led = t_leds ? t_led : LED_CTL_NONE;
	return ret;
}

static void test_wps_start(void)
{
	int led;

	dev_reset();
	CHECK(wps_start(1, &led) == 0 && led == LED_CTL_START_WPS);
	CHECK(wps_start(2, &led) == 0 && led == LED_CTL_STOP_WPS);
	CHECK(wps_start(3, &led) == 0 && led == LED_CTL_STOP_WPS_FAIL);
	CHECK(wps_start(0, &led) == 0 && led == LED_CTL_NONE);
	CHECK(wps_start(4, &led) == 0 && led == LED_CTL_NONE);
	/* the int, not its low byte */
	CHECK(wps_start(0x102, &led) == 0 && led == LED_CTL_NONE);
	CHECK(wps_start(-255, &led) == 0 && led == LED_CTL_NONE);
}

/* "p2p_set": the command string in a block of the size the ioctl declares */
static int p2p_set(const char *cmd)
{
	union iwreq_data w;
	char *extra = calloc(1, 1024);
	size_t len = strlen(cmd) + 1;
	int ret;

	if (!extra)
		abort();
	memcpy(extra, cmd, len);
	memset(&w, 0, sizeof(w));
	w.data.length = (u16)len;
	t_sub_calls = 0;
	ret = rtw_p2p_set(&ndev, &info, &w, extra);
	free(extra);
	return ret;
}

static void test_p2p_set(void)
{
	char cmd[64];

	dev_reset();
	/* a device name of WPS_MAX_DEVICE_NAME_LEN bytes, then one more */
	snprintf(cmd, sizeof(cmd), "setDN=%.32s", "0123456789abcdef0123456789abcdef");
	CHECK(p2p_set(cmd) == 0);
	CHECK(ndev.priv.wdinfo.device_name_len == 32 &&
	      !memcmp(ndev.priv.wdinfo.device_name, "0123456789abcdef0123456789abcdef", 32));
	dev_reset();
	snprintf(cmd, sizeof(cmd), "setDN=%.33s", "0123456789abcdef0123456789abcdefX");
	CHECK(p2p_set(cmd) == -EINVAL);
	CHECK(ndev.priv.wdinfo.device_name_len == 0);

	/* the invitation's own answer */
	t_sub_ret = -EINVAL;
	CHECK(p2p_set("invite=00:11:22") == -EINVAL);
	CHECK(t_sub_calls == 1);
	t_sub_ret = 0;
	CHECK(p2p_set("invite=00:11:22") == 0);
	CHECK(t_sub_calls == 1);
}

/* every command the stubs stand for: the answer of what it was handed on to */
static void test_p2p_set_answers(void)
{
	static const char *const cmds[] = {
		"enable=1", "prov_disc=00:11:22:33:44:55_display", "nego=00:11:22:33:44:55",
		"ssid=DIRECT-xy", "got_wpsinfo=1", "invite=00:11:22", "persistent=1", "uuid=0",
		"sa=1", "pc=1", "wfd_type=1", "wfd_enable=1", "driver_iface=1",
	};
	unsigned int i;

	dev_reset();
	for (i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
		t_sub_ret = -EIO;
		CHECK(p2p_set(cmds[i]) == -EIO);
		CHECK(t_sub_calls == 1);
		t_sub_ret = 0;
		CHECK(p2p_set(cmds[i]) == 0);
	}
}

/* the handlers cut out with it: a value out of range, a full table, P2P off */
static void test_p2p_set_values(void)
{
	char cmd[64];
	unsigned int i;

	dev_reset();
	CHECK(p2p_set("intent=15") == 0 && ndev.priv.wdinfo.intent == 15);
	CHECK(p2p_set("intent=16") == -EINVAL && ndev.priv.wdinfo.intent == 15);
	CHECK(p2p_set("listen_ch=11") == 0 && ndev.priv.wdinfo.listen_channel == 11);
	CHECK(p2p_set("listen_ch=2") == -EINVAL && ndev.priv.wdinfo.listen_channel == 11);
	CHECK(p2p_set("op_ch=36") == 0 && ndev.priv.wdinfo.operating_channel == 36);
	CHECK(p2p_set("op_ch=0") == -EINVAL && ndev.priv.wdinfo.operating_channel == 36);

	/* profiles: none while P2P is off; up to P2P_MAX_PERSISTENT_GROUP_NUM, then a full table */
	dev_reset();
	CHECK(p2p_set("profilefound=100:e0:4c:00:00:01") == -ENETDOWN);
	CHECK(ndev.priv.wdinfo.profileindex == 0);
	ndev.priv.wdinfo.p2p_state = P2P_STATE_IDLE;
	for (i = 0; i < P2P_MAX_PERSISTENT_GROUP_NUM; i++) {
		snprintf(cmd, sizeof(cmd), "profilefound=100:e0:4c:00:00:%02x", i);
		CHECK(p2p_set(cmd) == 0);
	}
	CHECK(ndev.priv.wdinfo.profileindex == P2P_MAX_PERSISTENT_GROUP_NUM);
	CHECK(p2p_set("profilefound=100:e0:4c:00:00:ff") == -ENOSPC);
	CHECK(ndev.priv.wdinfo.profileindex == P2P_MAX_PERSISTENT_GROUP_NUM);
	CHECK(p2p_set("profilefound=0") == 0 && ndev.priv.wdinfo.profileindex == 0);
}

/* "test": the command at wrqu->data.pointer */
static int run_test(const char *cmd)
{
	union iwreq_data w;
	char buf[64], reply[2048];
	size_t len = strlen(cmd);
	int ret;

	memcpy(buf, cmd, len);
	user_set(buf, len);
	memset(&w, 0, sizeof(w));
	w.data.pointer = buf;
	w.data.length = (u16)len;
	ret = rtw_test(&ndev, &info, &w, reply);
	CHECK(t_free_mismatch == 0);
	blocks_reset();
	return ret;
}

static void test_rtw_test(void)
{
	dev_reset();
	CHECK(run_test("h2c,1,2") == 0);
	CHECK(run_test("other") == 0);
	/* a parameter error is an invalid request, and frees the block too */
	CHECK(run_test("") == -EINVAL);
	CHECK(run_test(",") == -EINVAL);
	CHECK(run_test("h2c") == -EINVAL);
	CHECK(run_test("h2c,") == -EINVAL);
}

static int priv(int set, u16 subcmd)
{
	union iwreq_data w;
	char extra[64] = "";

	memset(&w, 0, sizeof(w));
	w.data.flags = subcmd;
	return set ? rtw_priv_set(&ndev, &info, &w, extra) : rtw_priv_get(&ndev, &info, &w, extra);
}

static void test_priv(void)
{
	int set;

	dev_reset();
	for (set = 0; set <= 1; set++) {
#ifdef CONFIG_MP_INCLUDED
		/* the MP handler's answer, whatever it is */
		t_mp_calls = 0;
		t_mp_ret = -EIO;
		CHECK(priv(set, 1) == -EIO);
		t_mp_ret = -EINVAL;
		CHECK(priv(set, MP_NULL - 1) == -EINVAL);
		t_mp_ret = 0;
		CHECK(priv(set, 0) == 0);
		CHECK(t_mp_calls == 3);
#else
		/* no MP command in a build without MP: none of them is done */
		CHECK(priv(set, 0) == -EOPNOTSUPP);
		CHECK(priv(set, MP_NULL - 1) == -EOPNOTSUPP);
#endif
		/* a command no build here knows */
		CHECK(priv(set, MP_NULL + 50) == -EIO);
	}

	/* the WoWLAN and indirect SDIO subcommands: what they were handed on to answers */
	{
		static const struct { int set; u16 subcmd; } sub[] = {
			{ 1, MP_WOW_ENABLE }, { 1, MP_WOW_SET_PATTERN }, { 1, MP_AP_WOW_ENABLE },
			{ 0, MP_SD_IREAD }, { 0, MP_SD_IWRITE },
		};
		unsigned int i;

		for (i = 0; i < sizeof(sub) / sizeof(sub[0]); i++) {
			t_sub_calls = 0;
			t_sub_ret = -EINVAL;
			CHECK(priv(sub[i].set, sub[i].subcmd) == -EINVAL);
			t_sub_ret = 0;
			CHECK(priv(sub[i].set, sub[i].subcmd) == 0);
			CHECK(t_sub_calls == 2);
		}
	}
	ndev.priv.bup = 0;
	CHECK(priv(1, 0) == -ENETDOWN && priv(0, 0) == -ENETDOWN);
}

/*
 * "vendor_ie_set": the command in the block of the size the ioctl declares
 * (1024 bytes), length bytes of it stated, the terminator counted.
 */
#define T_VIE_SET_SIZE	1024

static int vie_set_block(const char *bytes, size_t n, u16 length)
{
	union iwreq_data w;
	char *extra = malloc(T_VIE_SET_SIZE);
	int ret;

	if (!extra)
		abort();
	memset(extra, 0, T_VIE_SET_SIZE);
	memcpy(extra, bytes, n);
	memset(&w, 0, sizeof(w));
	w.data.flags = VENDOR_IE_SET;
	w.data.length = length;
	ret = rtw_priv_set(&ndev, &info, &w, extra);
	free(extra);
	return ret;
}

static int vie_set(const char *cmd)
{
	return vie_set_block(cmd, strlen(cmd) + 1, (u16)(strlen(cmd) + 1));
}

/* "vendor_ie_get": the slot's number at wrqu->data.pointer, the reply in extra (IW_PRIV_SIZE_MASK bytes) */
#define T_VIE_GET_SIZE	0x7FF

static int vie_get_raw(const char *in, size_t len, int in_user, char *reply, u16 *reply_len)
{
	union iwreq_data w;
	char buf[64];
	int ret;

	memcpy(buf, in, len);
	user_set(in_user ? buf : NULL, len);
	memset(&w, 0, sizeof(w));
	w.data.pointer = buf;
	w.data.length = (u16)len;
	w.data.flags = VENDOR_IE_GET;
	memset(reply, 0, T_VIE_GET_SIZE);
	ret = rtw_priv_get(&ndev, &info, &w, reply);
	*reply_len = w.data.length;
	CHECK(t_free_mismatch == 0);
	blocks_reset();
	return ret;
}

static int vie_get(const char *in, char *reply, u16 *reply_len)
{
	return vie_get_raw(in, strlen(in) + 1, 1, reply, reply_len);
}

static const u8 t_ie[] = { 0xdd, 0x04, 0x00, 0xe0, 0x4c, 0x01 };

static int slot_is(unsigned int n, const u8 *ie, u32 len, u32 mask)
{
	struct mlme_priv *m = &ndev.priv.mlmepriv;

	return m->vendor_ielen[n] == len && m->vendor_ie_mask[n] == mask && !memcmp(m->vendor_ie[n], ie, len);
}

static int guard_intact(void)
{
	unsigned int i;

	for (i = 0; i < T_GUARD_LEN; i++)
		if (ndev.priv.guard[i] != T_GUARD)
			return 0;
	return 1;
}

static void vie_reset(void)
{
	dev_reset();
	memset(ndev.priv.guard, T_GUARD, T_GUARD_LEN);
}

static void test_vendor_ie_set(void)
{
	static const char *const bad[] = {
		"5,1,dd0400e04c01",		/* no slot 5 */
		"-1,1,dd0400e04c01",		/* nor -1 */
		"x,1,dd0400e04c01",		/* no number */
		"1",				/* no mask */
		"1,x,dd0400e04c01",
		"1,80,dd0400e04c01",		/* a frame the mask does not have */
		"1,3x,dd0400e04c01",		/* text after the mask */
		"1,0;dd0400e04c01",		/* text after a clearing mask */
		"4294967297,1,dd0400e04c01",	/* 2^32 + 1: no slot, not slot 1 */
		"1,100000003,dd0400e04c01",	/* 2^32 + 3: not mask 3 */
		"1, 3,dd0400e04c01",		/* a mask that is not all digits */
		" 1,3,dd0400e04c01",
		"00000000001,1,dd0400e04c01",	/* more digits than a u32 has */
		"1,000000000003,dd0400e04c01",
		"0x1,1,dd0400e04c01",		/* the slot is decimal */
		",3,dd0400e04c01",		/* no number */
		"1,,dd0400e04c01",		/* no mask */
		"1,1,",				/* a mask with no element */
		"1,1,dd0400e04c0",		/* half a byte */
		"1,1,dd0300e04c0",		/* half a byte after a whole element */
		"1,1,dd0400e04c0g",		/* not hex */
		"1,1,dd04 0e04c01",
		"1,1,dc0400e04c01",		/* not a vendor specific element */
		"1,1,dd0500e04c01",		/* a length the bytes do not match */
		"1,1,dd0300e04c01",
		"1,1,dd",			/* no length */
		"1,1,dd0200e0",			/* no room for an OUI */
	};
	char cmd[400];
	u8 big[127];
	unsigned int i;
	int n;

	vie_reset();
	/* a set answers 0 and stores the element, the mask and its length */
	CHECK(vie_set("1,3,dd0400e04c01") == 0);
	CHECK(slot_is(1, t_ie, sizeof(t_ie), 3));
	CHECK(vie_set("4,7f,DD0400E04C01") == 0);
	CHECK(slot_is(4, t_ie, sizeof(t_ie), 0x7f));

	/* a request it cannot take is -EINVAL and leaves the slot as it was */
	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		CHECK(vie_set(bad[i]) == -EINVAL);
		CHECK(slot_is(1, t_ie, sizeof(t_ie), 3));
		if (vie_set(bad[i]) != -EINVAL || !slot_is(1, t_ie, sizeof(t_ie), 3))
			fprintf(stderr, "  (\"%s\")\n", bad[i]);
	}

	/* 127 bytes (254 digits) is the longest element; one byte more is refused */
	big[0] = WLAN_EID_VENDOR_SPECIFIC;
	big[1] = sizeof(big) - 2;
	for (i = 2; i < sizeof(big); i++)
		big[i] = (u8)i;
	n = snprintf(cmd, sizeof(cmd), "2,1,");
	for (i = 0; i < sizeof(big); i++)
		n += snprintf(cmd + n, sizeof(cmd) - n, "%02x", big[i]);
	CHECK(vie_set(cmd) == 0 && slot_is(2, big, sizeof(big), 1));
	cmd[6] = '7';		/* the length byte: 0x7d -> 0x7e */
	cmd[7] = 'e';
	snprintf(cmd + n, sizeof(cmd) - n, "00");
	CHECK(vie_set(cmd) == -EINVAL && slot_is(2, big, sizeof(big), 1));

	/* a mask of 0 clears that slot, and only that slot, with or without an element after it */
	CHECK(vie_set("0,1,dd0400e04c01") == 0);
	CHECK(vie_set("0,0,") == 0);
	CHECK(slot_is(0, (const u8 *)"", 0, 0));
	CHECK(slot_is(1, t_ie, sizeof(t_ie), 3));
	CHECK(vie_set("4,0") == 0);
	CHECK(slot_is(4, (const u8 *)"", 0, 0));
	CHECK(slot_is(1, t_ie, sizeof(t_ie), 3));
	CHECK(slot_is(2, big, sizeof(big), 1));
	CHECK(guard_intact());
	CHECK(vie_set("1,0,dd0400e04c01") == 0 && slot_is(1, (const u8 *)"", 0, 0));
	{
		static const u8 zero[WLAN_MAX_VENDOR_IE_LEN];

		CHECK(!memcmp(ndev.priv.mlmepriv.vendor_ie[1], zero, sizeof(zero)));
	}
}

static void test_vendor_ie_get(void)
{
	char *reply = malloc(T_VIE_GET_SIZE);
	u16 len;

	if (!reply)
		abort();
	vie_reset();
	CHECK(vie_set("2,3,dd0400e04c01") == 0);
	/* the slot as text, and its length */
	CHECK(vie_get("2", reply, &len) == 0);
	CHECK(strstr(reply, "Mask:3 [Beacon][Probe Req]") && strstr(reply, "\nVendor IE:\ndd0400e04c01"));
	CHECK(len == strlen(reply));
	/* a slot it does not have, or no number, is -EINVAL */
	CHECK(vie_get("5", reply, &len) == -EINVAL);
	CHECK(vie_get("-1", reply, &len) == -EINVAL);
	CHECK(vie_get("x", reply, &len) == -EINVAL);
	CHECK(vie_get("4294967298", reply, &len) == -EINVAL);	/* 2^32 + 2: not slot 2 */
	CHECK(vie_get("2x", reply, &len) == -EINVAL);
	CHECK(vie_get(" 2", reply, &len) == -EINVAL);
	/* the kernel's number: a trailing newline is taken */
	CHECK(vie_get("2\n", reply, &len) == 0 && strstr(reply, "dd0400e04c01"));
	CHECK(vie_get_raw("2", 0, 1, reply, &len) == -EINVAL);
	/* the number is not in the caller's memory */
	CHECK(vie_get_raw("2", 2, 0, reply, &len) == -EFAULT);
	free(reply);
}

/* rtw_vendor_ie_get_api()'s: "num,mask,element" in hex, within the caller's buffer */
static void test_vendor_ie_raw(void)
{
	static const char want[] = "3,7f,dd0400e04c01";
	char none[1] = "", *b;

	vie_reset();
	CHECK(vie_set("3,7f,dd0400e04c01") == 0);
	CHECK(rtw_vendor_ie_get_raw_data(&ndev, 5, none, sizeof(none)) == -EINVAL);
	CHECK(rtw_vendor_ie_get_raw_data(&ndev, 0, none, sizeof(none)) == -ENODATA);
	b = malloc(sizeof(want));
	if (!b)
		abort();
	CHECK(rtw_vendor_ie_get_raw_data(&ndev, 3, b, sizeof(want)) == (int)strlen(want));
	CHECK(!strcmp(b, want));
	free(b);
	/* one byte short of the terminator: refused, nothing written */
	b = malloc(sizeof(want) - 1);
	if (!b)
		abort();
	memset(b, 'x', sizeof(want) - 1);
	CHECK(rtw_vendor_ie_get_raw_data(&ndev, 3, b, sizeof(want) - 1) == -ENOSPC);
	free(b);
}

/* a command that fills its block: what was not stated, or not ended, is not read */
static void test_vendor_ie_unended(void)
{
	char block[T_VIE_SET_SIZE];
	char *reply = malloc(T_VIE_GET_SIZE);
	char digit = '2';
	u16 len;

	if (!reply)
		abort();
	vie_reset();
	memset(block, '1', sizeof(block));
	CHECK(vie_set_block(block, sizeof(block), T_VIE_SET_SIZE) == -EINVAL);
	CHECK(vie_set_block("1,3,dd0400e04c01", 17, 0) == -EINVAL);
	CHECK(vie_set_block("1,3,dd0400e04c01", 17, T_VIE_SET_SIZE + 1) == -EINVAL);
	CHECK(slot_is(1, (const u8 *)"", 0, 0));
	CHECK(vie_set("2,3,dd0400e04c01") == 0);
	/* the number with no terminator after it */
	CHECK(vie_get_raw(&digit, 1, 1, reply, &len) == 0 && strstr(reply, "dd0400e04c01"));
	free(reply);
}

/* a frame gets the slots whose mask names it, in slot order, and its pointer moves past them */
static void test_vendor_ie_frames(void)
{
	static const u8 ie3[] = { 0xdd, 0x03, 0x00, 0xe0, 0x4c };
	struct xmit_frame xf = { .padapter = &ndev.priv };
	u8 *frame, *p;
	u32 len;

	xf.buf_addr = malloc(XMIT_EXTBUF_ALLOC_SZ);
	if (!xf.buf_addr)
		abort();
	frame = xf.buf_addr + TXDESC_OFFSET;
	vie_reset();
	CHECK(vie_set("1,2,dd0400e04c01") == 0);	/* probe requests */
	CHECK(vie_set("3,5,dd0300e04c") == 0);		/* beacons, probe responses */
	p = frame;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_BEACON_VENDOR_IE_BIT);
	CHECK(len == sizeof(ie3) && p == frame + len && !memcmp(frame, ie3, len));
	p = frame;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_PROBEREQ_VENDOR_IE_BIT);
	CHECK(len == sizeof(t_ie) && p == frame + len && !memcmp(frame, t_ie, len));
	p = frame;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_ASSOCREQ_VENDOR_IE_BIT);
	CHECK(len == 0 && p == frame);
	CHECK(vie_set("0,4,dd0400e04c01") == 0);	/* probe responses too */
	p = frame;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_PROBERESP_VENDOR_IE_BIT);
	CHECK(len == sizeof(t_ie) + sizeof(ie3) && p == frame + len &&
	      !memcmp(frame, t_ie, sizeof(t_ie)) && !memcmp(frame + sizeof(t_ie), ie3, sizeof(ie3)));
	free(xf.buf_addr);
}

/*
 * Element n (127 bytes, all a frame takes from one slot) as the hex
 * "vendor_ie_set" takes: its ID, length, an OUI, then 122 bytes of n.
 */
static void vie_long(unsigned int n, u8 *ie, char *hex)
{
	unsigned int i;

	ie[0] = WLAN_EID_VENDOR_SPECIFIC;
	ie[1] = 125;
	ie[2] = 0x00;
	ie[3] = 0xe0;
	ie[4] = 0x4c;
	for (i = 5; i < 127; i++)
		ie[i] = (u8)(0x10 + n);
	for (i = 0; i < 127; i++)
		sprintf(hex + 2 * i, "%02x", ie[i]);
}

/*
 * The slots hold up to 5 x 127 bytes, more than is left behind the longest
 * frames the builders make: a frame gets only the slots that fit whole in
 * what is left of its xmit buffer (XMIT_EXTBUF_ALLOC_SZ from buf_addr), one
 * that does not fit is left out and the ones after it still go in, and
 * nothing is written past the buffer (ASan watches its end; the bytes
 * behind it in a longer block must stay as they were).
 */
#define T_ROOM_SLACK	1024

static void test_vendor_ie_room(void)
{
	static const u8 ie5[] = { 0xdd, 0x03, 0x00, 0xe0, 0x4c };
	u8 ie[WLAN_MAX_VENDOR_IE_NUM][127], *block, *end, *p;
	char cmd[16 + 2 * 127];
	struct xmit_frame xf = { .padapter = &ndev.priv };
	unsigned int n, i, slack_ok;
	u32 len;

	vie_reset();
	for (n = 0; n < WLAN_MAX_VENDOR_IE_NUM; n++) {
		i = sprintf(cmd, "%u,8,", n);			/* association requests */
		vie_long(n, ie[n], cmd + i);
		CHECK(vie_set(cmd) == 0);
	}

	/* a buffer of its size alone: a byte written past it is a heap overflow */
	xf.buf_addr = malloc(XMIT_EXTBUF_ALLOC_SZ);
	if (!xf.buf_addr)
		abort();
	end = xf.buf_addr + XMIT_EXTBUF_ALLOC_SZ;

	/* 300 bytes left: the first two slots, whole */
	p = end - 300;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_ASSOCREQ_VENDOR_IE_BIT);
	CHECK(len == 2 * 127 && p == end - 300 + len &&
	      !memcmp(end - 300, ie[0], 127) && !memcmp(end - 300 + 127, ie[1], 127));
	/* exactly 5 x 127 left: all five, up to the last byte */
	p = end - 5 * 127;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_ASSOCREQ_VENDOR_IE_BIT);
	CHECK(len == 5 * 127 && p == end && !memcmp(end - 127, ie[4], 127));
	/* one byte short of a slot: none */
	p = end - 126;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_ASSOCREQ_VENDOR_IE_BIT);
	CHECK(len == 0 && p == end - 126);
	/* at the end: none */
	p = end;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_ASSOCREQ_VENDOR_IE_BIT);
	CHECK(len == 0 && p == end);

	/* slot 3 shortened to 5 bytes: with 10 left, it goes in although slots 0-2 do not fit */
	CHECK(vie_set("3,8,dd0300e04c") == 0);
	p = end - 10;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_ASSOCREQ_VENDOR_IE_BIT);
	CHECK(len == sizeof(ie5) && p == end - 10 + len && !memcmp(end - 10, ie5, len));
	free(xf.buf_addr);

	/* a frame already past its buffer's end (in a longer block): none, nothing behind it touched */
	block = malloc(XMIT_EXTBUF_ALLOC_SZ + T_ROOM_SLACK);
	if (!block)
		abort();
	memset(block, T_GUARD, XMIT_EXTBUF_ALLOC_SZ + T_ROOM_SLACK);
	xf.buf_addr = block;
	p = block + XMIT_EXTBUF_ALLOC_SZ + 8;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_ASSOCREQ_VENDOR_IE_BIT);
	slack_ok = 1;
	for (i = XMIT_EXTBUF_ALLOC_SZ; i < XMIT_EXTBUF_ALLOC_SZ + T_ROOM_SLACK; i++)
		if (block[i] != T_GUARD)
			slack_ok = 0;
	CHECK(len == 0 && p == block + XMIT_EXTBUF_ALLOC_SZ + 8 && slack_ok);
	free(block);
}

/*
 * A beacon's room ends where issue_beacon() refuses it, at MAX_BEACON_LEN
 * with its TX descriptor, not at its xmit buffer's end: a slot that would
 * push it past is left out, so the beacon still goes out, without it.
 */
static void test_vendor_ie_beacon_room(void)
{
	u8 ie[WLAN_MAX_VENDOR_IE_NUM][127], *frame, *end, *p;
	char cmd[16 + 2 * 127];
	struct xmit_frame xf = { .padapter = &ndev.priv };
	unsigned int n, i;
	u32 len;

	vie_reset();
	for (n = 0; n < WLAN_MAX_VENDOR_IE_NUM; n++) {
		i = sprintf(cmd, "%u,1,", n);			/* beacons */
		vie_long(n, ie[n], cmd + i);
		CHECK(vie_set(cmd) == 0);
	}
	xf.buf_addr = malloc(XMIT_EXTBUF_ALLOC_SZ);
	if (!xf.buf_addr)
		abort();
	frame = xf.buf_addr + TXDESC_OFFSET;
	end = frame + MAX_BEACON_LEN - TXDESC_SIZE;

	/* 300 bytes of beacon left: the first two slots, whole */
	p = end - 300;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_BEACON_VENDOR_IE_BIT);
	CHECK(len == 2 * 127 && p == end - 300 + len &&
	      !memcmp(end - 300, ie[0], 127) && !memcmp(end - 300 + 127, ie[1], 127));
	/* exactly 3 x 127 left: three, up to the beacon's last byte */
	p = end - 3 * 127;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_BEACON_VENDOR_IE_BIT);
	CHECK(len == 3 * 127 && p == end && !memcmp(end - 127, ie[2], 127));
	/* one byte short of a slot, and at the end: none */
	p = end - 126;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_BEACON_VENDOR_IE_BIT);
	CHECK(len == 0 && p == end - 126);
	p = end;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_BEACON_VENDOR_IE_BIT);
	CHECK(len == 0 && p == end);
	/* the same slots for probe responses: those have the whole buffer */
	for (n = 0; n < WLAN_MAX_VENDOR_IE_NUM; n++) {
		i = sprintf(cmd, "%u,5,", n);			/* beacons, probe responses */
		vie_long(n, ie[n], cmd + i);
		CHECK(vie_set(cmd) == 0);
	}
	p = end - 126;
	len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_PROBERESP_VENDOR_IE_BIT);
	CHECK(len == 5 * 127 && p == end - 126 + len && !memcmp(end - 126 + 4 * 127, ie[4], 127));
	free(xf.buf_addr);
}

/*
 * A slot rewritten while it is read: one thread sets slot 0 to one element,
 * another, then clears it, over and over, while one thread builds beacons
 * from the slots (rtw_build_vendor_ie()) and one reads slot 0 back as text
 * (rtw_vendor_ie_get_raw_data(), rtw_vendor_ie_get_data()). Every frame and
 * every reply is one of the three states whole: never the bytes of one
 * element with the length or the mask of another. Under ThreadSanitizer, an
 * access to a slot outside its lock fails the run on its own.
 */
#define T_RACE_ROUNDS	20000

static const char *const t_race_cmd[] = {
	"0,1,dd0400e04c01", "0,1,dd0a00e04c02112233445566", "0,0",
};
static const u8 t_race_ie_b[] = { 0xdd, 0x0a, 0x00, 0xe0, 0x4c, 0x02, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66 };
static char t_race_text[3][T_VIE_GET_SIZE];
static unsigned int t_race_bad_frame, t_race_bad_raw, t_race_bad_text;

static void *race_set(void *arg)
{
	char cmd[64];
	unsigned int i;

	(void)arg;
	for (i = 0; i < T_RACE_ROUNDS; i++) {
		snprintf(cmd, sizeof(cmd), "%s", t_race_cmd[i % 3]);
		rtw_vendor_ie_set(&ndev, NULL, NULL, cmd);
	}
	return NULL;
}

static void *race_frame(void *arg)
{
	struct xmit_frame xf = { .padapter = &ndev.priv };
	u8 *frame, *p;
	unsigned int i;
	u32 len;

	(void)arg;
	xf.buf_addr = malloc(XMIT_EXTBUF_ALLOC_SZ);
	if (!xf.buf_addr)
		abort();
	frame = xf.buf_addr + TXDESC_OFFSET;
	for (i = 0; i < T_RACE_ROUNDS; i++) {
		p = frame;
		len = rtw_build_vendor_ie(&ndev.priv, &xf, &p, WIFI_BEACON_VENDOR_IE_BIT);
		if (p != frame + len ||
		    !(len == 0 || (len == sizeof(t_ie) && !memcmp(frame, t_ie, len)) ||
		      (len == sizeof(t_race_ie_b) && !memcmp(frame, t_race_ie_b, len))))
			t_race_bad_frame++;
	}
	free(xf.buf_addr);
	return NULL;
}

static void *race_read(void *arg)
{
	char *text = malloc(T_VIE_GET_SIZE), raw[64];
	unsigned int i;
	int ret, n;

	(void)arg;
	if (!text)
		abort();
	for (i = 0; i < T_RACE_ROUNDS; i++) {
		ret = rtw_vendor_ie_get_raw_data(&ndev, 0, raw, sizeof(raw));
		if (!(ret == -ENODATA ||
		      (ret == (int)strlen(t_race_cmd[0]) && !strcmp(raw, t_race_cmd[0])) ||
		      (ret == (int)strlen(t_race_cmd[1]) && !strcmp(raw, t_race_cmd[1]))))
			t_race_bad_raw++;
		memset(text, 0, T_VIE_GET_SIZE);
		n = rtw_vendor_ie_get_data(&ndev, 0, text);
		if (!((n == (int)strlen(t_race_text[0]) && !strcmp(text, t_race_text[0])) ||
		      (n == (int)strlen(t_race_text[1]) && !strcmp(text, t_race_text[1])) ||
		      (n == (int)strlen(t_race_text[2]) && !strcmp(text, t_race_text[2]))))
			t_race_bad_text++;
	}
	free(text);
	return NULL;
}

static void test_vendor_ie_race(void)
{
	pthread_t t_set, t_frame, t_read;
	unsigned int i;

	vie_reset();
	/* the text of each state, read alone */
	for (i = 0; i < 3; i++) {
		CHECK(vie_set(t_race_cmd[i]) == 0);
		CHECK(rtw_vendor_ie_get_data(&ndev, 0, t_race_text[i]) == (int)strlen(t_race_text[i]));
	}
	if (pthread_create(&t_set, NULL, race_set, NULL) ||
	    pthread_create(&t_frame, NULL, race_frame, NULL) ||
	    pthread_create(&t_read, NULL, race_read, NULL))
		abort();
	pthread_join(t_set, NULL);
	pthread_join(t_frame, NULL);
	pthread_join(t_read, NULL);
	CHECK(t_race_bad_frame == 0);
	CHECK(t_race_bad_raw == 0);
	CHECK(t_race_bad_text == 0);
	if (t_race_bad_frame || t_race_bad_raw || t_race_bad_text)
		fprintf(stderr, "  torn: %u frames, %u raw replies, %u texts of %u\n",
			t_race_bad_frame, t_race_bad_raw, t_race_bad_text, T_RACE_ROUNDS);
}

int main(void)
{
	test_read32();
	test_wps_start();
	test_p2p_set();
	test_p2p_set_answers();
	test_p2p_set_values();
	test_rtw_test();
	test_priv();
	test_vendor_ie_set();
	test_vendor_ie_get();
	test_vendor_ie_raw();
	test_vendor_ie_unended();
	test_vendor_ie_frames();
	test_vendor_ie_room();
	test_vendor_ie_beacon_room();
	test_vendor_ie_race();
	CHECK(t_leaked == 0);

	printf("priv-result-test%s: %lu checks, %lu failures\n",
#ifdef CONFIG_MP_INCLUDED
	       " (MP)",
#else
	       "",
#endif
	       t_checks, t_failures);
	return t_failures ? 1 : 0;
}
