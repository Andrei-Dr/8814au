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
#define _RTL8814AU_RECV_C_

/* #include <drv_types.h> */
#include <rtl8814a_hal.h>

int	rtl8814au_init_recv_priv(_adapter *padapter)
{
#ifdef CONFIG_RTW_RX_AGG_ADAPTIVE
	struct rtw_rx_agg *agg = &padapter->recvpriv.rx_agg;

	mutex_init(&agg->mutex);
	_init_workitem(&agg->burst_work, rtl8814au_rx_agg_burst_work, padapter);
	/* until the hardware is initialized: the fixed setting, nothing counted as full */
	agg->ctl.state = RTW_RX_AGG_ACTIVE;
	agg->ctl.full_len = ~0U;
#endif
	return usb_init_recv_priv(padapter, INTERRUPT_MSG_FORMAT_LEN);
}

void rtl8814au_free_recv_priv(_adapter *padapter)
{
#ifdef CONFIG_RTW_RX_AGG_ADAPTIVE
	/*
	 * Set up in rtl8814au_init_recv_priv(). The primary adapter is zeroed
	 * at allocation, so when its init fails before that call, func is NULL
	 * and there is nothing to cancel. The guard does not cover a virtual
	 * adapter: it starts as a byte copy of the primary
	 * (rtw_drv_add_vir_if()), and when its own init fails before
	 * _rtw_init_recv_priv(), the recv_priv it frees still names the
	 * primary as its adapter, so this runs on the primary itself.
	 */
	if (padapter->recvpriv.rx_agg.burst_work.func)
		_cancel_workitem_sync(&padapter->recvpriv.rx_agg.burst_work);
#endif
	usb_free_recv_priv(padapter, INTERRUPT_MSG_FORMAT_LEN);
}
