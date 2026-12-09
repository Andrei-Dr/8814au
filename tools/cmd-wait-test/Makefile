# SPDX-License-Identifier: GPL-2.0
#
# A caller that waits for a queued command: the command runs once, before the
# caller returns, or never; a late one still in the queue is taken back and
# let go like one the command thread never ran. The rule is in
# ../../include/rtw_cmd_rules.h, which this compiles as the module does; every
# waiting caller, the wait itself (rtw_cmd_wait()) and what the thread does
# with a command it never runs are held by audit.sh.
#
#   make check          the rule over every case and the wait over every
#                       interleaving, under ASan and UBSan; the audit of the
#                       source; the audit's negative tests
#   make mutants        break the rule one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := cmd_wait_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)
	sh ./audit.sh
	sh ./audit.sh --selftest

$(OUT): main.c $(INC)/rtw_cmd_rules.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp audit.tmp
