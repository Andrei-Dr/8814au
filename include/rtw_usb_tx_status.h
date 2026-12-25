/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What the status of a completed bulk-out transfer says about the device
 * (usb_write_port_complete()). No driver around it: tools/usb-tx-status-test
 * runs it on the build host.
 *
 * Needs the errno values from the includer.
 */
#ifndef __RTW_USB_TX_STATUS_H_
#define __RTW_USB_TX_STATUS_H_

enum rtw_usb_tx_class {
	RTW_USB_TX_OK,		/* sent */
	RTW_USB_TX_TRANSIENT,	/* the transfer failed, the device is still there */
	RTW_USB_TX_STALL,	/* the endpoint is halted */
	RTW_USB_TX_STOPPED,	/* unlinked by the driver itself */
	RTW_USB_TX_GONE,	/* the device or the host controller is gone */
};

/*
 * rtw_usb_tx_status_class - the class of a bulk-out completion's status
 * @status: the URB's status
 *
 * Gone is only what says so: -ENODEV (the device was disconnected) and
 * -ESHUTDOWN (the host controller or the device is shutting down). Every
 * other failure (-EPROTO, -EILSEQ, -ETIME, -ECOMM, -EOVERFLOW, ... and a
 * value the table does not know) is one failed transfer of a device that
 * stays: the receive side takes the same statuses the same way
 * (usb_rx_urb_error()), and the USB core's disconnect callback is the
 * authority on a removal.
 */
static inline enum rtw_usb_tx_class rtw_usb_tx_status_class(int status)
{
	switch (status) {
	case 0:
		return RTW_USB_TX_OK;
	case -EPIPE:
		return RTW_USB_TX_STALL;
	case -ENOENT:
	case -ECONNRESET:
	case -EINPROGRESS:
		return RTW_USB_TX_STOPPED;
	case -ENODEV:
	case -ESHUTDOWN:
		return RTW_USB_TX_GONE;
	default:
		return RTW_USB_TX_TRANSIENT;
	}
}

#endif /* __RTW_USB_TX_STATUS_H_ */
