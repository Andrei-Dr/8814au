# SPDX-License-Identifier: GPL-2.0
#
# User-space test of how the rate adaptation reads a peer's RSSI before the
# first of the peer's frames is measured (rssi_stat.rssi is -1 until then).
# It compiles rtw_phydm_ra_registed() (hal/hal_dm.c), phydm_ra_registed()
# (hal/phydm/phydm_rainfo.c), phydm_rssi_monitor_h2c() and
# phydm_calculate_rssi_min_max() (hal/phydm/phydm_rssi_monitor.c), cut out
# of the source by extract.sh, over the driver's own station row
# (include/cmn_info/rtw_sta_info.h), not copies.
#
#   make check          a peer not measured yet registers at start level 0
#                       and a measured one at the level of its signal; no
#                       RSSI command is sent for it; the smallest and largest
#                       RSSI leave it out, keep their values when no peer is
#                       measured, and the walk still stops at the count of
#                       linked clients (ASan, UBSan)
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check must
#                       fail with a FAIL line
#
CC ?= cc
INC ?= ../../include
HAL ?= ../../hal

# the stand-ins take arguments they do not read; the cut RSSI command sets
# two locals it does not send (ldpc_en, is_tx)
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-but-set-variable
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC)
OUT := rssi_unknown_test

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	@./$(OUT) 2> ubsan.log; rc=$$?; cat ubsan.log >&2; \
	if grep -q 'runtime error' ubsan.log; then \
		echo "FAIL undefined behavior: $$(grep -m1 'runtime error' ubsan.log)"; exit 1; fi; \
	exit $$rc

$(OUT): main.c ru_shim.h ru_funcs.h $(INC)/cmn_info/rtw_sta_info.h
	$(CC) $(CFLAGS) -o $@ main.c

ru_funcs.h: extract.sh $(HAL)/hal_dm.c $(HAL)/phydm/phydm.h $(HAL)/phydm/phydm_rainfo.c $(HAL)/phydm/phydm_rssi_monitor.c
	sh ./extract.sh $(HAL) > $@

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) ru_funcs.h ubsan.log *.dSYM mutant.*
