# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a peer's VHT fields do to its station entry. It
# compiles rtw_vht_nss_to_mcsmap(), rtw_vht_mcs_map_to_bitmap() and
# rtw_process_vht_op_mode_notify(), with the macros they use, cut out of the
# driver's own source (extract.sh), not copies.
#
#   make check          the rate bitmap of every map, and every operating mode
#                       notification byte on links and entries with and
#                       without VHT (ASan, UBSan); a shift UBSan reports fails
#                       the run as well
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check must
#                       fail with a FAIL line
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

WARN := -Wall -Wextra -Werror -Wshadow
# a shift UBSan finds is reported and the run goes on, so the wrong bitmap it
# leaves is reported too; any other finding stops the run
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all -fsanitize-recover=shift
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := vht_peer_test

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	@./$(OUT) 2> ubsan.log; rc=$$?; cat ubsan.log >&2; \
	if grep -q 'runtime error' ubsan.log; then \
		echo "FAIL undefined behavior: $$(grep -m1 'runtime error' ubsan.log)"; exit 1; fi; \
	exit $$rc

$(OUT): main.c vht_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

vht_extract.h: extract.sh $(INC)/ieee80211.h $(INC)/cmn_info/rtw_sta_info.h $(INC)/basic_types.h $(INC)/rtw_vht.h $(INC)/drv_types.h $(INC)/osdep_service.h $(CORE)/rtw_vht.c
	sh ./extract.sh $(INC) $(CORE) > $@

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) vht_extract.h ubsan.log *.dSYM mutant.*
