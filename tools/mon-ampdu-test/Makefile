# SPDX-License-Identifier: GPL-2.0
#
# In monitor mode only the first MPDU of a PPDU comes with a PHY status. Which
# other frames get its bandwidth and signal is the rule of
# ../../include/rtw_mon_ampdu.h, which this compiles as the module does; the
# place that must use it is held by audit.sh.
#
#   make check          the rule case by case and against the code it
#                       replaced, under ASan and UBSan; the audit of the
#                       source; the audit's negative tests; the header
#                       compiled on its own
#   make mutants        break the rule one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include
HOST ?= ../rx-parser-test

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC) -iquote $(HOST)
OUT := mon_ampdu_test

.PHONY: check alone mutants clean

check: alone $(OUT)
	./$(OUT)
	sh ./audit.sh
	sh ./audit.sh --selftest

# the header needs nothing its user did not include: compiled first, alone
alone:
	printf '#include "rtw_mon_ampdu.h"\n' | $(CC) $(CFLAGS) -fsyntax-only -x c -

$(OUT): main.c $(INC)/rtw_mon_ampdu.h $(HOST)/rxparse_host.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
