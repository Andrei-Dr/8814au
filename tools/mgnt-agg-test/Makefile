# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the layout of injected frames that share a bus transfer,
# of the bound on their backlog, and of the rules by which a transfer that
# collects frames is opened, kept and sent.
# They compile the header the module itself is built from (../../include), not
# a copy.
#
#   make check          fixed cases, ITERS random transfers and ITERS / 20 runs of
#                       the driver model, under ASan and UBSan
#   make mutants        proof that the tests can fail: every change mutants.sh
#                       makes to the header must fail the run
#
CC ?= cc
ITERS ?= 20000
SEED ?= 0
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := mgnt_agg_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT) $(ITERS) $(SEED)

$(OUT): main.c $(INC)/rtw_mgnt_agg.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
