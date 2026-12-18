# SPDX-License-Identifier: GPL-2.0
#
# User-space model check of the RX walk hold: the steps of
# usb_rx_walk_hold(), usb_rx_walk_release(), usb_rx_walk_end(), the RX
# tasklet and the NAPI poll, read out of os_dep/linux/usb_ops_linux.c
# (extract.awk, comments cut out first), run by holders and walkers in every
# interleaving, with stores that reach memory late (model.c says what must
# hold).
#
#   make check          extract the steps, build the model under ASan and
#                       UBSan, run every scenario
#   make mutants        break the source one way at a time in a scratch
#                       copy; every one must fail
#
CC ?= cc
OSDEP ?= ../../os_dep/linux
STRIP ?= ../strip-comments.awk

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O2 -g -fno-omit-frame-pointer $(WARN) $(SAN)
OUT := rx_walk_model

all: check

$(OUT): model.c
	$(CC) $(CFLAGS) -o $@ model.c

steps.txt: $(OSDEP)/usb_ops_linux.c extract.awk $(STRIP)
	awk -f $(STRIP) $(OSDEP)/usb_ops_linux.c | awk -f extract.awk > $@.tmp && mv $@.tmp $@

check: $(OUT) steps.txt
	./$(OUT) steps.txt

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OUT).dSYM steps.txt steps.txt.tmp mutant.*

.PHONY: all check mutants clean
