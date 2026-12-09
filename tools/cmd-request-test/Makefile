# SPDX-License-Identifier: GPL-2.0
#
# User-space test of how work reaches the command thread: the module's
# functions that queue it (rtw_enqueue_cmd(), rtw_run_in_thread_cmd(), the
# request flags of rtw_cmd_request() and the thread's rtw_cmd_run_requests(),
# cut out of core/rtw_cmd.c whole, with rtw_setopmode_cmd() and the clear of
# RCR_AM, rtw_rcr_am_off_cmd()) and the callers under test, cut out of
# os_dep/linux/ioctl_cfg80211.c and ioctl_linux.c, against a model of the
# thread and an allocator that can fail. Built twice: as the module's
# default build, and with CONFIG_CONCURRENT_MODE, where the thread is the
# primary adapter's and a second adapter's work must reach it.
#
#   make check          every case, in both builds, under ASan and UBSan
#   make mutants        break the module's functions one way at a time in a
#                       scratch copy; every one must fail
#
CC ?= cc
CORE ?= ../../core
OSDEP ?= ../../os_dep

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN)
OUT := cmd_request_test
CMD := $(CORE)/rtw_cmd.c
CFG := $(OSDEP)/linux/ioctl_cfg80211.c
WEXT := $(OSDEP)/linux/ioctl_linux.c

.PHONY: check mutants clean

check: $(OUT) $(OUT)_mi
	./$(OUT)
	./$(OUT)_mi

$(OUT): main.c shim.h extract.h
	$(CC) $(CFLAGS) -o $@ main.c

$(OUT)_mi: main.c shim.h extract.h
	$(CC) $(CFLAGS) -DCONFIG_CONCURRENT_MODE -o $@ main.c

# The module's functions, cut out whole, the exported ones made static. A
# function this test knows from one version of the source only is told by a
# HAVE_ line, so the test builds on the tree before a change too.
extract.h: $(CMD) $(CFG) $(WEXT)
	@awk '/^u32 rtw_enqueue_cmd\(/ || /^u8 rtw_run_in_thread_cmd\(/ || /^void rtw_cmd_request\(/ || \
	     /^u8 rtw_setopmode_cmd\(/ || /^u8 rtw_rcr_am_off_cmd\(/ { printf "static "; p = 1 } \
	     /^static void rtw_cmd_run_requests\(/ || /^static void rtw_rcr_am_off_hdl\(/ { p = 1 } \
	     /^void rtw_cmd_request\(/ { have["CMD_REQUEST"] = 1 } \
	     p { print } p && /^}/ { p = 0; n++; print "" } \
	     END { for (h in have) print "#define HAVE_" h " 1"; exit !(n >= 2) }' $(CMD) > $@ || \
		{ rm -f $@; echo "rtw_cmd.c: the functions that queue work are not where this test cuts them"; exit 1; }
	@awk '/^static void rtw_cfg80211_mon_crc_err_cmd\(/ { p = 1 } \
	     /^void rtw_cfg80211_mon_crc_err_sync\(/ { printf "static "; p = 1; s = 1 } \
	     p { print } p && /^}/ { p = 0; print "" } \
	     END { exit !s }' $(CFG) >> $@ || \
		{ rm -f $@; echo "ioctl_cfg80211.c: rtw_cfg80211_mon_crc_err_sync() is not where this test cuts it"; exit 1; }
	@# The end of the two requests that set a WPA IE (rtw_cfg80211_set_wpa_ie(), and the wext
	@# rtw_set_wpa_ie() of a CONFIG_RTW_LEGACY_IOCTL build): from the clear of RCR_AM to the
	@# exit label, as a function that returns the request's result.
	@for f in $(CFG):am_tail_cfg $(WEXT):am_tail_wext; do \
		awk -v name=$${f##*:} 'BEGIN { print "static int " name "(_adapter *padapter)"; print "{"; print "\tint ret = 0;" } \
		     /^\t\/\* TKIP and AES disallow multicast packets until installing group key/ { p = 1; n++ } \
		     p && /^exit:$$/ { p = 0 } \
		     p { print } \
		     END { print "\treturn ret;"; print "}"; print ""; exit !(n == 1) }' $${f%:*} >> $@ || \
			{ rm -f $@; echo "$${f%:*}: the clear of RCR_AM is not where this test cuts it"; exit 1; }; \
	done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OUT)_mi extract.h *.dSYM mutant.tmp
