# SPDX-License-Identifier: GPL-2.0
#
# User-space test of how a station is taken into beamforming. It compiles
# beamforming_init_entry() and phydm_sta_info_init(), cut out of
# hal/phydm/phydm_beamforming.c with the types they use (extract.sh), over
# the driver's own station row (include/cmn_info/rtw_sta_info.h), not copies.
#
#   make check          a station whose phydm row is missing or not active is
#                       refused with no kernel warning, its index and the
#                       station info left as they were and no entry table
#                       asked; an active station gets the beamformer or
#                       beamformee entry its capabilities name, made once, and
#                       one being set up is not taken again (ASan, UBSan)
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check must
#                       fail with a FAIL line
#
CC ?= cc
INC ?= ../../include
PHYDM ?= ../../hal/phydm

# the entry tables' stand-ins take arguments they do not read; the cut text
# keeps a local the CE build does not read (ADAPTER *adapter)
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter -Wno-unused-variable
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC)
OUT := bf_entry_test

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	@./$(OUT) 2> ubsan.log; rc=$$?; cat ubsan.log >&2; \
	if grep -q 'runtime error' ubsan.log; then \
		echo "FAIL undefined behavior: $$(grep -m1 'runtime error' ubsan.log)"; exit 1; fi; \
	exit $$rc

$(OUT): main.c bf_shim.h bf_types.h bf_funcs.h $(INC)/cmn_info/rtw_sta_info.h
	$(CC) $(CFLAGS) -o $@ main.c

bf_types.h: extract.sh $(INC)/basic_types.h $(PHYDM)/phydm.h $(PHYDM)/phydm_beamforming.h
	sh ./extract.sh types $(INC) $(PHYDM) > $@

bf_funcs.h: extract.sh $(PHYDM)/phydm_beamforming.c
	sh ./extract.sh funcs $(INC) $(PHYDM) > $@

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) bf_types.h bf_funcs.h ubsan.log *.dSYM mutant.*
