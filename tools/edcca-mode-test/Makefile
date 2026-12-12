# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule by which rtw_adaptivity_en picks the EDCCA mode
# in force: 0 normal, 1 ETSI adaptivity, 2 auto (ETSI adaptivity while the
# channel plan in force is ETSI, normal otherwise), any other value normal.
# It compiles the header the module itself is built from
# (../../include/rtw_edcca_mode.h), not a copy.
#
#   make check          every setting and plan pair against a model, the
#                       table of the pairs the driver names, and the plan
#                       value the header fixes against the enum the driver
#                       is built from; ASan and UBSan
#   make mutants        change each rule in a scratch copy of the header, and
#                       the enum in a scratch copy of rtw_rf.h, in turn; every
#                       such copy must fail
#
CC ?= cc
INC ?= ../../include
REGD ?= $(INC)/rtw_rf.h

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := edcca_mode_test

.PHONY: check wiring mutants clean

check: wiring $(OUT)
	./$(OUT)

# The header fixes the plan regulation auto compares against, for want of a
# driver include; the driver builds against the enum in include/rtw_rf.h. The
# two must say the same, or auto follows a plan that no plan table names.
wiring: $(REGD)
	@awk '/TXPWR_LMT_ETSI = 3,/{ ok = 1 } END { exit !ok }' $(REGD) || \
		{ echo "wiring: TXPWR_LMT_ETSI in $(REGD) is no longer 3 (include/rtw_edcca_mode.h fixes it)"; exit 1; }

$(OUT): main.c $(INC)/rtw_edcca_mode.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
