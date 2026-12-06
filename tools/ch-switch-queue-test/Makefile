# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the queue that holds channel switch events until a work
# item can hand them to cfg80211 under the lock it asserts. They compile the
# header the module itself is built from (../../include), not a copy.
#
#   make check          fixed cases + ITERS random operations against a model,
#                       under ASan and UBSan
#
CC ?= cc
ITERS ?= 200000
SEED ?= 0
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := ch_switch_queue_test

.PHONY: check clean

check: $(OUT)
	./$(OUT) $(ITERS) $(SEED)

$(OUT): main.c $(INC)/rtw_ch_switch_queue.h
	$(CC) $(CFLAGS) -o $@ main.c

clean:
	rm -rf $(OUT) *.dSYM
