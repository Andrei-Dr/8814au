# SPDX-License-Identifier: GPL-2.0
#
# User-space test of what cfg80211's set_wiphy_params may ask of the driver
# (`iw phy <phy> set retry|rts|frag|distance`): the retry limits the 6-bit
# fields hold, the RTS threshold kept for the transmit path and shown in the
# wiphy, the fragmentation threshold the driver can honor, the changes it
# refuses (a request is taken whole or not at all), and the retry limit in
# force. It compiles the header the module itself is built from
# (../../include/rtw_wiphy_params.h), not a copy.
#
#   make check          every retry limit, the RTS and fragmentation
#                       thresholds at their edges, the refused changes and
#                       the limit in force; ASan and UBSan
#   make mutants        change each rule in a scratch copy of the header in
#                       turn; every such copy must fail
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := wiphy_params_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_wiphy_params.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
