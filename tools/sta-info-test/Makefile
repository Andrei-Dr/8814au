# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of what the driver reports about a station's transmit
# side. They compile the headers the module itself is built from
# (../../include), not copies.
#
#   make check          fixed cases, the rate decoder over every input, the others
#                       over each input's range or against a model; ASan and UBSan
#   make mutants        remove each guard from a scratch copy of the headers in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := sta_info_test
HDRS := $(wildcard $(INC)/rtw_zero_keep.h $(INC)/rtw_tx_rate_info.h $(INC)/rtw_txrpt_req.h $(INC)/rtw_chain_signal.h $(INC)/rtw_sta_session.h $(INC)/rtw_rx_bar.h)

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(HDRS)
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
