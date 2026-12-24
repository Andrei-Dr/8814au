# SPDX-License-Identifier: GPL-2.0
#
# The host time of a monitor frame, taken when its USB transfer completes:
# which transfers are dated, and the gaps between their completions that
# bound how far a stamp can be from the air. The rule is in
# ../../include/rtw_rx_stamp.h, which this compiles as the module does; the
# places that must use it are held by ../source-rules-test/rx-stamp.rules.
#
#   make check          the rule over its inputs, under ASan and UBSan; the
#                       header compiled on its own
#   make mutants        break the rule one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include
HOST ?= ../rx-parser-test

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC) -iquote $(HOST)
OUT := rx_stamp_test

.PHONY: check alone mutants clean

check: alone $(OUT)
	./$(OUT)

# the header needs nothing its user did not include: compiled first, alone
alone:
	printf '#include "rtw_rx_stamp.h"\n' | $(CC) $(CFLAGS) -fsyntax-only -x c -

$(OUT): main.c $(INC)/rtw_rx_stamp.h $(HOST)/rxparse_host.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
