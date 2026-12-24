// SPDX-License-Identifier: GPL-2.0
/*
 * The station table's pool: rtw_alloc_stainfo(), rtw_init_bcmc_stainfo() and
 * the pool's own rtw_sta_entry_get() and rtw_sta_entry_put() cut out of
 * core/rtw_sta_mgt.c (pool_extract.h), on a table of NUM_STA entries set up
 * here as _rtw_init_sta_priv() sets it up, with sta_hash_lock counted.
 *
 * An allocation from a table with no free entry fails, and lets go of the
 * lock as often as it took it. The broadcast station's entry is taken once,
 * by the first allocation of the table, and a later rtw_init_bcmc_stainfo()
 * starts it over in place: it asks the pool for nothing, so a full table
 * cannot refuse it, and the pool keeps no entry for it.
 */
#include <stdbool.h>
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

/* the driver's own duplicate record, as the entry's receive state holds it */
#include "rtw_rx_trust.h"

struct recv_reorder_ctrl {
	_adapter *padapter;
	u8 tid, enable, ampdu_size;
	u16 indicate_seq;
	u8 started;
	u16 plain_seq, trusted_seq, bar_reach;
	u16 wend_b;
	u8 wsize_b;
	_queue pending_recvframe_queue;
	unsigned long rec_abba_rsp_ack;
};

#define TID_NUM 16

typedef unsigned long systime;
#define rtw_time_after(a, b) ((long)((b) - (a)) < 0)
#define _rtw_memcmp(a, b, n) (memcmp((a), (b), (n)) == 0)

struct sta_info {
	_list list, hash_list, retire_list;
	u32 session;
	/* when the entry was handed out: the allocation writes it, the pool reads nothing of it */
	unsigned long first_seen, asoc_seen;
	/* the record of a slot kept for a station: the pool reads it, nothing here sets it */
	u8 owed;
	u8 owed_to[ETH_ALEN];
	systime owed_until;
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
			struct rtw_rx_dup tid_rxseq[16];
		} rxcache;
		struct rtw_rx_dup bmc_tid_rxseq[16];
		struct rtw_rx_dup nonqos_rxseq;
		struct rtw_rx_dup nonqos_bmc_rxseq;
	} sta_recvpriv;
	struct recv_reorder_ctrl recvreorder_ctrl[TID_NUM];
	u16 RxMgmtFrameSeqNum;
	u8 tx_q_enable;
	_queue tx_queue;
	struct {
		struct tx_servq {
			int qcnt;
		} be_q;
	} sta_xmitpriv;
};

typedef u8 NDIS_802_11_MAC_ADDRESS[ETH_ALEN];

struct sta_priv {
	_adapter *padapter;
	_queue free_sta_queue;
	int sta_hash_lock;
	_list sta_hash[NUM_STA];
	_list sta_retired, sta_ripe;
	int asoc_sta_count;
	u32 session_last;
	u64 tx_pn_floor;
	struct sta_info *bcmc_entry;
};

struct adapter {
	struct sta_priv stapriv;
	int mlmepriv;
	struct sta_info entries[NUM_STA];
};

/* what the allocation calls besides the pool: none of it touches the pool */
#define _rtw_init_stainfo(psta) ((void)(psta))
#define rtw_get_current_time() 0UL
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

/* the group entry started over in place: counted, the restart itself is the station table's own test's */
static int bcmc_restarts;
static struct sta_info *bcmc_restarted;

static void rtw_bcmc_sta_restart(_adapter *padapter, struct sta_info *psta)
{
	(void)padapter;
	bcmc_restarts++;
	bcmc_restarted = psta;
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
u32 rtw_init_bcmc_stainfo(_adapter *padapter);

#include "pool_extract.h"

/* a station leaves the table: out of its hash list, then back into the pool, as rtw_free_stainfo() does */
static void sta_free(struct sta_priv *s, struct sta_info *psta)
{
	rtw_list_delete(&psta->hash_list);
	s->asoc_sta_count--;
	rtw_sta_entry_put(s, psta);
}

/* the table as _rtw_init_sta_priv() leaves it: every entry free, no station hashed */
static void table_init(_adapter *a)
{
	struct sta_priv *s = &a->stapriv;
	int i;

	memset(a, 0, sizeof(*a));
	s->padapter = a;
	_rtw_init_listhead(&s->free_sta_queue.queue);
	_rtw_init_listhead(&s->sta_retired);
	_rtw_init_listhead(&s->sta_ripe);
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

static int lock_ok(const _adapter *a)
{
	return a->stapriv.sta_hash_lock == 0 && bad_unlocks == 0;
}

/* other stations taken until the table gives no more: how many it gave */
static int take_all(_adapter *a, struct sta_info **got, int from)
{
	u8 addr[ETH_ALEN];
	int n = 0;

	for (;;) {
		struct sta_info *psta;

		sta_addr(addr, from + n);
		psta = rtw_alloc_stainfo(&a->stapriv, addr);
		if (!psta || n == NUM_STA)
			return n;
		got[n++] = psta;
	}
}

/*
 * As the init takes it, the broadcast station first; then the whole table,
 * then one more: that one fails, and the lock is let go once per hold. The
 * broadcast station again, in the full table, is its entry started over.
 */
static void test_empty_table(void)
{
	static _adapter a;
	struct sta_info *got[NUM_STA + 1];
	int n;

	table_init(&a);
	bad_unlocks = 0;
	CHECK(rtw_init_bcmc_stainfo(&a) == _SUCCESS, "no broadcast station in an empty table");
	n = take_all(&a, got, 0);
	CHECK(n == NUM_STA - 1, "a table of %d entries with the broadcast station gave %d other stations", NUM_STA, n);
	CHECK(lock_ok(&a), "a table taken whole, and once more: lock count %d, %lu releases of sta_hash_lock not held",
	      a.stapriv.sta_hash_lock, bad_unlocks);
	bcmc_restarts = 0;
	CHECK(rtw_init_bcmc_stainfo(&a) == _SUCCESS && bcmc_restarts == 1 && bcmc_restarted == a.stapriv.bcmc_entry,
	      "the broadcast station again, in a full table: not started over in place (%d restarts)", bcmc_restarts);
	CHECK(lock_ok(&a), "a broadcast station from a full table: lock count %d, %lu releases not held",
	      a.stapriv.sta_hash_lock, bad_unlocks);
}

/*
 * The broadcast station's entry is taken once and kept: the pool keeps no
 * entry for it (other stations ahead of it take the whole table, and then it
 * finds none), and once it is there, other stations take every other entry,
 * the last one included, and its next rtw_init_bcmc_stainfo() starts the same
 * entry over, with no entry taken from the pool or given back to it.
 */
static void test_bcmc_once(void)
{
	static _adapter a;
	struct sta_info *got[NUM_STA + 1], *bcmc;
	u8 addr[ETH_ALEN];
	int n;

	table_init(&a);
	bad_unlocks = 0;
	n = take_all(&a, got, 0);
	CHECK(n == NUM_STA, "with no broadcast station in the table, other stations took %d of its %d entries", n, NUM_STA);
	CHECK(rtw_init_bcmc_stainfo(&a) == _FAIL && a.stapriv.bcmc_entry == NULL,
	      "a broadcast station from a table the others took whole");

	table_init(&a);
	bad_unlocks = 0;
	CHECK(rtw_init_bcmc_stainfo(&a) == _SUCCESS, "no broadcast station in an empty table");
	bcmc = a.stapriv.bcmc_entry;
	CHECK(bcmc && bcmc->cmn.mac_addr[0] == 0xff, "the broadcast station's entry is not on record");
	n = take_all(&a, got, 0);
	CHECK(n == NUM_STA - 1, "with the broadcast station in the table, other stations took %d of the other %d entries", n, NUM_STA - 1);
	if (n > 0)
		sta_free(&a.stapriv, got[0]);
	bcmc_restarts = 0;
	CHECK(rtw_init_bcmc_stainfo(&a) == _SUCCESS && bcmc_restarts == 1 && a.stapriv.bcmc_entry == bcmc && bcmc_restarted == bcmc,
	      "the broadcast station again: not its entry started over in place (%d restarts)", bcmc_restarts);
	sta_addr(addr, 100);
	CHECK(rtw_alloc_stainfo(&a.stapriv, addr) != NULL, "the broadcast station started over, and it took the free entry");

	/* were its entry given back, the table forgets it, and the next init takes one from the pool */
	sta_free(&a.stapriv, bcmc);
	CHECK(a.stapriv.bcmc_entry == NULL, "the broadcast station's entry went back, and it is still on record");
	bcmc_restarts = 0;
	CHECK(rtw_init_bcmc_stainfo(&a) == _SUCCESS && bcmc_restarts == 0 && a.stapriv.bcmc_entry == bcmc,
	      "the broadcast station's entry went back: the next init did not take it from the pool (%d restarts)", bcmc_restarts);
	CHECK(lock_ok(&a), "lock count %d, %lu releases of sta_hash_lock not held", a.stapriv.sta_hash_lock, bad_unlocks);
}

int main(void)
{
	test_empty_table();
	test_bcmc_once();

	printf("sta-pool-test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
