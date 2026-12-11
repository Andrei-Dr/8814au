/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the set-key guard of core/rtw_security.c (keys_extract.h) needs from
 * the driver's headers: the key slots it reads and writes, and the cipher
 * constants. The structures hold only the fields the guard names; the
 * constants are checked against the headers that define them by the
 * Makefile rule of keys_extract.h, so they cannot drift.
 */
#ifndef __KEYS_SHIM_H__
#define __KEYS_SHIM_H__

#include <stdbool.h>
#include <string.h>
#include "rxparse_host.h"
#include "rtw_rx_pn.h"

typedef unsigned int uint;

#define _TRUE	1
#define _FALSE	0
#define BIT(x)	(1 << (x))
#define is_wep_enc(alg)	(((alg) == _WEP40_) || ((alg) == _WEP104_))	/* include/rtw_security.h */
#define _rtw_memset(d, c, n)	memset((d), (c), (n))
#define _rtw_memcpy(d, s, n)	memcpy((d), (s), (n))
/* the order of stores matters to readers on other CPUs only; the tests run on one */
#define smp_wmb()	__atomic_thread_fence(__ATOMIC_RELEASE)

#define CONFIG_IEEE80211W

#define _NO_PRIVACY_	0x0	/* include/rtw_security.h */
#define _WEP40_		0x1	/* include/rtw_security.h */
#define _TKIP_		0x2	/* include/rtw_security.h */
#define _AES_		0x4	/* include/rtw_security.h */
#define _WEP104_	0x5	/* include/rtw_security.h */
#define _BIP_		0x8	/* include/rtw_security.h */
#define BIP_MAX_KEYID	5	/* include/ieee80211.h */
#define WEP_KEYS	4	/* include/ieee80211.h */

union Keytype {
	u8 skey[16];
	u32 lkey[4];
};

struct security_priv {
	u32 dot11PrivacyAlgrthm;
	u32 dot11DefKeylen[6];
	u32 dot118021XGrpPrivacy;
	union Keytype dot118021XGrpKey[6];
	union Keytype dot118021XGrptxmickey[6];
	union Keytype dot118021XGrprxmickey[6];
	u8 grp_key_in_place;
	union Keytype dot11wBIPKey[6];
	u8 binstallGrpkey;
	u8 binstallBIPkey;
	u8 key_mask;
	u32 dot11PrivacyKeyIndex;
	u32 dot118021XGrpKeyid;
	u32 dot11wBIPKeyid;
	union Keytype dot11DefKey[6];
};

struct sta_info {
	uint ieee8021x_blocked;
	uint dot118021XPrivacy;
	union Keytype dot11tkiptxmickey;
	union Keytype dot11tkiprxmickey;
	union Keytype dot118021x_UncstKey;
	u8 bpairwise_key_installed;
};

#endif /* __KEYS_SHIM_H__ */
