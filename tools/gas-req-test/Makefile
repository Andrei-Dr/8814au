# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the decision whether a received GAS initial request
# holds off scans. They compile the header the module itself is built from
# (../../include), not a copy.
#
#   make check          every combination of the states, under ASan and UBSan
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := gas_req_test

.PHONY: check clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_gas_req.h $(INC)/rtw_p2p_answer.h
	$(CC) $(CFLAGS) -o $@ main.c

clean:
	rm -rf $(OUT) *.dSYM
