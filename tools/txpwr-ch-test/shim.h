/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the module's functions under test (extract.h) need of the driver,
 * and nothing more: the types, the adapter's wireless mode, the HAL data's
 * tables of TX power indexes (their declarations are checked against
 * hal_data.h by the Makefile), and the warnings, counted.
 */
#ifndef TXPWR_CH_TEST_SHIM_H
#define TXPWR_CH_TEST_SHIM_H

#include <stdint.h>

typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef u8 BOOLEAN;
typedef BOOLEAN *PBOOLEAN;

#define _TRUE	1
#define _FALSE	0

#define CONFIG_IEEE80211_BAND_5GHZ

#include "consts.h"

#define MAX_RF_PATH	4
#define MAX_TX_COUNT	4

/* the wireless mode of the registry: 2.4 and 5 GHz, so every channel number reaches the tables */
#define SUPPORTED_24G_NETTYPE_MSK	0x1
#define SUPPORTED_5G_NETTYPE_MSK	0x2
#define IsSupported24G(NetType) ((NetType) & SUPPORTED_24G_NETTYPE_MSK ? _TRUE : _FALSE)
#define is_supported_5g(NetType) ((NetType) & SUPPORTED_5G_NETTYPE_MSK ? _TRUE : _FALSE)

struct registry_priv {
	u8 wireless_mode;
};

typedef struct _ADAPTER {
	struct registry_priv registrypriv;
} _adapter, ADAPTER, *PADAPTER;

typedef struct hal_com_data {
	u8	Index24G_CCK_Base[MAX_RF_PATH][CENTER_CH_2G_NUM];
	u8	Index24G_BW40_Base[MAX_RF_PATH][CENTER_CH_2G_NUM];
	s8	CCK_24G_Diff[MAX_RF_PATH][MAX_TX_COUNT];
	s8	OFDM_24G_Diff[MAX_RF_PATH][MAX_TX_COUNT];
	s8	BW20_24G_Diff[MAX_RF_PATH][MAX_TX_COUNT];
	s8	BW40_24G_Diff[MAX_RF_PATH][MAX_TX_COUNT];
	u8	Index5G_BW40_Base[MAX_RF_PATH][CENTER_CH_5G_ALL_NUM];
	u8	Index5G_BW80_Base[MAX_RF_PATH][CENTER_CH_5G_80M_NUM];
	s8	OFDM_5G_Diff[MAX_RF_PATH][MAX_TX_COUNT];
	s8	BW20_5G_Diff[MAX_RF_PATH][MAX_TX_COUNT];
	s8	BW40_5G_Diff[MAX_RF_PATH][MAX_TX_COUNT];
	s8	BW80_5G_Diff[MAX_RF_PATH][MAX_TX_COUNT];
} HAL_DATA_TYPE, *PHAL_DATA_TYPE;

extern HAL_DATA_TYPE test_hal;
#define GET_HAL_DATA(adapter)	((void)(adapter), &test_hal)

extern unsigned int test_warns;
#define rtw_warn_on(condition)	do { if (condition) test_warns++; } while (0)
#define RTW_INFO(...)		do { } while (0)

#endif
