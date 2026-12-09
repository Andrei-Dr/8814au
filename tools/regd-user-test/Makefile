# SPDX-License-Identifier: GPL-2.0
#
# A regulatory hint of the user (iw reg set, the country= of a supplicant)
# selects the adapter's channel plan. The rule is in
# ../../include/rtw_regd_user.h, which this compiles as the module does; the
# place that must use it, without waiting for the command thread under RTNL,
# is held by audit.sh.
#
#   make check          the rules over every kind of request and state, under ASan and
#                       UBSan; the audit of the source; the audit's negative
#                       tests
#   make mutants        break the rule one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := regd_user_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)
	sh ./audit.sh
	sh ./audit.sh --selftest

$(OUT): main.c $(INC)/rtw_regd_user.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp audit.tmp
