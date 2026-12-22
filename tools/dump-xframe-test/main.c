// SPDX-License-Identifier: GPL-2.0
/*
 * Test of rtw_dump_xframe() (hal/rtl8814a/usb/rtl8814au_xmit.c) for a frame
 * that came in more than one fragment, cut out of the driver with the
 * function it calls for the log (dump_extract.h). Such a frame is dropped
 * with its buffer and counted in tx_drop. The test runs for every frame, in
 * softirq context: the log gets the first such frame of each adapter as a
 * backtrace, and every later one, of any adapter, as a line with its
 * fragment count and the adapter's total, as many as the rate limit lets
 * through. A frame of one fragment goes to the bus.
 *
 * The kernel's WARN(), WARN_ON_ONCE() and __ratelimit() are modeled here:
 * WARN_ON_ONCE() as one flag per call site for the whole module, as the
 * kernel has it.
 *
 * rtw_hal_mgnt_xmit() (hal/hal_intf.c) is cut out of the driver the same
 * way: a management frame that needed protection and could not get it is
 * dropped with its buffer and counted in tx_drop, and its log line is held
 * by the same kind of site rate limit; an injected frame and a mesh link's
 * frames never reach that rule.
 */
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t s32;
typedef int ATOMIC_T;

#define _SUCCESS	1
#define _FAIL		0
#define _FALSE		0

/* the build the module is: Linux, with HT and management frame protection */
#define PLATFORM_LINUX
#define CONFIG_80211N_HT
#define CONFIG_IEEE80211W

#define DATA_FRAMETAG		0x01
#define TXDESC_SIZE		40
#define PACKET_OFFSET_SZ	8
#define HZ			100
#define DRIVER_PREFIX		"RTW: "
#define FUNC_ADPT_FMT		"%s(%s)"
#define FUNC_ADPT_ARG(a)	__func__, (a)->name

/* what management frame protection did with a frame (include/rtw_xmit.h) */
enum rtw_mgmt_protect {
	RTW_MGMT_PROTECTED,
	RTW_MGMT_UNPROTECTED,
	RTW_MGMT_REFUSED,
};
#define MLME_IS_MESH(a)		((a)->mesh)
#define RTW_WARN(fmt, ...)	shim_line(fmt, ##__VA_ARGS__)

struct xmit_buf {
	int id;
};

struct pkt_attrib {
	u8 nr_frags;
	u16 ether_type;
	u8 dhcp_pkt;
	u32 last_txcmdsz;
	u8 qsel;
	u32 pktlen;
	struct {
		u8 injected;
	} inject;
};

struct xmit_frame {
	int frame_tag;
	u8 *buf_addr;
	void *pkt;
	struct xmit_buf *pxmitbuf;
	struct pkt_attrib attrib;
};

struct xmit_priv {
	u64 tx_drop;
	ATOMIC_T tx_frag_drop;
};

typedef struct adapter_model {
	const char *name;
	struct xmit_priv xmitpriv;
	int mesh;		/* MLME_IS_MESH() */
	struct {
		s32 (*mgnt_xmit)(struct adapter_model *a, struct xmit_frame *f);
	} hal_func;
} _adapter;

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static struct {
	bool allow;		/* what __ratelimit() answers */
	unsigned int asked;	/* times it was asked */
	unsigned int warns;	/* backtraces */
	char warn[256];		/* the last one's message */
	unsigned int lines;	/* log lines without a backtrace */
	char line[256];
	unsigned int writes, stats, addba, bufs_freed, frames_freed;
	unsigned int coalesce, mgnt_sends;	/* rtw_hal_mgnt_xmit()'s calls */
	int coalesce_res;			/* what the coalesce answers */
} t;

static int shim_warn(int cond, const char *fmt, ...)
{
	va_list ap;

	if (!cond)
		return 0;
	t.warns++;
	va_start(ap, fmt);
	vsnprintf(t.warn, sizeof(t.warn), fmt, ap);
	va_end(ap);
	return 1;
}

static void shim_line(const char *fmt, ...)
{
	va_list ap;

	t.lines++;
	va_start(ap, fmt);
	vsnprintf(t.line, sizeof(t.line), fmt, ap);
	va_end(ap);
}

#define WARN(cond, fmt, ...)		shim_warn(!!(cond), fmt, ##__VA_ARGS__)
#define pr_warn(fmt, ...)		shim_line(fmt, ##__VA_ARGS__)
#define rtw_warn_on(cond)		((void)shim_warn(!!(cond), "%s", ""))
#define rtw_warn_on_once(cond) \
	({ \
		static bool __done; \
		int __c = !!(cond); \
		if (__c && !__done) { \
			__done = true; \
			shim_warn(1, "%s", ""); \
		} \
		__c; \
	})
#define DEFINE_RATELIMIT_STATE(name, interval, burst)	int name = (interval) + (burst)
#define ATOMIC_INC_RETURN(v)		(++*(v))

static int __ratelimit(int *rs)
{
	(void)rs;
	t.asked++;
	return t.allow;
}

static int update_txdesc(struct xmit_frame *f, u8 *pmem, s32 sz, u8 bagg)
{
	return 0;
}

static u32 rtw_get_ff_hwaddr(struct xmit_frame *f)
{
	return 0x1234;
}

static u32 rtw_write_port(_adapter *a, u32 addr, u32 cnt, u8 *mem)
{
	t.writes++;
	return 1;
}

static void rtw_count_tx_stats(_adapter *a, struct xmit_frame *f, int sz)
{
	t.stats++;
}

static void rtw_issue_addbareq_cmd(_adapter *a, struct xmit_frame *f)
{
	t.addba++;
}

static void rtw_free_xmitbuf(struct xmit_priv *p, struct xmit_buf *b)
{
	t.bufs_freed++;
}

static void rtw_free_xmitframe(struct xmit_priv *p, struct xmit_frame *f)
{
	t.frames_freed++;
}

/* rtw_hal_mgnt_xmit()'s calls */
static void update_mgntframe_attrib_addr(_adapter *a, struct xmit_frame *f)
{
}

static s32 rtw_mgmt_xmitframe_coalesce(_adapter *a, void *pkt, struct xmit_frame *f)
{
	t.coalesce++;
	return t.coalesce_res;
}

static s32 model_mgnt_xmit(_adapter *a, struct xmit_frame *f)
{
	t.mgnt_sends++;
	return _SUCCESS;
}

#include "dump_extract.h"
#include "mgmt_extract.h"

static s32 send(_adapter *a, u8 nr_frags)
{
	struct xmit_buf buf = { 1 };
	u8 mem[64] = { 0 };
	struct xmit_frame f = {
		.frame_tag = DATA_FRAMETAG,
		.buf_addr = mem,
		.pxmitbuf = &buf,
		.attrib = { .nr_frags = nr_frags, .ether_type = 0x0800, .last_txcmdsz = 16 },
	};

	return rtw_dump_xframe(a, &f);
}

/* one management frame through rtw_hal_mgnt_xmit() */
static s32 mgnt_send(_adapter *a, u8 injected)
{
	struct xmit_buf buf = { 2 };
	struct xmit_frame f = {
		.pkt = &buf,
		.pxmitbuf = &buf,
		.attrib = { .pktlen = 100, .inject = { .injected = injected } },
	};

	return rtw_hal_mgnt_xmit(a, &f);
}

static bool has(const char *s, const char *what)
{
	return strstr(s, what) != NULL;
}

int main(void)
{
	_adapter a = { .name = "wlan0" }, b = { .name = "wlan1" };
	int i;

	t.allow = true;

	/* one fragment: to the bus, nothing logged, nothing dropped */
	CHECK(send(&a, 1) == _SUCCESS);
	CHECK(t.writes == 1 && t.stats == 1 && t.frames_freed == 1 && t.bufs_freed == 0);
	CHECK(t.warns == 0 && t.lines == 0 && a.xmitpriv.tx_drop == 0);

	/* the adapter's first frame of two fragments: dropped with its buffer, a backtrace that names it */
	CHECK(send(&a, 2) == _FAIL);
	CHECK(t.writes == 1 && t.frames_freed == 2 && t.bufs_freed == 1);
	CHECK(a.xmitpriv.tx_drop == 1);
	CHECK(t.warns == 1 && has(t.warn, "wlan0") && has(t.warn, " 2 fragments"));
	CHECK(t.lines == 0);

	/* a later one of another cause: no second backtrace, a line with its count and the adapter's total */
	CHECK(send(&a, 3) == _FAIL);
	CHECK(a.xmitpriv.tx_drop == 2);
	CHECK(t.warns == 1);
	CHECK(t.lines == 1 && has(t.line, "wlan0") && has(t.line, " 3 fragments") && has(t.line, " 2 on this"));

	/* another adapter's first: a backtrace of its own */
	CHECK(send(&b, 0) == _FAIL);
	CHECK(b.xmitpriv.tx_drop == 1);
	CHECK(t.warns == 2 && has(t.warn, "wlan1") && has(t.warn, " 0 fragments"));
	CHECK(t.lines == 1);

	/* lines the rate limit holds back: still counted, and the next line has the total */
	t.allow = false;
	for (i = 0; i < 5; i++)
		CHECK(send(&a, 2) == _FAIL);
	CHECK(t.lines == 1 && t.warns == 2);
	CHECK(t.asked >= 5);
	t.allow = true;
	CHECK(send(&a, 4) == _FAIL);
	CHECK(t.lines == 2 && has(t.line, "wlan0") && has(t.line, " 4 fragments") && has(t.line, " 8 on this"));
	CHECK(t.warns == 2);

	/* counted per adapter, every drop in tx_drop, every frame and buffer given back */
	CHECK(a.xmitpriv.tx_frag_drop == 8 && b.xmitpriv.tx_frag_drop == 1);
	CHECK(a.xmitpriv.tx_drop == 8 && b.xmitpriv.tx_drop == 1);
	CHECK(t.frames_freed == 10 && t.bufs_freed == 9 && t.writes == 1);

	/*
	 * rtw_hal_mgnt_xmit(): a management frame that needed protection and
	 * could not get it. Checks after this point count from here on.
	 */
	{
		_adapter m = { .name = "wlan9" };
		unsigned int lines0 = t.lines, asks0 = t.asked, frees0 = t.frames_freed,
			     bufs0 = t.bufs_freed, coalesce0 = t.coalesce, sends0 = t.mgnt_sends;

		m.hal_func.mgnt_xmit = model_mgnt_xmit;
		t.allow = true;
		t.coalesce_res = RTW_MGMT_REFUSED;

		/* refused: dropped with its buffer, counted, a line the rate limit let through */
		CHECK(mgnt_send(&m, 0) == _FAIL);
		CHECK(t.coalesce == coalesce0 + 1 && t.mgnt_sends == sends0);
		CHECK(m.xmitpriv.tx_drop == 1 && t.frames_freed == frees0 + 1 && t.bufs_freed == bufs0 + 1);
		CHECK(t.asked == asks0 + 1);
		CHECK(t.lines == lines0 + 1 && has(t.line, "wlan9") && has(t.line, "100-byte") &&
		      has(t.line, "could not be protected"));

		/* a later one the rate limit holds back: still dropped, counted and freed */
		t.allow = false;
		CHECK(mgnt_send(&m, 0) == _FAIL);
		CHECK(m.xmitpriv.tx_drop == 2 && t.frames_freed == frees0 + 2 && t.bufs_freed == bufs0 + 2);
		CHECK(t.asked == asks0 + 2 && t.lines == lines0 + 1);
		t.allow = true;

		/* an injected frame goes out as given: the protection rule is not asked */
		CHECK(mgnt_send(&m, 1) == _SUCCESS);
		CHECK(t.coalesce == coalesce0 + 2 && t.mgnt_sends == sends0 + 1 && m.xmitpriv.tx_drop == 2);

		/* a mesh link protects with its group key elsewhere: not asked either */
		m.mesh = 1;
		CHECK(mgnt_send(&m, 0) == _SUCCESS);
		CHECK(t.coalesce == coalesce0 + 2 && t.mgnt_sends == sends0 + 2);
		m.mesh = 0;

		/* a frame the protection rule sent: to the hal, not dropped */
		t.coalesce_res = RTW_MGMT_PROTECTED;
		CHECK(mgnt_send(&m, 0) == _SUCCESS);
		CHECK(t.coalesce == coalesce0 + 3 && t.mgnt_sends == sends0 + 3 && m.xmitpriv.tx_drop == 2);
		t.coalesce_res = RTW_MGMT_UNPROTECTED;
		CHECK(mgnt_send(&m, 0) == _SUCCESS);
		CHECK(t.coalesce == coalesce0 + 4 && t.mgnt_sends == sends0 + 4 && m.xmitpriv.tx_drop == 2);
	}

	printf("dump_xframe_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
