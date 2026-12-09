/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the module's functions of the receive configuration register need,
 * for the host test: the types and fields they use, and the register access
 * and HAL entry points, which main.c defines over a model of the register.
 * The functions themselves are the module's, cut out of hal/hal_com.c
 * (extract.h).
 */
#ifndef RCR_UPDATE_SHIM_H
#define RCR_UPDATE_SHIM_H

#include <stdbool.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

#define _SUCCESS 1
#define _FAIL 0
#define BIT(n) (1u << (n))

/* REG_RCR and its bits, as the module has them */
#include "hal_com_reg.h"

typedef struct hal_com_data {
	u32 ReceiveConfig;
} HAL_DATA_TYPE, *PHAL_DATA_TYPE;

typedef struct _ADAPTER {
	HAL_DATA_TYPE *HalData;
} _adapter, ADAPTER, *PADAPTER;

#define GET_HAL_DATA(a) ((a)->HalData)

enum { HW_VAR_RCR = 1 };

u32 rtw_read32(_adapter *adapter, u32 addr);
int rtw_write32(_adapter *adapter, u32 addr, u32 val);
u8 rtw_hal_set_hwreg(_adapter *adapter, u8 variable, u8 *val);
void rtw_hal_get_hwreg(_adapter *adapter, u8 variable, u8 *val);

#endif
