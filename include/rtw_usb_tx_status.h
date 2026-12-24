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
 * The stub of today's mapping: every status the completion does not name
 * marks the adapter removed.
 */
static inline enum rtw_usb_tx_class rtw_usb_tx_status_class(int status)
{
	switch (status) {
	case 0:
		return RTW_USB_TX_OK;
	case -EPIPE:
	case -EPROTO:
		return RTW_USB_TX_TRANSIENT;
	case -ENOENT:
	case -ECONNRESET:
	case -EINPROGRESS:
		return RTW_USB_TX_STOPPED;
	default:
		return RTW_USB_TX_GONE;
	}
}

#endif /* __RTW_USB_TX_STATUS_H_ */
