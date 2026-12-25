# SPDX-License-Identifier: GPL-2.0
#
# User-space test of which interfaces a system resume brings up. It compiles
# rtw_resume_process_normal(), the helpers it uses and
# rtw_os_mon_ifaces_up(), cut out of os_dep/linux/os_intfs.c whole, not
# copies, against stand-ins: an open that leaves the marks _netdev_open()
# leaves (CONFIG_IOCTL_CFG80211).
#
#   make check          no netdev of the device runs: left down, no bring-up;
#                       the interface runs: brought up and open, as before;
#                       the interface is down and its monitor vif (or another
#                       interface of the device) runs: the bring-up runs and
#                       the interface's marks are what they were before the
#                       suspend; the open fails: an interface that is down
#                       is left marked closed, one that runs as the open left
#                       it; a second interface that is down is left closed
#                       too; the per-interface step (a station's resume roam,
#                       an AP's mode command) runs for an interface whose own
#                       netdev runs and for no other; under ASan and UBSan
#
CC ?= cc
OSDEP ?= ../../os_dep/linux

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
# the cut-out functions are the vendor's code as it stands: not this test's to warn about
EXTRACT_WARN := -Wno-unused-parameter -Wno-unused-label -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable
OUT := resume_down_test

.PHONY: check clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c extract.h
	$(CC) $(CFLAGS) $(EXTRACT_WARN) -o $@ main.c

extract.h: $(OSDEP)/os_intfs.c
	awk '/^unsigned int rtw_os_mon_ifaces_up\(_adapter \*adapter\)$$/ || \
	     /^static void rtw_netdev_mark_closed\(_adapter \*padapter\)$$/ || \
	     /^static bool rtw_dev_netdev_runs\(struct dvobj_priv \*dvobj\)$$/ || \
	     /^static void rtw_resume_netdevs_settle\(struct dvobj_priv \*dvobj\)$$/ || \
	     /^void rtw_mi_resume_process_normal\(_adapter \*padapter\)$$/ || \
	     /^int rtw_resume_process_normal\(_adapter \*padapter\)$$/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q '^int rtw_resume_process_normal' $@ && grep -q '^unsigned int rtw_os_mon_ifaces_up' $@ || \
		{ echo "extract.h: the resume or the reader not found in $<"; rm -f $@; exit 1; }

clean:
	rm -rf $(OUT) extract.h *.dSYM
