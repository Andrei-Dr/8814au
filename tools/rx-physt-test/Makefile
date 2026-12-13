# SPDX-License-Identifier: GPL-2.0
#
# Whether a received PPDU's PHY status is worked out: past a few dozen data
# PPDUs a tenth of a second a station keeps one in four, except while a
# monitor vif beside it takes a copy of each frame. The rule is in
# ../../include/rtw_rx_physt.h, which this compiles as the module does; the
# place that must use it is held by ../source-rules-test/rx.rules.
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
OUT := rx_physt_test

.PHONY: check alone mutants clean

check: alone $(OUT)
	./$(OUT)

# the header needs nothing its user did not include: compiled first, alone
alone:
	printf '#include "rtw_rx_physt.h"\n' | $(CC) $(CFLAGS) -fsyntax-only -x c -

$(OUT): main.c $(INC)/rtw_rx_physt.h $(INC)/rtw_mon_sniff.h $(INC)/rtw_rx_frame.h $(HOST)/rxparse_host.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
