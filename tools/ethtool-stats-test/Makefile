# SPDX-License-Identifier: GPL-2.0
#
# ethtool -S comes from one table, ../../include/rtw_ethtool_stats.h: the
# names, their order, what each statistic is and the expression that reads
# it. This compiles the table as the module does, for each of the eight
# builds its three options can make; the places that must be expansions of
# it, and the form tools read it in, are held by audit.sh.
#
#   make check          the table's rules in every build, under ASan and
#                       UBSan; the audit of the source; the audit's negative
#                       tests
#   make mutants        break the table one way at a time in a scratch copy;
#                       every one must fail the build or the test
#   make dump O=<0..7>  the rows of one build: name, kind, scope, unit,
#                       domain, value (bit 0 CONFIG_RTW_RX_URB_RECOVERY,
#                       bit 1 CONFIG_PROC_DEBUG, bit 2 CONFIG_RTW_RX_AGG_ADAPTIVE)
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := ethtool_stats_test
OPTIONS := 0 1 2 3 4 5 6 7
O ?= 7

.PHONY: check mutants dump clean

check: $(OPTIONS:%=$(OUT).%)
	@set -e; for o in $(OPTIONS); do ./$(OUT).$$o; done
	sh ./audit.sh
	sh ./audit.sh --selftest

$(OUT).%: main.c $(INC)/rtw_ethtool_stats.h
	$(CC) $(CFLAGS) -DTEST_OPTIONS=$* -o $@ main.c

dump: $(OUT).$(O)
	@./$(OUT).$(O) --dump

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT).[0-7] *.dSYM mutant.tmp audit.tmp
