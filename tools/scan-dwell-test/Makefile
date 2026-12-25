# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the dwell per channel a cfg80211 scan request names, as
# the survey takes it (include/rtw_scan_dwell.h). It compiles the header the
# module itself is built from (../../include), not a copy.
#
#   make check          fixed cases and every u16 dwell against a model,
#                       under ASan and UBSan
#   make mutants        break the header one way at a time in a scratch
#                       copy; every such build must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := scan_dwell_test
HDRS := $(INC)/rtw_scan_dwell.h

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(HDRS)
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
