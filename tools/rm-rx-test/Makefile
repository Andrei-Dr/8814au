# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the 802.11k code (CONFIG_RTW_80211K) that takes fields of
# received frames. The code under test is cut out of core/rtw_rm.c and
# core/rtw_mlme_ext.c whole (rm_rx.awk), not copied.
#
#   make check     build and run rm_rx_test under ASan and UBSan, then the
#                  source rule (awk -v check=1 -f rm_rx.awk): every RM Enabled
#                  Capabilities copy is bounded by its destination, and a
#                  beacon report frame is filled only while it fits its
#                  extension xmit buffer and its measurement's buffers
#   make mutants   take each bound out of a scratch copy of the source in
#                  turn; every such copy must fail "make check"
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
# the cut-out functions keep their locals and parameters the shims leave unused
RM_WARN := -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-parameter -Wno-unused-function
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(RM_WARN) $(SAN) -iquote .
OUT := rm_rx_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)
	@awk -v check=1 -f rm_rx.awk $(CORE)/rtw_rm.c $(CORE)/rtw_mlme_ext.c

$(OUT): rm_rx_test.c rm_rx_extract_types.h rm_rx_extract.h
	$(CC) $(CFLAGS) -o $@ rm_rx_test.c

rm_rx_extract_types.h: $(INC)/rtw_rm_fsm.h $(INC)/rtw_rm.h rm_rx.awk
	awk -f rm_rx.awk $(INC)/rtw_rm_fsm.h $(INC)/rtw_rm.h > $@ || { cat $@; rm -f $@; exit 1; }

rm_rx_extract.h: $(CORE)/rtw_rm.c $(CORE)/rtw_mlme_ext.c rm_rx.awk
	awk -f rm_rx.awk $(CORE)/rtw_rm.c $(CORE)/rtw_mlme_ext.c > $@ || { cat $@; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OUT).dSYM rm_rx_extract_types.h rm_rx_extract.h mutant.tmp
