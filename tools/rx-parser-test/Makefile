# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the driver's RX parser. They compile the parser headers
# the module itself is built from (../../include), not copies.
#
#   make check          fixed cases + ITERS random rounds, under ASan and UBSan
#   make mutants        remove each guard from a scratch copy of the parser in
#                       turn; every such build must fail the tests
#   make fuzz           coverage-guided fuzzing (clang libFuzzer), FUZZ_SECS long
#
CC ?= cc
ITERS ?= 200000
SEED ?= 0
FUZZ_SECS ?= 60
PARSER_INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-missing-field-initializers
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(PARSER_INC)

SRCS := test_agg.c test_hdr.c test_c2h.c
HDRS := t.h rxparse_host.h $(PARSER_INC)/rtl8814a_rxparse.h $(PARSER_INC)/rtw_rx_frame.h
OUT ?= rxparse_test

.PHONY: check mutants fuzz clean

check: $(OUT)
	./$(OUT) $(ITERS) $(SEED)

$(OUT): main.c $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ main.c $(SRCS)

mutants:
	sh ./mutants.sh

rxparse_fuzz: fuzz.c $(SRCS) $(HDRS)
	clang $(CFLAGS) -fsanitize=fuzzer -o $@ fuzz.c $(SRCS)

fuzz: rxparse_fuzz
	./rxparse_fuzz -max_len=4096 -max_total_time=$(FUZZ_SECS)

clean:
	rm -rf rxparse_test rxparse_fuzz *.dSYM mutant.tmp
