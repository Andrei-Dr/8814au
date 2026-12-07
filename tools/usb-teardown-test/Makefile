# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the decision "is this USB teardown ours". It compiles
# the header the module itself is built from (../../include), not a copy.
#
#   make check          the table of the header, every input combination
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := usb_teardown_test

.PHONY: check clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_usb_teardown.h
	$(CC) $(CFLAGS) -o $@ main.c

clean:
	rm -rf $(OUT) *.dSYM
