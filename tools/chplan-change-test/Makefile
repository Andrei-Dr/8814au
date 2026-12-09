# SPDX-License-Identifier: GPL-2.0
#
# A change of the channel plan: the wiphy's channel flags are written under
# RTNL, each channel once; the channel set is replaced in one step under its
# lock; a scan follows the plan in force from its next step on. The rules are
# in ../../include/rtw_chplan_rules.h, which this compiles as the module does;
# the places that must use them, and every function that names the channel
# set, are held by audit.sh.
#
#   make check          the rules over every case and over sessions of an
#                       unload and a suspend, under ASan and UBSan; the audit
#                       of the source; the audit's negative tests
#   make mutants        break a rule one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := chplan_change_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)
	sh ./audit.sh
	sh ./audit.sh --selftest

$(OUT): main.c $(INC)/rtw_chplan_rules.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp audit.tmp scan.tmp fence.tmp mk.tmp mkall.tmp
