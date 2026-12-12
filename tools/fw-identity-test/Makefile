# SPDX-License-Identifier: GPL-2.0
#
# ethtool -i shows the version of the firmware the chip runs (drvinfo
# fw_version), and nothing while it runs none. The rule is in
# ../../include/rtw_fw_identity.h, which this compiles as the module does;
# the place that must use it is held by tools/source-rules-test
# (fw-identity.rules).
#
#   make check          the rule over its cases, under ASan and UBSan
#   make mutants        break the rule one way at a time in a scratch copy;
#                       every one must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := fw_identity_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_fw_identity.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
