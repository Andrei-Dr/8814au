/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __RTW_USB_EP_LAYOUT_H__
#define __RTW_USB_EP_LAYOUT_H__

/*
 * Does the chip code serve the endpoints the device declares? The probe
 * (usb_dvobj_init()) stores every bulk-in and interrupt-in in RtInPipe[],
 * the first bulk-in in RtInPipe[0] wherever the device lists it, because
 * receive submits its bulk transfers there; every bulk-out goes in
 * RtOutPipe[]. Transmit goes through the out-pipe mapping
 * (HalUsbSetQueuePipeMapping8814AUsb()), which serves one to four
 * bulk-outs, a single one only beside a single in-endpoint. Its result is
 * not looked at, and a layout it refuses leaves every queue on endpoint 0,
 * where no transmit goes out. So the probe refuses what the chip's own
 * mapping refuses, and a device with no bulk-in.
 *
 *   bulk_in   a bulk-in was stored
 *   num_in    in-endpoints stored, bulk and interrupt
 *   num_out   bulk-outs stored
 *   max_out   room for bulk-outs (RtOutPipe[])
 */
static inline bool rtw_usb_ep_layout_ok(bool bulk_in, int num_in, int num_out, int max_out)
{
	/* a stub: every device is driven, as the probe does today */
	(void)bulk_in;
	(void)num_in;
	(void)num_out;
	(void)max_out;
	return true;
}

#endif /* __RTW_USB_EP_LAYOUT_H__ */
