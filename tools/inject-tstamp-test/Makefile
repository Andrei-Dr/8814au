# SPDX-License-Identifier: GPL-2.0
#
# Host tests of include/rtw_inject_tstamp.h, the software transmit stamps of
# injected frames, with the kernel's socket buffers stood in for (shim.h).
#
#   make check     build with the sanitizers and run (ITERS, SEED)
#   make mutants   the proof that the tests can fail (mutants.sh)

ROOT ?= ../..
INC ?= $(ROOT)/include
ITERS ?= 20000
SEED ?= 0
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS = -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := inject_tstamp_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT) $(ITERS) $(SEED)

$(OUT): main.c shim.h $(INC)/rtw_inject_tstamp.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.*
