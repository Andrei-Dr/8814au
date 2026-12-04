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
#   make vectors        regenerate ccmp_vectors.h (the known answers of the CCMP
#                       test) from OpenSSL; needs python3 with "cryptography"
#
CC ?= cc
ITERS ?= 200000
SEED ?= 0
FUZZ_SECS ?= 60
PARSER_INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-missing-field-initializers
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(PARSER_INC) -idirafter $(PARSER_INC)

SRCS := test_agg.c test_desc.c test_hdr.c test_c2h.c test_rtap.c test_ccmp.c test_pn.c test_msdu.c test_ie.c
HDRS := t.h rxparse_host.h $(PARSER_INC)/rtl8814a_rxparse.h $(PARSER_INC)/rtw_rx_frame.h $(PARSER_INC)/rtw_rx_radiotap.h $(PARSER_INC)/rtw_rx_pn.h $(PARSER_INC)/rtw_rx_msdu.h $(PARSER_INC)/rtw_rx_ie.h $(PARSER_INC)/rtl8814a_recv.h
OUT ?= rxparse_test

.PHONY: check mutants fuzz pcap corpus vectors clean

check: $(OUT)
	./$(OUT) $(ITERS) $(SEED)

$(OUT): main.c $(SRCS) $(HDRS) ccmp_extract.h ccmp_vectors.h
	$(CC) $(CFLAGS) -o $@ main.c $(SRCS)

# The software CCMP code of the driver, cut out of its source file: the AES
# helpers with aes_cipher, and aes_decipher. What lies between them and around
# them needs the whole driver.
ccmp_extract.h: $(CORE)/rtw_security.c
	awk '/^#define MAX_MSG_SIZE/ { p = 1 } /^u32\trtw_aes_encrypt\(/ { p = 0 } \
	     /^static sint aes_decipher\(/ { p = 1 } /^u32\trtw_aes_decrypt\(/ { p = 0 } p' $< > $@
	@grep -q '^static sint aes_decipher' $@ && grep -q '^static sint aes_cipher' $@ || { echo "ccmp_extract.h: markers not found in $<"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

rxparse_fuzz: fuzz.c $(SRCS) $(HDRS) ccmp_extract.h ccmp_vectors.h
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

vectors:
	python3 ccmp_vectors.py > ccmp_vectors.h.tmp && mv ccmp_vectors.h.tmp ccmp_vectors.h

clean:
	rm -rf rxparse_test rxparse_fuzz radiotap.pcap corpus ccmp_extract.h *.dSYM mutant.tmp
