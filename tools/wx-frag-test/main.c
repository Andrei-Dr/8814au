// SPDX-License-Identifier: GPL-2.0
/*
 * WEXT fragmentation threshold tests: usage wx_frag_test
 *
 * The driver sends every frame as one MPDU, so the only threshold it can
 * honor is the maximum, which never splits a frame. The set handler must
 * take "off" and the maximum, refuse every other value and leave the
 * threshold the transmit path reads at the maximum whatever it is given.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>

typedef uint8_t u8;
typedef int32_t s32;

/* include/ieee80211.h; the Makefile checks the values against it */
#define MIN_FRAG_THRESHOLD	256U
#define MAX_FRAG_THRESHOLD	2346U

/* what the handlers use of the kernel and of the driver */
struct iw_param {
	s32 value;
	u8 fixed;
	u8 disabled;
};
union iwreq_data {
	struct iw_param frag;
};
struct iw_request_info {
	int cmd;
};
struct xmit_priv {
	unsigned int frag_len;
};
typedef struct {
	struct xmit_priv xmitpriv;
} _adapter;
struct net_device {
	_adapter priv;
};
#define rtw_netdev_priv(dev)	(&(dev)->priv)
#define RTW_INFO(...)		do { } while (0)

#include "frag_extract.h"
#include "range_extract.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static int set_frag(struct net_device *dev, s32 value, u8 disabled)
{
	struct iw_request_info info = { 0 };
	union iwreq_data wrqu = { .frag = { .value = value, .disabled = disabled } };

	return rtw_wx_set_frag(dev, &info, &wrqu, NULL);
}

static s32 get_frag(struct net_device *dev)
{
	struct iw_request_info info = { 0 };
	union iwreq_data wrqu = { .frag = { .value = -1 } };

	CHECK(rtw_wx_get_frag(dev, &info, &wrqu, NULL) == 0);
	return wrqu.frag.value;
}

int main(void)
{
	struct net_device dev = { .priv = { .xmitpriv = { .frag_len = MAX_FRAG_THRESHOLD } } };
	s32 v;

	/* "off" and the maximum are the same thing: one MPDU per frame */
	CHECK(set_frag(&dev, 0, 1) == 0);
	CHECK(dev.priv.xmitpriv.frag_len == MAX_FRAG_THRESHOLD);
	CHECK(set_frag(&dev, 512, 1) == 0);
	CHECK(dev.priv.xmitpriv.frag_len == MAX_FRAG_THRESHOLD);
	CHECK(set_frag(&dev, (s32)MAX_FRAG_THRESHOLD, 0) == 0);
	CHECK(dev.priv.xmitpriv.frag_len == MAX_FRAG_THRESHOLD);
	CHECK(get_frag(&dev) == (s32)MAX_FRAG_THRESHOLD);

	/* every value a caller can pass, and some it should not */
	for (v = -70000; v <= 70000; v++) {
		int want, ret = set_frag(&dev, v, 0);

		if (v < (s32)MIN_FRAG_THRESHOLD || v > (s32)MAX_FRAG_THRESHOLD)
			want = -EINVAL;
		else if (v < (s32)MAX_FRAG_THRESHOLD)
			want = -EOPNOTSUPP;	/* a threshold that would split frames */
		else
			want = 0;

		if (ret != want || dev.priv.xmitpriv.frag_len != MAX_FRAG_THRESHOLD) {
			t_failures++;
			fprintf(stderr, "frag %d: returned %d (want %d), threshold %u\n",
				v, ret, want, dev.priv.xmitpriv.frag_len);
			dev.priv.xmitpriv.frag_len = MAX_FRAG_THRESHOLD;
			if (t_failures > 8)
				break;
		}
		t_checks++;
	}

	/*
	 * The range rtw_wx_get_range() advertises (range_extract.h, cut from
	 * the driver's source): every threshold in it is one the set handler
	 * takes, so a tool that picks one from the range is not refused.
	 */
	CHECK(RANGE_MIN_FRAG <= RANGE_MAX_FRAG);
	for (v = (s32)RANGE_MIN_FRAG; v <= (s32)RANGE_MAX_FRAG; v++) {
		if (set_frag(&dev, v, 0) != 0) {
			t_failures++;
			fprintf(stderr, "frag %d: in the advertised range %u-%u, refused\n", v,
				RANGE_MIN_FRAG, RANGE_MAX_FRAG);
			break;
		}
		t_checks++;
	}

	printf("wx_frag_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
