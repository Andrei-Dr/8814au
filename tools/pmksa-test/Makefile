# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the PMKSA cache: the entry a PMKID goes to, the entry a
# new BSSID takes (a free one first; only a full cache gives up the entry
# stored longest ago), removal and flush. It compiles the header the module
# itself is built from (../../include/rtw_pmksa.h), not a copy.
#
#   make check          fixed cases and random stores and removals against a model; ASan and UBSan
#   make wiring         the driver reads and writes the cache under security_key_mutex
#                       only, and a join decides every step by its one copy of it;
#                       nothing that runs while that lock, a spinlock, is held
#                       takes it again
#   make mutants        remove each rule from a scratch copy of the header in
#                       turn; every such build must fail the tests
#
# make check also runs ops_test: the cfg80211 PMKSA operations, cut out of
# ../../os_dep/linux/ioctl_cfg80211.c whole, on the requests nl80211 hands
# them, those without a BSSID or a PMKID included.
#
CC ?= cc
INC ?= ../../include
OSDEP ?= ../../os_dep/linux
GEN ?= gen

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(INC)
OUT := pmksa_test
OPS := ops_test

.PHONY: check wiring mutants clean

check: wiring $(OUT) $(OPS)
	./$(OUT)
	./$(OPS)

# the driver source: the cache under its lock, a join on its one copy
wiring:
	sh ./wiring.sh

$(OUT): main.c $(INC)/rtw_pmksa.h
	$(CC) $(CFLAGS) -o $@ main.c

# The operations and the PMKID format, cut out of the driver's own files.
$(OPS): ops.c $(OSDEP)/ioctl_cfg80211.c $(INC)/drv_types.h
	@mkdir -p $(GEN)
	@awk '/^static int cfg80211_rtw_(set|del|flush)_pmksa\(/ { p = 1 } p { print } p && /^}/ { p = 0; print "" }' \
		$(OSDEP)/ioctl_cfg80211.c > $(GEN)/ops_extract.h
	@[ "$$(grep -cE '^static int cfg80211_rtw_(set|del|flush)_pmksa\(' $(GEN)/ops_extract.h)" = 3 ] || \
		{ echo "ops_extract.h: the three PMKSA operations are not in $(OSDEP)/ioctl_cfg80211.c"; rm -f $(GEN)/ops_extract.h; exit 1; }
	@awk '/^#define KEY_(FMT|ARG)/ { p = 1 } p { print } p && !/\\$$/ { p = 0 }' $(INC)/drv_types.h > $(GEN)/key_fmt.h
	@[ "$$(grep -cE '^#define KEY_(FMT|ARG)' $(GEN)/key_fmt.h)" = 2 ] || \
		{ echo "key_fmt.h: KEY_FMT and KEY_ARG are not in $(INC)/drv_types.h"; rm -f $(GEN)/key_fmt.h; exit 1; }
	$(CC) $(CFLAGS) -Wno-unused-parameter -Wno-unused-variable -iquote $(GEN) -o $@ ops.c

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OPS) $(GEN) *.dSYM mutant.*
