/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_USB_TEARDOWN_H__
#define __RTW_USB_TEARDOWN_H__

/*
 * Whose teardown is it? The USB core disables the endpoints before it calls
 * disconnect(), so the bulk-in URBs fail with -ESHUTDOWN first, and
 * disconnect() must decide whether the hardware can still be powered down.
 *
 *                               unloading unbinding unregistering notattached
 *   module unload                   1         1          0             0      ours
 *   driver unbind (sysfs, usbfs,    0         1          0             0      ours
 *     a reset that rebinds)
 *   de-authorization, a new         0         1          1             0      not ours
 *     configuration
 *   unplug                          x         1          1             1      not ours
 *
 * unloading:     module exit has started (rtw_usb_drv_unloading())
 * unbinding:     the interface is in USB_INTERFACE_UNBINDING
 * unregistering: the USB core is removing the interface itself
 *                (usb_disable_device() set usb_interface.unregistering)
 * notattached:   the device is in USB_STATE_NOTATTACHED
 *
 * Ours means: expected, not logged, and the device is still there for the
 * power-down sequence. Anything else keeps its warning and is treated as a
 * device that went away. A device that is gone is never ours, whatever else
 * is going on.
 */
static inline bool rtw_usb_teardown_ours(bool unloading, bool unbinding,
					 bool unregistering, bool notattached)
{
	if (notattached || unregistering)
		return false;
	return unloading || unbinding;
}

#endif /* __RTW_USB_TEARDOWN_H__ */
