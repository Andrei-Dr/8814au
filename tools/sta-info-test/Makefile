# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of what the driver reports about a station's transmit
# side. They compile the headers the module itself is built from
# (../../include), not copies.
#
#   make check          fixed cases, the rate decoder over every input, the others
#                       over each input's range or against a model; ASan and UBSan;
#                       and the steps of phydm's dB table, read from its source
#   make mutants        remove each guard from a scratch copy of the headers in
#                       turn; every such build must fail the tests
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := sta_info_test
HDRS := $(wildcard $(INC)/rtw_zero_keep.h $(INC)/rtw_tx_rate_info.h $(INC)/rtw_txrpt_req.h $(INC)/rtw_chain_signal.h $(INC)/rtw_sta_session.h $(INC)/rtw_rx_bar.h $(INC)/rtw_sta_flags.h $(INC)/rtw_sta_nss.h $(INC)/cmn_info/rtw_sta_info.h)

HAL ?= ../../hal

.PHONY: check dbtable mutants clean

check: dbtable $(OUT)
	./$(OUT)

# phydm's dB table: every entry one step above the last (db_table.awk says why)
dbtable:
	awk -f db_table.awk $(HAL)/phydm/phydm_math_lib.c

$(OUT): main.c $(HDRS)
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
