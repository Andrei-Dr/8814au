# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the lifetime of an adapter's netdev against the reader
# that follows the netdev of every adapter from the command thread,
# rtw_os_mon_ifaces_up(). It compiles rtw_init_netdev(), rtw_os_ndev_alloc(),
# rtw_os_ndev_free(), rtw_os_ndevs_alloc() and the reader, cut out of
# os_dep/linux/os_intfs.c whole, not copies, against stand-ins that keep a
# record of every netdev and of the grace periods (CONFIG_CONCURRENT_MODE,
# CONFIG_IOCTL_CFG80211).
#
#   make check          the probe, whole and with the cfg80211 resources of
#                       each adapter failing in turn; a new netdev for an
#                       adapter that has one (a new interface on a pool
#                       adapter), whole and failing; the free; and the
#                       reader: a netdev is published whole, taken back with
#                       its pointer first and a grace period before it is
#                       freed, freed once, and read only under RCU; under
#                       ASan and UBSan
#   make mutants        break that one way at a time in a scratch copy of the
#                       source; every one must fail
#
CC ?= cc
OSDEP ?= ../../os_dep/linux

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
# the cut-out functions are the vendor's code as it stands, and not every source calls every
# stand-in: neither is this test's to warn about
EXTRACT_WARN := -Wno-unused-parameter -Wno-unused-label -Wno-unused-function
OUT := ndev_lifetime_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c extract.h
	$(CC) $(CFLAGS) $(EXTRACT_WARN) -o $@ main.c

extract.h: $(OSDEP)/os_intfs.c
	awk '/^struct net_device \*rtw_init_netdev\(_adapter \*old_padapter\)$$/ || \
	     /^int rtw_os_ndev_alloc\(_adapter \*adapter\)$$/ || /^void rtw_os_ndev_free\(_adapter \*adapter\)$$/ || \
	     /^int rtw_os_ndevs_alloc\(struct dvobj_priv \*dvobj\)$$/ || \
	     /^unsigned int rtw_os_mon_ifaces_up\(_adapter \*adapter\)$$/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $< > $@
	@[ "$$(grep -c '^}' $@)" = 5 ] || \
		{ echo "extract.h: not all five functions found in $<"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h *.dSYM mutant.tmp
