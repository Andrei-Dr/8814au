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
wiring: $(CORE)/rtw_recv.c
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
