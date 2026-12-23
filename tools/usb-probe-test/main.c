// SPDX-License-Identifier: GPL-2.0
/*
 * Tests of rtw_usb_ep_layout_ok() and of the pipes the probe stores:
 * endpoint lists walked the way usb_dvobj_init() walks them (its bound on
 * the three arrays, then the stores, the first bulk-in in RtInPipe[0]),
 * the adapter's own list and one permuted order first, then every input
 * combination of the helper against the rule the header states.
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "rtw_usb_ep_layout.h"

/* the probe's arrays (include/drv_types.h): ep_num[], RtInPipe[], RtOutPipe[] */
#define EP_ROOM		6
#define IN_ROOM		2
#define OUT_ROOM	4

enum ep_type { BULK_IN, INT_IN, BULK_OUT, ISO_IN };

struct ep {
	enum ep_type type;
	unsigned char num;
};

struct pipes {
	bool driven;
	int in, out;
	unsigned char in_pipe[IN_ROOM], out_pipe[OUT_ROOM];
};

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

/* the probe: the bound, the stores, the layout test */
static struct pipes probe(const struct ep *eps, int n)
{
	struct pipes p;
	bool bulk_in = false;
	int i;

	memset(&p, 0, sizeof(p));
	for (i = 0; i < n; i++) {
		bool is_in = eps[i].type == BULK_IN || eps[i].type == INT_IN;
		bool is_out = eps[i].type == BULK_OUT;

		if (i >= EP_ROOM || (is_in && p.in >= IN_ROOM) || (is_out && p.out >= OUT_ROOM))
			return p;
		if (eps[i].type == BULK_IN) {
			if (!bulk_in) {
				p.in_pipe[p.in] = p.in_pipe[0];
				p.in_pipe[0] = eps[i].num;
				bulk_in = true;
			} else {
				p.in_pipe[p.in] = eps[i].num;
			}
			p.in++;
		} else if (eps[i].type == INT_IN) {
			p.in_pipe[p.in++] = eps[i].num;
		} else if (eps[i].type == BULK_OUT) {
			p.out_pipe[p.out++] = eps[i].num;
		}
	}
	p.driven = rtw_usb_ep_layout_ok(bulk_in, p.in, p.out, OUT_ROOM);
	return p;
}

/* the stores of v1.2.1: in the order the device lists them */
static struct pipes stores_v121(const struct ep *eps, int n)
{
	struct pipes p;
	int i;

	memset(&p, 0, sizeof(p));
	for (i = 0; i < n; i++) {
		if (eps[i].type == BULK_IN || eps[i].type == INT_IN)
			p.in_pipe[p.in++] = eps[i].num;
		else if (eps[i].type == BULK_OUT)
			p.out_pipe[p.out++] = eps[i].num;
	}
	return p;
}

static bool same_pipes(const struct pipes *a, const struct pipes *b)
{
	return a->in == b->in && a->out == b->out &&
	       !memcmp(a->in_pipe, b->in_pipe, sizeof(a->in_pipe)) &&
	       !memcmp(a->out_pipe, b->out_pipe, sizeof(a->out_pipe));
}

#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))
#define DRIVEN(...) probe((const struct ep[]){ __VA_ARGS__ }, \
			  N(((const struct ep[]){ __VA_ARGS__ }))).driven

int main(void)
{
	/* the adapter at high speed, in the order it lists them */
	static const struct ep captured[] = {
		{ BULK_IN, 1 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }, { BULK_OUT, 4 }, { INT_IN, 5 },
	};
	/* the same endpoints, the interrupt-in listed first and the bulk-in in the middle */
	static const struct ep permuted[] = {
		{ INT_IN, 5 }, { BULK_OUT, 2 }, { BULK_IN, 1 }, { BULK_OUT, 3 }, { BULK_OUT, 4 },
	};
	struct pipes c = probe(captured, N(captured));
	struct pipes p = probe(permuted, N(permuted));
	struct pipes old = stores_v121(captured, N(captured));
	int bulk, in, out;

	CHECK(c.driven);
	CHECK(c.in == 2 && c.in_pipe[0] == 1 && c.in_pipe[1] == 5);
	CHECK(c.out == 3 && c.out_pipe[0] == 2 && c.out_pipe[1] == 3 && c.out_pipe[2] == 4);
	/* the captured order stores what v1.2.1 stored, byte for byte */
	CHECK(same_pipes(&c, &old));
	/* the permuted order stores the same pipes: receive's is the bulk-in */
	CHECK(p.driven);
	CHECK(same_pipes(&p, &c));

	/* the layouts the out-pipe mapping serves, in any order of the in-endpoints */
	CHECK(DRIVEN({ BULK_IN, 1 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }, { BULK_OUT, 4 }, { BULK_OUT, 6 }, { INT_IN, 5 }));
	CHECK(DRIVEN({ BULK_IN, 1 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }, { INT_IN, 5 }));
	CHECK(DRIVEN({ INT_IN, 5 }, { BULK_IN, 1 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }));
	CHECK(DRIVEN({ BULK_IN, 1 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }));
	CHECK(DRIVEN({ BULK_IN, 1 }, { BULK_OUT, 2 }));
	CHECK(DRIVEN({ BULK_IN, 1 }, { BULK_IN, 7 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }, { BULK_OUT, 4 }));
	/* an endpoint the probe does not store changes nothing */
	CHECK(DRIVEN({ BULK_IN, 1 }, { ISO_IN, 6 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }, { BULK_OUT, 4 }, { INT_IN, 5 }));

	/* no bulk-in: receive would submit bulk transfers on the interrupt endpoint */
	CHECK(!DRIVEN({ INT_IN, 5 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }, { BULK_OUT, 4 }));
	CHECK(!DRIVEN({ INT_IN, 5 }, { INT_IN, 6 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }));
	/* no in-endpoint: receive would submit on endpoint 0 */
	CHECK(!DRIVEN({ BULK_OUT, 2 }, { BULK_OUT, 3 }, { BULK_OUT, 4 }));
	/* no endpoint */
	CHECK(!probe(NULL, 0).driven);
	/* zero bulk-outs: the mapping refuses, every queue is on endpoint 0 */
	CHECK(!DRIVEN({ BULK_IN, 1 }, { INT_IN, 5 }));
	CHECK(!DRIVEN({ BULK_IN, 1 }));
	/* one bulk-out beside two in-endpoints: the mapping refuses */
	CHECK(!DRIVEN({ BULK_IN, 1 }, { BULK_OUT, 2 }, { INT_IN, 5 }));
	CHECK(!DRIVEN({ BULK_IN, 1 }, { BULK_IN, 7 }, { BULK_OUT, 2 }));
	/* past the arrays: refused by the bound */
	CHECK(!DRIVEN({ BULK_IN, 1 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }, { BULK_OUT, 4 }, { BULK_OUT, 6 }, { BULK_OUT, 7 }));
	CHECK(!DRIVEN({ BULK_IN, 1 }, { INT_IN, 5 }, { INT_IN, 6 }, { BULK_OUT, 2 }));
	CHECK(!DRIVEN({ BULK_IN, 1 }, { BULK_OUT, 2 }, { BULK_OUT, 3 }, { BULK_OUT, 4 }, { INT_IN, 5 },
		      { ISO_IN, 6 }, { ISO_IN, 7 }));

	for (bulk = 0; bulk < 2; bulk++)
		for (in = 0; in <= IN_ROOM; in++)
			for (out = 0; out <= OUT_ROOM + 1; out++) {
				bool want = bulk && out >= 1 && out <= OUT_ROOM && (out != 1 || in == 1);

				CHECK(rtw_usb_ep_layout_ok(bulk, in, out, OUT_ROOM) == want);
			}

	printf("usb_probe_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures != 0;
}
