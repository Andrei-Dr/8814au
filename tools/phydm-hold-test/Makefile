# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what a write to the module parameter rtw_phydm_hold means
# and what a read of it prints: the grammar (`none`, or NAME=VALUE and
# NAME=auto joined by commas), a write taken whole or not at all, a write that
# changes only the subsystems it names, the values a register field holds, and
# the line a read prints. It compiles the header the module itself is built
# from (../../include/rtw_phydm_hold.h), not a copy.
#
#   make check          the refused writes, the allowed ones, the merge and the
#                       release, every value of every subsystem, random writes
#                       against a second reading of the grammar, the printed
#                       line written back, and the whole corpus against the
#                       grammar define RTW_PHYDM_HOLD_PATTERN (the regex the
#                       API manifest carries); ASan and UBSan
#   make mutants        change each rule in a scratch copy of the header in
#                       turn; every such copy must fail
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := phydm_hold_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c corpus.h $(INC)/rtw_phydm_hold.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
