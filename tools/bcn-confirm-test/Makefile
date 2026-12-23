# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule that holds a channel switch announced by a
# frame nobody with a key stands behind (a beacon of the joined network, or
# an action frame on a link without management frame protection) pending
# until one full beacon interval has passed and no further beacon of the AP
# is due before it, and cancels it on a beacon without it. It compiles the
# header the module itself is built from (../../include/rtw_bcn_confirm.h),
# not a copy. Where the driver feeds it is held by source rules
# (../source-rules-test/beacon-link.rules).
#
#   make check          fixed cases and random histories against a model;
#                       ASan and UBSan
#   make mutants        change each rule in a scratch copy of the header in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := bcn_confirm_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_bcn_confirm.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
