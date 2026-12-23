// SPDX-License-Identifier: GPL-2.0
/*
 * Test of the USB xmit tasklet: rtl8814au_xmit_tasklet() cut out of the
 * driver's own source file and run against counted stand-ins for what it
 * calls.
 *
 * The tasklet is started for three things: injected frames that collected
 * behind a transfer in flight, injected frames that wait for a management
 * buffer, and data frames in the queues. Its data loop takes a data xmit
 * buffer, asks the queues for a frame and gives the buffer back when there
 * is none. A run that was started for injected frames only, on an interface
 * that has no data frame queued, must not make that round trip, and must not
 * mark the data queues as being drained. And a run that a waker started
 * without a look at the queues must test them under the xmit lock, the lock
 * senders queue under, and give it back before it sends or leaves.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef int32_t s32;
typedef int _irqL;
typedef struct { int held; } _lock;

#define _TRUE	1
#define _FALSE	0
#define CONFIG_USB_TX_AGGREGATION

struct xmit_priv {
	_lock lock;
	u8 xmit_draining;
};

typedef struct {
	struct xmit_priv xmitpriv;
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

/* what the tasklet finds, and what it did */
static struct {
	unsigned int queued;	/* data frames in the queues */
	unsigned int burst;	/* frames one transfer takes */
	bool cannot_tx;
	bool blocked;
	char log[64];		/* F flush, D drain, P queues asked, X data loop pass */
	unsigned int n;
	unsigned int empty_trips;	/* data loop passes that found no frame */
	unsigned int unmarked;		/* data loop passes without the mark set */
	unsigned int mark_writes;
	int depth;			/* the xmit lock: times taken and not given back */
	unsigned int unlocked_tests;	/* queue tests without the xmit lock */
	unsigned int locked_passes;	/* data loop passes with the xmit lock held */
	unsigned int lock_errors;	/* a lock other than this adapter's xmit lock, or given back untaken */
	int rcu_depth;			/* the read section: opened and not closed */
	unsigned int unread_passes;	/* data loop passes outside the read section */
	unsigned int rcu_errors;	/* the read section closed while not open */
} m;

static void logc(char c)
{
	if (m.n < sizeof(m.log) - 1)
		m.log[m.n++] = c;
}

#define WRITE_ONCE(x, v)	do { (x) = (v); m.mark_writes++; } while (0)
#define smp_store_release(p, v)	do { *(p) = (v); m.mark_writes++; } while (0)
#define RTW_INFO(...)		do { } while (0)
#define RTW_CANNOT_TX(a)	((void)(a), m.cannot_tx)
#define rtw_rcu_read_lock()	do { m.rcu_depth++; } while (0)
#define rtw_rcu_read_unlock()	do { if (m.rcu_depth-- <= 0) m.rcu_errors++; } while (0)

static _adapter *m_ad;

static void _enter_critical_bh(_lock *l, _irqL *irql)
{
	(void)irql;
	if (l != &m_ad->xmitpriv.lock)
		m.lock_errors++;
	l->held++;
	m.depth++;
}

static void _exit_critical_bh(_lock *l, _irqL *irql)
{
	(void)irql;
	if (l != &m_ad->xmitpriv.lock || l->held <= 0)
		m.lock_errors++;
	l->held--;
	m.depth--;
}

static void rtl8814au_mgnt_agg_flush(_adapter *padapter)
{
	(void)padapter;
	logc('F');
}

static void rtw_mon_pend_drain(_adapter *padapter)
{
	(void)padapter;
	logc('D');
}

static int rtw_txframes_pending(_adapter *padapter)
{
	(void)padapter;
	logc('P');
	if (m.depth != 1 || padapter->xmitpriv.lock.held != 1)
		m.unlocked_tests++;
	return m.queued > 0;
}

static int rtw_xmit_ac_blocked(_adapter *padapter)
{
	(void)padapter;
	return m.blocked ? _TRUE : _FALSE;
}

/* takes a data xmit buffer; with no frame queued it gives the buffer back and returns _FALSE */
static int rtl8814au_xmitframe_complete(_adapter *padapter, struct xmit_priv *pxmitpriv, void *pxmitbuf)
{
	(void)pxmitbuf;
	logc('X');
	if (m.depth != 0)
		m.locked_passes++;
	if (m.rcu_depth <= 0)
		m.unread_passes++;
	if (pxmitpriv != &padapter->xmitpriv || !pxmitpriv->xmit_draining)
		m.unmarked++;
	if (!m.queued) {
		m.empty_trips++;
		return _FALSE;
	}
	m.queued -= m.queued < m.burst ? m.queued : m.burst;
	return _TRUE;
}

/* declared ahead of its definition, as the driver's header does */
void rtl8814au_xmit_tasklet(unsigned long priv);

#include "tasklet_extract.h"

static void run(_adapter *ad, unsigned int queued, unsigned int burst, bool cannot_tx, bool blocked)
{
	memset(&m, 0, sizeof(m));
	m.queued = queued;
	m.burst = burst;
	m.cannot_tx = cannot_tx;
	m.blocked = blocked;
	memset(ad, 0, sizeof(*ad));
	m_ad = ad;
	rtl8814au_xmit_tasklet((unsigned long)ad);
	/*
	 * The queues are tested under the xmit lock, every time: a run that
	 * a waker started without a look at the queues sees a frame a sender
	 * queued under that lock ahead of the test. The lock is given back
	 * before the data loop, which takes it itself to dequeue, and before
	 * the tasklet leaves on either path.
	 */
	CHECK(strchr(m.log, 'P') != NULL);
	CHECK(m.unlocked_tests == 0);
	CHECK(m.locked_passes == 0);
	CHECK(m.lock_errors == 0);
	CHECK(m.depth == 0 && ad->xmitpriv.lock.held == 0);
	/*
	 * The data loop runs inside one read section (a station entry it
	 * reaches is not given back under it), closed before the tasklet
	 * leaves.
	 */
	CHECK(m.unread_passes == 0);
	CHECK(m.rcu_depth == 0 && m.rcu_errors == 0);
}

int main(void)
{
	_adapter ad;
	unsigned int queued, burst;

	/*
	 * Nothing queued: the run was for injected frames. They are flushed
	 * and drained, the queues are asked, and that is all: no data xmit
	 * buffer is taken to find no frame, and the mark that makes senders
	 * queue behind the tasklet is never set.
	 */
	run(&ad, 0, 1, false, false);
	CHECK(!strncmp(m.log, "FD", 2));
	CHECK(m.empty_trips == 0);
	CHECK(!strchr(m.log, 'X'));
	CHECK(m.mark_writes == 0);
	CHECK(ad.xmitpriv.xmit_draining == 0);

	/* the same with transmission off or blocked: still nothing but the injected frames' part */
	run(&ad, 0, 1, true, false);
	CHECK(!strncmp(m.log, "FD", 2) && !strchr(m.log, 'X') && m.mark_writes == 0);
	run(&ad, 0, 1, false, true);
	CHECK(!strncmp(m.log, "FD", 2) && !strchr(m.log, 'X') && m.mark_writes == 0);

	/*
	 * Frames queued: all of them are sent, each pass of the data loop with
	 * the mark set, and the mark is clear when the run ends. The injected
	 * frames' part comes first, once.
	 */
	for (queued = 1; queued <= 40; queued++)
		for (burst = 1; burst <= 5; burst++) {
			run(&ad, queued, burst, false, false);
			CHECK(!strncmp(m.log, "FD", 2));
			CHECK(strchr(m.log + 1, 'F') == NULL && strchr(m.log + 2, 'D') == NULL);
			CHECK(m.queued == 0);
			CHECK(m.unmarked == 0);
			/* the pass that finds the queues empty ends the loop: one, as before */
			CHECK(m.empty_trips == 1);
			CHECK(ad.xmitpriv.xmit_draining == 0);
		}

	/* frames queued while transmission is off or blocked: they stay, and the mark does not */
	run(&ad, 3, 1, true, false);
	CHECK(!strncmp(m.log, "FD", 2) && !strchr(m.log, 'X'));
	CHECK(m.queued == 3 && ad.xmitpriv.xmit_draining == 0);
	run(&ad, 3, 1, false, true);
	CHECK(!strncmp(m.log, "FD", 2) && !strchr(m.log, 'X'));
	CHECK(m.queued == 3 && ad.xmitpriv.xmit_draining == 0);

	printf("xmit_tasklet_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
