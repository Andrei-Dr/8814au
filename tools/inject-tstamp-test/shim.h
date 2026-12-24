/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Stand-ins for the kernel's socket buffers, just what
 * include/rtw_inject_tstamp.h uses: a reference count, the list pointer, the
 * socket and the shared info's transmit flags. Each stand-in checks how it
 * is called (a stamp on a live frame of a socket, a free of a frame that is
 * on no list) and records what it did, for main.c to check.
 */
#ifndef INJECT_TSTAMP_SHIM_H
#define INJECT_TSTAMP_SHIM_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char u8;

/* include/linux/skbuff.h: the flag a socket's SOF_TIMESTAMPING_TX_SOFTWARE sets on its frames */
#define SKBTX_HW_TSTAMP		(1 << 0)
#define SKBTX_SW_TSTAMP		(1 << 1)
#define SKBTX_IN_PROGRESS	(1 << 2)

struct sock {
	int id;
};

struct skb_shared_info {
	u8 tx_flags;
};

struct sk_buff {
	struct sk_buff *next;
	struct sock *sk;
	int users;
	struct skb_shared_info shinfo;
	/* the test's own */
	int id;
	int stamps;
	bool freed;
};

#define skb_shinfo(skb)	(&(skb)->shinfo)

extern unsigned long checks, failures;

#define CHECK(cond) \
	do { \
		checks++; \
		if (!(cond)) { \
			failures++; \
			fprintf(stderr, "main.c:%d: %s\n", __LINE__, #cond); \
		} \
	} while (0)

/* the order frames were stamped in */
#define MAX_LOG	256
extern int stamp_log[MAX_LOG];
extern int nstamps;

static inline struct sk_buff *skb_get(struct sk_buff *skb)
{
	CHECK(skb->users > 0);
	skb->users++;
	return skb;
}

/* the stamp of a frame its socket asked for one for, on a frame still alive */
static inline void skb_tstamp_tx(struct sk_buff *skb, void *hwtstamps)
{
	CHECK(hwtstamps == NULL);
	CHECK(skb->users > 0 && !skb->freed);
	CHECK(skb->sk != NULL && (skb->shinfo.tx_flags & SKBTX_SW_TSTAMP));
	skb->stamps++;
	if (nstamps < MAX_LOG)
		stamp_log[nstamps] = skb->id;
	nstamps++;
}

/* the last reference puts the frame on a list of its own, through ->next: it must be on no other */
static inline void dev_kfree_skb_any(struct sk_buff *skb)
{
	CHECK(skb->users > 0 && !skb->freed);
	CHECK(skb->next == NULL);
	if (--skb->users == 0)
		skb->freed = true;
}

#endif
