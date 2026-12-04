# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the driver's RX parser. They compile the parser headers
# the module itself is built from (../../include), not copies.
#
#   make check          fixed cases + ITERS random rounds, under ASan and UBSan
#   make mutants        remove each guard from a scratch copy of the parser in
#                       turn; every such build must fail the tests
#   make fuzz           coverage-guided fuzzing (clang libFuzzer), FUZZ_SECS long
#   make pcap           write every radiotap header the builder can emit to
#                       radiotap.pcap and let tshark look for malformed ones
#   make corpus         write transfers and their expected outcome to corpus/,
#                       for the rx_selftest proc node of a debug build
#
CC ?= cc
ITERS ?= 200000
SEED ?= 0
FUZZ_SECS ?= 60
PARSER_INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-missing-field-initializers
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(PARSER_INC) -idirafter $(PARSER_INC)

SRCS := test_agg.c test_desc.c test_hdr.c test_c2h.c test_rtap.c
HDRS := t.h rxparse_host.h $(PARSER_INC)/rtl8814a_rxparse.h $(PARSER_INC)/rtw_rx_frame.h $(PARSER_INC)/rtw_rx_radiotap.h $(PARSER_INC)/rtl8814a_recv.h
OUT ?= rxparse_test

.PHONY: check mutants fuzz pcap corpus clean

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

pcap: $(OUT)
	./$(OUT) 0 0 radiotap.pcap
	@n=$$(tshark -r radiotap.pcap 2>/dev/null | wc -l); \
	 m=$$(tshark -r radiotap.pcap -Y '_ws.malformed || _ws.expert.severity == "Error"' 2>/dev/null | wc -l); \
	 echo "tshark: $$n frames, $$m malformed"; [ "$$n" -gt 0 ] && [ "$$m" -eq 0 ]

corpus: $(OUT)
	rm -rf corpus && mkdir corpus
	./$(OUT) corpus corpus $(SEED)

clean:
	rm -rf rxparse_test rxparse_fuzz radiotap.pcap corpus *.dSYM mutant.tmp
