# SPDX-License-Identifier: GPL-2.0
#
# The quality values of a monitor frame: the signal-to-noise ratio of each
# receive path, the error vector magnitude of each stream and the frequency
# offset, which the chip reports with a PHY status and a capture gets where
# the user asked (rtw_mon_phy_quality). ../../include/rtw_rx_quality.h reads
# them out of the PHY status and ../../include/rtw_rx_radiotap.h puts them in
# a vendor namespace of the radiotap header; this compiles both as the module
# does. The places that must use them are held by
# ../source-rules-test/rx-quality.rules.
#
#   make check          the values over every rate code and set of paths, the
#                       header with and without them over its inputs, under
#                       ASan and UBSan; the headers compiled on their own
#   make mutants        break the headers one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include
HOST ?= ../rx-parser-test

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC) -iquote $(HOST)
OUT := rx_quality_test

.PHONY: check alone mutants clean

check: alone $(OUT)
	./$(OUT)

# a header needs nothing its user did not include: compiled first, alone
alone:
	printf '#include "rtw_rx_quality.h"\n' | $(CC) $(CFLAGS) -fsyntax-only -x c -
	printf '#include "rtw_rx_radiotap.h"\n' | $(CC) $(CFLAGS) -fsyntax-only -x c -

$(OUT): main.c $(INC)/rtw_rx_quality.h $(INC)/rtw_rx_radiotap.h $(HOST)/rxparse_host.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
