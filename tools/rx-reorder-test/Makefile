# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a frame does at the reorder window of a block ack
# session, and the audit of the driver code that calls the rule. It compiles
# the header the module itself is built from (../../include/rtw_rx_reorder.h),
# not a copy.
#
#   make check          every start, number and state of the window against a
#                       model, and the sequences the rule exists for; ASan and
#                       UBSan. Then the bound of what forged and copied
#                       frames cost a window and what real links lose (bound.c
#                       says the cases and the bounds). Then the audit of
#                       core/rtw_recv.c (audit.sh says what it requires and
#                       why) and its negative tests
#   make mutants        remove each rule from a scratch copy of the header in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := rx_reorder_test
BOUND := rx_reorder_bound

.PHONY: check mutants clean

check: $(OUT) $(BOUND)
	./$(OUT)
	./$(BOUND)
	sh ./audit.sh
	sh ./audit.sh --selftest

$(OUT): main.c $(INC)/rtw_rx_reorder.h
	$(CC) $(CFLAGS) -o $@ main.c

$(BOUND): bound.c $(INC)/rtw_rx_reorder.h $(INC)/rtw_rx_bar.h
	$(CC) $(CFLAGS) -o $@ bound.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(BOUND) *.dSYM mutant.tmp
