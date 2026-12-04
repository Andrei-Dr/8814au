# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the station link liveness decisions. They compile the
# header the module itself is built from (../../include), not a copy.
#
#   make check          fixed cases + ITERS random rounds, under ASan and UBSan
#
CC ?= cc
ITERS ?= 20000
SEED ?= 0
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := sta_liveness_test

.PHONY: check clean

check: $(OUT)
	./$(OUT) $(ITERS) $(SEED)

$(OUT): main.c $(INC)/rtw_sta_liveness.h
	$(CC) $(CFLAGS) -o $@ main.c

clean:
	rm -rf $(OUT) *.dSYM
