# SPDX-License-Identifier: GPL-2.0
#
# A scan abort ends a survey whatever its dwell: the abort and wait functions
# of core/rtw_mlme.c, the survey's abort handler and timer callback of
# core/rtw_mlme_ext.c and the survey request of core/rtw_cmd.c, cut out of
# their files whole and run on the host against a clock, a timer and a command
# queue (main.c).
#
#   make check          every case, under ASan and UBSan
#                       twice: as the default build, and as a build of
#                       two interfaces (CONFIG_CONCURRENT_MODE)
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror
# the cut-out functions are the vendor code as it stands: its warnings are not this test's
CUT_WARN := -Wno-shadow -Wno-unused -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(CUT_WARN) $(SAN)
OUT := scan_abort_test
CONC := scan_abort_test_conc
EXTRACTS := wait_extract.h hdl_extract.h cmd_extract.h

.PHONY: check clean

check: $(OUT) $(CONC)
	./$(OUT)
	./$(CONC)

$(OUT): main.c shim.h $(EXTRACTS)
	$(CC) $(CFLAGS) -o $@ main.c

$(CONC): main.c shim.h $(EXTRACTS)
	$(CC) $(CFLAGS) -DCONFIG_CONCURRENT_MODE -o $@ main.c

# five functions, in the order the file has them
wait_extract.h: $(CORE)/rtw_mlme.c
	awk '/^(static u32 _rtw_wait_scan_done|void rtw_scan_wait_completed|u32 rtw_scan_abort_timeout|void rtw_scan_abort_no_wait|void rtw_scan_abort)\(/ { p = 1; n++ } p { print } p && /^}/ { p = 0 } END { exit n == 5 ? 0 : 1 }' $< > $@ || \
		{ echo "$@: the abort and wait functions not found in $<"; rm -f $@; exit 1; }

hdl_extract.h: $(CORE)/rtw_mlme_ext.c
	awk '/^(static bool scan_abort_hdl|void survey_timer_hdl)\(/ { p = 1; n++ } p { print } p && /^}/ { p = 0 } END { exit n == 2 ? 0 : 1 }' $< > $@ || \
		{ echo "$@: scan_abort_hdl() and survey_timer_hdl() not found in $<"; rm -f $@; exit 1; }

cmd_extract.h: $(CORE)/rtw_cmd.c
	awk '/^u8 rtw_sitesurvey_cmd\(/ { p = 1; n++ } p { print } p && /^}/ { p = 0 } END { exit n == 1 ? 0 : 1 }' $< > $@ || \
		{ echo "$@: rtw_sitesurvey_cmd() not found in $<"; rm -f $@; exit 1; }

clean:
	rm -rf $(OUT) $(OUT).dSYM $(CONC) $(CONC).dSYM $(EXTRACTS)
