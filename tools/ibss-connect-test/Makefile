# SPDX-License-Identifier: GPL-2.0
#
# User-space test of how cfg80211 is told an IBSS was joined. It compiles
# rtw_cfg80211_ibss_indicate_connect(), cut out of os_dep/linux/ioctl_cfg80211.c
# with the state test of include/rtw_mlme.h (extract.sh), over the driver's
# own BSS and scan entry types (include/wlan_bssdef.h), not copies.
#
#   make check          every IBSS creator and member, with cfg80211 knowing
#                       the BSS or not, the join's entry named or not, its name
#                       and address the joined BSS's or not: the entry (or the
#                       join's copy) is reported only when both match, the
#                       creator reports the BSS it made, the join is told once
#                       with the copy's address, a station interface tells
#                       nothing, and no case gives a kernel warning (ASan,
#                       UBSan)
#   make mutants        take one of those rules at a time out of a scratch
#                       copy of the source; every such run of make check must
#                       fail with a FAIL line
#
CC ?= cc
INC ?= ../../include
OSDEP ?= ../../os_dep/linux

# the cfg80211 stand-ins take arguments they do not read
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC)
OUT := ibss_connect_test

.PHONY: check mutants clean
.DELETE_ON_ERROR:

check: $(OUT)
	@./$(OUT) 2> ubsan.log; rc=$$?; cat ubsan.log >&2; \
	if grep -q 'runtime error' ubsan.log; then \
		echo "FAIL undefined behavior: $$(grep -m1 'runtime error' ubsan.log)"; exit 1; fi; \
	exit $$rc

$(OUT): main.c ibss_shim.h ibss_extract.h $(INC)/wlan_bssdef.h
	$(CC) $(CFLAGS) -o $@ main.c

ibss_extract.h: extract.sh $(INC)/rtw_mlme.h $(OSDEP)/ioctl_cfg80211.c
	sh ./extract.sh $(INC) $(OSDEP) > $@

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) ibss_extract.h ubsan.log *.dSYM mutant.*
