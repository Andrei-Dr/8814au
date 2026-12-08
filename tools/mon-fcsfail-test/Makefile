# SPDX-License-Identifier: GPL-2.0
#
# Frames with an FCS error in monitor mode go only to an interface that asked
# for them (iw dev <if> set monitor fcsfail). The rules are in
# ../../include/rtw_mon_flags.h, which this compiles as the module does; the
# places that must use them are held by audit.sh.
#
#   make check          the rules over every input, under ASan and UBSan; the
#                       audit of the source; the audit's negative tests
#   make mutants        break the rules one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := mon_fcsfail_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)
	sh ./audit.sh
	sh ./audit.sh --selftest

$(OUT): main.c $(INC)/rtw_mon_flags.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
