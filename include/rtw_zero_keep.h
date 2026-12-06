/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_ZERO_KEEP_H__
#define __RTW_ZERO_KEEP_H__

/*
 * Zero an object, all but the members on a list.
 *
 * A station pool entry is zeroed when it is handed out, but its timers, its
 * work, its locks and its session number have to live through that
 * (rtw_stainfo_zero() says why). The caller lists what to keep, in any
 * order, as an offset and a length each; everything else is zeroed.
 *
 * The list may hold a member of no size at all. A spinlock is one on a
 * kernel built for a single CPU without lock debugging: sizeof(spinlock_t)
 * is 0 there, and the lock of a queue then has the offset of the member
 * that follows the queue. So two entries can share an offset, and an entry
 * can lie inside another. The walk below only ever moves forward: it zeroes
 * the gap before an entry when there is one, and steps to the entry's end
 * only when that is further than it already is. Nothing outside the object
 * is written and nothing listed is zeroed, whatever the list holds.
 */
struct rtw_zero_keep {
	u32 off, len;
};

/* sorts keep[] by offset (n is small), then zeroes obj[0..size) outside it */
static inline void rtw_zero_keep(void *obj, size_t size, struct rtw_zero_keep *keep, int n)
{
	u8 *base = obj;
	struct rtw_zero_keep k;
	size_t pos = 0, off, len;
	int i, j;

	for (i = 1; i < n; i++)
		for (j = i; j > 0 && keep[j - 1].off > keep[j].off; j--) {
			k = keep[j];
			keep[j] = keep[j - 1];
			keep[j - 1] = k;
		}
	/* pos never moves back and never passes size */
	for (i = 0; i < n; i++) {
		off = keep[i].off < size ? keep[i].off : size;
		len = keep[i].len < size - off ? keep[i].len : size - off;
		if (off > pos)
			memset(base + pos, 0, off - pos);
		if (off + len > pos)
			pos = off + len;
	}
	memset(base + pos, 0, size - pos);
}

#endif /* __RTW_ZERO_KEEP_H__ */
