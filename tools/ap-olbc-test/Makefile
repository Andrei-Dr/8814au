# SPDX-License-Identifier: GPL-2.0
#
# User-space test of how long a legacy BSS seen in a scan keeps an AP's BSS
# from 40 MHz: the newest sighting, its hold and its release, on a clock the
# test drives, the wrap of the clock included. It compiles the header the
# module itself is built from (../../include/rtw_ap_olbc.h), not a copy; the
# places in the driver that call it are held by
# tools/source-rules-test/ap-olbc.rules.
#
#   make check          the cases, with ASan and UBSan
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := ap_olbc_test

.PHONY: check clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_ap_olbc.h
	$(CC) $(CFLAGS) -o $@ main.c

clean:
	rm -rf $(OUT) *.dSYM mutant.*
