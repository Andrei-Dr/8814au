# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the WEXT fragmentation threshold handlers. It compiles
# rtw_wx_set_frag() and rtw_wx_get_frag() cut out of the driver's own source
# file, not copies.
#
#   make check          every value a caller can pass, under ASan and UBSan
#
CC ?= cc
INC ?= ../../include
OSDEP ?= ../../os_dep/linux

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := wx_frag_test

.PHONY: check clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c frag_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# The two handlers, cut out of their source file whole. The thresholds main.c
# defines are checked against the header that defines them.
frag_extract.h: $(OSDEP)/ioctl_linux.c $(INC)/ieee80211.h
	@for c in 'MIN_FRAG_THRESHOLD[[:space:]]+256U' 'MAX_FRAG_THRESHOLD[[:space:]]+2346U'; do \
		grep -Eq "^#define[[:space:]]+$$c([[:space:]]|$$)" $(INC)/ieee80211.h || \
			{ echo "main.c: $$c differs from ieee80211.h"; exit 1; }; done
	awk '/^static int rtw_wx_(set|get)_frag\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@grep -q '^static int rtw_wx_set_frag' $@ && grep -q '^static int rtw_wx_get_frag' $@ || \
		{ echo "frag_extract.h: handlers not found in $<"; rm -f $@; exit 1; }

clean:
	rm -rf $(OUT) frag_extract.h *.dSYM
