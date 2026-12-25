# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what the driver reports for a management frame it sends
# once and waits on: dump_mgntframe_and_wait_write() and
# dump_mgntframe_and_wait(). It compiles those functions, the submit context
# functions they use, the status values and the lines with which the USB write
# path and its completion give a context its status, all cut out of the
# driver's own source files, not a copy, against stand-ins for the bus.
#
#   make check          the test, under ASan and UBSan
#   make mutants        proof that the test can fail: every change mutants.sh
#                       makes to the driver must fail the run
#
CC ?= cc
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux
INC ?= ../../include
# where the cut text goes: mutants.sh builds from a scratch copy of the driver into a directory of its own
GEN ?= gen

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(GEN)
OUT := mgmt_tx_write_test
CUT := $(GEN)/wait_extract.h $(GEN)/sctx_extract.h $(GEN)/status_extract.h $(GEN)/outcome_extract.h $(GEN)/bus_extract.h

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(CUT)
	$(CC) $(CFLAGS) -o $@ main.c

# the two waits, cut out whole
$(GEN)/wait_extract.h: $(CORE)/rtw_mlme_ext.c
	@mkdir -p $(GEN)
	awk '/^(s32|u8) dump_mgntframe_and_wait(_write)?\(_adapter/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q '^u8 dump_mgntframe_and_wait_write(' $@ && grep -q '^s32 dump_mgntframe_and_wait(' $@ || \
		{ echo "wait_extract.h: the waits were not found in $<"; rm -f $@; exit 1; }

# how a submit context starts and how it is completed, cut out whole
$(GEN)/sctx_extract.h: $(CORE)/rtw_xmit.c
	@mkdir -p $(GEN)
	awk '/^(void|bool) (rtw_sctx_init|rtw_sctx_chk_waring_status|rtw_sctx_done_err)\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q '^void rtw_sctx_done_err(' $@ && grep -q '^void rtw_sctx_init(' $@ || \
		{ echo "sctx_extract.h: the submit context functions were not found in $<"; rm -f $@; exit 1; }

# the statuses of a submit context
$(GEN)/status_extract.h: $(INC)/rtw_xmit.h
	@mkdir -p $(GEN)
	awk '/^enum \{/ { head = $$0; next } \
	     head != "" && /RTW_SCTX_SUBMITTED/ { print head; p = 1 } \
	     { head = "" } p { print } p && /^};/ { p = 0 }' $< > $@
	@grep -q 'RTW_SCTX_DONE_SUCCESS' $@ || \
		{ echo "status_extract.h: the statuses were not found in $<"; rm -f $@; exit 1; }

# what the write wait answers
$(GEN)/outcome_extract.h: $(INC)/rtw_mlme_ext.h
	@mkdir -p $(GEN)
	grep '^#define RTW_MGNT_TX_' $< > $@ || \
		{ echo "outcome_extract.h: the outcomes were not found in $<"; rm -f $@; exit 1; }

# the status the USB write path gives a context: refused before the submit,
# refused by the submit, and at the completion
$(GEN)/bus_extract.h: $(OSDEP)/usb_ops_linux.c bus.awk
	@mkdir -p $(GEN)
	awk -f bus.awk $< > $@
	@grep -q '^static void bus_complete(' $@ && grep -q '^static void bus_deny(' $@ && \
		grep -q '^static void bus_submit_refused(' $@ || \
		{ echo "bus_extract.h: the status lines were not found in $<"; rm -f $@; exit 1; }

mutants:
	sh mutants.sh

clean:
	rm -rf $(OUT) gen *.dSYM mutant.*
