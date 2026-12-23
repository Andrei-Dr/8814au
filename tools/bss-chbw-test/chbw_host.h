/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the functions cut out of core/rtw_ieee80211.c and core/rtw_vht.c need
 * from the driver, in user space. A warning and a log line are counted, not
 * printed: the test requires no warning at all, and reads the log count.
 */
#ifndef __CHBW_HOST_H__
#define __CHBW_HOST_H__

#include <stdio.h>
#include "rtw_rx_ie.h"

typedef int sint;
typedef unsigned int uint;

#define CONFIG_80211N_HT
#define CONFIG_80211AC_VHT

#define _TRUE	1
#define _FALSE	0

extern unsigned int n_warn, n_info;

#define rtw_warn_on(c)	do { if (c) n_warn++; } while (0)
#define RTW_INFO(...)	do { n_info++; if (0) printf(__VA_ARGS__); } while (0)

typedef struct { int unused; } _adapter;
#define FUNC_ADPT_FMT		"%s"
#define FUNC_ADPT_ARG(a)	((void)(a), __func__)

typedef struct _NDIS_802_11_FIXED_IEs {
	u8 Timestamp[8];
	u16 BeaconInterval;
	u16 Capabilities;
} NDIS_802_11_FIXED_IEs;

/* the three fields rtw_bss_get_chbw() reads */
typedef struct {
	struct { u32 DSConfig; } Configuration;
	u32 IELength;
	u8 IEs[768];
} WLAN_BSSID_EX;

#include "chbw_cut.h"

/* the functions as they were before 40 MHz needed a side (base_chbw.c) */
void base_ies_get_chbw(u8 *ies, int ies_len, u8 *ch, u8 *bw, u8 *offset, u8 ht, u8 vht);
void base_check_for_vht20(u8 *ies, int ies_len);

#endif /* __CHBW_HOST_H__ */
