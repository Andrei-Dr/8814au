/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the injection entry, cut out of the driver (entry_extract.h), calls:
 * an skb whose bytes are a heap block of exactly its length, readers of it
 * that report a read past the end of the frame, management buffers of
 * exactly the room the driver gives a frame, filled with 0xa5 so that a
 * header field read from room nobody cleared does not read as zero by luck,
 * and recorders for the frames that are handed to the HAL. Included by
 * main.c after the readers (xmit_extract.h, mlme_extract.h): the entry calls
 * them, and so do the HAL stand-ins here, as rtw_hal_mgnt_xmit() does.
 */
#ifndef INJECT_RAW_ENTRY_H
#define INJECT_RAW_ENTRY_H

#define unlikely(x)		(x)
#define READ_ONCE(x)		(x)
#define WRITE_ONCE(x, v)	((x) = (v))
#define ATOMIC_ADD(p, v)	(*(p) += (v))
#define ATOMIC_INC(p)		(++*(p))
#define ATOMIC_READ(p)		(*(p))
#define _enter_critical_bh(l, i)	((void)(l), (void)(i))
#define _exit_critical_bh(l, i)		((void)(l), (void)(i))

struct sk_buff {
	u8 *data;		/* exactly len bytes */
	unsigned int len;
	unsigned int end;	/* where the 802.11 frame ends: its FCS and anything behind it are not read */
	unsigned int freed;
};

struct net_device {
	_adapter *adapter;
	/* a monitor vif's frames are counted in its netdev's own counters */
	struct {
		u64 tx_packets;
		u64 tx_bytes;
	} stats;
};

#define rtw_netdev_priv(ndev)	((ndev)->adapter)

/* include/linux/ieee80211_radiotap.h (the kernel's, not a driver header) */
struct ieee80211_radiotap_header {
	u8 it_version;
	u8 it_pad;
	u16 it_len;
	u32 it_present;
} __attribute__((packed));

static inline unsigned int ieee80211_get_radiotap_len(const u8 *data)
{
	return shim_le16_at(data + 2);
}

#define rtw_is_hw_init_completed(a)	((a)->hw_init)
#define RTW_CANNOT_TX(a)		((a)->cannot_tx)
#define adapter_to_dvobj(a)		(&(a)->dvobj)
#define adapter_to_rfctl(a)		(&(a)->rfctl)

/* what a placement did, for main.c to judge */
enum { SHIM_TO_NONE, SHIM_TO_OWN, SHIM_TO_FIRST, SHIM_TO_SHARED };

#define SHIM_MAX_BLOCKS	8

static struct {
	/* set by the test before a frame */
	unsigned int raw;		/* the module parameter's value for the frame's first read */
	struct rtw_inject_req req;	/* what the radiotap parser hands back */
	bool no_buf;			/* alloc_mgtxmitframe() finds none */
	bool no_room;			/* rtw_hal_mgnt_agg_reserve() finds no room */
	bool full;			/* rtw_hal_mgnt_agg_commit() finds the transfer full */

	/* counted per frame */
	unsigned int raw_reads;
	unsigned int skb_reads;		/* reads of the frame's bytes in the skb */
	unsigned int past_end;		/* of those, the ones that reached past the end of the frame */
	unsigned int frames, frames_freed, bufs, bufs_freed;
	unsigned int agg_xmits;
	unsigned int vif_drop;

	/* rtw_inject_tstamp_hold(): calls, the list and frame of the last, holds made before each send */
	unsigned int holds;
	uintptr_t hold_head;
	const struct sk_buff *hold_skb;
	uintptr_t own_head;		/* the list of the buffer alloc_mgtxmitframe() handed out */
	unsigned int held_at_xmit, held_at_agg_xmit;

	/* the frame handed to the HAL, if one was */
	int to;
	unsigned int got_len;
	u8 got[XMIT_EXTBUF_ALLOC_SZ];
	struct pkt_attrib got_attrib;
	u8 *got_buf_addr;
	int got_frame_tag;

	/* heap blocks this file handed out for one frame, freed by shim_end_frame() */
	void *blocks[SHIM_MAX_BLOCKS];
	unsigned int nblocks;
} shim;

/* the module parameter: every read is counted, and a read after the first sees other bits */
static inline unsigned int *shim_raw_read(void)
{
	static unsigned int v;

	v = shim.raw_reads++ ? shim.raw ^ 0x7 : shim.raw;
	return &v;
}

static inline void *shim_block(size_t n, int fill)
{
	void *p = malloc(n ? n : 1);

	if (!p || shim.nblocks == SHIM_MAX_BLOCKS)
		abort();
	memset(p, fill, n);
	shim.blocks[shim.nblocks++] = p;
	return p;
}

static inline void shim_end_frame(void)
{
	while (shim.nblocks)
		free(shim.blocks[--shim.nblocks]);
}

/* a read of the frame's bytes: nothing past its end, and the kernel's answer past the skb's */
static inline bool shim_skb_read(const struct sk_buff *skb, int off, int len)
{
	shim.skb_reads++;
	if (off < 0 || len < 0 || (unsigned int)off + (unsigned int)len > skb->end)
		shim.past_end++;
	return off >= 0 && len >= 0 && (unsigned int)off + (unsigned int)len <= skb->len;
}

static inline int pskb_may_pull(struct sk_buff *skb, unsigned int len)
{
	return len <= skb->len;
}

/* the bytes, copied to a block of exactly that size: a read of fh past them is an ASan report */
static inline void *skb_header_pointer(const struct sk_buff *skb, int off, int len, void *buffer)
{
	u8 *p;

	(void)buffer;
	if (!shim_skb_read(skb, off, len))
		return NULL;
	p = shim_block((size_t)len, 0);
	memcpy(p, skb->data + off, (size_t)len);
	return p;
}

static inline int skb_copy_bits(const struct sk_buff *skb, int off, void *to, int len)
{
	if (!shim_skb_read(skb, off, len))
		return -EFAULT;
	memcpy(to, skb->data + off, (size_t)len);
	return 0;
}

static inline void rtw_skb_free(struct sk_buff *skb)
{
	skb->freed++;
}

/* the radiotap parser is not what these tests are about: it hands back what the test asked for */
static inline int rtw_inject_parse_radiotap(u8 *rtap, unsigned int rtap_len, struct rtw_inject_req *req)
{
	(void)rtap;
	(void)rtap_len;
	*req = shim.req;
	return 0;
}

/* a management frame and its buffer: XMIT_EXTBUF_ALLOC_SZ bytes, as the pool's */
static inline struct xmit_frame *alloc_mgtxmitframe(struct xmit_priv *pxmitpriv)
{
	struct xmit_frame *f;

	(void)pxmitpriv;
	if (shim.no_buf)
		return NULL;
	f = calloc(1, sizeof(*f));
	if (!f)
		abort();
	f->pxmitbuf = calloc(1, sizeof(*f->pxmitbuf));
	f->buf_addr = malloc(XMIT_EXTBUF_ALLOC_SZ);
	if (!f->pxmitbuf || !f->buf_addr)
		abort();
	memset(f->buf_addr, 0xa5, XMIT_EXTBUF_ALLOC_SZ);
	f->frame_tag = MGNT_FRAMETAG;
	shim.own_head = (uintptr_t)&f->pxmitbuf->inject_tstamp;
	shim.frames++;
	shim.bufs++;
	return f;
}

static inline void rtw_free_xmitbuf(struct xmit_priv *pxmitpriv, struct xmit_buf *pxmitbuf)
{
	(void)pxmitpriv;
	free(pxmitbuf);
	shim.bufs_freed++;
}

static inline void rtw_free_xmitframe(struct xmit_priv *pxmitpriv, struct xmit_frame *f)
{
	(void)pxmitpriv;
	free(f->buf_addr);
	free(f);
	shim.frames_freed++;
}

static inline void rtw_init_xmitframe(struct xmit_frame *f)
{
	f->buf_addr = NULL;
	f->pxmitbuf = NULL;
	memset(&f->attrib, 0, sizeof(f->attrib));
	f->frame_tag = DATA_FRAMETAG;
}

/* what the HAL got: the frame's bytes, read back from where the descriptor says it starts */
static inline void shim_record(int to, struct xmit_frame *f)
{
	CHECK(shim.to == SHIM_TO_NONE);
	shim.to = to;
	shim.got_attrib = f->attrib;
	shim.got_buf_addr = f->buf_addr;
	shim.got_frame_tag = f->frame_tag;
	shim.got_len = rtw_min(f->attrib.pktlen, (u32)XMIT_EXTBUF_ALLOC_SZ);
	memcpy(shim.got, f->buf_addr + TXDESC_OFFSET, shim.got_len);
}

/* hal/hal_intf.c: the addresses are read from the buffer, then the frame is sent and given back */
static inline s32 rtw_hal_mgnt_xmit(_adapter *padapter, struct xmit_frame *f)
{
	update_mgntframe_attrib_addr(padapter, f);
	shim.held_at_xmit = shim.holds;
	shim_record(SHIM_TO_OWN, f);
	rtw_free_xmitbuf(&padapter->xmitpriv, f->pxmitbuf);
	rtw_free_xmitframe(&padapter->xmitpriv, f);
	return _SUCCESS;
}

/* the first frame of a transfer that collects the ones behind it: the HAL takes it all the same */
static inline s32 rtw_mon_agg_first(_adapter *padapter, struct xmit_frame *f, u32 hold_ns)
{
	s32 ret;

	(void)hold_ns;
	ret = rtw_hal_mgnt_xmit(padapter, f);
	if (ret == _SUCCESS)
		shim.to = SHIM_TO_FIRST;
	return ret;
}

/*
 * Room behind the frames of a shared transfer: the descriptor, then at
 * least the 24 bytes of a three-address header, as the HAL reserves it
 * (rtl8814au_mgnt_agg_reserve(), held by the Makefile's raw-sites).
 */
static inline u8 *rtw_hal_mgnt_agg_reserve(_adapter *padapter, u32 len)
{
	u8 *base;

	(void)padapter;
	if (shim.no_room)
		return NULL;
	base = shim_block(PACKET_OFFSET_SZ + TXDESC_SIZE + rtw_max(len, (u32)WLAN_HDR_A3_LEN), 0xa5);
	return base + PACKET_OFFSET_SZ + TXDESC_SIZE;
}

static inline bool rtw_hal_mgnt_agg_commit(_adapter *padapter, struct xmit_frame *f, u32 len)
{
	(void)padapter;
	CHECK(len == f->attrib.pktlen);
	shim_record(SHIM_TO_SHARED, f);
	return shim.full;
}

static inline void rtw_hal_mgnt_agg_xmit(_adapter *padapter)
{
	(void)padapter;
	shim.agg_xmits++;
	shim.held_at_agg_xmit = shim.holds;
}

/* include/rtw_inject_tstamp.h: tools/inject-tstamp-test runs it; here, where and when a frame is held */
static inline void rtw_inject_tstamp_hold(struct sk_buff **head, struct sk_buff *skb)
{
	shim.holds++;
	shim.hold_head = (uintptr_t)head;
	shim.hold_skb = skb;
}

static inline void rtw_mon_vif_tx_drop_inc(struct xmit_priv *pxmitpriv)
{
	(void)pxmitpriv;
	shim.vif_drop++;
}

/* the entry reads the module parameter through this */
#define rtw_inject_raw	(*shim_raw_read())

#endif /* INJECT_RAW_ENTRY_H */
