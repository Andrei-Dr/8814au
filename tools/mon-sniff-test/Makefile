# SPDX-License-Identifier: GPL-2.0
#
# A monitor vif beside a station receives: the receive filter is opened for
# it, and the station's own filter is applied in software, so that the
# station gets exactly what the MAC handed it without the vif. The rules are
# in ../../include/rtw_mon_sniff.h, which this compiles as the module does;
# the places that must use them are held by ../source-rules-test/rx.rules.
#
#   make check          the rules over their inputs, under ASan and UBSan
#                       (every frame in a buffer of exactly its length); the
#                       header compiled on its own
#   make mutants        break the rules one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include
HOST ?= ../rx-parser-test

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC) -iquote $(HOST)
OUT := mon_sniff_test

.PHONY: check alone mutants clean

check: alone $(OUT)
	./$(OUT)

# the header needs nothing its user did not include: compiled first, alone
alone:
	printf '#include "rtw_mon_sniff.h"\n' | $(CC) $(CFLAGS) -fsyntax-only -x c -

$(OUT): main.c $(INC)/rtw_mon_sniff.h $(INC)/rtw_rx_frame.h $(HOST)/rxparse_host.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
