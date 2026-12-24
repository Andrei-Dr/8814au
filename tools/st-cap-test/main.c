// SPDX-License-Identifier: GPL-2.0
/*
 * How many TCP session trackers a station holds: session_tracker_cmd_hdl()
 * from ../../core/rtw_cmd.c and the tracker types from ../../include/sta_info.h,
 * compiled as they are (st_cap_types.h, st_cap_hdl.h), over a model of the
 * queue, its lock and the allocator.
 *
 * With Wi-Fi Display, every TCP SYN-ACK to or from the RTSP ports of a P2P
 * group's station queues an ADD for its address/port tuple, and the handler
 * keeps a tracker for each tuple it has not seen. Established trackers do not
 * expire and go away only on a FIN with the exact tuple, so without a bound a
 * peer grows kernel memory, and the walk under the queue's lock, by one
 * tracker per tuple it sends. At the cap an unseen tuple takes the oldest
 * tracker of that station (the head of its queue: new trackers go in at the
 * tail), so the count stays at the cap, nothing more is allocated, and the
 * newest session is always tracked.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long systime;
typedef unsigned long _irqL;
typedef struct { int held; } _lock;
typedef struct list_head { struct list_head *next, *prev; } _list;
typedef struct { _list queue; _lock lock; } _queue;
typedef struct adapter { int unused; } _adapter;

/* the number of trackers one station may hold, as this test wants it */
#define WANT_CAP 4

#define _TRUE 1
#define _FALSE 0
#define BIT0 0x01
#define BIT1 0x02
#define BIT2 0x04
#define _FW_LINKED 0x00000001

#define DBG_SESSION_TRACKER 0
#define RTW_INFO(...) ((void)0)

static unsigned long t_checks, t_failures;
#define CHECK(c) do { t_checks++; if (!(c)) { t_failures++; printf("FAIL %s:%d: %s\n", __func__, __LINE__, #c); } } while (0)

/* the lock: never taken twice, and every change of a queue is made under it */
static int locks_held;
static void _enter_critical_bh(_lock *l, _irqL *irq)
{
	CHECK(!l->held);
	l->held = 1;
	locks_held++;
}
static void _exit_critical_bh(_lock *l, _irqL *irq)
{
	CHECK(l->held);
	l->held = 0;
	locks_held--;
}

#define LIST_CONTAINOR(ptr, type, member) ((type *)((char *)(ptr) - offsetof(type, member)))
static _list *get_next(_list *l) { return l->next; }
static int rtw_end_of_queue_search(_list *head, _list *plist) { return head == plist; }
static void _rtw_init_listhead(_list *l) { l->next = l->prev = l; }
static void rtw_list_delete(_list *l)
{
	CHECK(locks_held == 1);
	l->prev->next = l->next;
	l->next->prev = l->prev;
	_rtw_init_listhead(l);
}
static void rtw_list_insert_tail(_list *l, _list *head)
{
	CHECK(locks_held == 1);
	l->prev = head->prev;
	l->next = head;
	head->prev->next = l;
	head->prev = l;
}

/* the allocator: how many allocations, how many are live */
static unsigned long allocs, live;
static void *rtw_zmalloc(size_t n)
{
	allocs++;
	live++;
	return calloc(1, n);
}
static void rtw_mfree(u8 *p, size_t n)
{
	live--;
	free(p);
}

static systime now = 1000;
static systime rtw_get_current_time(void) { return now; }

#include "st_cap_types.h"

struct sta_info {
	u32 state;
	u32 session;
	struct st_ctl_t st_ctl;
};

/*
 * rtw_sta_cmd_due() (core/rtw_cmd.c), as this model has it: the station
 * still holds the session the command was made for. The model's station
 * is always hashed; a session that moved on is a station that left, or an
 * entry handed out again.
 */
static unsigned long due_calls;
static bool rtw_sta_cmd_due(struct sta_info *psta, u32 session)
{
	due_calls++;
	return psta && psta->session == session && (session & 1);
}

static unsigned long chk_calls;
static void session_tracker_chk_for_sta(_adapter *adapter, struct sta_info *sta) { chk_calls++; }
static void session_tracker_chk_for_adapter(_adapter *adapter) { chk_calls++; }

#include "st_cap_hdl.h"

/* the model: one station, one adapter; a tuple is told apart by its remote port */
static _adapter adapter;
static struct sta_info sta;
/* the session the next command is made for: the station's own, unless a case says otherwise */
static u32 cmd_session;

#define LOCAL_NADDR 0x0101a8c0u
#define LOCAL_PORT 0x441cu
#define REMOTE_NADDR 0x0201a8c0u

static void cmd4(u8 c, u32 local_naddr, u16 local_port, u32 remote_naddr, u16 remote_port)
{
	struct st_cmd_parm parm = {
		.cmd = c, .sta = &sta, .session = cmd_session,
		.local_naddr = local_naddr, .local_port = local_port,
		.remote_naddr = remote_naddr, .remote_port = remote_port,
	};

	session_tracker_cmd_hdl(&adapter, &parm);
	CHECK(locks_held == 0);
}
#define cmd(c, p) cmd4(c, LOCAL_NADDR, LOCAL_PORT, REMOTE_NADDR, p)
#define add(p) cmd(ST_CMD_ADD, p)
#define del(p) cmd(ST_CMD_DEL, p)

static unsigned count(void)
{
	_list *l;
	unsigned n = 0;

	for (l = sta.st_ctl.tracker_q.queue.next; l != &sta.st_ctl.tracker_q.queue; l = l->next)
		n++;
	return n;
}

/* the k-th tracker of the queue, from its head */
static struct session_tracker *nth(unsigned k)
{
	_list *l = sta.st_ctl.tracker_q.queue.next;

	while (k-- && l != &sta.st_ctl.tracker_q.queue)
		l = l->next;
	return l == &sta.st_ctl.tracker_q.queue ? NULL : LIST_CONTAINOR(l, struct session_tracker, list);
}

/* the queue holds these remote ports, head first, and each tracker the rest of the tuple */
static int holds(const u16 *ports, unsigned n)
{
	unsigned i;

	if (count() != n)
		return 0;
	for (i = 0; i < n; i++) {
		struct session_tracker *st = nth(i);

		if (st->remote_port != ports[i] || st->local_port != LOCAL_PORT
		    || st->local_naddr != LOCAL_NADDR || st->remote_naddr != REMOTE_NADDR)
			return 0;
	}
	return 1;
}

static void start(void)
{
	_list *l = sta.st_ctl.tracker_q.queue.next;

	if (l) {
		while (l != &sta.st_ctl.tracker_q.queue) {
			_list *next = l->next;

			free(LIST_CONTAINOR(l, struct session_tracker, list));
			l = next;
		}
	}
	_rtw_init_listhead(&sta.st_ctl.tracker_q.queue);
	sta.st_ctl.tracker_q.lock.held = 0;
	sta.state = _FW_LINKED;
	sta.session = 5;
	cmd_session = sta.session;
	allocs = live = 0;
	now = 1000;
}

/* as the periodic check does to a tracker it sees: established */
static void establish_all(void)
{
	unsigned i;

	for (i = 0; i < count(); i++)
		nth(i)->status = ST_STATUS_ESTABLISH;
}

/* below the cap each unseen tuple gets a tracker of its own, at the tail, as before */
static void test_below_cap(void)
{
	const u16 want[WANT_CAP] = { 1, 2, 3, 4 };
	unsigned i;

	start();
	for (i = 0; i < WANT_CAP; i++) {
		now = 1000 + i;
		add(want[i]);
		CHECK(count() == i + 1);
		CHECK(allocs == i + 1);
		CHECK(nth(i)->status == ST_STATUS_CHECK);
		CHECK(nth(i)->set_time == 1000 + i);
	}
	CHECK(holds(want, WANT_CAP));
	CHECK(live == WANT_CAP);
}

/* at the cap an unseen tuple takes the oldest tracker: the same node, nothing allocated */
static void test_at_cap_takes_the_oldest(void)
{
	const u16 fill[WANT_CAP] = { 1, 2, 3, 4 };
	const u16 after1[WANT_CAP] = { 2, 3, 4, 9 };
	const u16 after2[WANT_CAP] = { 3, 4, 9, 10 };
	struct session_tracker *oldest;
	unsigned i;

	start();
	for (i = 0; i < WANT_CAP; i++) {
		now = 1000 + i;
		add(fill[i]);
	}
	establish_all();
	oldest = nth(0);

	now = 5000;
	add(9);
	CHECK(count() == WANT_CAP);
	CHECK(allocs == WANT_CAP);
	CHECK(live == WANT_CAP);
	CHECK(holds(after1, WANT_CAP));
	/* the oldest node, at the tail now, starts as a new tracker */
	CHECK(nth(WANT_CAP - 1) == oldest);
	CHECK(oldest->status == ST_STATUS_CHECK);
	CHECK(oldest->set_time == 5000);
	/* the others are as they were */
	CHECK(nth(0)->status == ST_STATUS_ESTABLISH && nth(0)->set_time == 1001);

	/* the next unseen tuple takes the next oldest, not the one just taken */
	now = 6000;
	add(10);
	CHECK(holds(after2, WANT_CAP));
	CHECK(allocs == WANT_CAP);
	CHECK(nth(WANT_CAP - 2)->set_time == 5000);
	CHECK(nth(WANT_CAP - 1)->set_time == 6000);
}

/* at the cap a tuple it holds changes nothing: no order, status, time or allocation */
static void test_seen_at_cap(void)
{
	const u16 fill[WANT_CAP] = { 1, 2, 3, 4 };
	struct session_tracker *was[WANT_CAP];
	unsigned i;

	start();
	for (i = 0; i < WANT_CAP; i++) {
		now = 1000 + i;
		add(fill[i]);
	}
	establish_all();
	for (i = 0; i < WANT_CAP; i++)
		was[i] = nth(i);

	now = 7000;
	add(1);
	add(3);
	CHECK(holds(fill, WANT_CAP));
	CHECK(allocs == WANT_CAP);
	for (i = 0; i < WANT_CAP; i++) {
		CHECK(nth(i) == was[i]);
		CHECK(nth(i)->status == ST_STATUS_ESTABLISH);
		CHECK(nth(i)->set_time == 1000 + i);
	}
}

/* a flood of tuples: the count, the live trackers and the allocations stop at the cap */
static void test_flood(void)
{
	const u16 newest[WANT_CAP] = { 997, 998, 999, 1000 };
	unsigned most = 0;
	u16 p;

	start();
	for (p = 1; p <= 1000; p++) {
		now = 1000 + p;
		add(p);
		if (count() > most)
			most = count();
	}
	CHECK(most == WANT_CAP);
	CHECK(count() == WANT_CAP);
	CHECK(live == WANT_CAP);
	CHECK(allocs == WANT_CAP);
	CHECK(holds(newest, WANT_CAP));
}

/* a FIN under the cap frees its tracker, and the next unseen tuple allocates again */
static void test_del_then_add(void)
{
	const u16 fill[WANT_CAP] = { 1, 2, 3, 4 };
	const u16 after[WANT_CAP] = { 1, 3, 4, 5 };
	unsigned i;

	start();
	for (i = 0; i < WANT_CAP; i++)
		add(fill[i]);
	del(2);
	CHECK(count() == WANT_CAP - 1);
	CHECK(live == WANT_CAP - 1);
	add(5);
	CHECK(allocs == WANT_CAP + 1);
	CHECK(live == WANT_CAP);
	CHECK(holds(after, WANT_CAP));
	/* a FIN for a tuple it does not hold changes nothing */
	del(77);
	CHECK(holds(after, WANT_CAP));
}

/* the taken tracker holds the whole new tuple: every field the mode report and a FIN read */
static void test_take_rewrites_the_tuple(void)
{
	const u16 fill[WANT_CAP] = { 1, 2, 3, 4 };
	struct session_tracker *oldest, *st;
	unsigned i;

	start();
	for (i = 0; i < WANT_CAP; i++)
		add(fill[i]);
	oldest = nth(0);

	cmd4(ST_CMD_ADD, 0x0301a8c0u, 0x1f90u, 0x0401a8c0u, 0x2a2au);
	CHECK(count() == WANT_CAP);
	st = nth(WANT_CAP - 1);
	CHECK(st == oldest);
	CHECK(st->local_naddr == 0x0301a8c0u);
	CHECK(st->local_port == 0x1f90u);
	CHECK(st->remote_naddr == 0x0401a8c0u);
	CHECK(st->remote_port == 0x2a2au);

	/* and a FIN with that tuple frees it */
	cmd4(ST_CMD_DEL, 0x0301a8c0u, 0x1f90u, 0x0401a8c0u, 0x2a2au);
	CHECK(count() == WANT_CAP - 1);
	CHECK(live == WANT_CAP - 1);
}

/*
 * A command made for a session that is over (the station left, its entry
 * was handed out again, the same address or another): neither an ADD nor
 * a DEL touches the entry's trackers.
 */
static void test_stale_session(void)
{
	const u16 fill[2] = { 1, 2 };
	unsigned long before;

	start();
	add(1);
	add(2);
	CHECK(count() == 2);
	before = due_calls;
	cmd_session = sta.session - 2;
	add(3);
	CHECK(count() == 2);
	CHECK(allocs == 2);
	CHECK(holds(fill, 2));
	del(1);
	CHECK(count() == 2);
	CHECK(live == 2);
	CHECK(holds(fill, 2));
	CHECK(due_calls == before + 2);
	cmd_session = sta.session;
	add(3);
	CHECK(count() == 3);
}

/* a station that is not linked: nothing is tracked, as before */
static void test_not_linked(void)
{
	start();
	sta.state = 0;
	add(1);
	CHECK(count() == 0);
	CHECK(allocs == 0);
}

int main(void)
{
	test_below_cap();
	test_at_cap_takes_the_oldest();
	test_seen_at_cap();
	test_flood();
	test_del_then_add();
	test_take_rewrites_the_tuple();
	test_not_linked();
	test_stale_session();
	start();

	printf("st-cap-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
