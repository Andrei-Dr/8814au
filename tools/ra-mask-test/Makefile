# SPDX-License-Identifier: GPL-2.0
#
# User-space test of a user's transmit rate mask (nl80211
# NL80211_CMD_SET_TX_BITRATE_MASK): the request in the layout of the
# firmware's rate mask (legacy rates by the band's own bitrates, HT MCS, VHT
# rates per stream, the guard interval), what it leaves of a peer's mask, the
# requests refused, and the cut by signal level that may not empty a mask the
# user asked for. It compiles the header the module itself is built from
# (../../include/rtw_ra_mask.h), not a copy.
#
#   make check          the layout, the refusals, the mask applied to peers of
#                       each kind and band, a cleared mask, the guard
#                       interval and the guard on the cut by level; ASan and
#                       UBSan
#   make mutants        change each rule in a scratch copy of the header in
#                       turn; every such copy must fail
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := ra_mask_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_ra_mask.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
