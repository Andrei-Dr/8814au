# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the beacon-loss rule of the gain control: the beacon
# count below which a linked station is taken for one that is losing beacons,
# and the code that uses it. It compiles the header the module itself is built
# from (../../include), not a copy, and the functions of the module that hold
# the rule, cut out of their source files.
#
#   make check          fixed cases, every interval and share, then the rule
#                       itself on a link that loses nothing, under ASan and UBSan
#   make mutants        break the header and the module's use of it one way
#                       at a time in a scratch copy; every one must fail
#
CC ?= cc
INC ?= ../../include
HAL ?= ../../hal
PHYDM ?= $(HAL)/phydm

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := dig_bcn_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c dig_shim.h dig_extract.h $(INC)/rtw_dig_bcn.h
	$(CC) $(CFLAGS) -o $@ main.c

# The module's side of the rule, cut out of its source files whole: where DIG
# applies the count (phydm_get_new_igi), where it is stored, and where the
# driver works it out from the beacon interval. rtw_phydm_watchdog() must hand
# the count over before either phydm watchdog runs DIG. The constants of
# dig_shim.h are checked against the header that defines them.
dig_extract.h: $(PHYDM)/phydm_dig.c $(PHYDM)/phydm_dig.h $(HAL)/hal_dm.c dig_shim.h
	@for c in 'DM_DIG_FA_TH1[[:space:]]+750' 'DM_DIG_BCN_LOSS_TH[[:space:]]+5' 'DIG_MAX_DFS[[:space:]]+0x28'; do \
		grep -Eq "^#define[[:space:]]+$$c([[:space:]]|$$)" $(PHYDM)/phydm_dig.h || \
			{ echo "dig_shim.h: $$c differs from phydm_dig.h"; exit 1; }; done
	@awk '/^void rtw_phydm_watchdog\(/ { p = 1 } \
	     p && /^\trtw_phydm_dig_bcn_loss_update\(adapter\);/ && !w { u = NR } \
	     p && /phydm_watchdog(_lps)?\(/ && !/^void / && !w { w = NR } \
	     p && /^}/ { exit } \
	     END { exit !(u && w && u < w) }' $(HAL)/hal_dm.c || \
		{ echo "dig_extract.h: rtw_phydm_watchdog() does not set the beacon loss count before the phydm watchdogs"; exit 1; }
	awk '/^void phydm_dig_set_bcn_loss_th\(/ || /^u8 phydm_get_new_igi\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' \
		$(PHYDM)/phydm_dig.c > $@
	awk '/^static void rtw_phydm_dig_bcn_loss_update\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' \
		$(HAL)/hal_dm.c >> $@
	@grep -q '^u8 phydm_get_new_igi' $@ && grep -q '^void phydm_dig_set_bcn_loss_th' $@ && \
	 grep -q '^static void rtw_phydm_dig_bcn_loss_update' $@ || { echo "dig_extract.h: markers not found"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) dig_extract.h *.dSYM mutant.tmp
