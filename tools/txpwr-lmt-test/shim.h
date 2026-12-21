/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the module's functions under test (extract.h) need of the driver,
 * and nothing more: the types, a list of limit entries, the adapter's
 * registry and HAL fields the lookup reads, and the prints, dropped.
 */
#ifndef TXPWR_LMT_TEST_SHIM_H
#define TXPWR_LMT_TEST_SHIM_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t s32;
typedef u8 BOOLEAN;

#define _TRUE	1
#define _FALSE	0
#define BIT0	0x01
#define BIT1	0x02
#define BIT4	0x10

#define CONFIG_TXPWR_LIMIT	1
#define CONFIG_IEEE80211_BAND_5GHZ
#define DBG_TXPWR_LMT_BAND_CHK	0

/* the driver's own, checked against include/drv_types.h by the Makefile */
#define TXPWR_LMT_REF_VHT_FROM_HT	BIT0
#define TXPWR_LMT_REF_HT_FROM_VHT	BIT1
#define TXPWR_LMT_HAS_CCK_1T	BIT0
#define TXPWR_LMT_HAS_OFDM_1T	BIT4

typedef struct _list {
	struct _list *next, *prev;
} _list;

static inline _list *get_next(_list *l)
{
	return l->next;
}

static inline int rtw_end_of_queue_search(_list *head, _list *plist)
{
	return head == plist ? _TRUE : _FALSE;
}

static inline void _rtw_init_listhead(_list *l)
{
	l->next = l;
	l->prev = l;
}

static inline void rtw_list_insert_tail(_list *n, _list *head)
{
	n->prev = head->prev;
	n->next = head;
	head->prev->next = n;
	head->prev = n;
}

#define LIST_CONTAINOR(ptr, type, member) \
	((type *)((char *)(ptr) - offsetof(type, member)))

typedef int _irqL;
typedef int _mutex;
#define _enter_critical_mutex_lock(m, i)		do { (void)(m); (void)(i); } while (0)
#define _exit_critical_mutex(m, i)		do { (void)(m); (void)(i); } while (0)

#define rtw_zvmalloc(sz)		calloc(1, (sz))
#define _rtw_memcpy(d, s, n)		memcpy((d), (s), (n))
#define _rtw_memcmp(a, b, n)		(memcmp((a), (b), (n)) == 0 ? _TRUE : _FALSE)
#define rtw_min(a, b)			((a) < (b) ? (a) : (b))

#define RTW_PRINT(...)	do { } while (0)
#define RTW_INFO(...)	do { } while (0)
#define RTW_ERR(...)	do { } while (0)
extern unsigned int test_warns;
#define rtw_warn_on(condition)	do { if (condition) test_warns++; } while (0)

#include "consts.h"

struct rf_ctl_t {
	_mutex txpwr_lmt_mutex;
	_list txpwr_lmt_list;
	u8 txpwr_regd_num;
	const char *regd_name;
	u8 txpwr_lmt_2g_cck_ofdm_state;
	u8 txpwr_lmt_5g_cck_ofdm_state;
	u8 txpwr_lmt_5g_20_40_ref;
};

struct hal_spec_t {
	u8 txgi_max;
};

struct registry_priv {
	u8 RegEnableTxPowerLimit;
};

typedef struct hal_com_data {
	u8 EEPROMRegulatory;
} HAL_DATA_TYPE;

struct dvobj_priv;

typedef struct _ADAPTER {
	struct registry_priv registrypriv;
	struct dvobj_priv *dvobj;
} _adapter, ADAPTER, *PADAPTER;

struct dvobj_priv {
	struct rf_ctl_t rf_ctl;
	_adapter *primary;
};

struct dm_struct {
	_adapter *adapter;
};

extern HAL_DATA_TYPE test_hal;
extern struct hal_spec_t test_hal_spec;
#define GET_HAL_DATA(adapter)		((void)(adapter), &test_hal)
#define GET_HAL_SPEC(adapter)		((void)(adapter), &test_hal_spec)
#define adapter_to_dvobj(adapter)	((adapter)->dvobj)
#define adapter_to_rfctl(adapter)	(&(adapter)->dvobj->rf_ctl)
#define rfctl_to_dvobj(rfctl)		LIST_CONTAINOR((rfctl), struct dvobj_priv, rf_ctl)
#define dvobj_get_primary_adapter(d)	((d)->primary)
/* the 8814A is a Jaguar chip */
#define IS_HARDWARE_TYPE_JAGUAR_ALL(adapter)	((void)(adapter), 1)

/* the driver's names (core/rtw_rf.c), the two the functions under test compare with */
#define regd_str(regd)	((regd) == TXPWR_LMT_NONE ? "NONE" : "WW")
#define band_str(b)		""
#define ch_width_str(b)	""
#define txpwr_lmt_rs_str(rs)	""

#endif
