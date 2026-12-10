// SPDX-License-Identifier: GPL-2.0
/*
 * The cipher of a live link: usage link_cipher_test
 *
 * GET_ENCRY_ALGO() gives the cipher a frame to or from a station is sent or
 * taken with, for TX, RX and the key commands. A station's association is
 * made on the interface's security settings, but WEXT writes the next
 * association's settings into the same place while the link is still up.
 * Whatever is written there then, a station whose association is bound to
 * its entry (sec_bound) keeps the cipher it was made with, unicast and
 * group-addressed; an entry with nothing bound (an AP's stations, a TDLS
 * peer) follows the interface as before.
 *
 * The macros and the constants they use are cut out of the driver's
 * headers, not copied.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef unsigned int uint;

#include "link_extract.h"

/* what the macros read of the driver's structs */
struct security_priv {
	u32 dot11AuthAlgrthm;
	u32 dot11PrivacyAlgrthm;
	u32 dot118021XGrpPrivacy;
};
struct sta_info {
	uint dot118021XPrivacy;
	u8 sec_bound;
	u8 sec_auth_algo;
	u8 sec_grp_privacy;
};

#include "link_macros.h"

static unsigned long t_checks, t_failures;

#define CHECK(cond) \
	do { \
		t_checks++; \
		if (!(cond)) { \
			t_failures++; \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
		} \
	} while (0)

static u8 algo(struct security_priv *sec, struct sta_info *sta, int bmc)
{
	u8 a = 0xee;

	GET_ENCRY_ALGO(sec, sta, a, bmc);
	return a;
}

/* the macro on a pointer, as the driver calls it: gcc refuses a NULL test of an address that is never NULL */
static u32 auth_algo(struct security_priv *sec, struct sta_info *sta)
{
	return RTW_STA_AUTH_ALGO(sec, sta);
}

/* what the interface's settings become while the link is up */
static const struct security_priv rewrites[] = {
	{ dot11AuthAlgrthm_Open, _NO_PRIVACY_, _NO_PRIVACY_ },	/* a link's reset, DROP_UNENCRYPTED */
	{ dot11AuthAlgrthm_Shared, _WEP40_, _WEP40_ },		/* WEP keys of a next association */
	{ dot11AuthAlgrthm_8021X, _TKIP_, _TKIP_ },		/* the element of a next association */
	{ dot11AuthAlgrthm_Auto, _NO_PRIVACY_, _NO_PRIVACY_ },
};

int main(void)
{
	struct security_priv sec;
	struct sta_info sta;
	size_t i;

	for (i = 0; i < sizeof(rewrites) / sizeof(rewrites[0]); i++) {
		/* an 802.1X link made with CCMP pairwise and group */
		sec = rewrites[i];
		memset(&sta, 0, sizeof(sta));
		sta.sec_bound = 1;
		sta.sec_auth_algo = dot11AuthAlgrthm_8021X;
		sta.dot118021XPrivacy = _AES_;
		sta.sec_grp_privacy = _AES_;
		CHECK(algo(&sec, &sta, 0) == _AES_);
		CHECK(algo(&sec, &sta, 1) == _AES_);
		CHECK(auth_algo(&sec, &sta) == dot11AuthAlgrthm_8021X);

		/* a WEP link made with a 104-bit key */
		sta.sec_auth_algo = dot11AuthAlgrthm_Open;
		sta.dot118021XPrivacy = _WEP104_;
		sta.sec_grp_privacy = _NO_PRIVACY_;
		CHECK(algo(&sec, &sta, 0) == _WEP104_);
		CHECK(algo(&sec, &sta, 1) == _WEP104_);
		CHECK(auth_algo(&sec, &sta) == dot11AuthAlgrthm_Open);

		/* a WAPI link */
		sta.sec_auth_algo = dot11AuthAlgrthm_WAPI;
		sta.dot118021XPrivacy = _SMS4_;
		CHECK(algo(&sec, &sta, 0) == _SMS4_);
		CHECK(algo(&sec, &sta, 1) == _SMS4_);

		/* an open link: what is written for the next one does not protect it either */
		sta.sec_auth_algo = dot11AuthAlgrthm_Open;
		sta.dot118021XPrivacy = _NO_PRIVACY_;
		CHECK(algo(&sec, &sta, 0) == _NO_PRIVACY_);
		CHECK(algo(&sec, &sta, 1) == _NO_PRIVACY_);
	}

	/* nothing bound: the interface's settings, as before */
	memset(&sta, 0, sizeof(sta));
	sta.dot118021XPrivacy = _AES_;
	sec = (struct security_priv){ dot11AuthAlgrthm_8021X, _AES_, _TKIP_ };
	CHECK(algo(&sec, &sta, 0) == _AES_);
	CHECK(algo(&sec, &sta, 1) == _TKIP_);
	CHECK(auth_algo(&sec, &sta) == dot11AuthAlgrthm_8021X);
	sec = (struct security_priv){ dot11AuthAlgrthm_Shared, _WEP40_, _NO_PRIVACY_ };
	CHECK(algo(&sec, &sta, 0) == _WEP40_);
	CHECK(algo(&sec, &sta, 1) == _WEP40_);
	CHECK(auth_algo(&sec, &sta) == dot11AuthAlgrthm_Shared);
	sec = (struct security_priv){ dot11AuthAlgrthm_Open, _NO_PRIVACY_, _NO_PRIVACY_ };
	CHECK(algo(&sec, &sta, 0) == _NO_PRIVACY_);

	printf("link_cipher_test: %lu checks, %lu failures\n", t_checks, t_failures);
	return t_failures ? 1 : 0;
}
