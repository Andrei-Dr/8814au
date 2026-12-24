/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Software transmit timestamps of injected frames: what a socket that asked
 * for them (SOF_TIMESTAMPING_TX_SOFTWARE) gets on its error queue, an
 * SCM_TSTAMP_SND stamp taken when the USB transfer that carries its frame is
 * handed to the host controller (usb_submit_urb() returned success), the
 * moment the frame leaves the driver.
 *
 * A frame that wants one is held from where it is placed in its transfer's
 * buffer (rtw_inject_tstamp_hold(): a reference on the frame, the frame on
 * the buffer's list, in the order frames were placed) to that submit.
 * usb_write_port() takes the list off the buffer before the submit
 * (rtw_inject_tstamp_take()), stamps and lets go of every frame on it once
 * the submit succeeded (rtw_inject_tstamp_sent()) and lets go of them
 * unstamped when it failed (rtw_inject_tstamp_drop()); a buffer that goes
 * back to its pool lets go of whatever it still holds, unstamped
 * (rtw_free_xmitbuf_ext()). A frame that wants no stamp is never held: the
 * path of every other frame is the same as without this header.
 *
 * No stamp at the transfer's completion: the kernel's error queue has no
 * type for it (SCM_TSTAMP_SND, SCM_TSTAMP_SCHED and SCM_TSTAMP_ACK only, in
 * every kernel the module is built for), and a host time never goes where a
 * hardware stamp belongs.
 *
 * tools/inject-tstamp-test runs these functions on the host.
 */
#ifndef __RTW_INJECT_TSTAMP_H_
#define __RTW_INJECT_TSTAMP_H_

/* does the socket that sent the frame want a software transmit stamp? */
static inline bool rtw_inject_tstamp_wanted(const struct sk_buff *skb)
{
	return skb->sk && (skb_shinfo(skb)->tx_flags & SKBTX_SW_TSTAMP);
}

/*
 * Hold @skb on the list @head of the buffer it was placed in, at its end,
 * when its socket wants a stamp; the caller owns the buffer or holds the lock
 * that keeps it open, and still owns its own reference on @skb.
 */
static inline void rtw_inject_tstamp_hold(struct sk_buff **head, struct sk_buff *skb)
{
	struct sk_buff **end = head;

	if (!rtw_inject_tstamp_wanted(skb))
		return;
	while (*end)
		end = &(*end)->next;
	skb->next = NULL;
	*end = skb_get(skb);
}

/* the frames a buffer holds, taken off it: the buffer holds none after */
static inline struct sk_buff *rtw_inject_tstamp_take(struct sk_buff **head)
{
	struct sk_buff *list = *head;

	*head = NULL;
	return list;
}

/* the transfer that carries the frames of @list was submitted: stamp each, in order, and let go of it */
static inline void rtw_inject_tstamp_sent(struct sk_buff *list)
{
	struct sk_buff *next;

	for (; list; list = next) {
		next = list->next;
		list->next = NULL;
		skb_tstamp_tx(list, NULL);
		dev_kfree_skb_any(list);
	}
}

/* the frames of @list leave the driver without a submit: let go of each, unstamped */
static inline void rtw_inject_tstamp_drop(struct sk_buff *list)
{
	struct sk_buff *next;

	for (; list; list = next) {
		next = list->next;
		list->next = NULL;
		dev_kfree_skb_any(list);
	}
}

#endif /* __RTW_INJECT_TSTAMP_H_ */
