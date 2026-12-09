# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the PMKSA cache: the entry a PMKID goes to, the entry a
# new BSSID takes (a free one first; only a full cache gives up the entry
# stored longest ago), removal and flush. It compiles the header the module
# itself is built from (../../include/rtw_pmksa.h), not a copy.
#
#   make check          fixed cases and random stores and removals against a model; ASan and UBSan
#   make mutants        remove each rule from a scratch copy of the header in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := pmksa_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_pmksa.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
