# SPDX-License-Identifier: GPL-2.0
#
# User-space tests of the length rules the RX path applies to the body of a
# frame behind the parser (../../include/rtw_rx_body.h). They compile the
# header the module itself is built from, not a copy, and run every rule on
# buffers of exactly the length it allows, under ASan and UBSan.
#
#   make check          fixed cases + ITERS random rounds; and in the source,
#                       the readers go by the rules (make wiring)
#   make mutants        remove each rule from a scratch copy of the header or
#                       of the source in turn; every such run must fail
#
CC ?= cc
ITERS ?= 200000
SEED ?= 0
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-missing-field-initializers
# rxparse_host.h: the kernel types the RX parser headers use, in user space
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC) -iquote ../rx-parser-test

SRCS := test_eapol.c test_tcp.c test_mic.c test_llc.c test_mgmt.c test_defrag.c
HDRS := t.h $(INC)/rtw_rx_body.h $(INC)/rtw_sta_session.h $(INC)/rtw_rx_frame.h $(INC)/rtw_rx_defrag.h $(INC)/rtw_rx_pn.h
OUT ?= rxbody_test

.PHONY: check wiring mutants clean

check: wiring $(OUT)
	./$(OUT) $(ITERS) $(SEED)

$(OUT): main.c $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ main.c $(SRCS)

# The readers go by the rules, and by nothing else for the length
# (body_sites.awk); the reassembly goes by include/rtw_rx_defrag.h
# (defrag_sites.awk). Both read the code of the functions, not its layout
# (sites_lib.awk).
wiring: sites_lib.awk body_sites.awk defrag_sites.awk $(CORE)/rtw_wlan_util.c $(CORE)/rtw_recv.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_mlme.c $(CORE)/rtw_security.c
	@awk -f sites_lib.awk -f body_sites.awk $(CORE)/rtw_wlan_util.c $(CORE)/rtw_recv.c $(CORE)/rtw_sta_mgt.c $(CORE)/rtw_mlme.c $(CORE)/rtw_security.c
	@awk -f sites_lib.awk -f defrag_sites.awk $(CORE)/rtw_recv.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
