# SPDX-License-Identifier: GPL-2.0
#
# User-space test of when the driver answers a received frame with a frame of
# its own: the deauthentication sent for a data frame from a peer the
# interface has no association with. It compiles the driver's own functions,
# taken out of the sources (extract.h), not copies.
#
#   make check          every place that answers, on the operating channel,
#                       while a scan has the radio and without a link; the
#                       limit per interface; the hold on the data queues
#                       against a model, for every input. ASan and UBSan
#   make mutants        remove each test from a scratch copy of the sources in
#                       turn; every such build must fail the tests
#
CC ?= cc
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer -Wall -Werror $(SAN)
OUT := rx_answer_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h extract.h
	$(CC) $(CFLAGS) -o $@ main.c

extract.h: $(CORE)/rtw_xmit.c $(CORE)/rtw_recv.c Makefile
	awk '/^static bool rtw_xmit_radio_held\(/ || /^bool rtw_xmit_ac_blocked\(/ || /^bool rtw_rx_may_answer\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_xmit.c > $@
	awk '/^static void recv_answer_class3\(/ || /^sint ap2sta_data_frame\($$/ || /^sint sta2ap_data_frame\($$/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_recv.c >> $@
	@for f in 'static bool rtw_xmit_radio_held\(' 'bool rtw_xmit_ac_blocked\(' 'bool rtw_rx_may_answer\(' \
		'static void recv_answer_class3\(' 'sint ap2sta_data_frame\(' 'sint sta2ap_data_frame\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract.h: '$$f' not found once in the sources"; rm -f $@; exit 1; }; done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h *.dSYM mutant.tmp
