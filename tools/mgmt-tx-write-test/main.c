// SPDX-License-Identifier: GPL-2.0
/*
 * Test of dump_mgntframe_and_wait_write() (core/rtw_mlme_ext.c): what it
 * answers for a management frame it sends once, by what became of the frame's
 * write to the bus. The function, the submit context functions
 * (core/rtw_xmit.c), the statuses (include/rtw_xmit.h), the outcomes
 * (include/rtw_mlme_ext.h) and the lines with which the USB write path and its
 * completion give a context its status (os_dep/linux/usb_ops_linux.c) are cut
 * out of the driver; the bus is a stand-in that runs those lines when the
 * scene says so.
 *
 *  - a write that completed is sent;
 *  - a frame refused before the bus, by the device's state or by the submit,
 *    is not sent: nothing of it went out, so the caller may try it again;
 *  - a write that completed with an error is neither: something of it may
 *    have gone out, so it is not "not sent", and it is not sent either;
 *  - no completion within the bound, a context that ended without a
 *    completion, and every status that is not one of the above are never
 *    "not sent" and never sent.
 * The frame is handed to the bus once in every case.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef int32_t s32;
typedef unsigned long _irqL;
typedef int _lock;

#define _SUCCESS	1
#define _FAIL		0
#define _TRUE		1
#define _FALSE		0

/* the build the module is */
#define PLATFORM_LINUX

#define RTW_INFO(...)	do { } while (0)

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

struct completion {
	int done;
};
#define init_completion(c)	((c)->done = 0)
#define complete(c)		((c)->done++)
#define rtw_get_current_time()	0UL

struct submit_ctx {
	unsigned long submit_time;
	u32 timeout_ms;
	int status;
	struct completion done;
};

struct urb {
	int status;
};

struct xmit_buf {
	struct submit_ctx *sctx;
};

struct xmit_priv {
	_lock lock_sctx;
};

struct xmit_frame {
	struct xmit_buf *pxmitbuf;
};

typedef struct adapter {
	bool stopped;
	struct xmit_priv xmitpriv;
} _adapter;

#define RTW_CANNOT_RUN(a)	((a)->stopped)

static int t_lock_twice;

/* the lock of the submit contexts: never taken while held */
#define _enter_critical(l, i) \
	do { \
		(void)(i); \
		t_lock_twice += *(l); \
		*(l) = 1; \
	} while (0)
#define _exit_critical(l, i) \
	do { \
		(void)(i); \
		*(l) = 0; \
	} while (0)

#include "status_extract.h"
#include "outcome_extract.h"

bool rtw_sctx_chk_waring_status(int status);
void rtw_sctx_init(struct submit_ctx *sctx, int timeout_ms);
void rtw_sctx_done_err(struct submit_ctx **sctx, int status);

#include "sctx_extract.h"
#include "bus_extract.h"

/* what the bus does with the frame while it is handed over */
enum at_xmit {
	X_REFUSED,		/* refused before the write: frame and buffer freed */
	X_DENIED,		/* the device cannot transmit: no submit */
	X_SUBMIT_REFUSED,	/* the submit returned an error */
	X_COMPLETES,		/* the write completes before the hand-over returns */
	X_PENDING,		/* submitted: the rest happens during the wait */
};

/* what happens while the sender waits */
enum at_wait {
	W_NOTHING,	/* no completion within the bound */
	W_COMPLETES,	/* the write completes */
	W_CLEARED,	/* the context is taken off the buffer with no completion */
	W_STATUS,	/* the context is completed with the scene's status */
	W_REUSED,	/* the write completes and the buffer goes to another wait */
};

static struct {
	enum at_xmit x;
	enum at_wait w;
	int urb_status;
	int status;
	_adapter adapter;
	struct xmit_buf buf;
	struct xmit_frame frame;
	struct submit_ctx other;
	int xmits, waits, buf_frees, frame_frees, waits_locked;
} sc;

static s32 rtw_free_xmitbuf(struct xmit_priv *pxmitpriv, struct xmit_buf *pxmitbuf)
{
	sc.buf_frees++;
	if (pxmitbuf->sctx)
		rtw_sctx_done_err(&pxmitbuf->sctx, RTW_SCTX_DONE_BUF_FREE);
	return _SUCCESS;
}

static s32 rtw_free_xmitframe(struct xmit_priv *pxmitpriv, struct xmit_frame *pxmitframe)
{
	sc.frame_frees++;
	return _SUCCESS;
}

static s32 rtw_hal_mgnt_xmit(_adapter *padapter, struct xmit_frame *pmgntframe)
{
	struct xmit_buf *pxmitbuf = pmgntframe->pxmitbuf;
	struct urb urb = { .status = sc.urb_status };

	sc.xmits++;
	switch (sc.x) {
	case X_REFUSED:
		rtw_free_xmitbuf(&padapter->xmitpriv, pxmitbuf);
		rtw_free_xmitframe(&padapter->xmitpriv, pmgntframe);
		return _FAIL;
	case X_DENIED:
		/* the write path frees the buffer it could not write and the frame's sender is not told */
		bus_deny(pxmitbuf);
		rtw_free_xmitbuf(&padapter->xmitpriv, pxmitbuf);
		break;
	case X_SUBMIT_REFUSED:
		bus_submit_refused(pxmitbuf);
		rtw_free_xmitbuf(&padapter->xmitpriv, pxmitbuf);
		break;
	case X_COMPLETES:
		bus_complete(&padapter->xmitpriv, pxmitbuf, &urb);
		break;
	case X_PENDING:
		break;
	}
	return _SUCCESS;
}

static int rtw_sctx_wait(struct submit_ctx *sctx, const char *msg)
{
	struct urb urb = { .status = sc.urb_status };
	struct urb ok = { .status = 0 };

	sc.waits++;
	sc.waits_locked += sc.adapter.xmitpriv.lock_sctx;
	switch (sc.w) {
	case W_NOTHING:
		break;
	case W_COMPLETES:
		bus_complete(&sc.adapter.xmitpriv, &sc.buf, &urb);
		break;
	case W_CLEARED:
		sc.buf.sctx = NULL;
		break;
	case W_STATUS:
		rtw_sctx_done_err(&sc.buf.sctx, sc.status);
		break;
	case W_REUSED:
		bus_complete(&sc.adapter.xmitpriv, &sc.buf, &ok);
		sc.buf.sctx = &sc.other;
		break;
	}
	return sctx->status == RTW_SCTX_DONE_SUCCESS ? _SUCCESS : _FAIL;
}

#include "wait_extract.h"

static void scene(enum at_xmit x, enum at_wait w, int urb_status)
{
	memset(&sc, 0, sizeof(sc));
	sc.x = x;
	sc.w = w;
	sc.urb_status = urb_status;
	sc.frame.pxmitbuf = &sc.buf;
	rtw_sctx_init(&sc.other, 0);
}

static u8 write_wait(enum at_xmit x, enum at_wait w, int urb_status)
{
	u8 o;

	scene(x, w, urb_status);
	o = dump_mgntframe_and_wait_write(&sc.adapter, &sc.frame, 500);
	/* handed to the bus once, whatever became of it */
	CHECK(sc.xmits == 1);
	CHECK(sc.adapter.xmitpriv.lock_sctx == 0);
	CHECK(sc.waits_locked == 0);
	return o;
}

/* the statuses a bulk-out completion ends with when the write did not succeed */
static const int urb_errors[] = { -71, -32, -104, -2, -108, -84, -62, -75, -19, -5 };

static void test_write_wait(void)
{
	unsigned int i;
	int v;
	u8 o;

	/* a write that completed */
	o = write_wait(X_PENDING, W_COMPLETES, 0);
	CHECK(o == RTW_MGNT_TX_SENT);
	CHECK(sc.waits == 1 && sc.buf.sctx == NULL);
	o = write_wait(X_COMPLETES, W_NOTHING, 0);
	CHECK(o == RTW_MGNT_TX_SENT);

	/* refused before the bus, or by the submit: nothing went out */
	o = write_wait(X_REFUSED, W_NOTHING, 0);
	CHECK(o == RTW_MGNT_TX_NOT_SENT);
	CHECK(sc.waits == 0 && sc.buf_frees == 1 && sc.frame_frees == 1);
	o = write_wait(X_DENIED, W_NOTHING, 0);
	CHECK(o == RTW_MGNT_TX_NOT_SENT);
	o = write_wait(X_SUBMIT_REFUSED, W_NOTHING, 0);
	CHECK(o == RTW_MGNT_TX_NOT_SENT);

	/* an interface that cannot run: nothing is handed over */
	scene(X_PENDING, W_NOTHING, 0);
	sc.adapter.stopped = true;
	o = dump_mgntframe_and_wait_write(&sc.adapter, &sc.frame, 500);
	CHECK(o == RTW_MGNT_TX_NOT_SENT);
	CHECK(sc.xmits == 0 && sc.buf_frees == 1 && sc.frame_frees == 1);

	/* a write that completed with an error: not "not sent", and not sent */
	for (i = 0; i < sizeof(urb_errors) / sizeof(urb_errors[0]); i++) {
		o = write_wait(X_PENDING, W_COMPLETES, urb_errors[i]);
		CHECK(o != RTW_MGNT_TX_NOT_SENT);
		CHECK(o != RTW_MGNT_TX_SENT);
		CHECK(o != RTW_MGNT_TX_UNKNOWN);
		CHECK(sc.buf.sctx == NULL);
		o = write_wait(X_COMPLETES, W_NOTHING, urb_errors[i]);
		CHECK(o != RTW_MGNT_TX_NOT_SENT);
		CHECK(o != RTW_MGNT_TX_SENT);
		CHECK(o != RTW_MGNT_TX_UNKNOWN);
	}

	/* no completion within the bound: the wait takes its context back */
	o = write_wait(X_PENDING, W_NOTHING, 0);
	CHECK(o == RTW_MGNT_TX_UNKNOWN);
	CHECK(sc.buf.sctx == NULL);

	/* the context left the buffer with no completion: the write may be on its way */
	o = write_wait(X_PENDING, W_CLEARED, 0);
	CHECK(o == RTW_MGNT_TX_UNKNOWN);

	/* every status that says neither "completed" nor "refused before the write" */
	for (v = RTW_SCTX_DONE_SUCCESS + 1; v < 32; v++) {
		if (v == RTW_SCTX_DONE_TX_DENY || v == RTW_SCTX_DONE_WRITE_PORT_ERR)
			continue;
		scene(X_PENDING, W_STATUS, 0);
		sc.status = v;
		o = dump_mgntframe_and_wait_write(&sc.adapter, &sc.frame, 500);
		CHECK(o != RTW_MGNT_TX_NOT_SENT);
		CHECK(o != RTW_MGNT_TX_SENT);
	}

	/* the buffer of a completed write carries another wait's context: it stays */
	o = write_wait(X_PENDING, W_REUSED, 0);
	CHECK(o == RTW_MGNT_TX_SENT);
	CHECK(sc.buf.sctx == &sc.other);
	CHECK(sc.other.status == RTW_SCTX_SUBMITTED && sc.other.done.done == 0);
}

/*
 * dump_mgntframe_and_wait(), the older wait: it answers whether the write
 * completed within its bound, and takes back only the context it set
 */
static void test_older_wait(void)
{
	s32 r;

	scene(X_PENDING, W_COMPLETES, 0);
	r = dump_mgntframe_and_wait(&sc.adapter, &sc.frame, 100);
	CHECK(r == _SUCCESS);
	CHECK(sc.xmits == 1 && sc.waits == 1 && sc.buf.sctx == NULL);

	/* no completion within the bound: its own context comes off the buffer */
	scene(X_PENDING, W_NOTHING, 0);
	r = dump_mgntframe_and_wait(&sc.adapter, &sc.frame, 100);
	CHECK(r == _FAIL);
	CHECK(sc.buf.sctx == NULL);

	/* refused before the write */
	scene(X_REFUSED, W_NOTHING, 0);
	r = dump_mgntframe_and_wait(&sc.adapter, &sc.frame, 100);
	CHECK(r == _FAIL);
	CHECK(sc.waits == 0 && sc.buf.sctx == NULL);

	/* the buffer of its completed write carries another wait's context: it stays */
	scene(X_PENDING, W_REUSED, 0);
	r = dump_mgntframe_and_wait(&sc.adapter, &sc.frame, 100);
	CHECK(r == _SUCCESS);
	CHECK(sc.buf.sctx == &sc.other);
	CHECK(sc.other.status == RTW_SCTX_SUBMITTED && sc.other.done.done == 0);
	CHECK(sc.adapter.xmitpriv.lock_sctx == 0 && sc.waits_locked == 0);

	/* an interface that cannot run: nothing is handed over */
	scene(X_PENDING, W_NOTHING, 0);
	sc.adapter.stopped = true;
	r = dump_mgntframe_and_wait(&sc.adapter, &sc.frame, 100);
	CHECK(r == _FAIL);
	CHECK(sc.xmits == 0 && sc.buf_frees == 1 && sc.frame_frees == 1);
}

int main(void)
{
	test_write_wait();
	test_older_wait();
	CHECK(t_lock_twice == 0);
	printf("mgmt-tx-write-test: %lu checks, %lu failed\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
