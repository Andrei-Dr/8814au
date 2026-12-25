# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the decision "what does this bulk-out completion's
# status say about the device" (usb_write_port_complete()). It compiles the
# header the module itself is built from (../../include), not a copy; the
# place that must use it is held by tools/source-rules-test
# (teardown-tx.rules).
#
#   make check          every status against its class, under ASan and UBSan
#   make mutants        break the table one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := usb_tx_status_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_usb_tx_status.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
