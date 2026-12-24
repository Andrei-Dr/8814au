# SPDX-License-Identifier: GPL-2.0
#
# The MAC's receive counters (REG_RXERR_RPT) as running totals: the
# selection of each counter and the totals that stay right across the
# counters' wraps. The rules are in ../../include/rtw_mac_rxcnt.h, which this
# compiles as the module does, over the register fields of
# ../../include/hal_com_reg.h; the places that must use them are held by
# tools/source-rules-test (mac-rxcnt.rules).
#
#   make check          the rules over their cases, under ASan and UBSan
#   make mutants        break the rules one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := mac_rxcnt_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_mac_rxcnt.h $(INC)/hal_com_reg.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
