# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule that turns a TX power request (automatic, a
# limit in dBm, a fixed power in dBm) into the index offset of a rate. It
# compiles the header the module itself is built from
# (../../include/rtw_txpwr_user.h), not a copy.
#
#   make check          fixed cases and every request against a model; ASan and UBSan
#   make mutants        change each rule in a scratch copy of the header in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := txpwr_user_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_txpwr_user.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
