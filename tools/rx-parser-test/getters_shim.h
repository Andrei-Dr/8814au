/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the element and attribute getters of core/rtw_ieee80211.c need from
 * the driver's headers, for the host build of getters_extract.h. The values
 * are checked against the headers that define them by the Makefile rule of
 * getters_extract.h, so they cannot drift.
 */
#ifndef __GETTERS_SHIM_H__
#define __GETTERS_SHIM_H__

#include <limits.h>
#include <stdbool.h>
#include <string.h>
#include "rxparse_host.h"
#include "rtw_rx_ie.h"

typedef int sint;
typedef unsigned int uint;

#define _TRUE	1
#define _FALSE	0
#define _FAIL		0	/* include/osdep_service.h */
#define _SUCCESS	1	/* include/osdep_service.h */
#ifndef BIT
#define BIT(x)	(1 << (x))	/* include/basic_types.h */
#endif
#define _rtw_memset(d, c, n)	memset((d), (c), (n))

/* the driver's compare answers _TRUE for equal bytes */
#define _rtw_memcmp(a, b, n)	(memcmp((a), (b), (n)) == 0 ? _TRUE : _FALSE)
#define _rtw_memcpy(d, s, n)	memcpy((d), (s), (n))
#define _rtw_memmove(d, s, n)	memmove((d), (s), (n))

#define RTW_GET_LE16(p)	((u16)(((const u8 *)(p))[0] | ((const u8 *)(p))[1] << 8))
#define RTW_PUT_LE16(p, v)	do { (p)[0] = (u8)((u16)(v) & 0xff); (p)[1] = (u8)((u16)(v) >> 8); } while (0)

/* the getters warn about a caller's mistake; the tests count the warnings */
extern unsigned long t_getter_warnings;
#define rtw_warn_on(c)	do { if (c) t_getter_warnings++; } while (0)

#define MAX_IE_SZ			768	/* include/wlan_bssdef.h */
#define _WPA_IE_ID_			0xdd	/* include/rtw_security.h */
#define _WPA2_IE_ID_			0x30	/* include/rtw_security.h */
#define _WAPI_IE_			68	/* include/wifi.h */
#define _VENDOR_SPECIFIC_IE_		221	/* include/wifi.h */
#define _TIMESTAMP_			8	/* include/wifi.h */
#define _BEACON_ITERVAL_		2	/* include/wifi.h */
#define _CAPABILITY_			2	/* include/wifi.h */
#define WLAN_EID_VENDOR_SPECIFIC	221	/* include/ieee80211.h */
#define WLAN_EID_RSN			48	/* include/ieee80211.h */

/*
 * For rtw_ies_get_chbw() and rtw_action_frame_parse(). The default build
 * has both of these; enumerators cannot be cut out of their headers like
 * the macros are, so they are repeated here and checked the same way.
 */
#define CONFIG_80211N_HT
#define CONFIG_80211AC_VHT

#define EID_HTCapability		45	/* include/wifi.h */
#define EID_HTInfo			61	/* include/wifi.h */
#define EID_VHTOperation		192	/* include/wifi.h */
#define SCA				1	/* include/ieee80211.h */
#define SCB				3	/* include/ieee80211.h */
#define RTW_WLAN_CATEGORY_P2P		0x7f	/* include/ieee80211.h */
#define ACT_PUBLIC_MAX			16	/* include/ieee80211.h: the enumerator behind 15 */
#define CHANNEL_WIDTH_20		0	/* include/cmn_info/rtw_sta_info.h */
#define CHANNEL_WIDTH_40		1	/* include/cmn_info/rtw_sta_info.h */
#define CHANNEL_WIDTH_80		2	/* include/cmn_info/rtw_sta_info.h */

/* include/ieee80211.h */
struct rtw_ieee80211_hdr_3addr {
	u16 frame_ctl;
	u16 duration_id;
	u8 addr1[6];
	u8 addr2[6];
	u8 addr3[6];
	u16 seq_ctl;
} __attribute__((packed));
_Static_assert(sizeof(struct rtw_ieee80211_hdr_3addr) == 24, "the three-address header is 24 bytes");

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "the host tests read little-endian fields in place"
#endif
#define le16_to_cpu(x)	((u16)(x))

#define RTW_INFO(...)	do { } while (0)

#endif /* __GETTERS_SHIM_H__ */
