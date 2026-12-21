// SPDX-License-Identifier: GPL-2.0
/*
 * The set-key guard of core/rtw_security.c (keys_extract.h, cut out of the
 * driver's source): which cipher a set-key call names, and whether the key
 * handed over for a pairwise, a group or a management group key slot is the
 * one in place, in which case the caller leaves the slot and its packet
 * numbers alone; and what a pairwise key that is taken away leaves in the
 * station's entry.
 *
 * The key a call hands over sits in a buffer of exactly key_len bytes, as
 * the ioctl paths allocate it, so a read past it trips the sanitizer.
 */
#include "t.h"
#include "keys_shim.h"
#include "rtw_tx_key.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "keys_extract.h"
#pragma GCC diagnostic pop

/* a TKIP key as user space hands it over: 16 key bytes, TX MIC key, RX MIC key */
static void key_fill(u8 *k, u8 seed)
{
	int i;

	for (i = 0; i < 32; i++)
		k[i] = (u8)(seed * 31 + i * 7 + 1);
}

/* the caller's stores after a hand-over the guard let through */
static void pairwise_store(struct sta_info *sta, u8 cipher, const u8 *k)
{
	sta->dot118021XPrivacy = cipher;
	memcpy(sta->dot118021x_UncstKey.skey, k, 16);
	memcpy(sta->dot11tkiptxmickey.skey, k + 16, 8);
	memcpy(sta->dot11tkiprxmickey.skey, k + 24, 8);
	sta->bpairwise_key_installed = _TRUE;
}

/*
 * A group key put in place after its guard said it is a new one, as the
 * set-key handlers and rtw_rx_group_key_install() do: the bytes, then the
 * mark that the key ID holds a key (key IDs 0-3 only).
 */
static void group_store(struct security_priv *sec, u32 idx, u8 cipher, const u8 *k)
{
	sec->dot118021XGrpPrivacy = cipher;
	memcpy(sec->dot118021XGrpKey[idx].skey, k, 16);
	memcpy(sec->dot118021XGrptxmickey[idx].skey, k + 16, 8);
	memcpy(sec->dot118021XGrprxmickey[idx].skey, k + 24, 8);
	if (idx < 4)
		sec->grp_key_in_place |= (u8)BIT(idx);
}

/* the pointer is volatile so that the compiler's analysis of the call cannot follow it back into
 * t_exact's empty frame, a pointer past the end that no writer ever touched: a reinstall guard
 * that reads an empty key must still trip the sanitizer, and the volatile changes no call */
static bool pairwise_same(struct sta_info *sta, u8 cipher, const u8 *k, u32 len)
{
	u8 * volatile b = t_exact(k, len);
	bool r = rtw_pairwise_key_reinstall(sta, cipher, b, len);

	t_exact_free(b, len);
	return r;
}

static bool group_same(struct security_priv *sec, u32 idx, u8 cipher, const u8 *k, u32 len)
{
	u8 * volatile b = t_exact(k, len);	/* opaque into t_exact's empty frame, as above */
	bool r = rtw_group_key_reinstall(sec, idx, cipher, b, len);

	t_exact_free(b, len);
	return r;
}

static void test_alg_cipher(void)
{
	CHECK(rtw_key_alg_cipher("CCMP", 16) == _AES_, "CCMP");
	CHECK(rtw_key_alg_cipher("TKIP", 32) == _TKIP_, "TKIP");
	CHECK(rtw_key_alg_cipher("WEP", 5) == _WEP40_, "WEP, 5 bytes");
	CHECK(rtw_key_alg_cipher("WEP", 13) == _WEP104_, "WEP, 13 bytes");
	CHECK(rtw_key_alg_cipher("WEP", 0) == _WEP40_, "WEP, no bytes");
	CHECK(rtw_key_alg_cipher("none", 0) == _NO_PRIVACY_, "none");
	/* names the pairwise and group slots do not take */
	CHECK(rtw_key_alg_cipher("BIP", 16) == _NO_PRIVACY_, "BIP");
	CHECK(rtw_key_alg_cipher("SMS4", 32) == _NO_PRIVACY_, "SMS4");
	CHECK(rtw_key_alg_cipher("ccmp", 16) == _NO_PRIVACY_, "lower case");
	CHECK(rtw_key_alg_cipher("CCMP ", 16) == _NO_PRIVACY_, "trailing space");
	CHECK(rtw_key_alg_cipher("", 0) == _NO_PRIVACY_, "empty name");
}

/* the length a WEP key is stored with: one its slot holds, and the one a valid key has */
static void test_wep_key_len(void)
{
	union Keytype slot;
	u32 len, s;

	CHECK(rtw_wep_key_len(5) == 5, "a WEP-40 key keeps its 5 bytes");
	CHECK(rtw_wep_key_len(13) == 13, "a WEP-104 key keeps its 13 bytes");
	for (len = 0; len <= 0x10000; len++) {
		s = rtw_wep_key_len(len);
		CHECK(s == 5 || s == 13, "a key of %u bytes is stored with %u", len, s);
		CHECK(s <= sizeof(slot.skey), "a key of %u bytes is stored with %u, the slot holds %zu", len, s,
		      sizeof(slot.skey));
		CHECK(s == (len <= 5 ? 5u : 13u), "a key of %u bytes is stored with %u", len, s);
	}
	CHECK(rtw_wep_key_len(0xffffffffu) == 13, "a key of 2^32 - 1 bytes");
}

/*
 * A WEP key into its slot: the bytes handed over and none behind them
 * (the set-key call's block ends there), zero up to the stored length, and
 * nothing written past it.
 */
static void test_wep_key_copy(void)
{
	u8 key[20], slot[16], want;
	u32 len, j, s;

	for (j = 0; j < sizeof(key); j++)
		key[j] = 0x40 + j;
	for (len = 0; len <= sizeof(key); len++) {
		memset(slot, 0xa5, sizeof(slot));
		rtw_wep_key_copy(slot, key, len);
		s = rtw_wep_key_len(len);
		for (j = 0; j < sizeof(slot); j++) {
			want = j >= s ? 0xa5 : j < len ? key[j] : 0;
			CHECK(slot[j] == want, "a WEP key of %u bytes: slot byte %u is 0x%02x, not 0x%02x", len, j,
			      slot[j], want);
		}
	}
}

/* a TKIP key is taken only with the two MIC keys the set-key paths copy from behind its 16 key bytes */
static void test_key_len_covers(void)
{
	u32 len;

	for (len = 0; len <= 0x10000; len++)
		CHECK(rtw_key_len_covers("TKIP", len) == (len >= 32), "a TKIP key of %u bytes", len);
	CHECK(rtw_key_len_covers("TKIP", 0xffffffffu), "a TKIP key of 2^32 - 1 bytes");
	/* the other ciphers copy no more than the length they name */
	CHECK(rtw_key_len_covers("CCMP", 16), "CCMP");
	CHECK(rtw_key_len_covers("CCMP", 0), "CCMP, no bytes");
	CHECK(rtw_key_len_covers("WEP", 1), "WEP");
	CHECK(rtw_key_len_covers("BIP", 16), "BIP");
	CHECK(rtw_key_len_covers("none", 0), "none");
	CHECK(rtw_key_len_covers("tkip", 0), "lower case names no cipher");
}

/* the key IDs a set-key call may name: 4 and 5 only for a management group key or its removal */
static void test_key_idx_ok(void)
{
	static const char *const algs[] = { "WEP", "TKIP", "CCMP", "BIP", "none", "SMS4", "" };
	u32 a, idx;
	bool want;

	for (a = 0; a < sizeof(algs) / sizeof(algs[0]); a++) {
		for (idx = 0; idx <= 0x100; idx++) {
			want = idx < 4 || (idx <= 5 && (!strcmp(algs[a], "BIP") || !strcmp(algs[a], "none")));
			CHECK(rtw_key_idx_ok(algs[a], idx) == want, "%s key ID %u", algs[a], idx);
		}
		CHECK(!rtw_key_idx_ok(algs[a], 0xffffffffu), "%s key ID 2^32 - 1", algs[a]);
	}
}

static void test_pairwise(void)
{
	struct sta_info sta;
	u8 k[32], o[32];
	int i;

	memset(&sta, 0, sizeof(sta));
	key_fill(k, 1);

	CHECK(!pairwise_same(&sta, _AES_, k, 16), "no key in place, yet the first one is taken as a reinstall");
	pairwise_store(&sta, _AES_, k);
	CHECK(pairwise_same(&sta, _AES_, k, 16), "the CCMP key in place is not recognized");
	CHECK(!pairwise_same(&sta, _TKIP_, k, 32), "the same bytes under another cipher");
	CHECK(!pairwise_same(&sta, _NO_PRIVACY_, k, 16), "taking the key away counts as a reinstall");
	CHECK(!pairwise_same(&sta, _AES_, k, 0), "an empty key counts as the one in place");
	CHECK(pairwise_same(&sta, _AES_, k, 32), "bytes behind the 16 key bytes count for CCMP");
	for (i = 0; i < 16; i++) {
		memcpy(o, k, sizeof(o));
		o[i] ^= 0x01;
		CHECK(!pairwise_same(&sta, _AES_, o, 16), "a CCMP key differing in byte %d is the one in place", i);
	}

	/* TKIP: the two MIC keys belong to the key */
	memset(&sta, 0, sizeof(sta));
	key_fill(k, 2);
	pairwise_store(&sta, _TKIP_, k);
	CHECK(pairwise_same(&sta, _TKIP_, k, 32), "the TKIP key in place is not recognized");
	for (i = 0; i < 32; i++) {
		memcpy(o, k, sizeof(o));
		o[i] ^= 0x80;
		CHECK(!pairwise_same(&sta, _TKIP_, o, 32), "a TKIP key differing in byte %d is the one in place", i);
	}

	/*
	 * A TKIP key too short to hold its MIC keys: not the key in place,
	 * and nothing behind its key_len bytes is read.
	 */
	for (i = 0; i <= 31; i++)
		CHECK(!pairwise_same(&sta, _TKIP_, k, (u32)i), "a TKIP key of %d bytes is the one in place", i);

	/* no key in place: whatever the bytes, nothing is a reinstall */
	sta.bpairwise_key_installed = _FALSE;
	CHECK(!pairwise_same(&sta, _TKIP_, k, 32), "a forgotten key still counts as in place");
}

static void test_group(void)
{
	struct security_priv sec;
	u8 k[32], o[32];
	u32 idx;

	for (idx = 0; idx < 4; idx++) {
		memset(&sec, 0, sizeof(sec));
		key_fill(k, (u8)(10 + idx));

		CHECK(!group_same(&sec, idx, _AES_, k, 16), "key ID %u: the first key taken as a reinstall", idx);
		/* the guard marks nothing: the key ID holds a key once its bytes are in place */
		CHECK(sec.grp_key_in_place == 0, "key ID %u: marked as holding a key before its bytes are in place (mask %02x)",
		      idx, sec.grp_key_in_place);
		group_store(&sec, idx, _AES_, k);
		CHECK(group_same(&sec, idx, _AES_, k, 16), "key ID %u: the key in place not recognized", idx);
		CHECK(sec.grp_key_in_place == BIT(idx), "key ID %u: a reinstall changed the mask", idx);

		memcpy(o, k, sizeof(o));
		o[15] ^= 0x01;
		CHECK(!group_same(&sec, idx, _AES_, o, 16), "key ID %u: another key taken as the one in place", idx);
		CHECK(sec.grp_key_in_place == BIT(idx), "key ID %u: a replacement forgot the slot", idx);

		/* the key is taken away: the same bytes later are a first key again */
		CHECK(!group_same(&sec, idx, _NO_PRIVACY_, k, 0), "key ID %u: removal counts as a reinstall", idx);
		CHECK(sec.grp_key_in_place == 0, "key ID %u: removal left the slot marked (mask %02x)", idx,
		      sec.grp_key_in_place);
		CHECK(!group_same(&sec, idx, _AES_, k, 16), "key ID %u: a removed key still in place", idx);
	}

	/* key IDs are independent */
	memset(&sec, 0, sizeof(sec));
	key_fill(k, 20);
	key_fill(o, 21);
	CHECK(!group_same(&sec, 1, _AES_, k, 16), "key ID 1, first key");
	group_store(&sec, 1, _AES_, k);
	CHECK(!group_same(&sec, 2, _AES_, k, 16), "key ID 2 takes key ID 1's key as its own");
	group_store(&sec, 2, _AES_, k);
	CHECK(sec.grp_key_in_place == (BIT(1) | BIT(2)), "mask %02x after two key IDs", sec.grp_key_in_place);
	CHECK(!group_same(&sec, 2, _NO_PRIVACY_, o, 0), "removal of key ID 2");
	CHECK(sec.grp_key_in_place == BIT(1), "removing key ID 2 touched key ID 1 (mask %02x)", sec.grp_key_in_place);
	CHECK(group_same(&sec, 1, _AES_, k, 16), "key ID 1 lost its key when key ID 2 was removed");

	/* TKIP group key: the MIC keys count */
	memset(&sec, 0, sizeof(sec));
	key_fill(k, 30);
	CHECK(!group_same(&sec, 0, _TKIP_, k, 32), "TKIP group, first key");
	group_store(&sec, 0, _TKIP_, k);
	CHECK(group_same(&sec, 0, _TKIP_, k, 32), "TKIP group key in place not recognized");
	memcpy(o, k, sizeof(o));
	o[31] ^= 0x01;
	CHECK(!group_same(&sec, 0, _TKIP_, o, 32), "TKIP group key with another RX MIC key is the one in place");

	CHECK(!group_same(&sec, 0, _TKIP_, k, 16), "a TKIP group key without its MIC keys is the one in place");

	/* a join forgets every key ID */
	sec.grp_key_in_place = 0;
	CHECK(!group_same(&sec, 0, _TKIP_, k, 32), "the key of the last association counts as in place");

	/*
	 * key IDs 4 and 5 are not group (data) key IDs: no answer, no
	 * bookkeeping. Their bits of the mask are the BIP keys' (set here, as
	 * with both BIP key IDs in place), which a group key's removal there
	 * must not clear.
	 */
	memset(&sec, 0, sizeof(sec));
	key_fill(k, 40);
	for (idx = 4; idx <= BIP_MAX_KEYID; idx++) {
		group_store(&sec, idx, _AES_, k);
		sec.grp_key_in_place = 0x3f;
		CHECK(!group_same(&sec, idx, _AES_, k, 16), "key ID %u: a group key reinstall", idx);
		CHECK(sec.grp_key_in_place == 0x3f, "key ID %u changed the mask to %02x", idx, sec.grp_key_in_place);
		CHECK(!group_same(&sec, idx, _NO_PRIVACY_, k, 0), "key ID %u: removal", idx);
		CHECK(sec.grp_key_in_place == 0x3f, "key ID %u removal changed the mask to %02x", idx,
		      sec.grp_key_in_place);
	}
}

static bool bip_same(struct security_priv *sec, u32 idx, const u8 *k, u32 len)
{
	u8 * volatile b = t_exact(k, len);	/* opaque into t_exact's empty frame, as above */
	bool r = rtw_bip_key_reinstall(sec, idx, b, len);

	t_exact_free(b, len);
	return r;
}

/* the management group key (BIP): key IDs 4 and 5, a store of its own */
static void test_bip(void)
{
	struct security_priv sec;
	u8 k[32], o[32];
	u32 idx;
	int i;

	for (idx = 4; idx <= BIP_MAX_KEYID; idx++) {
		memset(&sec, 0, sizeof(sec));
		sec.grp_key_in_place = 0x0f;
		sec.dot118021XGrpPrivacy = _TKIP_;
		key_fill(k, (u8)(50 + idx));

		CHECK(!bip_same(&sec, idx, k, 16), "BIP key ID %u: the first key taken as a reinstall", idx);
		CHECK(sec.grp_key_in_place == (0x0f | BIT(idx)), "BIP key ID %u: mask %02x after the first key", idx,
		      sec.grp_key_in_place);
		memcpy(sec.dot11wBIPKey[idx].skey, k, 16);
		CHECK(bip_same(&sec, idx, k, 16), "BIP key ID %u: the key in place not recognized", idx);
		CHECK(sec.grp_key_in_place == (0x0f | BIT(idx)), "BIP key ID %u: a reinstall changed the mask", idx);
		for (i = 0; i < 16; i++) {
			memcpy(o, k, sizeof(o));
			o[i] ^= 0x01;
			CHECK(!bip_same(&sec, idx, o, 16), "BIP key ID %u: a key differing in byte %d is in place", idx, i);
		}
		CHECK(sec.grp_key_in_place == (0x0f | BIT(idx)), "BIP key ID %u: a replacement forgot the slot", idx);
		CHECK(!bip_same(&sec, idx, k, 0), "BIP key ID %u: an empty key is the one in place", idx);
		CHECK(bip_same(&sec, idx, k, 32), "BIP key ID %u: bytes behind the 16 key bytes count", idx);

		/* the group (data) key bookkeeping leaves it alone */
		CHECK(!rtw_group_key_reinstall(&sec, 0, _NO_PRIVACY_, k, 0), "group key removal");
		CHECK(bip_same(&sec, idx, k, 16), "BIP key ID %u: lost by a group key removal", idx);

		/* a join forgets it */
		sec.grp_key_in_place = 0;
		CHECK(!bip_same(&sec, idx, k, 16), "BIP key ID %u: the key of the last association in place", idx);
	}

	/* the other key ID, and the data group key store, are not its key */
	memset(&sec, 0, sizeof(sec));
	key_fill(k, 60);
	key_fill(o, 61);
	CHECK(!bip_same(&sec, 4, k, 16), "BIP key ID 4, first key");
	memcpy(sec.dot11wBIPKey[4].skey, k, 16);
	memcpy(sec.dot11wBIPKey[5].skey, k, 16);
	CHECK(!bip_same(&sec, 5, k, 16), "BIP key ID 5 takes key ID 4's key as its own");
	memcpy(sec.dot11wBIPKey[5].skey, o, 16);
	memcpy(sec.dot118021XGrpKey[5].skey, k, 16);
	CHECK(!bip_same(&sec, 5, k, 16), "BIP key ID 5 compared against the data group key store");
	CHECK(sec.grp_key_in_place == (BIT(4) | BIT(5)), "mask %02x after two BIP key IDs", sec.grp_key_in_place);

	/* key IDs a management group key does not take: no answer, no bookkeeping */
	for (idx = 0; idx < 8; idx++) {
		if (idx == 4 || idx == 5)
			continue;
		memset(&sec, 0, sizeof(sec));
		key_fill(k, (u8)(70 + idx));
		if (idx < 6)
			memcpy(sec.dot11wBIPKey[idx].skey, k, 16);
		sec.grp_key_in_place = (u8)BIT(idx);
		CHECK(!bip_same(&sec, idx, k, 16), "BIP key ID %u answered", idx);
		CHECK(sec.grp_key_in_place == (u8)BIT(idx), "BIP key ID %u changed the mask to %02x", idx,
		      sec.grp_key_in_place);
	}
}

/*
 * A pairwise install as the four set-key handlers run it; "make key-sites"
 * holds their source to these steps in this order. The guard first: the key
 * in place, handed over again, moves neither number. Another key continues
 * the transmit number (frames of the old key may still be on their way, and
 * the MAC encrypts them with the new one) and starts the receive number
 * where the call says. The two numbers are separate state: the floor of the
 * one is not the other's.
 */
struct site {
	struct sta_info sta;
	u64 txpn;	/* dot11txpn of the station */
	u64 rxpn;	/* dot11rxpn of the station */
};

static bool site_install(struct site *s, u8 cipher, const u8 *k, u32 len, u64 seq)
{
	if (pairwise_same(&s->sta, cipher, k, len))
		return false;
	if (cipher == _NO_PRIVACY_)
		s->sta.dot118021XPrivacy = _NO_PRIVACY_;	/* the handlers leave the rest of the slot */
	else
		pairwise_store(&s->sta, cipher, k);
	s->txpn = rtw_tx_key_first_pn(seq, s->txpn);
	s->rxpn = seq;
	return true;
}

static void test_install_site(void)
{
	struct site s;
	u8 k1[32], k2[32], k3[32];
	u64 lcg = 12345, tx, rx, seq;
	u8 cur[32], next[32];
	int i;

	memset(&s, 0, sizeof(s));
	key_fill(k1, 1);
	key_fill(k2, 2);
	key_fill(k3, 3);

	CHECK(site_install(&s, _AES_, k1, 16, 0), "a first key is refused");
	CHECK(s.txpn == 0 && s.rxpn == 0, "a first key starts at %llu / %llu",
	      (unsigned long long)s.txpn, (unsigned long long)s.rxpn);

	/* frames sent and received under it */
	s.txpn = 1000;
	s.rxpn = 700;

	/* the same key again, as a replayed handshake message makes user space do */
	CHECK(!site_install(&s, _AES_, k1, 16, 0), "the key in place is installed again");
	CHECK(s.txpn == 1000, "a reinstall moved the transmit number to %llu", (unsigned long long)s.txpn);
	CHECK(s.rxpn == 700, "a reinstall moved the receive number to %llu", (unsigned long long)s.rxpn);
	CHECK(!site_install(&s, _AES_, k1, 16, 5000), "the key in place with another number is installed again");
	CHECK(s.txpn == 1000 && s.rxpn == 700, "a reinstall with a higher number moved one: %llu / %llu",
	      (unsigned long long)s.txpn, (unsigned long long)s.rxpn);

	/* another key: the transmit number goes on, the receive number starts over */
	CHECK(site_install(&s, _AES_, k2, 16, 0), "another key is taken for the one in place");
	CHECK(s.txpn == 1000, "a replacement took the transmit number back to %llu", (unsigned long long)s.txpn);
	CHECK(s.rxpn == 0, "the receive number of a replacement starts at %llu, the transmit floor leaked",
	      (unsigned long long)s.rxpn);

	/* the replacement is the key in place now: the guard holds for it too */
	s.txpn = 1200;
	s.rxpn = 40;
	CHECK(!site_install(&s, _AES_, k2, 16, 0), "the replacement in place is installed again");
	CHECK(s.txpn == 1200 && s.rxpn == 40, "a reinstall of the replacement moved a number");
	/* and the key before it is another key again */
	CHECK(site_install(&s, _AES_, k1, 16, 0), "the key before the one in place is a reinstall");
	CHECK(s.txpn == 1200 && s.rxpn == 0, "the old key back: %llu / %llu",
	      (unsigned long long)s.txpn, (unsigned long long)s.rxpn);

	/* a key that comes with a number above the station's: both start there */
	CHECK(site_install(&s, _AES_, k3, 16, 5000), "a third key is refused");
	CHECK(s.txpn == 5000 && s.rxpn == 5000, "a key handed over with a number: %llu / %llu",
	      (unsigned long long)s.txpn, (unsigned long long)s.rxpn);

	/*
	 * A TKIP key too short to hold its MIC keys is not the key in place:
	 * it goes through the install, and the transmit number still does
	 * not go back.
	 */
	memset(&s, 0, sizeof(s));
	CHECK(site_install(&s, _TKIP_, k1, 32, 0), "a first TKIP key is refused");
	s.txpn = 77;
	s.rxpn = 55;
	CHECK(site_install(&s, _TKIP_, k1, 16, 0), "a TKIP key without MIC keys is the one in place");
	CHECK(s.txpn == 77, "a short TKIP key took the transmit number back to %llu", (unsigned long long)s.txpn);

	/* a key taken away and handed over again: not a reinstall, and no number is used twice */
	memset(&s, 0, sizeof(s));
	CHECK(site_install(&s, _AES_, k1, 16, 0), "a first key is refused");
	s.txpn = 300;
	CHECK(site_install(&s, _NO_PRIVACY_, k1, 0, 0), "a removal is taken for a reinstall");
	CHECK(s.txpn == 300, "a removal took the transmit number back to %llu", (unsigned long long)s.txpn);
	CHECK(site_install(&s, _AES_, k1, 16, 0), "the key handed over after its removal is a reinstall");
	CHECK(s.txpn == 300, "the key back after its removal restarts at %llu", (unsigned long long)s.txpn);

	/* any order of the same key, another key, numbers and traffic */
	memset(&s, 0, sizeof(s));
	key_fill(cur, 100);
	CHECK(site_install(&s, _AES_, cur, 16, 0), "a first key is refused");
	for (i = 0; i < 4000; i++) {
		bool same, done;

		lcg = lcg * 6364136223846793005ULL + 1442695040888963407ULL;
		same = (lcg >> 60) & 1;
		seq = (lcg >> 61) & 1 ? (lcg >> 20) & 0xffff : 0;
		s.txpn += (lcg >> 40) & 0xff;
		s.rxpn += (lcg >> 48) & 0xff;
		tx = s.txpn;
		rx = s.rxpn;

		memcpy(next, cur, sizeof(next));
		if (!same)
			next[(lcg >> 32) & 15] ^= (u8)(1 << ((lcg >> 36) & 7));
		done = site_install(&s, _AES_, next, 16, seq);
		CHECK(done == !same, "round %d: a %s key was %s", i, same ? "same" : "new", done ? "installed" : "kept");
		CHECK(s.txpn >= tx, "round %d: the transmit number went back from %llu to %llu", i,
		      (unsigned long long)tx, (unsigned long long)s.txpn);
		if (same) {
			CHECK(s.txpn == tx && s.rxpn == rx, "round %d: a reinstall moved a number", i);
		} else {
			CHECK(s.txpn == (seq > tx ? seq : tx), "round %d: transmit number %llu after %llu and %llu", i,
			      (unsigned long long)s.txpn, (unsigned long long)tx, (unsigned long long)seq);
			CHECK(s.rxpn == seq, "round %d: receive number %llu, handed over %llu", i,
			      (unsigned long long)s.rxpn, (unsigned long long)seq);
		}
		memcpy(cur, next, sizeof(cur));
	}
}

/*
 * The station side of a pairwise install, for the AP's entry, as its two
 * handlers run it: the entry's cipher is the BSS's whatever the call names,
 * the port opens with a key, and "none" takes the key away
 * (rtw_pairwise_key_remove(), behind the handler's own stores).
 */
static bool site_install_sta(struct site *s, u8 bss_cipher, u8 cipher, const u8 *k, u32 len, u64 seq)
{
	if (pairwise_same(&s->sta, cipher, k, len))
		return false;
	s->sta.dot118021XPrivacy = bss_cipher;
	memcpy(s->sta.dot118021x_UncstKey.skey, k, len > 16 ? 16 : len);
	if (cipher == _TKIP_) {
		memcpy(s->sta.dot11tkiptxmickey.skey, k + 16, 8);
		memcpy(s->sta.dot11tkiprxmickey.skey, k + 24, 8);
	}
	if (cipher != _NO_PRIVACY_)
		s->sta.ieee8021x_blocked = _FALSE;
	s->txpn = rtw_tx_key_first_pn(seq, s->txpn);
	s->rxpn = seq;
	s->sta.bpairwise_key_installed = _TRUE;
	if (cipher == _NO_PRIVACY_)
		rtw_pairwise_key_remove(&s->sta);
	return true;
}

static int site_no_key(const struct site *s)
{
	static const u8 zero[16];

	return s->sta.bpairwise_key_installed == _FALSE
	       && !memcmp(&s->sta.dot118021x_UncstKey, zero, 16)
	       && !memcmp(&s->sta.dot11tkiptxmickey, zero, 16)
	       && !memcmp(&s->sta.dot11tkiprxmickey, zero, 16);
}

/*
 * A station's pairwise key taken away. Nothing of it stays in the entry:
 * left there with the BSS's cipher, the open port and the mark, it went on
 * encrypting, the set-key command wrote it back to the CAM, and the same
 * key handed over afterwards was the one in place, which changes nothing.
 */
static void test_remove_site(void)
{
	static const u8 zero[32];
	struct site s;
	u8 k1[32], k2[32];

	key_fill(k1, 1);
	key_fill(k2, 2);

	/* a join leaves the port shut; the first key opens it */
	memset(&s, 0, sizeof(s));
	s.sta.ieee8021x_blocked = _TRUE;
	CHECK(site_install_sta(&s, _TKIP_, _TKIP_, k1, 32, 0), "a first key is refused");
	CHECK(s.sta.ieee8021x_blocked == _FALSE && s.sta.bpairwise_key_installed == _TRUE,
	      "a first key: port %u, mark %u", s.sta.ieee8021x_blocked, s.sta.bpairwise_key_installed);
	s.txpn = 300;
	s.rxpn = 200;

	CHECK(site_install_sta(&s, _TKIP_, _NO_PRIVACY_, k1, 0, 0), "a removal is taken for a reinstall");
	CHECK(s.sta.ieee8021x_blocked == _TRUE, "a key taken away leaves the port open");
	CHECK(s.sta.bpairwise_key_installed == _FALSE, "a key taken away leaves the station marked as having one");
	CHECK(!memcmp(&s.sta.dot118021x_UncstKey, zero, 16), "a key taken away leaves its bytes");
	CHECK(!memcmp(&s.sta.dot11tkiptxmickey, zero, 16), "a key taken away leaves its TX MIC key");
	CHECK(!memcmp(&s.sta.dot11tkiprxmickey, zero, 16), "a key taken away leaves its RX MIC key");
	CHECK(s.sta.dot118021XPrivacy == _TKIP_, "a key taken away changed the BSS's cipher to %u", s.sta.dot118021XPrivacy);
	CHECK(s.txpn == 300, "a removal took the transmit number back to %llu", (unsigned long long)s.txpn);

	/* a second removal finds nothing to take and leaves the port shut */
	CHECK(site_install_sta(&s, _TKIP_, _NO_PRIVACY_, k1, 0, 0), "a second removal is taken for a reinstall");
	CHECK(s.sta.ieee8021x_blocked == _TRUE && site_no_key(&s), "a second removal left a key or opened the port");

	/* the key it had, handed over again: a first key, with the port and the mark of one */
	CHECK(site_install_sta(&s, _TKIP_, _TKIP_, k1, 32, 0), "the key handed over after its removal is the one in place");
	CHECK(s.sta.ieee8021x_blocked == _FALSE && s.sta.bpairwise_key_installed == _TRUE
	      && !memcmp(s.sta.dot118021x_UncstKey.skey, k1, 16), "the key back after its removal is not in place");
	CHECK(s.txpn == 300, "the key back after its removal restarts at %llu", (unsigned long long)s.txpn);

	/* a removal that carries key bytes leaves none of them either */
	CHECK(site_install_sta(&s, _TKIP_, _NO_PRIVACY_, k2, 16, 0), "a removal with key bytes is taken for a reinstall");
	CHECK(s.sta.ieee8021x_blocked == _TRUE && site_no_key(&s), "a removal with key bytes left a key or the port open");

	/* a key of zeroes handed over then is a key, not the zeroes in place */
	CHECK(site_install_sta(&s, _TKIP_, _TKIP_, zero, 32, 0), "a key of zeroes after a removal is taken for the one in place");
	CHECK(s.sta.ieee8021x_blocked == _FALSE && s.sta.bpairwise_key_installed == _TRUE,
	      "a key of zeroes after a removal: port %u, mark %u", s.sta.ieee8021x_blocked, s.sta.bpairwise_key_installed);

}

/*
 * The slots a delete-key request can name beside a station's pairwise key:
 * whether one holds a key, by what the same-key guards recorded and, for
 * WEP, by the stored length.
 */
static void test_shared_slot(void)
{
	struct security_priv sec;
	u8 k[32];
	u32 idx;

	key_fill(k, 9);
	memset(&sec, 0, sizeof(sec));
	for (idx = 0; idx < 8; idx++)
		CHECK(!rtw_shared_key_in_place(&sec, idx), "an empty table holds a key at ID %u", idx);

	/* a group key and a management group key, as their guards record them */
	CHECK(!group_same(&sec, 2, _AES_, k, 16), "a first group key is the one in place");
	CHECK(!rtw_shared_key_in_place(&sec, 2), "a group key ID holds a key before its bytes are in place");
	group_store(&sec, 2, _AES_, k);
	CHECK(!bip_same(&sec, 5, k, 16), "a first BIP key is the one in place");
	for (idx = 0; idx < 8; idx++)
		CHECK(rtw_shared_key_in_place(&sec, idx) == (idx == 2 || idx == 5), "key ID %u after a group key at 2 and a BIP key at 5", idx);
	/* taken away through the guard: the slot is empty again */
	CHECK(!group_same(&sec, 2, _NO_PRIVACY_, k, 0), "a group key's removal is a reinstall");
	CHECK(!rtw_shared_key_in_place(&sec, 2), "a group key taken away is still in place");

	/*
	 * WEP keys: whatever the cipher is now (a slot keeps its key when the
	 * cipher changes, and is taken away under any), only a slot with a key,
	 * only IDs 0 to 3
	 */
	memset(&sec, 0, sizeof(sec));
	sec.dot11DefKeylen[1] = 5;
	sec.dot11DefKeylen[5] = 13;
	CHECK(rtw_shared_key_in_place(&sec, 1), "a WEP key is not found with no WEP cipher");
	sec.dot11PrivacyAlgrthm = _AES_;
	CHECK(rtw_shared_key_in_place(&sec, 1), "a WEP key is not found under CCMP");
	CHECK(!rtw_shared_key_in_place(&sec, 0), "an empty WEP slot holds a key under CCMP");
	sec.dot11PrivacyAlgrthm = _WEP104_;
	CHECK(rtw_shared_key_in_place(&sec, 1), "a WEP key in place is not found");
	CHECK(!rtw_shared_key_in_place(&sec, 0), "an empty WEP slot holds a key");
	CHECK(!rtw_shared_key_in_place(&sec, 5), "key ID 5 is a WEP slot");
	sec.dot11PrivacyAlgrthm = _WEP40_;
	CHECK(rtw_shared_key_in_place(&sec, 1), "a WEP40 key in place is not found");
	/* a key ID no slot has */
	sec.grp_key_in_place = 0xff;
	CHECK(!rtw_shared_key_in_place(&sec, 6) && !rtw_shared_key_in_place(&sec, 7) && !rtw_shared_key_in_place(&sec, 40),
	      "a key ID above 5 holds a key");
}

/*
 * A group-addressed frame names its key ID. Software decrypts it, and checks
 * its Michael MIC, only with a key ID that holds a key: an empty one holds
 * zeroes, which anyone can make a frame under.
 */
static void test_group_slot_ready(void)
{
	struct security_priv sec;
	u8 k[32];
	u32 idx;

	key_fill(k, 11);
	memset(&sec, 0, sizeof(sec));
	for (idx = 0; idx < 8; idx++)
		CHECK(!rtw_group_key_slot_ready(&sec, idx), "key ID %u is ready with no group key at all", idx);

	/* one group key, at key ID 1: the other key IDs hold none */
	CHECK(!group_same(&sec, 1, _TKIP_, k, 32), "a first group key is the one in place");
	sec.binstallGrpkey = _TRUE;
	CHECK(!rtw_group_key_slot_ready(&sec, 1), "key ID 1 is ready before its bytes are in place");
	group_store(&sec, 1, _TKIP_, k);
	for (idx = 0; idx < 8; idx++)
		CHECK(rtw_group_key_slot_ready(&sec, idx) == (idx == 1), "key ID %u with one group key, at key ID 1", idx);

	/*
	 * A second one after a rekey, into the other key ID: that key ID holds
	 * zeroes until the key's bytes are in place, and a frame anyone made
	 * under them would pass. Ready only from then on, both key IDs after.
	 */
	CHECK(!group_same(&sec, 2, _TKIP_, k, 32), "a group key at another key ID is the one in place");
	CHECK(rtw_group_key_slot_ready(&sec, 1) && !rtw_group_key_slot_ready(&sec, 2),
	      "a rekey into key ID 2 makes it ready before its bytes are in place");
	group_store(&sec, 2, _TKIP_, k);
	CHECK(rtw_group_key_slot_ready(&sec, 1) && rtw_group_key_slot_ready(&sec, 2), "two group keys, one not ready");
	CHECK(!rtw_group_key_slot_ready(&sec, 0) && !rtw_group_key_slot_ready(&sec, 3), "an empty key ID beside two group keys is ready");

	/* a management group key is no key for data frames, and its mark is no group key's */
	CHECK(!bip_same(&sec, 4, k, 16) && !bip_same(&sec, 5, k, 16), "a first BIP key is the one in place");
	CHECK(!rtw_group_key_slot_ready(&sec, 4) && !rtw_group_key_slot_ready(&sec, 5), "a BIP key ID decrypts data frames");
	sec.grp_key_in_place = 0xff;
	CHECK(!rtw_group_key_slot_ready(&sec, 6) && !rtw_group_key_slot_ready(&sec, 40), "a key ID above 3 is ready");

	/* taken away through the guard: empty again */
	sec.grp_key_in_place = (u8)(BIT(1) | BIT(2));
	CHECK(!group_same(&sec, 2, _NO_PRIVACY_, k, 0), "a group key's removal is a reinstall");
	CHECK(rtw_group_key_slot_ready(&sec, 1) && !rtw_group_key_slot_ready(&sec, 2), "a key ID whose key was taken away is ready");
}

static int all_zero(const void *p, size_t len)
{
	const u8 *b = p;
	size_t i;

	for (i = 0; i < len; i++)
		if (b[i])
			return 0;
	return 1;
}

/* a table with a group key at key IDs 1 and 2 (2 the current one), a BIP key at 4 and 5 (5 current) */
static void shared_fill(struct security_priv *sec)
{
	u32 idx;

	memset(sec, 0, sizeof(*sec));
	sec->dot11PrivacyAlgrthm = _AES_;
	sec->dot118021XGrpPrivacy = _TKIP_;
	for (idx = 0; idx < 6; idx++) {
		memset(&sec->dot118021XGrpKey[idx], 0x10 + (int)idx, 16);
		memset(&sec->dot118021XGrptxmickey[idx], 0x20 + (int)idx, 16);
		memset(&sec->dot118021XGrprxmickey[idx], 0x30 + (int)idx, 16);
		memset(&sec->dot11wBIPKey[idx], 0x40 + (int)idx, 16);
		memset(&sec->dot11DefKey[idx], 0x50 + (int)idx, 16);
	}
	sec->grp_key_in_place = (u8)(BIT(1) | BIT(2) | BIT(4) | BIT(5));
	sec->dot118021XGrpKeyid = 2;
	sec->binstallGrpkey = _TRUE;
	sec->dot11wBIPKeyid = 5;
	sec->binstallBIPkey = _TRUE;
}

/*
 * A group key, a management group key or a WEP default key that user space
 * deletes is taken away: nothing of it stays in the table, and the other
 * key IDs keep what they hold.
 */
static void test_shared_remove(void)
{
	struct security_priv sec, before;
	u32 idx;

	/* a group key that is not the current one */
	shared_fill(&sec);
	before = sec;
	rtw_shared_key_remove(&sec, 1);
	CHECK(all_zero(&sec.dot118021XGrpKey[1], 16), "a removed group key's bytes stay");
	CHECK(all_zero(&sec.dot118021XGrptxmickey[1], 16), "a removed group key's TX MIC key stays");
	CHECK(all_zero(&sec.dot118021XGrprxmickey[1], 16), "a removed group key's RX MIC key stays");
	CHECK(sec.grp_key_in_place == (u8)(BIT(2) | BIT(4) | BIT(5)), "mask %02x after key ID 1 went", sec.grp_key_in_place);
	CHECK(sec.binstallGrpkey == _TRUE, "the current group key went with another key ID's");
	CHECK(!rtw_shared_key_in_place(&sec, 1) && !rtw_group_key_slot_ready(&sec, 1), "a removed group key is in place");
	CHECK(rtw_group_key_slot_ready(&sec, 2), "the current group key is not ready after another key ID's removal");
	CHECK(!memcmp(&sec.dot118021XGrpKey[2], &before.dot118021XGrpKey[2], 16)
	      && !memcmp(&sec.dot118021XGrptxmickey[2], &before.dot118021XGrptxmickey[2], 16)
	      && !memcmp(&sec.dot118021XGrprxmickey[2], &before.dot118021XGrprxmickey[2], 16)
	      && !memcmp(sec.dot11wBIPKey, before.dot11wBIPKey, sizeof(sec.dot11wBIPKey)), "another key ID's key changed");
	CHECK(sec.binstallBIPkey == _TRUE, "a group key's removal took the BIP key");
	/* the same key handed over again is a first key */
	CHECK(!group_same(&sec, 1, _TKIP_, (const u8 *)&before.dot118021XGrpKey[1], 16), "a removed group key is still the one in place");

	/* the current group key: no group key is installed afterwards */
	shared_fill(&sec);
	rtw_shared_key_remove(&sec, 2);
	CHECK(sec.binstallGrpkey == _FALSE, "a group key is installed after the current one went");
	CHECK(all_zero(&sec.dot118021XGrpKey[2], 16) && all_zero(&sec.dot118021XGrptxmickey[2], 16)
	      && all_zero(&sec.dot118021XGrprxmickey[2], 16), "the current group key's bytes stay");
	CHECK(sec.grp_key_in_place == (u8)(BIT(1) | BIT(4) | BIT(5)), "mask %02x after the current group key went", sec.grp_key_in_place);
	for (idx = 0; idx < 4; idx++)
		CHECK(!rtw_group_key_slot_ready(&sec, idx), "key ID %u decrypts after the current group key went", idx);

	/* a key ID that holds nothing: nothing changes */
	shared_fill(&sec);
	before = sec;
	rtw_shared_key_remove(&sec, 0);
	rtw_shared_key_remove(&sec, 3);
	rtw_shared_key_remove(&sec, 6);
	rtw_shared_key_remove(&sec, 40);
	CHECK(!memcmp(&sec, &before, sizeof(sec)), "the removal of a key ID without a key changed the table");

	/* management group keys: the old one, then the current one */
	shared_fill(&sec);
	before = sec;
	rtw_shared_key_remove(&sec, 4);
	CHECK(all_zero(&sec.dot11wBIPKey[4], 16), "a removed BIP key's bytes stay");
	CHECK(sec.grp_key_in_place == (u8)(BIT(1) | BIT(2) | BIT(5)), "mask %02x after BIP key ID 4 went", sec.grp_key_in_place);
	CHECK(sec.binstallBIPkey == _TRUE, "the current BIP key went with the other key ID's");
	CHECK(!memcmp(&sec.dot11wBIPKey[5], &before.dot11wBIPKey[5], 16)
	      && !memcmp(sec.dot118021XGrpKey, before.dot118021XGrpKey, sizeof(sec.dot118021XGrpKey)), "another key changed with BIP key ID 4");
	CHECK(sec.binstallGrpkey == _TRUE, "a BIP key's removal took the group key");
	rtw_shared_key_remove(&sec, 5);
	CHECK(sec.binstallBIPkey == _FALSE, "a BIP key is installed after the current one went");
	CHECK(all_zero(&sec.dot11wBIPKey[5], 16), "the current BIP key's bytes stay");
	CHECK(sec.grp_key_in_place == (u8)(BIT(1) | BIT(2)), "mask %02x after both BIP keys went", sec.grp_key_in_place);
	CHECK(!bip_same(&sec, 5, (const u8 *)&before.dot11wBIPKey[5], 16), "a removed BIP key is still the one in place");

	/* WEP default keys: whatever the cipher is now, CCMP here, then WEP */
	shared_fill(&sec);
	sec.grp_key_in_place = 0;
	sec.dot11DefKeylen[0] = 13;
	sec.dot11DefKeylen[2] = 5;
	sec.dot11DefKeylen[3] = 13;
	sec.key_mask = (u8)(BIT(0) | BIT(2) | BIT(3));
	memset(&sec.dot11DefKey[2], 0x5a, 16);
	before = sec;
	rtw_shared_key_remove(&sec, 2);
	CHECK(sec.dot11DefKeylen[2] == 0 && all_zero(&sec.dot11DefKey[2], 16), "a WEP key stays while the cipher is CCMP");
	CHECK(sec.key_mask == (u8)(BIT(0) | BIT(3)) && sec.dot11PrivacyAlgrthm == before.dot11PrivacyAlgrthm,
	      "key mask %02x, cipher %u after WEP key 2 went under CCMP", sec.key_mask, sec.dot11PrivacyAlgrthm);
	sec.dot11PrivacyAlgrthm = _WEP104_;
	before = sec;
	rtw_shared_key_remove(&sec, 3);
	CHECK(sec.dot11DefKeylen[3] == 0, "a removed WEP key keeps its length");
	CHECK(all_zero(&sec.dot11DefKey[3], 16), "a removed WEP key's bytes stay");
	CHECK(sec.key_mask == (u8)BIT(0), "key mask %02x after WEP key 3 went", sec.key_mask);
	CHECK(sec.dot11DefKeylen[0] == 13 && !memcmp(&sec.dot11DefKey[0], &before.dot11DefKey[0], 16), "another WEP key changed");
	CHECK(!rtw_shared_key_in_place(&sec, 3) && rtw_shared_key_in_place(&sec, 0), "the wrong WEP slot is empty");
}

/*
 * The keys an interface itself encrypts with are read when a frame is sent:
 * the WEP default key that is the transmit key, and an AP's current group
 * key. A station's group keys only decrypt.
 */
static void test_shared_tx_in_use(void)
{
	struct security_priv sec;
	u32 idx;

	shared_fill(&sec);
	for (idx = 0; idx < 8; idx++) {
		CHECK(!rtw_shared_key_tx_in_use(&sec, idx, 0), "a station transmits with group key ID %u", idx);
		CHECK(rtw_shared_key_tx_in_use(&sec, idx, 1) == (idx == 2 || idx == 5),
		      "an AP and key ID %u, the current group key being 2 and the current BIP key 5", idx);
	}
	/* a current key ID that holds no key, or no group key installed */
	sec.grp_key_in_place = (u8)BIT(1);
	CHECK(!rtw_shared_key_tx_in_use(&sec, 2, 1), "an AP transmits with an empty key ID");
	sec.grp_key_in_place = (u8)(BIT(1) | BIT(2));
	sec.binstallGrpkey = _FALSE;
	CHECK(!rtw_shared_key_tx_in_use(&sec, 2, 1), "an AP transmits with a group key that is not installed");

	/* WEP: the transmit key, station or AP; not the other slots, not without the cipher */
	shared_fill(&sec);
	sec.grp_key_in_place = 0;
	sec.dot11DefKeylen[0] = 5;
	sec.dot11DefKeylen[1] = 5;
	sec.dot11PrivacyKeyIndex = 1;
	CHECK(!rtw_shared_key_tx_in_use(&sec, 1, 0) && !rtw_shared_key_tx_in_use(&sec, 1, 1), "a WEP slot is a transmit key under CCMP");
	sec.dot11PrivacyAlgrthm = _WEP40_;
	CHECK(rtw_shared_key_tx_in_use(&sec, 1, 0) && rtw_shared_key_tx_in_use(&sec, 1, 1), "the WEP transmit key is not in use");
	CHECK(!rtw_shared_key_tx_in_use(&sec, 0, 0) && !rtw_shared_key_tx_in_use(&sec, 0, 1), "a WEP key that is not the transmit key is in use");
	sec.dot11DefKeylen[1] = 0;
	CHECK(!rtw_shared_key_tx_in_use(&sec, 1, 0), "an empty WEP transmit slot is in use");
	CHECK(!rtw_shared_key_tx_in_use(&sec, 40, 1) && !rtw_shared_key_tx_in_use(&sec, 6, 1), "a key ID above 5 is a transmit key");

	/*
	 * The management group key an AP signs its group-addressed robust
	 * management frames with: the current one of key IDs 4 and 5. A
	 * station only verifies with it.
	 */
	shared_fill(&sec);
	for (idx = 4; idx <= BIP_MAX_KEYID; idx++) {
		CHECK(rtw_shared_key_tx_in_use(&sec, idx, 1) == (idx == 5), "an AP and BIP key ID %u, the current one being 5", idx);
		CHECK(!rtw_shared_key_tx_in_use(&sec, idx, 0), "a station signs with BIP key ID %u", idx);
	}
	sec.grp_key_in_place = (u8)(BIT(1) | BIT(2) | BIT(4));
	CHECK(!rtw_shared_key_tx_in_use(&sec, 5, 1), "an AP signs with an empty BIP key ID");
	sec.grp_key_in_place = (u8)(BIT(1) | BIT(2) | BIT(4) | BIT(5));
	sec.binstallBIPkey = _FALSE;
	CHECK(!rtw_shared_key_tx_in_use(&sec, 5, 1), "an AP signs with a BIP key that is not installed");
	/* the group key's checks do not answer for a BIP key ID, nor the other way round */
	shared_fill(&sec);
	sec.binstallGrpkey = _FALSE;
	CHECK(rtw_shared_key_tx_in_use(&sec, 5, 1), "the current BIP key is not in use without a group key");
	CHECK(!rtw_shared_key_tx_in_use(&sec, 2, 1), "a group key that is not installed is in use beside a BIP key");
}

/*
 * Software encryption of a frame that waited in a queue: a group-addressed
 * TKIP or CCMP frame and every WEP frame are encrypted with a key of the
 * interface as it is when the frame is sent. Whether that key is there.
 */
static void test_tx_shared_key(void)
{
	struct security_priv sec;
	u32 idx;

	/*
	 * An AP with group keys at key IDs 1 and 2, the current one 2. A group
	 * frame is encrypted with the key of the key ID it was bound to, which
	 * its IV names: after a rekey, a frame bound before it still names the
	 * key ID of the key before, and that key is there until it is deleted.
	 */
	shared_fill(&sec);
	CHECK(rtw_tx_shared_key_there(&sec, _AES_, 1, 2) && rtw_tx_shared_key_there(&sec, _TKIP_, 1, 2), "a group frame bound to the current key ID finds no key");
	CHECK(rtw_tx_shared_key_there(&sec, _AES_, 1, 1) && rtw_tx_shared_key_there(&sec, _TKIP_, 1, 1), "a group frame bound to the key ID before a rekey finds no key");
	CHECK(!rtw_tx_shared_key_there(&sec, _AES_, 1, 3) && !rtw_tx_shared_key_there(&sec, _TKIP_, 1, 0), "a group frame is encrypted with a key ID that holds no key");
	CHECK(!rtw_tx_shared_key_there(&sec, _AES_, 1, 4) && !rtw_tx_shared_key_there(&sec, _AES_, 1, 5), "a group frame is encrypted with a management group key's ID");
	CHECK(!rtw_tx_shared_key_there(&sec, _AES_, 1, 40), "a group frame is encrypted with a key ID outside the table");
	CHECK(rtw_tx_shared_key_there(&sec, _AES_, 0, 3) && rtw_tx_shared_key_there(&sec, _TKIP_, 0, 3), "a unicast frame is refused with the group key in place");
	/* the key ID the frame was bound to is deleted after the rekey: its mark goes first */
	sec.grp_key_in_place &= (u8)~BIT(1);
	CHECK(!rtw_tx_shared_key_there(&sec, _AES_, 1, 1), "a group frame is encrypted under a deleted key ID");
	CHECK(rtw_tx_shared_key_there(&sec, _AES_, 1, 2), "a group frame bound to the current key ID is refused after another key ID went");
	/* the current key ID changes: a frame is not moved to it */
	shared_fill(&sec);
	sec.dot118021XGrpKeyid = 3;
	CHECK(rtw_tx_shared_key_there(&sec, _AES_, 1, 2), "a group frame bound to key ID 2 is refused because the current key ID holds no key");
	/* the BSS stopped: the state is zeroed, the flag first */
	shared_fill(&sec);
	sec.binstallGrpkey = _FALSE;
	CHECK(!rtw_tx_shared_key_there(&sec, _AES_, 1, 2) && !rtw_tx_shared_key_there(&sec, _TKIP_, 1, 1), "a group frame is encrypted with no group key installed");
	CHECK(rtw_tx_shared_key_there(&sec, _AES_, 0, 2) && rtw_tx_shared_key_there(&sec, _TKIP_, 0, 2), "a unicast frame, which carries its key, is refused without a group key");
	memset(&sec, 0, sizeof(sec));
	CHECK(!rtw_tx_shared_key_there(&sec, _AES_, 1, 0) && !rtw_tx_shared_key_there(&sec, _TKIP_, 1, 1), "a group frame is encrypted under a zeroed state");
	CHECK(rtw_tx_shared_key_there(&sec, _AES_, 0, 0), "a unicast frame is refused under a zeroed state");

	/*
	 * WEP: the default key of the slot the frame was bound to (keyid, the
	 * transmit index when it was bound), group-addressed or not
	 */
	shared_fill(&sec);
	sec.dot11PrivacyAlgrthm = _WEP104_;
	for (idx = 0; idx < 4; idx++) {
		CHECK(!rtw_tx_shared_key_there(&sec, _WEP104_, 0, idx) && !rtw_tx_shared_key_there(&sec, _WEP40_, 1, idx), "a WEP frame is encrypted with empty slot %u", idx);
		sec.dot11DefKeylen[idx] = 13;
		CHECK(rtw_tx_shared_key_there(&sec, _WEP104_, 0, idx) && rtw_tx_shared_key_there(&sec, _WEP104_, 1, idx), "a WEP frame finds no key in slot %u", idx);
		sec.dot11DefKeylen[idx] = 5;
		CHECK(rtw_tx_shared_key_there(&sec, _WEP40_, 0, idx), "a WEP40 frame finds no key in slot %u", idx);
		sec.dot11DefKeylen[idx] = 0;
	}
	/*
	 * The transmit index moved from 1 to 2 while a frame bound to slot 1
	 * waited: the frame takes slot 1, which its IV names, whatever slot 2
	 * holds.
	 */
	sec.dot11DefKeylen[1] = 13;
	sec.dot11PrivacyKeyIndex = 2;
	CHECK(rtw_tx_shared_key_there(&sec, _WEP104_, 0, 1), "a WEP frame bound to slot 1 is refused because the transmit index moved to an empty slot");
	sec.dot11DefKeylen[2] = 13;
	sec.dot11DefKeylen[1] = 0;
	CHECK(!rtw_tx_shared_key_there(&sec, _WEP104_, 0, 1), "a WEP frame bound to slot 1 is encrypted after its slot was emptied, because the transmit index holds a key");
	sec.dot11DefKeylen[2] = 0;
	/* a length no key has, and a slot outside the table */
	sec.dot11PrivacyKeyIndex = 1;
	sec.dot11DefKeylen[1] = 3;
	CHECK(!rtw_tx_shared_key_there(&sec, _WEP40_, 0, 1), "a WEP frame is encrypted with a 3-byte key");
	sec.dot11DefKeylen[1] = 16;
	CHECK(!rtw_tx_shared_key_there(&sec, _WEP104_, 0, 1), "a WEP frame is encrypted with a 16-byte key");
	sec.dot11DefKeylen[4] = 13;
	sec.dot11DefKeylen[5] = 13;
	sec.dot11PrivacyKeyIndex = 4;
	CHECK(!rtw_tx_shared_key_there(&sec, _WEP104_, 0, 4), "a WEP frame is encrypted with slot 4");
	CHECK(!rtw_tx_shared_key_there(&sec, _WEP104_, 0, 0x7fffffff), "a WEP frame is encrypted with a slot outside the table");
	/* a WEP slot does not stand in for the group key, nor the group key for a WEP slot */
	shared_fill(&sec);
	CHECK(!rtw_tx_shared_key_there(&sec, _WEP104_, 1, 0), "a WEP frame is encrypted because a group key is installed");
	sec.binstallGrpkey = _FALSE;
	sec.dot11DefKeylen[0] = 13;
	CHECK(!rtw_tx_shared_key_there(&sec, _AES_, 1, 0), "a group CCMP frame is encrypted because a WEP slot holds a key");
	/* a frame that is not encrypted, or by a cipher with its own keys, is not this rule's */
	memset(&sec, 0, sizeof(sec));
	CHECK(rtw_tx_shared_key_there(&sec, _NO_PRIVACY_, 1, 0) && rtw_tx_shared_key_there(&sec, _NO_PRIVACY_, 0, 0), "a frame without a cipher is refused");
}

void test_keys(void)
{
	test_tx_shared_key();
	test_shared_remove();
	test_shared_tx_in_use();
	test_group_slot_ready();
	test_alg_cipher();
	test_wep_key_len();
	test_wep_key_copy();
	test_key_len_covers();
	test_key_idx_ok();
	test_pairwise();
	test_group();
	test_bip();
	test_install_site();
	test_remove_site();
	test_shared_slot();
}
