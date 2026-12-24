# SPDX-License-Identifier: GPL-2.0
#
# The firmware's rate-adaptation reports as running totals (ethtool -S
# ra_*): the reason of each report, its streams and width, and the last
# packet error ratio. The rules are in ../../include/rtw_ra_rpt.h, which this
# compiles as the module does; the places that must use them are held by
# tools/source-rules-test (ra-rpt.rules).
#
#   make check          the rules over their cases, under ASan and UBSan
#   make mutants        break the rules one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := ra_report_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_ra_rpt.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
