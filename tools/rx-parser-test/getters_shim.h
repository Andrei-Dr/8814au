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
#include <string.h>
#include "rxparse_host.h"
#include "rtw_rx_ie.h"

typedef int sint;
typedef unsigned int uint;

#define _TRUE	1
#define _FALSE	0

/* the driver's compare answers _TRUE for equal bytes */
#define _rtw_memcmp(a, b, n)	(memcmp((a), (b), (n)) == 0 ? _TRUE : _FALSE)
#define _rtw_memcpy(d, s, n)	memcpy((d), (s), (n))

#define RTW_GET_LE16(p)	((u16)(((const u8 *)(p))[0] | ((const u8 *)(p))[1] << 8))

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

#endif /* __GETTERS_SHIM_H__ */
