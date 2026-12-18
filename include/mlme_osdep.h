/******************************************************************************
 *
 * Copyright(c) 2007 - 2017 Realtek Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of version 2 of the GNU General Public License as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 *****************************************************************************/
#ifndef	__MLME_OSDEP_H_
#define __MLME_OSDEP_H_

extern void rtw_os_indicate_disconnect(_adapter *adapter, u16 reason, u8 locally_generated);
extern void rtw_os_indicate_connect(_adapter *adapter);
void rtw_os_indicate_scan_done(_adapter *padapter, bool aborted);
extern void rtw_report_sec_ie(_adapter *adapter, u8 authmode, u8 *sec_ie);

/* the security state and the reset a disconnect queues for it: rtw_sec_epoch.h */
void rtw_reset_securitypriv(_adapter *adapter, u32 stamp);
u32 rtw_sec_reset_stamp(_adapter *adapter);
void rtw_sec_next_assoc(_adapter *adapter);
void rtw_sec_next_setting(_adapter *adapter);
void rtw_sec_leave_link(_adapter *adapter);
void rtw_sec_join_begin(_adapter *adapter, bool issued);
void rtw_sec_join_by_user(_adapter *adapter);
bool rtw_sec_join_lesser_now(_adapter *adapter);
bool rtw_sec_join_issue_now(_adapter *adapter);
void rtw_sec_join_failed(_adapter *adapter);
void rtw_sec_assoc_abandoned(_adapter *adapter);
void rtw_sec_join_no_bss(_adapter *adapter);

#endif /* _MLME_OSDEP_H_ */
