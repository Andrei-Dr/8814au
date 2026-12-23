// SPDX-License-Identifier: GPL-2.0
/*
 * The driver's integrity checks of received management and TKIP frames,
 * cut out of core/rtw_security.c at build time (bip_extract.h,
 * michael_extract.h; see the Makefile), not copied:
 *
 * - rtw_BIP_verify() on a known answer (bip_vectors.h: the input of IEEE Std
 *   802.11-2012 M.9.1, the MIC from OpenSSL's AES-CMAC) is taken; the same
 *   frame is refused with any bit of its MIC changed, a replayed or older
 *   IPN, another key ID or another key; it is left alone (RTW_RX_HANDLED,
 *   not verified) when its last element is not an MMIE of length 16, or when
 *   it is too short to hold a header and an MMIE.
 * - omac1_aes_128() reproduces the AES-128-CMAC answers of the kernel's own
 *   test table, and rtw_secmicsetkey() / rtw_secmicappend() /
 *   rtw_secgetmic() the Michael answers of it (mic_vectors.h).
 * - omac1_aes_128_vector() gives the same answers from one part and from two
 *   parts cut at every byte, and reads its lists of parts no further than
 *   their last element.
 * - rtw_memneq(), the compare of every received MIC, ICV and tag, at each
 *   of its sites' lengths.
 *
 * Frames sit in heap buffers of their exact size, so the sanitizer sees any
 * access past the frame.
 */
#include "t.h"
#include "rtw_memneq.h"

/* what that part of rtw_security.c takes from the driver's headers */
typedef unsigned int uint;
typedef int sint;
#define _SUCCESS	1
#define _FAIL		0
#define RTW_RX_HANDLED	2	/* include/osdep_service.h */
#define _rtw_memset(p, c, n)	memset(p, c, n)
#define _rtw_memcpy(d, s, n)	memcpy(d, s, n)
/* include/osdep_service.h: true when the bytes are EQUAL */
#define _rtw_memcmp(a, b, n)	(memcmp(a, b, n) == 0)
#define rtw_malloc(n)		malloc(n)
#define rtw_zmalloc(n)		calloc(1, n)
#define rtw_mfree(p, n)		free(p)
#define RTW_INFO(...)		do { } while (0)
#define printk(...)		do { } while (0)
#define CONFIG_IEEE80211W
#define BIT(n)			(1u << (n))
#define ETH_ALEN		6
/* the host is little endian, as the frame is */
_Static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "test_mic.c reads frame fields in host order");
#define cpu_to_le16(x)		((u16)(x))
#define le16_to_cpu(x)		((u16)(x))
#define le64_to_cpu(x)		((u64)(x))
/* include/rtw_security.h */
#define AES_BLOCK_SIZE		16
#define AES_PRIV_SIZE		(4 * 44)
/* include/wifi.h and include/ieee80211.h */
#define WLAN_HDR_A3_LEN		24
#define BIP_AAD_SIZE		20
#define _MME_IE_		76
#define _RETRY_			BIT(11)
#define _PWRMGT_		BIT(12)
#define _MORE_DATA_		BIT(13)
#define ClearRetry(p)		do { *(unsigned short *)(p) &= ~cpu_to_le16(_RETRY_); } while (0)
#define ClearPwrMgt(p)		do { *(unsigned short *)(p) &= ~cpu_to_le16(_PWRMGT_); } while (0)
#define ClearMData(p)		do { *(unsigned short *)(p) &= ~cpu_to_le16(_MORE_DATA_); } while (0)
#define WIFI_QOS_DATA_TYPE	0x88
#define get_frame_sub_type(p)	((p)[0] & 0xfc)
#define GetPriority(qc)		((qc)[0] & 0x0f)
struct rtw_ieee80211_hdr {
	u16 frame_ctl;
	u16 duration_id;
	u8 addr1[ETH_ALEN];
	u8 addr2[ETH_ALEN];
	u8 addr3[ETH_ALEN];
	u16 seq_ctl;
	u8 addr4[ETH_ALEN];
} __attribute__((packed));
struct rtw_ieee80211_hdr_3addr {
	u16 frame_ctl;
	u16 duration_id;
	u8 addr1[ETH_ALEN];
	u8 addr2[ETH_ALEN];
	u8 addr3[ETH_ALEN];
	u16 seq_ctl;
} __attribute__((packed));
typedef void _adapter;

#include "mic_hdr_extract.h"
/*
 * RCON() shifts a u8 promoted to int into the sign bit: GNU C, which builds
 * the kernel, defines that shift; the host sanitizer does not. The same value
 * as an unsigned shift.
 */
#undef RCON
#define RCON(i)	((u32)rcons[(i)] << 24)
int omac1_aes_128(const u8 *key, const u8 *data, size_t data_len, u8 *mac);

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "michael_extract.h"
#include "bip_extract.h"
#pragma GCC diagnostic pop
#include "bip_vectors.h"
#include "mic_vectors.h"

/* the IPN the key holds after the last bip(): the frame's when taken, else the one before */
static u64 bip_ipn;

static u32 bip(const u8 *frame, size_t len, const u8 *key, u16 keyid, u64 ipn)
{
	u8 *f = malloc(len ? len : 1);
	u32 r;

	memcpy(f, frame, len);
	r = rtw_BIP_verify(NULL, f, (sint)len, key, keyid, &ipn);
	free(f);
	bip_ipn = ipn;
	return r;
}

/* refused (or left to the caller) and the key's IPN left as it was */
#define BIP_NOT_TAKEN(r, call, start, ...) do {						\
		CHECK((call) == (r), __VA_ARGS__);					\
		CHECK(bip_ipn == (start), "BIP: a frame not taken moved the IPN to %llu", \
		      (unsigned long long)bip_ipn);					\
	} while (0)

static void test_bip_vector(void)
{
	size_t n = sizeof(bip_vec_frame);
	u8 f[sizeof(bip_vec_frame)];
	u8 key[16];
	unsigned int i;

	CHECK(bip(bip_vec_frame, n, bip_vec_igtk, BIP_VEC_KEYID, BIP_VEC_IPN - 1) == _SUCCESS,
	      "BIP: the M.9.1 frame is refused");
	CHECK(bip_ipn == BIP_VEC_IPN, "BIP: the frame taken left the IPN at %llu", (unsigned long long)bip_ipn);
	CHECK(bip(bip_vec_frame, n, bip_vec_igtk, BIP_VEC_KEYID, 0) == _SUCCESS,
	      "BIP: the M.9.1 frame is refused after IPN 0");
	CHECK(bip_ipn == BIP_VEC_IPN, "BIP: the frame taken left the IPN at %llu", (unsigned long long)bip_ipn);

	/* every bit of the MIC */
	for (i = 0; i < 64; i++) {
		memcpy(f, bip_vec_frame, n);
		f[n - 8 + i / 8] ^= (u8)(1u << (i % 8));
		BIP_NOT_TAKEN(_FAIL, bip(f, n, bip_vec_igtk, BIP_VEC_KEYID, 0), 0,
			      "BIP: the frame with bit %u of its MIC changed is taken", i);
	}
	/* a bit of the body the MIC covers, and of the masked header */
	memcpy(f, bip_vec_frame, n);
	f[24] ^= 1;
	BIP_NOT_TAKEN(_FAIL, bip(f, n, bip_vec_igtk, BIP_VEC_KEYID, 0), 0, "BIP: a changed reason code is taken");
	memcpy(f, bip_vec_frame, n);
	f[10] ^= 1;
	BIP_NOT_TAKEN(_FAIL, bip(f, n, bip_vec_igtk, BIP_VEC_KEYID, 0), 0, "BIP: a changed transmitter address is taken");
	memcpy(f, bip_vec_frame, n);
	f[1] |= 0x08 | 0x10 | 0x20;
	CHECK(bip(f, n, bip_vec_igtk, BIP_VEC_KEYID, 0) == _SUCCESS,
	      "BIP: Retry, Power Management or More Data set in the frame (masked out of the MIC) makes it refused");

	/* replay: the IPN must be above the last one taken */
	BIP_NOT_TAKEN(_FAIL, bip(bip_vec_frame, n, bip_vec_igtk, BIP_VEC_KEYID, BIP_VEC_IPN), BIP_VEC_IPN,
		      "BIP: a replayed IPN is taken");
	BIP_NOT_TAKEN(_FAIL, bip(bip_vec_frame, n, bip_vec_igtk, BIP_VEC_KEYID, BIP_VEC_IPN + 1), BIP_VEC_IPN + 1,
		      "BIP: an IPN older than the last one taken is taken");

	/* the key: another key ID, another IGTK */
	BIP_NOT_TAKEN(_FAIL, bip(bip_vec_frame, n, bip_vec_igtk, BIP_VEC_KEYID + 1, 0), 0,
		      "BIP: a frame under another key ID is taken");
	memcpy(key, bip_vec_igtk, sizeof(key));
	key[0] ^= 1;
	BIP_NOT_TAKEN(_FAIL, bip(bip_vec_frame, n, key, BIP_VEC_KEYID, 0), 0, "BIP: a frame under another IGTK is taken");

	/* the element: its ID and its length */
	memcpy(f, bip_vec_frame, n);
	f[n - 18] = _MME_IE_ + 1;
	BIP_NOT_TAKEN(RTW_RX_HANDLED, bip(f, n, bip_vec_igtk, BIP_VEC_KEYID, 0), 0,
		      "BIP: a frame whose last element is not an MMIE is verified");
	memcpy(f, bip_vec_frame, n);
	f[n - 17] = 15;
	BIP_NOT_TAKEN(RTW_RX_HANDLED, bip(f, n, bip_vec_igtk, BIP_VEC_KEYID, 0), 0,
		      "BIP: an MMIE of length 15 is verified");
	f[n - 17] = 24;
	BIP_NOT_TAKEN(RTW_RX_HANDLED, bip(f, n, bip_vec_igtk, BIP_VEC_KEYID, 0), 0,
		      "BIP: an MMIE of length 24 is verified");

	/* too short: a 3-address header and an MMIE at the least */
	for (i = 0; i < sizeof(struct rtw_ieee80211_hdr_3addr) + 18; i++)
		BIP_NOT_TAKEN(RTW_RX_HANDLED, bip(bip_vec_frame, i, bip_vec_igtk, BIP_VEC_KEYID, 0), 0,
			      "BIP: a frame of %u bytes is verified", i);
}

static void test_cmac(void)
{
	unsigned int i;
	u8 mac[16];

	for (i = 0; i < sizeof(cmac_vectors) / sizeof(cmac_vectors[0]); i++) {
		const struct mic_vec *v = &cmac_vectors[i];

		CHECK(omac1_aes_128(v->key, v->msg, v->len, mac) == 0 && !memcmp(mac, v->digest, 16),
		      "AES-CMAC: the kernel's AES-128 answer %u is not reproduced", i);
	}
}

/* omac1_aes_128_vector() on n parts of v's message, cut at the cuts, each part and both arrays in heap
 * buffers of their exact size: a read of addr[] or len[] past element n - 1 meets the sanitizer's redzone */
static int cmac_parts(const struct mic_vec *v, size_t n, const size_t *cut, u8 *mac)
{
	const u8 **addr = malloc(n * sizeof(*addr));
	size_t *len = malloc(n * sizeof(*len));
	u8 *part[2] = { NULL, NULL };
	size_t e, from = 0;
	int r = -1;

	if (!addr || !len || n > 2)
		goto out;
	for (e = 0; e < n; e++) {
		size_t to = e + 1 < n ? cut[e] : v->len;

		len[e] = to - from;
		part[e] = malloc(len[e] ? len[e] : 1);
		if (!part[e])
			goto out;
		memcpy(part[e], v->msg + from, len[e]);
		addr[e] = part[e];
		from = to;
	}
	r = omac1_aes_128_vector(v->key, n, addr, len, mac);
out:
	free(part[0]);
	free(part[1]);
	free(addr);
	free(len);
	return r;
}

/*
 * The CMAC over a list of parts reads its list only as far as it goes: one part (what omac1_aes_128() passes) and
 * two parts cut at every byte, each with the kernel's answer, and nothing read past the last element of addr[]
 * or len[] (the heap buffers above). Every caller passes one part.
 */
static void test_cmac_parts(void)
{
	unsigned int i;
	size_t c;
	u8 mac[16];

	for (i = 0; i < sizeof(cmac_vectors) / sizeof(cmac_vectors[0]); i++) {
		const struct mic_vec *v = &cmac_vectors[i];

		CHECK(cmac_parts(v, 1, NULL, mac) == 0 && !memcmp(mac, v->digest, 16),
		      "AES-CMAC: answer %u is not reproduced from one part", i);
		for (c = 1; c < v->len; c++)
			CHECK(cmac_parts(v, 2, &c, mac) == 0 && !memcmp(mac, v->digest, 16),
			      "AES-CMAC: answer %u is not reproduced from two parts cut at %zu", i, c);
	}
}

static void test_michael(void)
{
	unsigned int i;
	struct mic_data m;
	u8 mic[8];

	for (i = 0; i < sizeof(michael_vectors) / sizeof(michael_vectors[0]); i++) {
		const struct mic_vec *v = &michael_vectors[i];
		u8 msg[64];

		memcpy(msg, v->msg, v->len);
		rtw_secmicsetkey(&m, (u8 *)v->key);
		rtw_secmicappend(&m, msg, v->len);
		rtw_secgetmic(&m, mic);
		CHECK(!memcmp(mic, v->digest, 8), "Michael: the kernel's answer %u is not reproduced", i);
	}
}

/*
 * rtw_memneq() (include/rtw_memneq.h), at the length of every site that
 * calls it: 4 (the WEP and TKIP ICVs), 8 (the BIP, CCMP and Michael MICs)
 * and 16 (the TDLS FTIE MIC). Equal bytes are equal; every bit changed at
 * the first, a middle and the last byte is a difference; a byte behind the
 * length is not compared. The buffers are of the exact size, so the
 * sanitizer sees a read past the length.
 */
static void test_memneq(void)
{
	static const unsigned int lens[] = { 4, 8, 16 };
	unsigned int l, k, p, bit;

	for (l = 0; l < sizeof(lens) / sizeof(lens[0]); l++) {
		unsigned int n = lens[l];
		unsigned int at[3] = { 0, n / 2, n - 1 };
		u8 *a = malloc(n), *b = malloc(n);

		for (k = 0; k < n; k++)
			a[k] = b[k] = (u8)(0xa5 ^ (k * 37));
		CHECK(!rtw_memneq(a, b, n), "rtw_memneq: %u equal bytes differ", n);
		for (p = 0; p < 3; p++) {
			for (bit = 0; bit < 8; bit++) {
				b[at[p]] ^= (u8)(1u << bit);
				CHECK(rtw_memneq(a, b, n), "rtw_memneq: %u bytes, bit %u of byte %u changed, are equal",
				      n, bit, at[p]);
				b[at[p]] ^= (u8)(1u << bit);
			}
			b[at[p]] = (u8)~a[at[p]];
			CHECK(rtw_memneq(a, b, n), "rtw_memneq: %u bytes, byte %u inverted, are equal", n, at[p]);
			b[at[p]] = a[at[p]];
		}
		CHECK(!rtw_memneq(a, b, n), "rtw_memneq: %u bytes differ after being put back", n);
		b[n - 1] ^= 1;
		CHECK(!rtw_memneq(a, b, n - 1), "rtw_memneq: a byte behind the length %u is compared", n - 1);
		free(a);
		free(b);
	}
	CHECK(!rtw_memneq((const u8 *)"", (const u8 *)"", 0), "rtw_memneq: no bytes differ");
}

void test_mic(void)
{
	test_memneq();
	/* first: a read past the list of parts is told by the case about the list */
	test_cmac_parts();
	test_bip_vector();
	test_cmac();
	test_michael();
}
