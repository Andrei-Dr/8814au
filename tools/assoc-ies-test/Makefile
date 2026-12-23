# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a station reports of the association request and
# response it keeps (../../include/rtw_assoc_ies.h, the header the module
# itself is built from, not a copy): the elements behind the header and the
# fixed fields, and nothing when the stored frame is missing or shorter than
# those.
#
#   make check          the cases, under ASan and UBSan
#   make mutants        proof that the test can fail: every change mutants.sh
#                       makes to the header must fail the run
#
# The places that use the header are kernel-only; tools/source-rules-test
# holds them (assoc-frames.rules).
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := assoc_ies_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_assoc_ies.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
