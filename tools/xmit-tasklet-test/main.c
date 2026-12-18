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
 * mark the data queues as being drained.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;

#define _TRUE	1
#define _FALSE	0
#define CONFIG_USB_TX_AGGREGATION

struct xmit_priv {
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
	rtl8814au_xmit_tasklet((unsigned long)ad);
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
