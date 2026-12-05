# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the beacon count below which the gain control takes the
# link for one that is losing beacons. It compiles the header the module
# itself is built from (../../include), not a copy.
#
#   make check          fixed cases, then every interval and share, under ASan and UBSan
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := dig_bcn_test

.PHONY: check clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_dig_bcn.h
	$(CC) $(CFLAGS) -o $@ main.c

clean:
	rm -rf $(OUT) *.dSYM
