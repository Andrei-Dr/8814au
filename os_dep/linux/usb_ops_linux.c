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
#define _USB_OPS_LINUX_C_

#include <drv_types.h>
#include <hal_data.h>
#include <rtw_sreset.h>
#include <rtw_inject_tstamp.h>
#include <rtw_usb_tx_status.h>

struct rtw_async_write_data {
	u8 data[VENDOR_CMD_MAX_DATA_LEN];
	struct usb_ctrlrequest dr;
};

int usbctrl_vendorreq(struct intf_hdl *pintfhdl, u8 request, u16 value, u16 index, void *pdata, u16 len, u8 requesttype)
{
	_adapter	*padapter = pintfhdl->padapter;
	struct dvobj_priv  *pdvobjpriv = adapter_to_dvobj(padapter);
	struct usb_device *udev = pdvobjpriv->pusbdev;

	unsigned int pipe;
	int status = 0;
#ifdef CONFIG_USB_VENDOR_REQ_BUFFER_DYNAMIC_ALLOCATE
	u32 tmp_buflen = 0;
#endif
	u8 reqtype;
	u8 *pIo_buf;
	int vendorreq_times = 0;

#if (defined(CONFIG_RTL8822B) || defined(CONFIG_RTL8821C)) || defined(CONFIG_RTL8822C)
#define REG_ON_SEC 0x00
#define REG_OFF_SEC 0x01
#define REG_LOCAL_SEC 0x02
	u8 current_reg_sec = REG_LOCAL_SEC;
#endif

#ifdef CONFIG_USB_VENDOR_REQ_BUFFER_DYNAMIC_ALLOCATE
	u8 *tmp_buf;
#else /* use stack memory */
	#ifndef CONFIG_USB_VENDOR_REQ_BUFFER_PREALLOC
	u8 tmp_buf[MAX_USB_IO_CTL_SIZE];
	#endif
#endif

	/* RTW_INFO("%s %s:%d\n",__FUNCTION__, current->comm, current->pid); */

	if (RTW_CANNOT_IO(padapter)) {
		status = -EPERM;
		goto exit;
	}

	if (len > MAX_VENDOR_REQ_CMD_SIZE) {
		RTW_INFO("[%s] Buffer len error ,vendor request failed\n", __FUNCTION__);
		status = -EINVAL;
		goto exit;
	}

#ifdef CONFIG_USB_VENDOR_REQ_MUTEX
	_enter_critical_mutex_lock(&pdvobjpriv->usb_vendor_req_mutex, NULL);
#endif


	/* Acquire IO memory for vendorreq */
#ifdef CONFIG_USB_VENDOR_REQ_BUFFER_PREALLOC
	pIo_buf = pdvobjpriv->usb_vendor_req_buf;
#else
	#ifdef CONFIG_USB_VENDOR_REQ_BUFFER_DYNAMIC_ALLOCATE
	tmp_buf = rtw_malloc((u32) len + ALIGNMENT_UNIT);
	tmp_buflen = (u32)len + ALIGNMENT_UNIT;
	#else /* use stack memory */
	tmp_buflen = MAX_USB_IO_CTL_SIZE;
	#endif

	/* Added by Albert 2010/02/09 */
	/* For mstar platform, mstar suggests the address for USB IO should be 16 bytes alignment. */
	/* Trying to fix it here. */
	pIo_buf = (tmp_buf == NULL) ? NULL : tmp_buf + ALIGNMENT_UNIT - ((SIZE_PTR)(tmp_buf) & 0x0f);
#endif

	if (pIo_buf == NULL) {
		RTW_INFO("[%s] pIo_buf == NULL\n", __FUNCTION__);
		status = -ENOMEM;
		goto release_mutex;
	}

	while (++vendorreq_times <= MAX_USBCTRL_VENDORREQ_TIMES) {
		_rtw_memset(pIo_buf, 0, len);

		if (requesttype == 0x01) {
			pipe = usb_rcvctrlpipe(udev, 0);/* read_in */
			reqtype =  REALTEK_USB_VENQT_READ;
		} else {
			pipe = usb_sndctrlpipe(udev, 0);/* write_out */
			reqtype =  REALTEK_USB_VENQT_WRITE;
			_rtw_memcpy(pIo_buf, pdata, len);
		}

		status = rtw_usb_control_msg(udev, pipe, request, reqtype, value, index, pIo_buf, len, RTW_USB_CONTROL_MSG_TIMEOUT);

		if (status == len) {  /* Success this control transfer. */
			rtw_reset_continual_io_error(pdvobjpriv);
			if (requesttype == 0x01) {
				/* For Control read transfer, we have to copy the read data from pIo_buf to pdata. */
				_rtw_memcpy(pdata, pIo_buf,  len);
			}
		} else { /* error cases */
			switch (len) {
				case 1:
					RTW_INFO("reg 0x%x, usb %s %u fail, status:%d value=0x%x, vendorreq_times:%d\n"
						, value, (requesttype == 0x01) ? "read" : "write" , len, status, *(u8 *)pdata, vendorreq_times);
				break;
				case 2:
					RTW_INFO("reg 0x%x, usb %s %u fail, status:%d value=0x%x, vendorreq_times:%d\n"
						, value, (requesttype == 0x01) ? "read" : "write" , len, status, *(u16 *)pdata, vendorreq_times);
				break;
				case 4:
					RTW_INFO("reg 0x%x, usb %s %u fail, status:%d value=0x%x, vendorreq_times:%d\n"
						, value, (requesttype == 0x01) ? "read" : "write" , len, status, *(u32 *)pdata, vendorreq_times);
				break;
				default:
					RTW_INFO("reg 0x%x, usb %s %u fail, status:%d, vendorreq_times:%d\n"
						, value, (requesttype == 0x01) ? "read" : "write" , len, status, vendorreq_times);
				break;
				
			}

			if (status < 0) {
				if (status == (-ESHUTDOWN)	|| status == -ENODEV)
					rtw_set_surprise_removed(padapter);
				else {
					#ifdef DBG_CONFIG_ERROR_DETECT
					{
						HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(padapter);
						pHalData->srestpriv.Wifi_Error_Status = USB_VEN_REQ_CMD_FAIL;
					}
					#endif
				}
			} else { /* status != len && status >= 0 */
				if (status > 0) {
					if (requesttype == 0x01) {
						/* For Control read transfer, we have to copy the read data from pIo_buf to pdata. */
						_rtw_memcpy(pdata, pIo_buf,  len);
					}
				}
			}

			if (rtw_inc_and_chk_continual_io_error(pdvobjpriv) == _TRUE) {
				rtw_set_surprise_removed(padapter);
				break;
			}

		}

		/* firmware download is checksumed, don't retry */
		if ((value >= FW_START_ADDRESS) || status == len)
			break;

	}

	/* a request that ends without its bytes moved, its retries spent: counted for good (rtw_io_fail_total()) */
	if (status != len)
		ATOMIC_INC(&pdvobjpriv->io_fail_total);

#if (defined(CONFIG_RTL8822B) || defined(CONFIG_RTL8821C)) || defined(CONFIG_RTL8822C)
	if (value < 0xFE00) {
		if (value <= 0xff)
			current_reg_sec = REG_ON_SEC;
		else if (0x1000 <= value && value <= 0x10ff)
			current_reg_sec = REG_ON_SEC;
		else
			current_reg_sec = REG_OFF_SEC;
	} else {
		current_reg_sec = REG_LOCAL_SEC;
	}

	if (current_reg_sec == REG_ON_SEC) {
		unsigned int t_pipe = usb_sndctrlpipe(udev, 0);/* write_out */
		u8 t_reqtype =  REALTEK_USB_VENQT_WRITE;
		u8 t_len = 1;
		u8 t_req = 0x05;
		u16 t_reg = 0;
		u16 t_index = 0;

		t_reg = 0x4e0;

		status = rtw_usb_control_msg(udev, t_pipe, t_req, t_reqtype, t_reg, t_index, pIo_buf, t_len, RTW_USB_CONTROL_MSG_TIMEOUT);

		if (status == t_len)
			rtw_reset_continual_io_error(pdvobjpriv);
		else
			RTW_INFO("reg 0x%x, usb %s %u fail, status:%d\n", t_reg, "write" , t_len, status);

	}
#endif

	/* release IO memory used by vendorreq */
#ifdef CONFIG_USB_VENDOR_REQ_BUFFER_DYNAMIC_ALLOCATE
	rtw_mfree(tmp_buf, tmp_buflen);
#endif

release_mutex:
#ifdef CONFIG_USB_VENDOR_REQ_MUTEX
	_exit_critical_mutex(&pdvobjpriv->usb_vendor_req_mutex, NULL);
#endif
exit:
	return status;

}

#ifdef CONFIG_USB_SUPPORT_ASYNC_VDN_REQ
static void _usbctrl_vendorreq_async_callback(struct urb *urb, struct pt_regs *regs)
{
	if (urb) {
		if (urb->context)
			rtw_mfree(urb->context, sizeof(struct rtw_async_write_data));
		usb_free_urb(urb);
	}
}

int _usbctrl_vendorreq_async_write(struct usb_device *udev, u8 request,
	u16 value, u16 index, void *pdata, u16 len, u8 requesttype)
{
	int rc;
	unsigned int pipe;
	u8 reqtype;
	struct usb_ctrlrequest *dr;
	struct urb *urb;
	struct rtw_async_write_data *buf;


	if (requesttype == VENDOR_READ) {
		pipe = usb_rcvctrlpipe(udev, 0);/* read_in */
		reqtype =  REALTEK_USB_VENQT_READ;
	} else {
		pipe = usb_sndctrlpipe(udev, 0);/* write_out */
		reqtype =  REALTEK_USB_VENQT_WRITE;
	}

	buf = (struct rtl819x_async_write_data *)rtw_zmalloc(sizeof(*buf));
	if (!buf) {
		rc = -ENOMEM;
		goto exit;
	}

	urb = usb_alloc_urb(0, GFP_ATOMIC);
	if (!urb) {
		rtw_mfree((u8 *)buf, sizeof(*buf));
		rc = -ENOMEM;
		goto exit;
	}

	dr = &buf->dr;

	dr->bRequestType = reqtype;
	dr->bRequest = request;
	dr->wValue = cpu_to_le16(value);
	dr->wIndex = cpu_to_le16(index);
	dr->wLength = cpu_to_le16(len);

	_rtw_memcpy(buf, pdata, len);

	usb_fill_control_urb(urb, udev, pipe, (unsigned char *)dr, buf, len,
		_usbctrl_vendorreq_async_callback, buf);

	rc = usb_submit_urb(urb, GFP_ATOMIC);
	if (rc < 0) {
		rtw_mfree((u8 *)buf, sizeof(*buf));
		usb_free_urb(urb);
	}

exit:
	return rc;
}


#endif /* CONFIG_USB_SUPPORT_ASYNC_VDN_REQ */

unsigned int ffaddr2pipehdl(struct dvobj_priv *pdvobj, u32 addr)
{
	unsigned int pipe = 0, ep_num = 0;
	struct usb_device *pusbd = pdvobj->pusbdev;

	if (addr == RECV_BULK_IN_ADDR)
		pipe = usb_rcvbulkpipe(pusbd, pdvobj->RtInPipe[0]);

	else if (addr == RECV_INT_IN_ADDR)
		pipe = usb_rcvintpipe(pusbd, pdvobj->RtInPipe[1]);

#ifdef RTW_HALMAC
         /* halmac already translate queue id to bulk out id (addr 0~3) */
		 /* 8814BU bulk out id range is 0~6 */
        else if (addr < MAX_BULKOUT_NUM) {
                ep_num = pdvobj->RtOutPipe[addr];
                pipe = usb_sndbulkpipe(pusbd, ep_num);
        }
#else
        else if (addr < HW_QUEUE_ENTRY) {
                ep_num = pdvobj->Queue2Pipe[addr];
                pipe = usb_sndbulkpipe(pusbd, ep_num);
        }
#endif


	return pipe;
}

struct zero_bulkout_context {
	void *pbuf;
	void *purb;
	void *pirp;
	void *padapter;
};
#if 0
static void usb_bulkout_zero_complete(struct urb *purb, struct pt_regs *regs)
{
	struct zero_bulkout_context *pcontext = (struct zero_bulkout_context *)purb->context;

	/* RTW_INFO("+usb_bulkout_zero_complete\n"); */

	if (pcontext) {
		if (pcontext->pbuf)
			rtw_mfree(pcontext->pbuf, sizeof(int));

		if (pcontext->purb && (pcontext->purb == purb))
			usb_free_urb(pcontext->purb);


		rtw_mfree((u8 *)pcontext, sizeof(struct zero_bulkout_context));
	}


}

static u32 usb_bulkout_zero(struct intf_hdl *pintfhdl, u32 addr)
{
	int pipe, status, len;
	u32 ret;
	unsigned char *pbuf;
	struct zero_bulkout_context *pcontext;
	PURB	purb = NULL;
	_adapter *padapter = (_adapter *)pintfhdl->padapter;
	struct dvobj_priv *pdvobj = adapter_to_dvobj(padapter);
	struct usb_device *pusbd = pdvobj->pusbdev;

	/* RTW_INFO("%s\n", __func__); */


	if (RTW_CANNOT_TX(padapter))
		return _FAIL;


	pcontext = (struct zero_bulkout_context *)rtw_zmalloc(sizeof(struct zero_bulkout_context));
	if (pcontext == NULL)
		return _FAIL;

	pbuf = (unsigned char *)rtw_zmalloc(sizeof(int));
	purb = usb_alloc_urb(0, GFP_ATOMIC);

	/* translate DMA FIFO addr to pipehandle */
	pipe = ffaddr2pipehdl(pdvobj, addr);

	len = 0;
	pcontext->pbuf = pbuf;
	pcontext->purb = purb;
	pcontext->pirp = NULL;
	pcontext->padapter = padapter;


	/* translate DMA FIFO addr to pipehandle */
	/* pipe = ffaddr2pipehdl(pdvobj, addr);	 */

	usb_fill_bulk_urb(purb, pusbd, pipe,
			  pbuf,
			  len,
			  usb_bulkout_zero_complete,
			  pcontext);/* context is pcontext */

	status = usb_submit_urb(purb, GFP_ATOMIC);

	if (!status)
		ret = _SUCCESS;
	else
		ret = _FAIL;


	return _SUCCESS;

}
#endif
void usb_read_mem(struct intf_hdl *pintfhdl, u32 addr, u32 cnt, u8 *rmem)
{

}

void usb_write_mem(struct intf_hdl *pintfhdl, u32 addr, u32 cnt, u8 *wmem)
{

}


void usb_read_port_cancel(struct intf_hdl *pintfhdl)
{
	int i;
	struct recv_buf *precvbuf;
	_adapter	*padapter = pintfhdl->padapter;
	precvbuf = (struct recv_buf *)padapter->recvpriv.precv_buf;

	RTW_INFO("%s\n", __func__);

#ifdef CONFIG_RTW_RX_URB_RECOVERY
	/* the caller set DF_RX_BIT: no new retry is queued, wait out a running one */
	cancel_delayed_work_sync(&padapter->recvpriv.rx_urb_retry_work);
#endif

	for (i = 0; i < NR_RECVBUFF ; i++) {

		if (precvbuf->purb)	 {
			/* RTW_INFO("usb_read_port_cancel : usb_kill_urb\n"); */
			usb_kill_urb(precvbuf->purb);
		}
		precvbuf++;
	}

#ifdef CONFIG_USB_INTERRUPT_IN_PIPE
	usb_kill_urb(padapter->recvpriv.int_in_urb);
#endif

#ifdef CONFIG_RTW_RX_URB_RECOVERY
	usb_rx_urb_quiesce(padapter);
#endif
}

static void usb_write_port_complete(struct urb *purb, struct pt_regs *regs)
{
	_irqL irqL;
	struct xmit_buf *pxmitbuf = (struct xmit_buf *)purb->context;
	/* struct xmit_frame *pxmitframe = (struct xmit_frame *)pxmitbuf->priv_data; */
	/* _adapter			*padapter = pxmitframe->padapter; */
	_adapter	*padapter = pxmitbuf->padapter;
	struct xmit_priv	*pxmitpriv = &padapter->xmitpriv;
	/* struct pkt_attrib *pattrib = &pxmitframe->attrib; */
	bool data;


	switch (pxmitbuf->flags) {
	case VO_QUEUE_INX:
		pxmitpriv->voq_cnt--;
		break;
	case VI_QUEUE_INX:
		pxmitpriv->viq_cnt--;
		break;
	case BE_QUEUE_INX:
		pxmitpriv->beq_cnt--;
		break;
	case BK_QUEUE_INX:
		pxmitpriv->bkq_cnt--;
		break;
	default:
		break;
	}


	/*
		_enter_critical(&pxmitpriv->lock, &irqL);

		pxmitpriv->txirp_cnt--;

		switch(pattrib->priority)
		{
			case 1:
			case 2:
				pxmitpriv->bkq_cnt--;

				break;
			case 4:
			case 5:
				pxmitpriv->viq_cnt--;

				break;
			case 6:
			case 7:
				pxmitpriv->voq_cnt--;

				break;
			case 0:
			case 3:
			default:
				pxmitpriv->beq_cnt--;

				break;

		}

		_exit_critical(&pxmitpriv->lock, &irqL);


		if(pxmitpriv->txirp_cnt==0)
		{
			_rtw_up_sema(&(pxmitpriv->tx_retevt));
		}
	*/
	/* rtw_free_xmitframe(pxmitpriv, pxmitframe); */

	if (RTW_CANNOT_TX(padapter)) {
		RTW_INFO("%s(): TX Warning! bDriverStopped(%s) OR bSurpriseRemoved(%s) pxmitbuf->buf_tag(%x)\n"
			 , __func__
			 , rtw_is_drv_stopped(padapter) ? "True" : "False"
			 , rtw_is_surprise_removed(padapter) ? "True" : "False"
			 , pxmitbuf->buf_tag);

		goto check_completion;
	}


	if (purb->status == 0) {

	} else {
		/* what the status says about the device: rtw_usb_tx_status.h */
		enum rtw_usb_tx_class cls;

		/* one per failed transfer, for as long as the stack sends: the counters below carry them all */
#ifdef CONFIG_RTW_DEBUG
		if (_DRV_INFO_ <= rtw_drv_log_level && net_ratelimit())
			RTW_INFO("###=> urb_write_port_complete status(%d)\n", purb->status);
#endif
		cls = rtw_usb_tx_status_class(purb->status);
		if (cls == RTW_USB_TX_STOPPED)
			goto check_completion;
		if (cls == RTW_USB_TX_GONE) {
			if (purb->status == -ESHUTDOWN)
				rtw_set_drv_stopped(padapter);
			else {
				rtw_set_surprise_removed(padapter);
				RTW_INFO("bSurpriseRemoved=TRUE\n");
			}
			goto check_completion;
		}
		/*
		 * One failed transfer of a device that stays: its frames are
		 * lost, counted, and the buffer goes back as on success. A
		 * halted endpoint stays halted (its halt is not cleared here).
		 */
		ATOMIC_INC(cls == RTW_USB_TX_STALL ? &pxmitpriv->tx_urb_err_stall : &pxmitpriv->tx_urb_err_transient);
		WRITE_ONCE(pxmitpriv->tx_urb_err_last, -purb->status);
		sreset_set_wifi_error_status(padapter, USB_WRITE_PORT_FAIL);
	}

	#ifdef DBG_CONFIG_ERROR_DETECT
	{
		HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(padapter);
		pHalData->srestpriv.last_tx_complete_time = rtw_get_current_time();
	}
	#endif

check_completion:
	_enter_critical(&pxmitpriv->lock_sctx, &irqL);
	rtw_sctx_done_err(&pxmitbuf->sctx,
		purb->status ? RTW_SCTX_DONE_WRITE_COMPLETE_ERR : RTW_SCTX_DONE_SUCCESS);
	_exit_critical(&pxmitpriv->lock_sctx, &irqL);

	data = pxmitbuf->buf_tag == XMITBUF_DATA;
	/* off the bus before it is back in the pool: the free looks at what is still on its way */
	if (pxmitbuf->buf_tag == XMITBUF_MGNT)
		ATOMIC_DEC(&pxmitpriv->mon_ext_inflight);
	rtw_free_xmitbuf(pxmitpriv, pxmitbuf);

	/*
	 * The xmit tasklet sends the data frames that wait in the queues; with
	 * none waiting it would take a data xmit buffer, find no frame and give
	 * the buffer back. For a data buffer, rtw_free_xmitbuf() has started it
	 * already if frames wait. After any other transfer it is started here,
	 * and likewise only for frames that wait already.
	 */
	if (!data && rtw_txframes_pending(padapter))
		tasklet_hi_schedule(&pxmitpriv->xmit_tasklet);


}

u32 usb_write_port(struct intf_hdl *pintfhdl, u32 addr, u32 cnt, u8 *wmem)
{
	_irqL irqL;
	unsigned int pipe;
	int status;
	u32 ret = _FAIL;
	PURB	purb = NULL;
	_adapter *padapter = (_adapter *)pintfhdl->padapter;
	struct dvobj_priv	*pdvobj = adapter_to_dvobj(padapter);
	struct xmit_priv	*pxmitpriv = &padapter->xmitpriv;
	struct xmit_buf *pxmitbuf = (struct xmit_buf *)wmem;
	struct xmit_frame *pxmitframe = (struct xmit_frame *)pxmitbuf->priv_data;
	struct usb_device *pusbd = pdvobj->pusbdev;
	struct sk_buff *tstamp;

	if (RTW_CANNOT_TX(padapter)) {
#ifdef DBG_TX
		RTW_INFO(" DBG_TX %s:%d bDriverStopped%s, bSurpriseRemoved:%s\n", __func__, __LINE__
			 , rtw_is_drv_stopped(padapter) ? "True" : "False"
			, rtw_is_surprise_removed(padapter) ? "True" : "False");
#endif
		rtw_sctx_done_err(&pxmitbuf->sctx, RTW_SCTX_DONE_TX_DENY);
		goto exit;
	}

	_enter_critical(&pxmitpriv->lock, &irqL);

	switch (addr) {
	case VO_QUEUE_INX:
		pxmitpriv->voq_cnt++;
		pxmitbuf->flags = VO_QUEUE_INX;
		break;
	case VI_QUEUE_INX:
		pxmitpriv->viq_cnt++;
		pxmitbuf->flags = VI_QUEUE_INX;
		break;
	case BE_QUEUE_INX:
		pxmitpriv->beq_cnt++;
		pxmitbuf->flags = BE_QUEUE_INX;
		break;
	case BK_QUEUE_INX:
		pxmitpriv->bkq_cnt++;
		pxmitbuf->flags = BK_QUEUE_INX;
		break;
	case HIGH_QUEUE_INX:
		pxmitbuf->flags = HIGH_QUEUE_INX;
		break;
	default:
		pxmitbuf->flags = MGT_QUEUE_INX;
		break;
	}

	_exit_critical(&pxmitpriv->lock, &irqL);

	purb	= pxmitbuf->pxmit_urb[0];

	/* translate DMA FIFO addr to pipehandle */
#ifdef RTW_HALMAC
	pipe = ffaddr2pipehdl(pdvobj, pxmitbuf->bulkout_id);
#else
	pipe = ffaddr2pipehdl(pdvobj, addr);
#endif

#ifdef CONFIG_REDUCE_USB_TX_INT
	if ((pxmitpriv->free_xmitbuf_cnt % NR_XMITBUFF == 0)
	    || (pxmitbuf->buf_tag > XMITBUF_DATA))
		purb->transfer_flags  &= (~URB_NO_INTERRUPT);
	else {
		purb->transfer_flags  |=  URB_NO_INTERRUPT;
		/* RTW_INFO("URB_NO_INTERRUPT "); */
	}
#endif


	usb_fill_bulk_urb(purb, pusbd, pipe,
			  pxmitframe->buf_addr, /* = pxmitbuf->pbuf */
			  cnt,
			  usb_write_port_complete,
			  pxmitbuf);/* context is pxmitbuf */

#ifdef CONFIG_USE_USB_BUFFER_ALLOC_TX
	purb->transfer_dma = pxmitbuf->dma_transfer_addr;
	purb->transfer_flags |= URB_NO_TRANSFER_DMA_MAP;
	purb->transfer_flags |= URB_ZERO_PACKET;
#endif /* CONFIG_USE_USB_BUFFER_ALLOC_TX */

#ifdef USB_PACKET_OFFSET_SZ
#if (USB_PACKET_OFFSET_SZ == 0)
	purb->transfer_flags |= URB_ZERO_PACKET;
#endif
#endif

#if 0
	if (bwritezero)
		purb->transfer_flags |= URB_ZERO_PACKET;
#endif

	/* on the bus from here to its completion: counted where the completion counts it off */
	if (pxmitbuf->buf_tag == XMITBUF_MGNT)
		ATOMIC_INC(&pxmitbuf->padapter->xmitpriv.mon_ext_inflight);

	/*
	 * The injected frames this transfer carries whose sockets asked for a
	 * software transmit stamp, off the buffer before the submit: once it
	 * is submitted, its completion may give the buffer back at any time
	 */
	tstamp = pxmitbuf->buf_tag == XMITBUF_MGNT ? rtw_inject_tstamp_take(&pxmitbuf->inject_tstamp) : NULL;
	status = usb_submit_urb(purb, GFP_ATOMIC);
	if (!status) {
		/* on its way: the stamp of the moment it left the driver */
		rtw_inject_tstamp_sent(tstamp);
		#ifdef DBG_CONFIG_ERROR_DETECT
		{
			HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(padapter);
			pHalData->srestpriv.last_tx_time = rtw_get_current_time();
		}
		#endif
	} else {
		/* not sent: no stamp */
		rtw_inject_tstamp_drop(tstamp);
		if (pxmitbuf->buf_tag == XMITBUF_MGNT)
			ATOMIC_DEC(&pxmitbuf->padapter->xmitpriv.mon_ext_inflight);
		rtw_sctx_done_err(&pxmitbuf->sctx, RTW_SCTX_DONE_WRITE_PORT_ERR);
		RTW_INFO("usb_write_port, status=%d\n", status);

		switch (status) {
		case -ENODEV:
			rtw_set_drv_stopped(padapter);
			break;
		default:
			break;
		}
		goto exit;
	}

	ret = _SUCCESS;

	/* Commented by Albert 2009/10/13
	 * We add the URB_ZERO_PACKET flag to urb so that the host will send the zero packet automatically. */
	/*
		if(bwritezero == _TRUE)
		{
			usb_bulkout_zero(pintfhdl, addr);
		}
	*/


exit:
	if (ret != _SUCCESS)
		rtw_free_xmitbuf(pxmitpriv, pxmitbuf);
	return ret;

}

static void usb_kill_xmitbuf_urbs(struct xmit_buf *pxmitbuf, int nr, bool poison)
{
	int i, j;

	for (i = 0; i < nr; i++, pxmitbuf++) {
		for (j = 0; j < 8; j++) {
			if (!pxmitbuf->pxmit_urb[j])
				continue;
			if (poison)
				usb_poison_urb(pxmitbuf->pxmit_urb[j]);
			else
				usb_kill_urb(pxmitbuf->pxmit_urb[j]);
		}
	}
}

/*
 * Kill every bulk-out URB of the adapter and wait for its completion handler:
 * the data buffers, the management buffers and the command buffers (beacon and
 * reserved page downloads). On return no completion of this adapter is running
 * or pending. With poison the URBs also stay unusable: the USB core refuses a
 * later submit, so none can be in flight again; that is for the buffers' last
 * use, before they are freed. Sleeps. Safe on an xmit_priv whose pools were
 * never allocated.
 */
void usb_write_port_kill(_adapter *padapter, bool poison)
{
	struct xmit_priv *pxmitpriv = &padapter->xmitpriv;

	if (pxmitpriv->pxmitbuf)
		usb_kill_xmitbuf_urbs((struct xmit_buf *)pxmitpriv->pxmitbuf, NR_XMITBUFF, poison);

	if (pxmitpriv->pxmit_extbuf)
		usb_kill_xmitbuf_urbs((struct xmit_buf *)pxmitpriv->pxmit_extbuf, NR_XMIT_EXTBUFF, poison);

	usb_kill_xmitbuf_urbs(pxmitpriv->pcmd_xmitbuf, CMDBUF_MAX, poison);
}

/*
 * An interface stop (suspend, power save, ndo_stop): the URBs are used again
 * at the next start, so they are killed, not poisoned. The caller has set
 * DF_TX_BIT. An xmit tasklet run that tested RTW_CANNOT_TX before that, on
 * another CPU, may still be on its way to usb_submit_urb(); a kill that ran
 * first would leave that transfer in flight across the suspend. So the run is
 * waited out first. A completion of the kill below starts the tasklet again;
 * that run finds DF_TX_BIT and submits nothing. Sleeps, and must not be called
 * from the tasklet.
 */
void usb_write_port_cancel(struct intf_hdl *pintfhdl)
{
	_adapter *padapter = pintfhdl->padapter;

	RTW_INFO("%s\n", __func__);

	tasklet_kill(&padapter->xmitpriv.xmit_tasklet);
	usb_write_port_kill(padapter, false);
}

void usb_init_recvbuf(_adapter *padapter, struct recv_buf *precvbuf)
{

	precvbuf->transfer_len = 0;

	precvbuf->len = 0;

	precvbuf->ref_cnt = 0;

	if (precvbuf->pbuf) {
		precvbuf->pdata = precvbuf->phead = precvbuf->ptail = precvbuf->pbuf;
		precvbuf->pend = precvbuf->pdata + MAX_RECVBUF_SZ;
	}

}

int recvbuf2recvframe(PADAPTER padapter, void *ptr);

/*
 * The pipe's state for one completed bulk-in transfer, moved for every
 * completion in the order they come and before the transfer is looked at or
 * dropped: a transfer that is dropped still says where the chip's next bytes
 * begin. Nonzero: this transfer is not walked (rtl8814a_rx_xfer_goes_on()).
 *
 * An error that ends a transfer after some of its bytes came, or a status
 * that says the host dropped bytes it received (-EOVERFLOW: more than the
 * packet or the buffer held; -ECOMM: more than memory took in time), is a
 * cut: the chip may go on from inside a packet, so the next transfer is not
 * walked (rtl8814a_rx_xfer_cut()). An errored transfer is never walked.
 */
static int usb_rx_xfer_done(struct recv_priv *precvpriv, struct urb *purb)
{
	/* a full buffer ends on a bus packet's end: whole bulk packets in every build */
	BUILD_BUG_ON(MAX_RECVBUF_SZ % RTL8814A_RX_BULK_MAX);

	if (purb->status) {
		rtl8814a_rx_xfer_cut(&precvpriv->rx_urb_prev_full, purb->actual_length,
				     purb->status == -EOVERFLOW || purb->status == -ECOMM);
		return 0;
	}
	return rtl8814a_rx_xfer_goes_on(&precvpriv->rx_urb_prev_full, purb->actual_length,
					purb->transfer_buffer_length);
}

#ifdef CONFIG_USE_USB_BUFFER_ALLOC_RX
void usb_recv_tasklet(unsigned long priv)
{
	struct recv_buf *precvbuf = NULL;
	_adapter	*padapter = (_adapter *)priv;
	struct recv_priv	*precvpriv = &padapter->recvpriv;

	while (NULL != (precvbuf = rtw_dequeue_recvbuf(&precvpriv->recv_buf_pending_queue))) {
		if (RTW_CANNOT_RUN(padapter)) {
			RTW_INFO("recv_tasklet => bDriverStopped(%s) OR bSurpriseRemoved(%s)\n"
				, rtw_is_drv_stopped(padapter)? "True" : "False"
				, rtw_is_surprise_removed(padapter)? "True" : "False");
			break;
		}

		recvbuf2recvframe(padapter, precvbuf);

		rtw_read_port(padapter, precvpriv->ff_hwaddr, 0, (unsigned char *)precvbuf);
	}
}

void usb_read_port_complete(struct urb *purb, struct pt_regs *regs)
{
	struct recv_buf	*precvbuf = (struct recv_buf *)purb->context;
	_adapter			*padapter = (_adapter *)precvbuf->adapter;
	struct recv_priv	*precvpriv = &padapter->recvpriv;
	int goes_on;

	ATOMIC_DEC(&(precvpriv->rx_pending_cnt));

	goes_on = usb_rx_xfer_done(precvpriv, purb);

	if (RTW_CANNOT_RX(padapter)) {
		RTW_INFO("%s() RX Warning! bDriverStopped(%s) OR bSurpriseRemoved(%s)\n"
			 , __func__
			 , rtw_is_drv_stopped(padapter) ? "True" : "False"
			, rtw_is_surprise_removed(padapter) ? "True" : "False");
		return;
	}

	if (purb->status == 0) {
		if ((purb->actual_length > MAX_RECVBUF_SZ) || (purb->actual_length < RXDESC_SIZE)) {
			RTW_INFO("%s()-%d: urb->actual_length:%u, MAX_RECVBUF_SZ:%u, RXDESC_SIZE:%u\n"
				, __FUNCTION__, __LINE__, purb->actual_length, MAX_RECVBUF_SZ, RXDESC_SIZE);
			rtw_read_port(padapter, precvpriv->ff_hwaddr, 0, (unsigned char *)precvbuf);
		} else if (goes_on) {
			/*
			 * the rest of a transfer that was longer than the buffer,
			 * or the one behind a cut: not walked
			 */
			rtw_reset_continual_io_error(adapter_to_dvobj(padapter));
			rtw_read_port(padapter, precvpriv->ff_hwaddr, 0, (unsigned char *)precvbuf);
		} else {
			rtw_reset_continual_io_error(adapter_to_dvobj(padapter));

			precvbuf->transfer_len = purb->actual_length;

			rtw_enqueue_recvbuf(precvbuf, &precvpriv->recv_buf_pending_queue);

			tasklet_schedule(&precvpriv->recv_tasklet);
		}
	} else {

		RTW_INFO("###=> usb_read_port_complete => urb.status(%d)\n", purb->status);

		if (rtw_inc_and_chk_continual_io_error(adapter_to_dvobj(padapter)) == _TRUE)
			rtw_set_surprise_removed(padapter);

		switch (purb->status) {
		case -EINVAL:
		case -EPIPE:
		case -ENODEV:
		case -ESHUTDOWN:
		case -ENOENT:
			rtw_set_drv_stopped(padapter);
			break;
		case -EPROTO:
		case -EILSEQ:
		case -ETIME:
		case -ECOMM:
		case -EOVERFLOW:
			#ifdef DBG_CONFIG_ERROR_DETECT
			{
				HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(padapter);
				pHalData->srestpriv.Wifi_Error_Status = USB_READ_PORT_FAIL;
			}
			#endif
			rtw_read_port(padapter, precvpriv->ff_hwaddr, 0, (unsigned char *)precvbuf);
			break;
		case -EINPROGRESS:
			RTW_INFO("ERROR: URB IS IN PROGRESS!/n");
			break;
		default:
			break;
		}
	}

}

u32 usb_read_port(struct intf_hdl *pintfhdl, u32 addr, u32 cnt, u8 *rmem)
{
	int err;
	unsigned int pipe;
	u32 ret = _SUCCESS;
	PURB purb = NULL;
	struct recv_buf	*precvbuf = (struct recv_buf *)rmem;
	_adapter		*adapter = pintfhdl->padapter;
	struct dvobj_priv	*pdvobj = adapter_to_dvobj(adapter);
	struct pwrctrl_priv *pwrctl = dvobj_to_pwrctl(pdvobj);
	struct recv_priv	*precvpriv = &adapter->recvpriv;
	struct usb_device	*pusbd = pdvobj->pusbdev;


	if (RTW_CANNOT_RX(adapter) || (precvbuf == NULL)) {
		return _FAIL;
	}

	usb_init_recvbuf(adapter, precvbuf);

	if (precvbuf->pbuf) {
		ATOMIC_INC(&(precvpriv->rx_pending_cnt));
		purb = precvbuf->purb;

		/* translate DMA FIFO addr to pipehandle */
		pipe = ffaddr2pipehdl(pdvobj, addr);

		usb_fill_bulk_urb(purb, pusbd, pipe,
			precvbuf->pbuf,
			MAX_RECVBUF_SZ,
			usb_read_port_complete,
			precvbuf);/* context is precvbuf */

		purb->transfer_dma = precvbuf->dma_transfer_addr;
		purb->transfer_flags |= URB_NO_TRANSFER_DMA_MAP;

		err = usb_submit_urb(purb, GFP_ATOMIC);
		if ((err) && (err != (-EPERM))) {
			RTW_INFO("cannot submit rx in-token(err = 0x%08x),urb_status = %d\n", err, purb->status);
			ret = _FAIL;
		}

	}


	return ret;
}
#else	/* CONFIG_USE_USB_BUFFER_ALLOC_RX */

/* rx_urb_flags bit: the tasklet, the NAPI poll or a holder (usb_rx_walk_hold()) is walking the RX path */
#define RTW_RX_URB_WALKING	1
/* rx_urb_flags bit: a holder wants the walk or has it; the tasklet and the poll start no walk */
#define RTW_RX_URB_HOLD		2

static void usb_rx_kick(_adapter *padapter);

/*
 * How long a holder waits at most before it looks at the walker bit again:
 * 2 ms, the longest the sleep it replaced slept (rtw_msleep_os(1), which is
 * usleep_range(1000, 2000)). It is bounded in real time, by an hrtimer with
 * the task's timer slack, as that sleep was: a bound in jiffies would be a
 * whole tick or two, 20 ms at HZ=100. Without high-resolution timers both
 * round up to the tick.
 */
#define RTW_RX_WALK_WAIT_NS	(2 * NSEC_PER_MSEC)

/*
 * A walk (the tasklet's, the poll's) gives up the walker bit, with
 * clear_bit_unlock() (usb_rx_walk_hold() says why), and wakes a holder that
 * waits for it. The barrier pairs with the one of the holder's wait: this
 * side clears the walker bit and then looks at the wait queue, the holder
 * puts itself on the queue and then reads the walker bit; without a full
 * barrier on both sides each could miss the other's write, and the holder
 * would sleep its whole timeout while nobody walks. The look is at the
 * queue, not at the hold bit: the release of another holder clears that
 * bit for all, also under a holder that has just gone to sleep. Only a walk
 * that finds a holder asleep takes the queue's lock: a receive path without
 * holders pays one barrier per walk, not per buffer. It is smp_mb(), as
 * waitqueue_active() asks for: smp_mb__after_atomic() is documented for
 * the atomics that return no value, and clear_bit_unlock() is a fetch with
 * release ordering on the kernels whose bitops are the generic ones.
 */
static void usb_rx_walk_end(struct recv_priv *precvpriv)
{
	clear_bit_unlock(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags);
	smp_mb();
	if (waitqueue_active(&precvpriv->rx_walk_wq))
		wake_up(&precvpriv->rx_walk_wq);
}

/*
 * Keep the RX walk (recvbuf2recvframe) to the caller: whoever walks receive
 * buffers stays out between hold and release. Process context; the caller
 * runs with bottom halves off until the release. Used by the RX self-test
 * of debug builds, to walk a buffer of its own, and when a key is handed
 * over or replaced (rtw_rx_key_install, rtw_rx_key_switch_begin,
 * rtw_rx_key_switch_end), to change RX state no frame may be halfway
 * through.
 *
 * The tasklet and the NAPI poll share the walker bit, so the caller takes
 * it too: with bottom halves off first, so that no walker on this CPU can
 * find the bit held and spin on it.
 *
 * How long the caller waits: it sets RTW_RX_URB_HOLD first, and a tasklet or
 * a poll that sees it starts no walk and does not come back by itself (the
 * release kicks it). So the bit is free after at most the walk that was
 * already on, one aggregate of the tasklet or one budget of the poll, on
 * another CPU; a saturated receive path cannot keep taking it. On one CPU
 * the first try succeeds: a walk runs with bottom halves off to its end.
 * Holders exclude each other through the walker bit. The release of one
 * clears the hold bit for all, so a holder that waits sets it again on every
 * try and once more when it has the walk: it waits for the other holder and
 * then for at most one walk that slipped in between.
 *
 * The walker bit is a lock, and what is written under it is read under it
 * by the next one to take it: the RX key state a holder writes (a key in
 * place and its bytes, struct rtw_rx_key) by the walk after it, the state
 * a walk leaves by a holder. So the bit is given up with
 * clear_bit_unlock(), here and where a walk ends: those writes are ordered
 * before the bit is seen clear on every architecture. clear_bit() alone
 * orders nothing; the taking side, test_and_set_bit(), is fully ordered.
 *
 * A caller that finds the walker bit taken sleeps on rx_walk_wq until it
 * is given up: the walk that ends wakes it (usb_rx_walk_end()), and so
 * does the release of another holder. It does
 * not poll with a sleep: each sleep (1-2 ms) runs on after the walker bit
 * is free, and for all that time the tasklet and the poll, which see the
 * hold bit, walk nothing while the bulk-in completions keep filling
 * rx_skb_queue. The timeout of the wait is the longest that sleep was
 * (RTW_RX_WALK_WAIT_NS), so a wake that does not come costs no more than
 * one turn of the poll did.
 */
void usb_rx_walk_hold(_adapter *padapter)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;

	for (;;) {
		set_bit(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags);
		local_bh_disable();
		if (!test_and_set_bit(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags)) {
			set_bit(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags);
			return;
		}
		/* a walk is on, on another CPU: the last one before us, or another holder */
		local_bh_enable();
		/*
		 * The wait puts a full barrier between putting this task on
		 * the queue and its look at the walker bit
		 * (set_current_state()), the walk's end one between its clear
		 * and its look at the queue (usb_rx_walk_end()): one of the
		 * two sees the other's write, so the walker bit is seen clear
		 * here or this task on the queue there, and the wake is not
		 * lost. Either way the next turn takes the bit again.
		 */
		wait_event_hrtimeout(precvpriv->rx_walk_wq,
				     !test_bit(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags),
				     ktime_set(0, RTW_RX_WALK_WAIT_NS));
	}
}

void usb_rx_walk_release(_adapter *padapter)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;

	clear_bit_unlock(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags);
	clear_bit(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags);
	/*
	 * Walkers that stepped aside left their buffers on the queue. A
	 * completion that queues one more now has the hold bit read after it
	 * queued, by the walk it schedules; this side reads the queue after
	 * it cleared the bit, and clear_bit() alone does not order that read
	 * behind the clear. Without the barrier both sides could read the
	 * old state on a weakly ordered CPU: no walk, no kick, and the buffer
	 * would wait for the next transfer.
	 */
	smp_mb__after_atomic();
	/* another holder that waits for the walker bit (its own hold bit is the one cleared above) */
	wake_up(&precvpriv->rx_walk_wq);
	if (!RTW_CANNOT_RX(padapter) && !skb_queue_empty(&precvpriv->rx_skb_queue))
		usb_rx_kick(padapter);
	local_bh_enable();
}

/* Slots waiting on recv_buf_pending_queue to be resubmitted (ethtool gauge). */
u32 usb_rx_urb_parked(_adapter *padapter)
{
	_queue *queue = &padapter->recvpriv.recv_buf_pending_queue;
	_list *plist, *phead;
	_irqL irqL;
	u32 n = 0;

	_enter_critical_ex(&queue->lock, &irqL);
	phead = get_list_head(queue);
	for (plist = get_next(phead); plist != phead; plist = get_next(plist))
		n++;
	_exit_critical_ex(&queue->lock, &irqL);

	return n;
}

/*
 * A bulk-in slot is either in flight, on rx_skb_queue's way back through the
 * tasklet, or parked on recv_buf_pending_queue. Every path that cannot submit
 * a slot parks it, and the retry work resubmits parked slots from process
 * context with a backoff, so a slot is never dropped while RX may run.
 */
enum {
	RTW_RX_URB_SUBMITTED,	/* in flight */
	RTW_RX_URB_BUSY,	/* found already in flight: left alone */
	RTW_RX_URB_PARKED,	/* on recv_buf_pending_queue, retry work queued */
	RTW_RX_URB_STOPPED,	/* RX cannot run: slot idle until the next start */
};

#define RTW_RX_URB_RETRY_MAX_MS	1000
/* error completions in a row resubmitted at once; past it, slots back off */
#define RTW_RX_URB_ERR_BUDGET	NR_RECVBUFF
/* rx_urb_flags bit: the bulk-in endpoint stalled, the retry work clears it */
#define RTW_RX_URB_HALT		0
/* filled buffers waiting for the RX walk (tasklet or NAPI poll); each pins a ~64 KB allocation */
#define RTW_RX_SKBQ_MAX		(4 * NR_RECVBUFF)

void usb_read_port_complete(struct urb *purb, struct pt_regs *regs);

static void usb_rx_urb_log(_adapter *padapter, const char *what, int err)
{
	if (net_ratelimit())
		dev_warn(dvobj_to_dev(adapter_to_dvobj(padapter)), "RX URB %s (%d)\n", what, err);
}

/* Any context. The slot keeps its skb, if it has one, for the next submit. */
static void usb_rx_urb_park(_adapter *padapter, struct recv_buf *precvbuf)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;

	rtw_enqueue_recvbuf(precvbuf, &precvpriv->recv_buf_pending_queue);

	/* usb_read_port_cancel() purges the queue after DF_RX_BIT is set */
	if (!RTW_CANNOT_RX(padapter))
		schedule_delayed_work(&precvpriv->rx_urb_retry_work,
				      msecs_to_jiffies(precvpriv->rx_urb_retry_ms));
}

/*
 * Any context: park a slot that an unlink or a vanishing device took away,
 * retried at the slowest rate. While RX may run, no slot is dropped; a real
 * removal stops RX and the stop path purges the queue.
 */
static void usb_rx_urb_park_slow(_adapter *padapter, struct recv_buf *precvbuf,
				 const char *what, int err)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;

	ATOMIC_INC(&precvpriv->rx_urb_stats.unlinked);
	if (what)
		usb_rx_urb_log(padapter, what, err);
	rtw_enqueue_recvbuf(precvbuf, &precvpriv->recv_buf_pending_queue);
	if (!RTW_CANNOT_RX(padapter))
		schedule_delayed_work(&precvpriv->rx_urb_retry_work,
				      msecs_to_jiffies(RTW_RX_URB_RETRY_MAX_MS));
}

/*
 * Any context: park the slot until the retry work has cleared the halt. A
 * stall counts toward the error streak like any failed completion, so an
 * endpoint that stalls every transfer is recovered at the backoff rate.
 */
static void usb_rx_urb_halt(_adapter *padapter, struct recv_buf *precvbuf, int err)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;

	ATOMIC_INC(&precvpriv->rx_urb_stats.halt);
	ATOMIC_INC(&precvpriv->rx_urb_err_burst);
	usb_rx_urb_log(padapter, "endpoint stalled, clearing the halt", err);
	set_bit(RTW_RX_URB_HALT, &precvpriv->rx_urb_flags);
	usb_rx_urb_park(padapter, precvbuf);
}

static int usb_rx_urb_submit(_adapter *adapter, struct recv_buf *precvbuf, gfp_t gfp)
{
	int err;
	unsigned int pipe;
	PURB purb = NULL;
	struct dvobj_priv	*pdvobj = adapter_to_dvobj(adapter);
	struct recv_priv	*precvpriv = &adapter->recvpriv;
	struct usb_device	*pusbd = pdvobj->pusbdev;

	if (RTW_CANNOT_RX(adapter)) {
		/* stopped, suspended or removed: inirp_init() resubmits it on the next start */
		ATOMIC_INC(&precvpriv->rx_urb_stats.cannot_rx);
		return RTW_RX_URB_STOPPED;
	}

	if (test_bit(RTW_RX_URB_HALT, &precvpriv->rx_urb_flags)) {
		/* nothing goes to a halted endpoint before the work clears it */
		usb_rx_urb_park(adapter, precvbuf);
		return RTW_RX_URB_PARKED;
	}

	usb_init_recvbuf(adapter, precvbuf);

	if (precvbuf->pskb == NULL) {
		SIZE_PTR tmpaddr = 0;
		SIZE_PTR alignment = 0;

		precvbuf->pskb = skb_dequeue(&precvpriv->free_recv_skb_queue);
		if (NULL != precvbuf->pskb)
			goto recv_buf_hook;

		#ifndef CONFIG_FIX_NR_BULKIN_BUFFER
		/* GFP_KERNEL from the retry work, GFP_ATOMIC from softirq */
		precvbuf->pskb = rtw_skb_alloc(MAX_RECVBUF_SZ + RECVBUFF_ALIGN_SZ);
		#endif

		if (precvbuf->pskb == NULL) {
			/* the RX walk or the retry work submits it when a buffer frees up */
			ATOMIC_INC(&precvpriv->rx_urb_stats.alloc_err);
			usb_rx_urb_log(adapter, "buffer allocation failed, slot parked", -ENOMEM);
			usb_rx_urb_park(adapter, precvbuf);
			return RTW_RX_URB_PARKED;
		}

		tmpaddr = (SIZE_PTR)precvbuf->pskb->data;
		alignment = tmpaddr & (RECVBUFF_ALIGN_SZ - 1);
		skb_reserve(precvbuf->pskb, (RECVBUFF_ALIGN_SZ - alignment));
	}

recv_buf_hook:
	precvbuf->phead = precvbuf->pskb->head;
	precvbuf->pdata = precvbuf->pskb->data;
	precvbuf->ptail = skb_tail_pointer(precvbuf->pskb);
	precvbuf->pend = skb_end_pointer(precvbuf->pskb);
	precvbuf->pbuf = precvbuf->pskb->data;

	purb = precvbuf->purb;

	/* translate DMA FIFO addr to pipehandle */
	pipe = ffaddr2pipehdl(pdvobj, precvpriv->ff_hwaddr);

	usb_fill_bulk_urb(purb, pusbd, pipe,
		precvbuf->pbuf,
		MAX_RECVBUF_SZ,
		usb_read_port_complete,
		precvbuf);

	err = usb_submit_urb(purb, gfp);
	switch (err) {
	case 0:
		ATOMIC_INC(&(precvpriv->rx_pending_cnt));
		return RTW_RX_URB_SUBMITTED;
	case -EBUSY:
		/* already in flight: the slot is alive, a second submit would corrupt it */
		ATOMIC_INC(&precvpriv->rx_urb_stats.busy);
		usb_rx_urb_log(adapter, "submit found the URB in flight", err);
		return RTW_RX_URB_BUSY;
	case -ENODEV:
	case -ESHUTDOWN:
	case -ENOENT:
		/*
		 * Device gone or endpoint disabled, possibly only for a reset.
		 * On module unload and on a driver unbind the USB core disables
		 * the endpoints while completed URBs still resubmit: expected,
		 * not logged.
		 */
		usb_rx_urb_park_slow(adapter, precvbuf,
				     rtw_usb_teardown_is_ours(adapter_to_dvobj(adapter)) ? NULL :
				     "submit refused, endpoint unavailable, slot parked", err);
		return RTW_RX_URB_PARKED;
	case -EPIPE:
		usb_rx_urb_halt(adapter, precvbuf, err);
		return RTW_RX_URB_PARKED;
	default:
		/* -ENOMEM, -EPERM (URB being killed), -EHOSTUNREACH, ... */
		ATOMIC_INC(&precvpriv->rx_urb_stats.submit_err);
		usb_rx_urb_log(adapter, "submit failed, slot parked", err);
		usb_rx_urb_park(adapter, precvbuf);
		return RTW_RX_URB_PARKED;
	}
}

/*
 * Softirq. A transient error resubmits the slot at once while the errors in a
 * row stay within the budget; past it the slot parks and the retry work backs
 * off, so a failing bus does not spin in completion context. A good
 * completion resets the count.
 */
static void usb_rx_urb_retry(_adapter *padapter, struct recv_buf *precvbuf, int status)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;

	if (ATOMIC_INC_RETURN(&precvpriv->rx_urb_err_burst) <= RTW_RX_URB_ERR_BUDGET) {
		usb_rx_urb_submit(padapter, precvbuf, GFP_ATOMIC);
		return;
	}

	ATOMIC_INC(&precvpriv->rx_urb_stats.err_backoff);
	usb_rx_urb_log(padapter, "errors past the budget, slot parked with backoff", status);
	usb_rx_urb_park(padapter, precvbuf);
}

/* Softirq: what a failed completion does to its slot. */
static void usb_rx_urb_error(_adapter *padapter, struct recv_buf *precvbuf, int status)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;

	RTW_INFO("%s: urb.status(%d)\n", __func__, status);

	switch (status) {
	case -ENOENT:
	case -ECONNRESET:
		if (test_bit(RTW_RX_URB_HALT, &precvpriv->rx_urb_flags)) {
			/* unlinked by the halt recovery: resubmitted once the halt is clear */
			usb_rx_urb_park(padapter, precvbuf);
			return;
		}
		/* not our unlink (ours set DF_RX_BIT first): keep the slot, retry slowly */
		usb_rx_urb_park_slow(padapter, precvbuf, "unlinked, slot parked", status);
		return;
	case -ESHUTDOWN:
	case -ENODEV:
		/*
		 * The device or the host controller is going away: stop as before.
		 * On module unload and on a driver unbind the USB core disables
		 * the endpoints, which completes these URBs with -ESHUTDOWN before
		 * dev_remove runs: our own teardown, not logged. Anything else
		 * (unplug, de-authorization) keeps its warning.
		 */
		rtw_set_drv_stopped(padapter);
		usb_rx_urb_park_slow(padapter, precvbuf,
				     rtw_usb_teardown_is_ours(adapter_to_dvobj(padapter)) ? NULL :
				     "device gone, RX stopped", status);
		return;
	case -EPIPE:
		usb_rx_urb_halt(padapter, precvbuf, status);
		return;
	case -EOVERFLOW:
		/* the device sent more than the buffer holds (over-aggregation) */
		ATOMIC_INC(&precvpriv->rx_urb_stats.err_overflow);
		break;
	default:
		/* -EPROTO, -EILSEQ, -ETIME, -ECOMM, -EINVAL, ... */
		ATOMIC_INC(&precvpriv->rx_urb_stats.err_transient);
		break;
	}

#ifdef DBG_CONFIG_ERROR_DETECT
	{
		HAL_DATA_TYPE	*pHalData = GET_HAL_DATA(padapter);
		pHalData->srestpriv.Wifi_Error_Status = USB_READ_PORT_FAIL;
	}
#endif
	usb_rx_urb_retry(padapter, precvbuf, status);
}

/*
 * Retry work: unlink what is queued on the stalled endpoint, then clear the
 * halt. The flag stays set when the clear fails, so slots keep parking and
 * the work retries the clear with backoff.
 */
static int usb_rx_urb_clear_halt(_adapter *padapter)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;
	struct dvobj_priv *pdvobj = adapter_to_dvobj(padapter);
	struct recv_buf *precvbuf;
	int i, err;

	/*
	 * USB 2.0 5.8.5: URBs still queued on a halted endpoint are unlinked
	 * before the halt is cleared. With RTW_RX_URB_HALT set, their -ENOENT
	 * completions park the slots. Poisoning (not just killing) also makes a
	 * submitter that tested the flag before it was set fail with -EPERM and
	 * park, so nothing is queued on the endpoint during the clear.
	 */
	precvbuf = (struct recv_buf *)precvpriv->precv_buf;
	for (i = 0; i < NR_RECVBUFF; i++, precvbuf++) {
		if (precvbuf->purb)
			usb_poison_urb(precvbuf->purb);
	}

	err = usb_clear_halt(pdvobj->pusbdev, ffaddr2pipehdl(pdvobj, precvpriv->ff_hwaddr));

	precvbuf = (struct recv_buf *)precvpriv->precv_buf;
	for (i = 0; i < NR_RECVBUFF; i++, precvbuf++) {
		if (precvbuf->purb)
			usb_unpoison_urb(precvbuf->purb);
	}

	if (err) {
		ATOMIC_INC(&precvpriv->rx_urb_stats.halt_clear_err);
		usb_rx_urb_log(padapter, "clearing the halt failed", err);
		return err;
	}

	clear_bit(RTW_RX_URB_HALT, &precvpriv->rx_urb_flags);
	return 0;
}

void usb_rx_urb_retry_work(struct work_struct *work)
{
	struct recv_priv *precvpriv = container_of(to_delayed_work(work),
						   struct recv_priv, rx_urb_retry_work);
	_adapter *padapter = precvpriv->adapter;
	struct recv_buf *precvbuf;
	int ret = RTW_RX_URB_SUBMITTED;

	if (!RTW_CANNOT_RX(padapter) && test_bit(RTW_RX_URB_HALT, &precvpriv->rx_urb_flags)
	    && usb_rx_urb_clear_halt(padapter) != 0)
		ret = RTW_RX_URB_PARKED;	/* still halted: retry the clear with backoff */

	while (ret != RTW_RX_URB_PARKED && !RTW_CANNOT_RX(padapter)
	       && (precvbuf = rtw_dequeue_recvbuf(&precvpriv->recv_buf_pending_queue)) != NULL) {
		ret = usb_rx_urb_submit(padapter, precvbuf, GFP_KERNEL);
		if (ret == RTW_RX_URB_SUBMITTED)
			ATOMIC_INC(&precvpriv->rx_urb_stats.retried);
		else if (ret != RTW_RX_URB_BUSY)
			break;	/* re-parked or stopped: back off instead of spinning on it */
	}

	/*
	 * Grow the backoff while slots re-park or completions keep failing (the
	 * next park waits for it); reset it once a good completion came in.
	 */
	if (ret == RTW_RX_URB_PARKED
	    || ATOMIC_READ(&precvpriv->rx_urb_err_burst) > RTW_RX_URB_ERR_BUDGET)
		precvpriv->rx_urb_retry_ms = precvpriv->rx_urb_retry_ms ?
			rtw_min(precvpriv->rx_urb_retry_ms * 2, (u32)RTW_RX_URB_RETRY_MAX_MS) : 1;
	else
		precvpriv->rx_urb_retry_ms = 0;

	if (ret == RTW_RX_URB_PARKED && !RTW_CANNOT_RX(padapter))
		mod_delayed_work(system_wq, &precvpriv->rx_urb_retry_work,
				 msecs_to_jiffies(precvpriv->rx_urb_retry_ms));
}

/*
 * Called from usb_read_port_cancel() after every URB is killed. inirp_init()
 * resubmits every slot on the next start, so none may stay parked or in flight.
 */
void usb_rx_urb_quiesce(_adapter *padapter)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;
	struct recv_buf *precvbuf = (struct recv_buf *)precvpriv->precv_buf;
	_pkt *pskb;
	int i;

	/*
	 * A completion that passed its RTW_CANNOT_RX check before DF_RX_BIT may
	 * have scheduled the tasklet or queued the work after the first cancel,
	 * and either may have submitted a parked slot after the kill above
	 * passed it. Wait both out, then kill again: from here on every
	 * completion and every submit sees DF_RX_BIT.
	 */
	tasklet_kill(&precvpriv->recv_tasklet);
#ifdef CONFIG_RTW_USB_RX_NAPI_WALK
	/*
	 * A poll that began its walk before DF_RX_BIT: one that begins now sees
	 * the bit and leaves. The poll sets the walker bit (a full barrier) and
	 * then reads DF_RX_BIT; this side stored DF_RX_BIT (a plain store, in
	 * the caller) and now reads the walker bit: without a barrier between
	 * its two steps each side could miss the other's store.
	 */
	smp_mb();
	while (test_bit(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags))
		rtw_msleep_os(1);
#endif
	cancel_delayed_work_sync(&precvpriv->rx_urb_retry_work);
	for (i = 0; i < NR_RECVBUFF; i++, precvbuf++) {
		if (precvbuf->purb)
			usb_kill_urb(precvbuf->purb);
	}
#ifdef CONFIG_RTW_RX_AGG_ADAPTIVE
	/* no completion is left to schedule it */
	_cancel_workitem_sync(&precvpriv->rx_agg.burst_work);
#endif

	while (rtw_dequeue_recvbuf(&precvpriv->recv_buf_pending_queue) != NULL)
		;
	/* filled buffers the RX walk did not get to are stale after a stop */
	while ((pskb = skb_dequeue(&precvpriv->rx_skb_queue)) != NULL) {
		skb_reset_tail_pointer(pskb);
		pskb->len = 0;
		skb_queue_tail(&precvpriv->free_recv_skb_queue, pskb);
	}
	precvpriv->rx_urb_retry_ms = 0;
	ATOMIC_SET(&precvpriv->rx_urb_err_burst, 0);
	/* the next start resubmits every slot; a halt that is still set re-stalls */
	clear_bit(RTW_RX_URB_HALT, &precvpriv->rx_urb_flags);
}

/*
 * One filled buffer off rx_skb_queue: parse the aggregate, put the buffer
 * back and feed a parked slot with it. _FALSE when RX cannot run: the buffer
 * is freed and the caller stops walking.
 */
static bool usb_recv_aggregate(_adapter *padapter, _pkt *pskb)
{
	struct recv_priv	*precvpriv = &padapter->recvpriv;
	struct recv_buf	*precvbuf;

	if (RTW_CANNOT_RUN(padapter)) {
		RTW_INFO("%s => bDriverStopped(%s) OR bSurpriseRemoved(%s)\n"
			, __func__
			, rtw_is_drv_stopped(padapter) ? "True" : "False"
			, rtw_is_surprise_removed(padapter) ? "True" : "False");
		#ifdef CONFIG_PREALLOC_RX_SKB_BUFFER
		if (rtw_free_skb_premem(pskb) != 0)
		#endif /* CONFIG_PREALLOC_RX_SKB_BUFFER */
			rtw_skb_free(pskb);
		return _FALSE;
	}

	recvbuf2recvframe(padapter, pskb);

	skb_reset_tail_pointer(pskb);
	pskb->len = 0;

	skb_queue_tail(&precvpriv->free_recv_skb_queue, pskb);

	/* a buffer just freed up: give it to a parked slot without waiting for the work */
	precvbuf = rtw_dequeue_recvbuf(&precvpriv->recv_buf_pending_queue);
	if (NULL != precvbuf)
		usb_rx_urb_submit(padapter, precvbuf, GFP_ATOMIC);

	return _TRUE;
}

#ifdef CONFIG_RTW_USB_RX_NAPI_WALK
/* the NAPI poll takes the filled buffers while NAPI is up; the tasklet otherwise */
static bool usb_rx_napi_up(_adapter *padapter)
{
	return padapter->registrypriv.en_napi && READ_ONCE(padapter->napi_state) == NAPI_ENABLE;
}

/*
 * Filled buffers the poll should come back for. A stopped RX leaves them to
 * usb_rx_urb_quiesce(), a holder (usb_rx_walk_hold()) kicks when it is done.
 */
bool usb_recv_poll_pending(_adapter *padapter)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;

	return !RTW_CANNOT_RX(padapter) && !test_bit(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags)
	       && !skb_queue_empty(&precvpriv->rx_skb_queue);
}

/*
 * Called from rtw_recv_napi_poll(): walks filled buffers until about @budget
 * frames went up. The frames the walk indicates out of an aggregate are
 * collected without a lock (rtw_os_recv_indicate_pkt() sees rx_poll_task)
 * and handed to the stack when that aggregate is parsed. Returns the frames
 * received; an aggregate without one still counts as work, so the walk is
 * bounded.
 */
int usb_recv_poll(_adapter *padapter, int budget)
{
	struct recv_priv	*precvpriv = &padapter->recvpriv;
	_pkt			*pskb;
	int			done = 0;
	u64			before;

	/* a holder has the walk or waits for it: it kicks when it is done */
	if (test_bit(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags))
		return 0;
	/*
	 * The tasklet is still in a walk it began before NAPI came up (once per
	 * NAPI start, it ends within one aggregate): poll again. With bottom
	 * halves preemptible (PREEMPT_RT) the tasklet can be preempted in that
	 * walk and this poll then comes back for as long; nothing is lost.
	 */
	if (test_and_set_bit(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags))
		return budget;

	WRITE_ONCE(precvpriv->rx_poll_task, current);
	/* RX being stopped: usb_rx_urb_quiesce() waits for this walk and takes the buffers */
	while (done < budget && !RTW_CANNOT_RX(padapter)
	       && (pskb = skb_dequeue(&precvpriv->rx_skb_queue)) != NULL) {
		before = precvpriv->rx_pkts;
		if (!usb_recv_aggregate(padapter, pskb))
			break;
		rtw_recv_poll_deliver(padapter);
		done += max_t(int, 1, precvpriv->rx_pkts - before);
	}
	rtw_recv_poll_deliver(padapter);
	WRITE_ONCE(precvpriv->rx_poll_task, NULL);
	rtw_recv_poll_frame_flush(precvpriv);
	usb_rx_walk_end(precvpriv);

	return done;
}
#endif /* CONFIG_RTW_USB_RX_NAPI_WALK */

/* a filled buffer is on rx_skb_queue: wake whoever walks it */
static void usb_rx_kick(_adapter *padapter)
{
#ifdef CONFIG_RTW_USB_RX_NAPI_WALK
	if (usb_rx_napi_up(padapter)) {
		napi_schedule(&padapter->napi);
		return;
	}
#endif
	tasklet_schedule(&padapter->recvpriv.recv_tasklet);
}

void usb_recv_tasklet(unsigned long priv)
{
	_pkt			*pskb;
	_adapter		*padapter = (_adapter *)priv;
	struct recv_priv	*precvpriv = &padapter->recvpriv;

	/* a holder has the walk or waits for it: it kicks when it is done */
	if (test_bit(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags))
		return;
	/* one walker at a time: the NAPI poll has the queue, come back after it (it ends within its budget) */
	if (test_and_set_bit(RTW_RX_URB_WALKING, &precvpriv->rx_urb_flags)) {
		tasklet_schedule(&precvpriv->recv_tasklet);
		return;
	}

	/*
	 * A holder that asked meanwhile gets the walk after the aggregate in
	 * hand: transfers that keep filling the queue do not keep it waiting.
	 * It kicks when it is done, for what is left here.
	 */
	/*
	 * The read section a free's grace period waits for (rtw_sta_reap_work()):
	 * a station entry looked up in this walk is not given back before it ends.
	 */
	rtw_rcu_read_lock();
	while (!test_bit(RTW_RX_URB_HOLD, &precvpriv->rx_urb_flags)
	       && NULL != (pskb = skb_dequeue(&precvpriv->rx_skb_queue))) {
		if (!usb_recv_aggregate(padapter, pskb))
			break;
#ifdef CONFIG_RTW_USB_RX_NAPI_WALK
		/* NAPI came up meanwhile: the poll takes the rest */
		if (usb_rx_napi_up(padapter)) {
			napi_schedule(&padapter->napi);
			break;
		}
#endif
	}
	rtw_rcu_read_unlock();
	usb_rx_walk_end(precvpriv);
}

/*
 * The time a transfer that completes now is dated with, 0 for none
 * (rtw_rx_stamp.h). Off, the default, the test of the control is all a
 * transfer pays. On, the clock is read once per transfer while an interface
 * takes monitor frames, and the gap to the transfer before is noted for
 * ethtool -S; a transfer of a time without such an interface breaks the chain
 * of gaps.
 */
static ktime_t usb_rx_stamp(_adapter *padapter)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;
	int on = READ_ONCE(rtw_mon_rx_stamp);
	unsigned long flags;
	ktime_t now;

	if (likely(!on))
		return 0;

	if (!rtw_rx_stamp_wanted(on, MLME_IS_MONITOR(padapter), rtw_mon_vif_takes(padapter))) {
		spin_lock_irqsave(&precvpriv->rx_stamp_lock, flags);
		rtw_rx_stamp_gap_break(&precvpriv->rx_stamp_gap);
		spin_unlock_irqrestore(&precvpriv->rx_stamp_lock, flags);
		return 0;
	}

	now = ktime_get_real();
	spin_lock_irqsave(&precvpriv->rx_stamp_lock, flags);
	rtw_rx_stamp_gap_note(&precvpriv->rx_stamp_gap, (u32)atomic_read(&rtw_mon_rx_stamp_gen), (u64)ktime_to_ns(now));
	spin_unlock_irqrestore(&precvpriv->rx_stamp_lock, flags);
	return now;
}

/* The gaps between the dated transfers, as one consistent copy (ethtool gauges). */
void usb_rx_stamp_gap_read(_adapter *padapter, struct rtw_rx_stamp_gap *gap)
{
	struct recv_priv *precvpriv = &padapter->recvpriv;
	unsigned long flags;

	spin_lock_irqsave(&precvpriv->rx_stamp_lock, flags);
	*gap = precvpriv->rx_stamp_gap;
	spin_unlock_irqrestore(&precvpriv->rx_stamp_lock, flags);
}

#ifdef CONFIG_RTW_RX_AGG_ADAPTIVE
/* one more bulk-in transfer with data, for the adaptive RX aggregation (struct rtw_rx_agg) */
static void usb_rx_agg_account(struct recv_priv *precvpriv, u32 len)
{
	struct rtw_rx_agg *agg = &precvpriv->rx_agg;

	agg->xfers++;
	agg->bytes += len;
	if (len >= READ_ONCE(agg->ctl.full_len))
		agg->full++;

	/* once per window: the work turns the aggregation on */
	if (rtw_rx_agg_burst(&agg->ctl, &agg->burst, jiffies, RTW_RX_AGG_BURST_JIFFIES))
		_set_workitem(&agg->burst_work);
}
#endif

void usb_read_port_complete(struct urb *purb, struct pt_regs *regs)
{
	struct recv_buf	*precvbuf = (struct recv_buf *)purb->context;
	_adapter			*padapter = (_adapter *)precvbuf->adapter;
	struct recv_priv	*precvpriv = &padapter->recvpriv;
	int goes_on;

	ATOMIC_DEC(&(precvpriv->rx_pending_cnt));

	/* ahead of every exit: a transfer dropped below still moves the pipe's state */
	goes_on = usb_rx_xfer_done(precvpriv, purb);

	if (RTW_CANNOT_RX(padapter)) {
		RTW_INFO("%s() RX Warning! bDriverStopped(%s) OR bSurpriseRemoved(%s)\n"
			, __func__
			, rtw_is_drv_stopped(padapter) ? "True" : "False"
			, rtw_is_surprise_removed(padapter) ? "True" : "False");
		ATOMIC_INC(&precvpriv->rx_urb_stats.cannot_rx);
		goto exit;
	}

	if (purb->status == 0) {
		/* counted when it held something: the transfer of no bytes that ends an exact fit costs nothing */
		if (rtl8814a_rx_xfer_lost(goes_on, purb->actual_length))
			ATOMIC_INC(&precvpriv->rx_urb_stats.after_full);

		if ((purb->actual_length > MAX_RECVBUF_SZ) || (purb->actual_length < RXDESC_SIZE)) {
			RTW_INFO("%s()-%d: urb->actual_length:%u, MAX_RECVBUF_SZ:%u, RXDESC_SIZE:%u\n"
				, __FUNCTION__, __LINE__, purb->actual_length, MAX_RECVBUF_SZ, RXDESC_SIZE);
			/* the bus works: resubmit at once, outside the error budget */
			ATOMIC_INC(&precvpriv->rx_urb_stats.bad_len);
			usb_rx_urb_submit(padapter, precvbuf, GFP_ATOMIC);
		} else {
			u32 qlen = skb_queue_len(&precvpriv->rx_skb_queue);

			if (ATOMIC_READ(&precvpriv->rx_urb_err_burst)) {
				/* the error streak is over: so is its backoff */
				ATOMIC_SET(&precvpriv->rx_urb_err_burst, 0);
				precvpriv->rx_urb_retry_ms = 0;
			}
			/*
			 * A working bulk-in pipe also vouches for the device to the
			 * register I/O retry loop, which marks it removed after
			 * MAX_CONTINUAL_IO_ERR failed attempts in a row.
			 */
			rtw_reset_continual_io_error(adapter_to_dvobj(padapter));
			/*
			 * The chip ends a transfer short of the buffer (the
			 * aggregation threshold leaves room for one more packet).
			 * One that fills it was longer: the host reports no
			 * overflow when the buffer is a multiple of the packet
			 * size, and the rest comes as the next transfer, which
			 * starts in the middle of a packet (goes_on).
			 */
			if (purb->actual_length == purb->transfer_buffer_length)
				ATOMIC_INC(&precvpriv->rx_urb_stats.buf_full);
#ifdef CONFIG_RTW_RX_AGG_ADAPTIVE
			usb_rx_agg_account(precvpriv, purb->actual_length);
#endif

			if (goes_on) {
				/* resubmitted with the same buffer, like an aggregate the queue has no room for */
				usb_rx_urb_log(padapter, goes_on == RTL8814A_RX_XFER_CUT ?
					       "transfer behind a cut, not walked" :
					       "transfer behind a full one, not walked", purb->actual_length);
			} else if (qlen >= RTW_RX_SKBQ_MAX) {
				/*
				 * The RX walk lags this far behind: drop the aggregate and
				 * resubmit with the same buffer, so the queue cannot pin an
				 * unbounded number of RX buffers (MAX_RECVBUF_SZ each).
				 */
				ATOMIC_INC(&precvpriv->rx_urb_stats.skbq_drop);
				usb_rx_urb_log(padapter, "rx_skb_queue full, aggregate dropped", qlen);
			} else {
				if (qlen >= precvpriv->rx_urb_stats.skbq_hwm)
					precvpriv->rx_urb_stats.skbq_hwm = qlen + 1;
				/* the channel its frames are labeled with in monitor mode: this one, not the one at their delivery */
				RTW_RX_XFER_CH(precvbuf->pskb) = rtw_get_oper_ch(padapter);

				precvbuf->transfer_len = purb->actual_length;
				skb_put(precvbuf->pskb, purb->actual_length);
				/* written for every transfer: the buffer may hold the time of one it carried before */
				precvbuf->pskb->tstamp = usb_rx_stamp(padapter);
				skb_queue_tail(&precvpriv->rx_skb_queue, precvbuf->pskb);
				precvbuf->pskb = NULL;
			}
			/*
			 * The queue is not empty: make sure it gets walked. Kicking
			 * only on the first buffer left leftovers from a walk that
			 * quit under RTW_CANNOT_RUN unprocessed for good.
			 *
			 * The barrier pairs with the one in usb_rx_walk_release():
			 * the buffer queued above is seen before the walk this
			 * kick asks for reads the hold bit. When the tasklet is
			 * already pending, the test_and_set_bit() of
			 * tasklet_schedule() fails. Kernels from 6.0 on, and the
			 * stable trees that took the same change, order a failed
			 * one fully; the generic one of the kernels before (arm64
			 * among its users) returned on a plain read of the bit,
			 * with no ordering, and the queue's unlock only orders
			 * what came before it. There, a releaser could find the
			 * queue empty while the pending walk still sees the hold
			 * bit set, and nobody would walk the buffer until the
			 * next transfer.
			 */
			smp_mb();
			usb_rx_kick(padapter);

			usb_rx_urb_submit(padapter, precvbuf, GFP_ATOMIC);
		}
	} else
		usb_rx_urb_error(padapter, precvbuf, purb->status);

exit:
	return;
}

/* _FAIL only when RX cannot run: a parked slot is retried, not lost */
u32 usb_read_port(struct intf_hdl *pintfhdl, u32 addr, u32 cnt, u8 *rmem)
{
	struct recv_buf	*precvbuf = (struct recv_buf *)rmem;

	if (precvbuf == NULL)
		return _FAIL;

	if (usb_rx_urb_submit(pintfhdl->padapter, precvbuf, GFP_ATOMIC) == RTW_RX_URB_STOPPED)
		return _FAIL;

	return _SUCCESS;
}
#endif /* CONFIG_USE_USB_BUFFER_ALLOC_RX */

#ifdef CONFIG_USB_INTERRUPT_IN_PIPE
void usb_read_interrupt_complete(struct urb *purb, struct pt_regs *regs)
{
	int	err;
	_adapter	*padapter = (_adapter *)purb->context;

	if (RTW_CANNOT_RX(padapter)) {
		RTW_INFO("%s() RX Warning! bDriverStopped(%s) OR bSurpriseRemoved(%s)\n"
			, __func__
			, rtw_is_drv_stopped(padapter) ? "True" : "False"
			, rtw_is_surprise_removed(padapter) ? "True" : "False");

		return;
	}

	if (purb->status == 0) {/*SUCCESS*/
		if (purb->actual_length > INTERRUPT_MSG_FORMAT_LEN)
			RTW_INFO("usb_read_interrupt_complete: purb->actual_length > INTERRUPT_MSG_FORMAT_LEN(%d)\n", INTERRUPT_MSG_FORMAT_LEN);

		rtw_hal_interrupt_handler(padapter, purb->actual_length, purb->transfer_buffer);

		err = usb_submit_urb(purb, GFP_ATOMIC);
		if ((err) && (err != (-EPERM)))
			RTW_INFO("cannot submit interrupt in-token(err = 0x%08x),urb_status = %d\n", err, purb->status);
	} else {
		RTW_INFO("###=> usb_read_interrupt_complete => urb status(%d)\n", purb->status);

		switch (purb->status) {
		case -EINVAL:
		case -EPIPE:
		case -ENODEV:
		case -ESHUTDOWN:
		case -ENOENT:
			rtw_set_drv_stopped(padapter);
			break;
		case -EPROTO:
			break;
		case -EINPROGRESS:
			RTW_INFO("ERROR: URB IS IN PROGRESS!/n");
			break;
		default:
			break;
		}
	}
}

u32 usb_read_interrupt(struct intf_hdl *pintfhdl, u32 addr)
{
	int	err;
	unsigned int pipe;
	u32	ret = _SUCCESS;
	_adapter			*adapter = pintfhdl->padapter;
	struct dvobj_priv	*pdvobj = adapter_to_dvobj(adapter);
	struct recv_priv	*precvpriv = &adapter->recvpriv;
	struct usb_device	*pusbd = pdvobj->pusbdev;


	if (RTW_CANNOT_RX(adapter)) {
		return _FAIL;
	}

	/*translate DMA FIFO addr to pipehandle*/
	pipe = ffaddr2pipehdl(pdvobj, addr);

	usb_fill_int_urb(precvpriv->int_in_urb, pusbd, pipe,
			precvpriv->int_in_buf,
			INTERRUPT_MSG_FORMAT_LEN,
			usb_read_interrupt_complete,
			adapter,
			1);

	err = usb_submit_urb(precvpriv->int_in_urb, GFP_ATOMIC);
	if ((err) && (err != (-EPERM))) {
		RTW_INFO("cannot submit interrupt in-token(err = 0x%08x), urb_status = %d\n", err, precvpriv->int_in_urb->status);
		ret = _FAIL;
	}

	return ret;
}
#endif /* CONFIG_USB_INTERRUPT_IN_PIPE */
