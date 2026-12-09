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
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;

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

typedef struct {
	int bup;
	int cannot_run;
	struct wifidirect_info wdinfo;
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
static u8 key_2char2num(u8 hch, u8 lch) { return (u8)(hch ^ lch); }
static void set_channel_bwmode(_adapter *a, u8 ch, u8 offset, u8 bw) { (void)a; (void)ch; (void)offset; (void)bw; }

/*
 * The subcommands of rtw_priv_set() and rtw_priv_get() above MP_NULL, with
 * the options that build them: WoWLAN (CONFIG_WOWLAN, CONFIG_AP_WOWLAN) and
 * the indirect SDIO access (CONFIG_SDIO_INDIRECT_ACCESS, an SDIO-only
 * option no build of this USB driver sets), handed on to stubs.
 */
#define CONFIG_WOWLAN
#define CONFIG_AP_WOWLAN
#define CONFIG_SDIO_INDIRECT_ACCESS
enum { MP_WOW_ENABLE = MP_NULL + 4, MP_WOW_SET_PATTERN, MP_AP_WOW_ENABLE, MP_SD_IREAD, MP_SD_IWRITE };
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

#include "priv_extract.h"

static struct net_device ndev;
static struct iw_request_info info;

static void dev_reset(void)
{
	memset(&ndev, 0, sizeof(ndev));
	ndev.priv.bup = 1;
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

int main(void)
{
	test_read32();
	test_wps_start();
	test_p2p_set();
	test_p2p_set_answers();
	test_p2p_set_values();
	test_rtw_test();
	test_priv();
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
