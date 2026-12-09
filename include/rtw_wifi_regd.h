/******************************************************************************
 *
 * Copyright(c) 2009-2010 - 2017 Realtek Corporation.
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

#ifndef __RTW_WIFI_REGD_H__
#define __RTW_WIFI_REGD_H__

struct country_code_to_enum_rd {
	u16 countrycode;
	const char *iso_name;
};

enum country_code_type_t {
	COUNTRY_CODE_USER = 0,

	/*add new channel plan above this line */
	COUNTRY_CODE_MAX
};

/* the module parameter: a user regulatory hint selects the channel plan (os_intfs.c, rtw_regd_user.h) */
extern int rtw_regd_user_hint;
/* the command thread has started: a change a user hint is owed is queued to it (wifi_regd.c) */
void rtw_regd_user_cmdthd_started(_adapter *adapter);

void rtw_regd_apply_flags(struct wiphy *wiphy);
/* the wiphy's channel flags follow a channel set the driver changed by itself (wifi_regd.c) */
void rtw_regd_flags_init(struct rf_ctl_t *rfctl);
void rtw_regd_flags_follow(struct rf_ctl_t *rfctl);
void rtw_regd_flags_stop(struct rf_ctl_t *rfctl);
int rtw_regd_init(struct wiphy *wiphy);

#endif /* __RTW_WIFI_REGD_H__ */
