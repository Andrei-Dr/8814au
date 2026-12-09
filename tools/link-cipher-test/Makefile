# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the cipher a live link's frames take. It compiles
# GET_ENCRY_ALGO() and RTW_STA_AUTH_ALGO(), with the authentication
# algorithms and ciphers they name, cut out of the driver's own headers,
# not copies.
#
#   make check          a link bound to its station entry keeps the cipher
#                       it was made with whatever the interface's settings
#                       become; an entry with nothing bound follows them;
#                       under ASan and UBSan
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check
#                       must fail
#
CC ?= cc
INC ?= ../../include

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := link_cipher_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c link_extract.h link_macros.h
	$(CC) $(CFLAGS) -o $@ main.c

# The authentication algorithms and the ciphers, as the headers define them.
link_extract.h: $(INC)/rtw_mlme.h $(INC)/rtw_security.h
	awk '/^enum dot11AuthAlgrthmNum \{/ { p = 1 } p { print } p && /^};/ { exit }' $(INC)/rtw_mlme.h > $@
	grep -E '^#define[[:space:]]+_(NO_PRIVACY|WEP40|TKIP|AES|WEP104|SMS4)_[[:space:]]' $(INC)/rtw_security.h >> $@
	@[ "$$(grep -c '^#define' $@)" = 6 ] && grep -q '^enum dot11AuthAlgrthmNum' $@ || \
		{ echo "link_extract.h: the algorithms or the ciphers are not found in $(INC)"; rm -f $@; exit 1; }

# The two macros, each from its #define to its last continued line.
link_macros.h: $(INC)/rtw_security.h
	awk '/^#define (RTW_STA_AUTH_ALGO|GET_ENCRY_ALGO)\(/ { p = 1 } p { print } p && !/\\$$/ { p = 0 }' $< > $@
	@grep -q '^#define RTW_STA_AUTH_ALGO(' $@ && grep -q '^#define GET_ENCRY_ALGO(' $@ || \
		{ echo "link_macros.h: RTW_STA_AUTH_ALGO() or GET_ENCRY_ALGO() not found in $<"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) link_extract.h link_macros.h *.dSYM mutant.tmp
