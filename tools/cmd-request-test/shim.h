/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the module's functions that hand work to the command thread need,
 * for the host test: the types and fields they use; the allocator, the
 * command filter and the queue, which main.c defines over a model. The
 * functions themselves are the module's, cut out of core/rtw_cmd.c and
 * os_dep/linux/ioctl_cfg80211.c (extract.h).
 */
#ifndef CMD_REQUEST_SHIM_H
#define CMD_REQUEST_SHIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef int32_t s32;
typedef unsigned int uint;

#define _SUCCESS 1
#define _FAIL 0
#define MAX_CMDSZ 1024
#define RTW_INFO(...) do { } while (0)
#define rtw_warn_on(c) do { (void)(c); } while (0)

struct list_head {
	struct list_head *next, *prev;
};
typedef struct list_head _list;

struct cmd_obj {
	struct _ADAPTER *padapter;
	u32 cmdcode;
	u8 res;
	u8 *parmbuf;
	u32 cmdsz;
	u8 *rsp;
	u32 rspsz;
	struct submit_ctx *sctx;
	_list list;
	struct cmd_obj *next;	/* the model's queue */
};

typedef struct {
	struct cmd_obj *head, *tail;
} _queue;

struct cmd_priv {
	int cmd_queue_sema;	/* the count of the semaphore */
	_queue cmd_queue;
	struct _ADAPTER *padapter;
	unsigned long requests;
	int sctx_mutex;
};

#define PRIMARY_ADAPTER 1
#define VIRTUAL_ADAPTER 2
#define IFACE_ID0 0

struct dvobj_priv {
	struct _ADAPTER *padapters[2];
};

struct security_priv {
	u32 dot11PrivacyAlgrthm;
};

typedef struct _ADAPTER {
	struct dvobj_priv *dvobj;
	int adapter_type;
	struct cmd_priv cmdpriv;
	struct security_priv securitypriv;
	const char *name;
} _adapter, ADAPTER, *PADAPTER;

/* the clear of RCR_AM in the requests that set a WPA IE: as include/rtw_security.h and hal_intf.h have them */
#include <errno.h>
#define _NO_PRIVACY_ 0x0
#define _TKIP_ 0x2
#define _TKIP_WTMIC_ 0x3
#define _AES_ 0x4
#define _WEP40_ 0x1
enum { HW_VAR_OFF_RCR_AM = 7 };
extern u8 null_addr[6];
u8 rtw_hal_set_hwreg(_adapter *padapter, u8 variable, u8 *val);
bool rtw_is_hw_init_completed(_adapter *adapter);

#ifdef CONFIG_CONCURRENT_MODE
#define is_primary_adapter(adapter) ((adapter)->adapter_type == PRIMARY_ADAPTER)
#else
#define is_primary_adapter(adapter) (1)
#endif
#define GET_PRIMARY_ADAPTER(padapter) (((_adapter *)padapter)->dvobj->padapters[IFACE_ID0])

/* the command codes these functions name */
enum { _Set_Drv_Extra = 1, _RunInThreadCMD = 2, _SetOpMode_CMD_ = 3 };
#define GEN_CMD_CODE(cmd) cmd

/* rtw_setopmode_cmd(): its flags, parameter and wait */
#define BIT0 1u
#define BIT1 2u
enum { RTW_CMDF_DIRECTLY = BIT0, RTW_CMDF_WAIT_ACK = BIT1 };
#define H2C_SUCCESS 0
typedef enum {
	Ndis802_11IBSS,
	Ndis802_11Infrastructure,
	Ndis802_11AutoUnknown,
	Ndis802_11InfrastructureMax,
	Ndis802_11APMode,
	Ndis802_11Monitor,
} NDIS_802_11_NETWORK_INFRASTRUCTURE;

struct setopmode_parm {
	u8 mode;
	u8 rsvd[3];
};

struct submit_ctx {
	int status;
};
#define RTW_SCTX_SUBMITTED 0
void rtw_sctx_init(struct submit_ctx *sctx, int timeout_ms);
int rtw_sctx_wait(struct submit_ctx *sctx, const char *msg);
/* rtw_cmd_rules.h: what a caller does after its wait (rtw_cmd_wait()) */
enum rtw_cmd_next {
	RTW_CMD_MADE,
	RTW_CMD_NOT_MADE,
	RTW_CMD_NOT_RUN,
	RTW_CMD_WAIT_MORE,
};
struct cmd_obj;
enum rtw_cmd_next rtw_cmd_wait(_adapter *adapter, struct cmd_obj *obj, struct submit_ctx *sctx, bool *taken_back);
#define _enter_critical_mutex_lock(m, i) do { (void)(m); } while (0)
#define _exit_critical_mutex(m, i) do { (void)(m); } while (0)
u8 setopmode_hdl(_adapter *padapter, u8 *pbuf);

struct drvextra_cmd_parm {
	int ec_id;
	int type;
	int size;
	unsigned char *pbuf;
};

struct RunInThread_param {
	void (*func)(void *);
	void *context;
};

/* as include/rtw_cmd.h has it */
#define init_h2fwcmd_w_parm_no_rsp(pcmd, pparm, code) \
	do {\
		pcmd->cmdcode = code;\
		pcmd->parmbuf = (u8 *)(pparm);\
		pcmd->cmdsz = sizeof (*pparm);\
		pcmd->rsp = NULL;\
		pcmd->rspsz = 0;\
	} while (0)

/* as include/rtw_cmd.h has it, after the change under test */
enum rtw_cmd_req {
	RTW_CMD_REQ_MON_CRC_ERR,
	RTW_CMD_REQ_STA_REAP,
};

void *rtw_zmalloc(u32 sz);
void rtw_mfree(void *p, u32 sz);
void rtw_free_cmd_obj(struct cmd_obj *pcmd);
int rtw_cmd_filter(struct cmd_priv *pcmdpriv, struct cmd_obj *cmd_obj);
int _rtw_enqueue_cmd(_queue *queue, struct cmd_obj *obj, bool to_head);
void _rtw_up_sema(int *sema);
void rtw_set_bit(int nr, unsigned long *addr);
int rtw_test_and_clear_bit(int nr, unsigned long *addr);
void rtw_hal_mon_crc_err_update(_adapter *adapter);
void rtw_sta_reap_ripe(_adapter *padapter);

#endif
