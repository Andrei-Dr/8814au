# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the time a scan result carries to cfg80211: when the
# BSS was last heard, not when the scan that reports it ended. It compiles
# the header the module itself is built from (../../include), not a copy.
#
#   make check          the conversions of the header, their edges included,
#                       under ASan and UBSan
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the header, and require "make check" to fail
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := bss_heard_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_bss_heard.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
