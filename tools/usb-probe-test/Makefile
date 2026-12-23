# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the decision "does the chip code serve the endpoints
# this device declares". It compiles the header the module itself is built
# from (../../include), not a copy.
#
#   make check          the endpoint lists, then every input combination
#   make mutants        each broken copy of the header must fail the test
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := usb_probe_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_usb_ep_layout.h
	$(CC) $(CFLAGS) -o $@ main.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM
