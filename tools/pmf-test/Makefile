# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the management frame protection rules that are plain
# logic (../../include/rtw_pmf.h). It compiles the header the module itself is
# built from, not a copy.
#
#   make check          the rules over every combination of their inputs;
#                       ASan and UBSan; and in the source, the places that
#                       must go by them do (make wiring)
#   make mutants        remove each rule from a scratch copy of the header
#                       or of the source in turn; every such run must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := pmf_test

.PHONY: check wiring mutants clean

check: wiring $(OUT)
	./$(OUT)

$(OUT): main.c $(INC)/rtw_pmf.h
	$(CC) $(CFLAGS) -o $@ main.c

# validate_mgmt_protect() decides by rtw_pmf_rx_checked() whether a received
# management frame is held to the protection rules, from the BIP key, the
# peer's protection flag and its pairwise key, and refuses a group-addressed
# robust frame it has no BIP key to verify with.
#
# issue_action_SA_Query() keeps the identifier it puts into a request with the
# station, before it arms the timeout; OnAction_sa_query() stops that timeout
# only for a response that rtw_sa_query_answer() takes.
wiring: $(CORE)/rtw_recv.c $(CORE)/rtw_mlme_ext.c
	@awk '/^void issue_action_SA_Query\(/ { p = 1 } \
	     p && /^\t\treq_tid = pmlmeext->sa_query_seq\+\+;$$/ { c = 1; next } \
	     p && c == 1 { c = /rtw_set_fixed_ie\(pframe, 2, \(unsigned char \*\)&req_tid, &pattrib->pktlen\);/ ? 2 : 0; next } \
	     p && c == 2 && /^\t\t\t\trtw_sa_query_sent\(&psta->sa_query$$/ { c = 3; next } \
	     p && c == 3 { c = /^\t\t\t\t\t, rtw_sta_timer_due\(psta, psta->sa_query_session\), req_tid\);$$/ ? 4 : 0; next } \
	     p && /rtw_sta_set_timer\(padapter, psta, pwlanhdr->addr1,/ { if (c == 4) ok = 1 } \
	     p && /^}/ { exit } \
	     END { exit !ok }' $(CORE)/rtw_mlme_ext.c && \
	 awk '/^unsigned int OnAction_sa_query\(/ { p = 1 } \
	     p && /^\t\t\tanswered = rtw_sa_query_answer\(&psta->sa_query$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\t\t, rtw_sta_timer_due\(psta, psta->sa_query_session\), tid\);$$/ ? 2 : 0; next } \
	     p && /^\t\t\tif \(answered\)$$/ { if (c == 2) c = 3; next } \
	     p && /_cancel_timer_ex\(&psta->dot11w_expire_timer\);/ { n++; if (c != 3) bad = 1; c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 1 && !bad) }' $(CORE)/rtw_mlme_ext.c || \
		{ echo "wiring: an SA Query response stops the timeout without being matched to a request of that station"; exit 1; }
	@awk '/^static sint validate_mgmt_protect\(/ { p = 1 } \
	     p && /^\tif \(!rtw_pmf_rx_checked\(SEC_IS_BIP_KEY_INSTALLED\(sec\) != _FALSE,$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\tpsta && \(psta->flags & WLAN_STA_MFP\),$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t\tpsta && psta->bpairwise_key_installed == _TRUE\)\)$$/ ? 3 : 0; next } \
	     p && c == 3 { if (/^\t\treturn _SUCCESS;$$/) gate = 1; c = 0 } \
	     p && /SEC_IS_BIP_KEY_INSTALLED\(sec\) == _FALSE/ { bad = 1 } \
	     p && /^\t\t\tif \(!rtw_pmf_bip_verifiable\(SEC_IS_BIP_KEY_INSTALLED\(sec\) != _FALSE\)\)$$/ { v = 1; next } \
	     p && v == 1 { v = /^\t\t\t\tgoto fail;$$/ ? 2 : 0 } \
	     p && /igtk = sec->dot11wBIPKey\[sec->dot11wBIPKeyid\]\.skey;/ { if (v == 2) bip = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(gate && bip && !bad) }' $< || \
		{ echo "wiring: validate_mgmt_protect() does not go by rtw_pmf_rx_checked() and rtw_pmf_bip_verifiable()"; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) *.dSYM mutant.tmp
