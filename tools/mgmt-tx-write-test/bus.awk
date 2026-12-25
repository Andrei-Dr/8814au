# SPDX-License-Identifier: GPL-2.0
#
# The lines of os_dep/linux/usb_ops_linux.c that give a buffer's submit
# context its status, each as a function the test's stand-in bus calls:
#   bus_complete()        usb_write_port_complete(), from its check_completion
#                         label to the end of the locked section
#   bus_deny()            usb_write_port(): the device cannot transmit, before
#                         the submit
#   bus_submit_refused()  usb_write_port(): usb_submit_urb() returned an error
/^static void usb_write_port_complete\(/ { c = 1 }
/^u32 usb_write_port\(/ { c = 0; w = 1 }
c && /^check_completion:/ {
	print "static void bus_complete(struct xmit_priv *pxmitpriv, struct xmit_buf *pxmitbuf, struct urb *purb)"
	print "{"
	print "\t_irqL irqL;"
	print ""
	p = 1
	next
}
p { print }
p && /_exit_critical\(&pxmitpriv->lock_sctx, &irqL\);/ { print "}"; print ""; p = 0 }
w && /rtw_sctx_done_err\(&pxmitbuf->sctx, RTW_SCTX_DONE_TX_DENY\);/ {
	print "static void bus_deny(struct xmit_buf *pxmitbuf)"
	print "{"
	print
	print "}"
	print ""
}
w && /rtw_sctx_done_err\(&pxmitbuf->sctx, RTW_SCTX_DONE_WRITE_PORT_ERR\);/ {
	print "static void bus_submit_refused(struct xmit_buf *pxmitbuf)"
	print "{"
	print
	print "}"
	print ""
}
w && /^}/ { w = 0 }
