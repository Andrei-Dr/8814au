// SPDX-License-Identifier: GPL-2.0
/*
 * The station table's pool: rtw_alloc_stainfo() cut out of
 * core/rtw_sta_mgt.c (pool_extract.h), on a table of NUM_STA entries set up
 * here as _rtw_init_sta_priv() sets it up, with sta_hash_lock counted.
 *
 * An allocation from a table with no free entry fails, and lets go of the
 * lock as often as it took it.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef uint64_t u64;
typedef int _irqL;

#define _SUCCESS 1
#define _FAIL 0
#define _TRUE 1
#define _FALSE 0
#define ETH_ALEN 6
#define NUM_STA 4
#define RX_AMPDU_SIZE_INVALID 0xff
#define RTW_RECV_ACK_OR_TIMEOUT 0

static unsigned long t_checks, t_failures;

#define CHECK(cond, ...) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			printf("FAIL: "); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} while (0)

typedef struct list_head {
	struct list_head *next, *prev;
} _list;

typedef struct {
	_list queue;
	int lock;
} _queue;

static void _rtw_init_listhead(_list *l)
{
	l->next = l->prev = l;
}

static void rtw_list_insert_tail(_list *n, _list *head)
{
	n->prev = head->prev;
	n->next = head;
	head->prev->next = n;
	head->prev = n;
}

static void rtw_list_delete(_list *l)
{
	l->prev->next = l->next;
	l->next->prev = l->prev;
	_rtw_init_listhead(l);
}

#define get_next(l) ((l)->next)
#define get_list_head(q) (&(q)->queue)
#define _rtw_queue_empty(q) ((q)->queue.next == &(q)->queue)
#define LIST_CONTAINOR(p, type, member) ((type *)((char *)(p) - offsetof(type, member)))

/* sta_hash_lock: taken and let go, counted; a release of a lock not held counts as an error */
static unsigned long bad_unlocks;

static void t_lock(int *l, int d)
{
	if (d < 0 && *l <= 0) {
		bad_unlocks++;
		return;
	}
	*l += d;
}

#define _enter_critical_bh(l, irq) ((void)(irq), t_lock((l), 1))
#define _exit_critical_bh(l, irq) ((void)(irq), t_lock((l), -1))

typedef struct adapter _adapter;

struct recv_reorder_ctrl {
	_adapter *padapter;
	u8 tid, enable, ampdu_size;
	u16 indicate_seq, wend_b, wsize_b;
	_queue pending_recvframe_queue;
	unsigned long rec_abba_rsp_ack;
};

struct sta_info {
	_list list, hash_list;
	u32 session;
	struct {
		u64 val;
	} dot11txpn;
	_adapter *padapter;
	struct {
		u8 mac_addr[ETH_ALEN];
		struct {
			s8 rssi, rssi_cck, rssi_ofdm;
		} rssi_stat;
	} cmn;
	struct {
		struct {
			u16 tid_rxseq[16];
		} rxcache;
		u16 bmc_tid_rxseq[16];
	} sta_recvpriv;
	struct recv_reorder_ctrl recvreorder_ctrl[16];
	u16 RxMgmtFrameSeqNum;
	u8 tx_q_enable;
	_queue tx_queue;
};

struct sta_priv {
	_adapter *padapter;
	_queue free_sta_queue;
	int sta_hash_lock;
	_list sta_hash[NUM_STA];
	int asoc_sta_count;
	u32 session_last;
	u64 tx_pn_floor;
};

struct adapter {
	struct sta_priv stapriv;
	int mlmepriv;
	struct sta_info entries[NUM_STA];
};

/* what the allocation calls besides the pool: none of it touches the pool */
#define _rtw_init_stainfo(psta) ((void)(psta))
#define WRITE_ONCE(x, v) ((x) = (v))
#define _rtw_memcpy memcpy
#define rtw_clear_bit(bit, p) ((void)(p))
#define rtw_sta_stats_reset(a, psta) ((void)(psta))
#define rtw_alloc_macid(a, psta) ((void)(psta))
#define rtw_mi_update_iface_status(m, state) ((void)(m))

static u32 rtw_sta_session_issue(u32 *last)
{
	return ++*last;
}

/* as include/sta_info.h */
static u32 wifi_mac_hash(const u8 *mac)
{
	u32 x;

	x = mac[0];
	x = (x << 2) ^ mac[1];
	x = (x << 2) ^ mac[2];
	x = (x << 2) ^ mac[3];
	x = (x << 2) ^ mac[4];
	x = (x << 2) ^ mac[5];

	x ^= x >> 8;
	x = x & (NUM_STA - 1);

	return x;
}

struct sta_info *rtw_alloc_stainfo(struct sta_priv *pstapriv, const u8 *hwaddr);

#include "pool_extract.h"

/* the table as _rtw_init_sta_priv() leaves it: every entry free, no station hashed */
static void table_init(_adapter *a)
{
	struct sta_priv *s = &a->stapriv;
	int i;

	memset(a, 0, sizeof(*a));
	s->padapter = a;
	_rtw_init_listhead(&s->free_sta_queue.queue);
	for (i = 0; i < NUM_STA; i++) {
		_rtw_init_listhead(&s->sta_hash[i]);
		rtw_list_insert_tail(&a->entries[i].list, get_list_head(&s->free_sta_queue));
	}
}

static void sta_addr(u8 *addr, int n)
{
	static const u8 base[ETH_ALEN] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x00 };

	memcpy(addr, base, ETH_ALEN);
	addr[5] = (u8)n;
}

/* the whole table taken, then one more: that one fails, and the lock is let go once per hold */
static void test_empty_table(void)
{
	static _adapter a;
	u8 addr[ETH_ALEN];
	int i, got = 0;

	table_init(&a);
	bad_unlocks = 0;
	for (i = 0; i < NUM_STA; i++) {
		sta_addr(addr, i);
		got += rtw_alloc_stainfo(&a.stapriv, addr) != NULL;
	}
	CHECK(got == NUM_STA, "a table of %d entries gave %d stations", NUM_STA, got);
	CHECK(a.stapriv.sta_hash_lock == 0 && bad_unlocks == 0, "a full allocation: lock count %d, %lu releases not held",
	      a.stapriv.sta_hash_lock, bad_unlocks);

	sta_addr(addr, NUM_STA);
	CHECK(rtw_alloc_stainfo(&a.stapriv, addr) == NULL, "an allocation from an empty table succeeds");
	CHECK(a.stapriv.sta_hash_lock == 0 && bad_unlocks == 0,
	      "an allocation from an empty table: lock count %d, %lu releases of sta_hash_lock not held",
	      a.stapriv.sta_hash_lock, bad_unlocks);
}

int main(void)
{
	test_empty_table();

	printf("sta-pool-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
