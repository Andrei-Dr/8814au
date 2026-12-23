# SPDX-License-Identifier: GPL-2.0
#
# User-space test of when the driver answers a received frame with a frame of
# its own: the deauthentication sent for a data frame from a peer the
# interface has no association with; and of when a frame of its own that
# belongs to the link may go out: whether the radio is on the interface's
# operating channel, and the SA Query procedure's retry timer, which waits
# while transmission is not handed back to that channel (rtw_rx_may_answer()),
# also in the channel's own turn of a scan. It compiles the driver's own functions, taken out of the
# sources (extract.h), not copies.
#
#   make check          every place that answers, on the operating channel,
#                       while a scan has the radio and without a link; the
#                       limit per interface; the hold on the data queues
#                       and the operating channel's test against a model,
#                       for every input; the SA Query procedure on the
#                       channel, away from it, woken at the return, and
#                       abandoned when held away past its bound.
#                       ASan and UBSan
#   make mutants        remove each test from a scratch copy of the sources in
#                       turn; every such build must fail the tests
#
CC ?= cc
CORE ?= ../../core
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer -Wall -Werror $(SAN) -iquote $(INC)
OUT := rx_answer_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h extract.h $(INC)/rtw_pmf.h
	$(CC) $(CFLAGS) -o $@ main.c

extract.h: $(CORE)/rtw_xmit.c $(CORE)/rtw_recv.c $(CORE)/rtw_mlme_ext.c Makefile
	awk '/^static bool rtw_xmit_radio_held\(/ || /^bool rtw_radio_on_oper_ch\(/ || /^bool rtw_xmit_ac_blocked\(/ || /^bool rtw_rx_may_answer\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_xmit.c > $@
	awk '/^void rtw_rx_answer_deauth\(/ || /^static void recv_answer_class3\(/ || /^sint ap2sta_data_frame\($$/ || /^sint sta2ap_data_frame\($$/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_recv.c >> $@
	awk '/^static u32 rtw_sa_query_wait_ms\(/ || /^static u32 rtw_sa_query_arm_ms\(/ || /^static int rtw_sa_query_owed\(/ || /^int rtw_sa_query_release\(/ || /^static bool rtw_sa_query_waits\(/ || /^void sa_query_timer_hdl\(/ || /^void rtw_sa_query_start\(/ || /^void rtw_sa_query_wake\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $(CORE)/rtw_mlme_ext.c >> $@
	@for f in 'static bool rtw_xmit_radio_held\(' 'bool rtw_radio_on_oper_ch\(' 'bool rtw_xmit_ac_blocked\(' 'bool rtw_rx_may_answer\(' \
		'void rtw_rx_answer_deauth\(' 'static void recv_answer_class3\(' 'sint ap2sta_data_frame\(' 'sint sta2ap_data_frame\(' \
		'static u32 rtw_sa_query_wait_ms\(' 'static u32 rtw_sa_query_arm_ms\(' 'static int rtw_sa_query_owed\(' 'int rtw_sa_query_release\(' 'static bool rtw_sa_query_waits\(' 'void sa_query_timer_hdl\(' 'void rtw_sa_query_start\(' 'void rtw_sa_query_wake\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract.h: '$$f' not found once in the sources"; rm -f $@; exit 1; }; done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h *.dSYM mutant.*
