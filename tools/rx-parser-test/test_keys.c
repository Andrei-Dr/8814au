// SPDX-License-Identifier: GPL-2.0
/*
 * The set-key guard of core/rtw_security.c (keys_extract.h, cut out of the
 * driver's source): which cipher a set-key call names, and whether the key
 * handed over for a pairwise, a group or a management group key slot is the
 * one in place, in which case the caller leaves the slot and its packet
 * numbers alone.
 *
 * The key a call hands over sits in a buffer of exactly key_len bytes, as
 * the ioctl paths allocate it, so a read past it trips the sanitizer.
 */
#include "t.h"
#include "keys_shim.h"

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

static void group_store(struct security_priv *sec, u32 idx, u8 cipher, const u8 *k)
{
	sec->dot118021XGrpPrivacy = cipher;
	memcpy(sec->dot118021XGrpKey[idx].skey, k, 16);
	memcpy(sec->dot118021XGrptxmickey[idx].skey, k + 16, 8);
	memcpy(sec->dot118021XGrprxmickey[idx].skey, k + 24, 8);
}

static bool pairwise_same(struct sta_info *sta, u8 cipher, const u8 *k, u32 len)
{
	u8 *b = t_exact(k, len);
	bool r = rtw_pairwise_key_reinstall(sta, cipher, b, len);

	t_exact_free(b, len);
	return r;
}

static bool group_same(struct security_priv *sec, u32 idx, u8 cipher, const u8 *k, u32 len)
{
	u8 *b = t_exact(k, len);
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
		CHECK(sec.grp_key_in_place == BIT(idx), "key ID %u: a new key not remembered (mask %02x)", idx,
		      sec.grp_key_in_place);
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

	/* key IDs 4 and 5 are not group (data) key IDs: no answer, no bookkeeping */
	memset(&sec, 0, sizeof(sec));
	key_fill(k, 40);
	for (idx = 4; idx <= BIP_MAX_KEYID; idx++) {
		group_store(&sec, idx, _AES_, k);
		sec.grp_key_in_place = 0x0f;
		CHECK(!group_same(&sec, idx, _AES_, k, 16), "key ID %u: a group key reinstall", idx);
		CHECK(sec.grp_key_in_place == 0x0f, "key ID %u changed the mask to %02x", idx, sec.grp_key_in_place);
		CHECK(!group_same(&sec, idx, _NO_PRIVACY_, k, 0), "key ID %u: removal", idx);
		CHECK(sec.grp_key_in_place == 0x0f, "key ID %u removal changed the mask to %02x", idx,
		      sec.grp_key_in_place);
	}
}

static bool bip_same(struct security_priv *sec, u32 idx, const u8 *k, u32 len)
{
	u8 *b = t_exact(k, len);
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

void test_keys(void)
{
	test_alg_cipher();
	test_pairwise();
	test_group();
	test_bip();
}
