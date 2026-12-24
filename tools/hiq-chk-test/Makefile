# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the policy of the AP's high-queue looks after a group
# release (rtw_chk_hi_queue_hdl()): one chain at a time, no end but an
# empty queue, a wait ahead of each next look. It compiles the header the
# module itself is built from (../../include), not a copy; the places that
# must use it are held by tools/source-rules-test (hiq-chk.rules).
#
#   make check          the policy over its cases, under ASan and UBSan
#   make mutants        break the policy one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := hiq_chk_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_hiq_chk.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
