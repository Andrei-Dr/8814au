# SPDX-License-Identifier: GPL-2.0
#
# User-space lock model of cfg80211_rtw_add_virtual_intf(). It compiles the
# op and what it calls on its way to wiphy_register() and register_netdev()
# (rtw_os_ndev_init(), rtw_os_ndev_register(), rtw_cfg80211_ndev_res_register(),
# rtw_wiphy_register(), dvobj_get_unregisterd_adapter(), the RTNL holder
# helpers and rtw_cfg80211_add_monitor_if()), the delete op
# cfg80211_rtw_del_virtual_intf() and the teardown's rtw_os_ndevs_unregister()
# and rtw_os_ndev_unregister(), cut out of the driver's own source files, not
# copies, against a model of RTNL and of the wiphy mutex that counts a lock
# taken by the thread that already holds it: nl80211 calls the ops with RTNL
# held, and from 5.12 with the wiphy mutex held too.
#
#   make check          for the default build (one interface), a concurrent
#                       one (CONFIG_CONCURRENT_MODE: two interfaces, each
#                       with its own wiphy) and a single-wiphy one, each
#                       against the locking of 6.1 and of 6.12: where each
#                       adapter owns its wiphy, adding a station or AP
#                       interface is refused with -EOPNOTSUPP, takes no lock
#                       again and allocates nothing, also while the probe or
#                       the teardown is part way through the adapters (one
#                       of them not registered); with one wiphy for all
#                       adapters, a station interface is added and
#                       registered without taking a lock again, and refused
#                       with -ENODEV, taking no adapter from the pool, while
#                       the primary adapter is not registered (the probe or
#                       the teardown part way through); in every
#                       build, a monitor interface is added and a second one
#                       on the same adapter is refused with -EBUSY; the
#                       teardown closes the interfaces under RTNL before
#                       its loop reads the adapters without it, so an add
#                       or a delete that comes during the teardown is
#                       refused with -ENODEV, and every netdev ends
#                       unregistered, once; in every build every netdev is
#                       registered with an address and the monitor interface's
#                       netdev has the adapter's address
#   make mutants        break the op, the monitor interface, the RTNL holder,
#                       the netdev registration and the teardown's closing
#                       of the interfaces one way at a time in a
#                       scratch copy of their source files; every such run
#                       must fail
#
CC ?= cc
OSDEP ?= ../../os_dep/linux
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := vif_add_lock_test

# build x kernel: the configurations the model is compiled for
KV_6_1 := -DKV_MAJOR=6 -DKV_MINOR=1
KV_6_12 := -DKV_MAJOR=6 -DKV_MINOR=12
CFG_default := -DCONFIG_IFACE_NUMBER=1
CFG_concurrent := -DCONFIG_IFACE_NUMBER=2 -DCONFIG_CONCURRENT_MODE
CFG_single := -DCONFIG_IFACE_NUMBER=2 -DCONFIG_CONCURRENT_MODE -DRTW_SINGLE_WIPHY
VARIANTS := default-6_1 default-6_12 concurrent-6_1 concurrent-6_12 single-6_1 single-6_12
BINS := $(addprefix $(OUT)-,$(VARIANTS))

.PHONY: check mutants clean

check: $(BINS)
	@f=0; for b in $(BINS); do ./$$b || f=1; done; exit $$f

$(OUT)-%: main.c vif_extract.h
	$(CC) $(CFLAGS) $(CFG_$(word 1,$(subst -, ,$*))) $(KV_$(word 2,$(subst -, ,$*))) \
		-DVARIANT='"$*"' -o $@ main.c

# The twelve functions, cut out of their source files whole and made static.
vif_extract.h: $(CORE)/rtw_wlan_util.c $(OSDEP)/os_intfs.c $(OSDEP)/ioctl_cfg80211.c
	awk '/^_adapter \*dvobj_get_unregisterd_adapter\(struct dvobj_priv \*dvobj\)$$/ { p = 1; sub(/^_adapter/, "static _adapter") } \
	     /^void rtw_os_ndev_unregister\(_adapter \*adapter\)$$/ || \
	     /^void rtw_os_ndevs_unregister\(struct dvobj_priv \*dvobj\)$$/ { p = 1; sub(/^void/, "static void") } \
	     /^int rtw_os_ndev_register\(_adapter \*adapter, const char \*name\)$$/ || \
	     /^int rtw_os_ndev_init\(_adapter \*adapter, const char \*name\)$$/ || \
	     /^int rtw_cfg80211_ndev_res_register\(_adapter \*adapter\)$$/ || \
	     /^int rtw_wiphy_register\(struct wiphy \*wiphy\)$$/ { p = 1; sub(/^int/, "static int") } \
	     /^inline u8 rtw_rtnl_lock_needed\(/ || /^inline void rtw_set_rtnl_lock_holder\(/ { p = 1; sub(/^inline/, "static inline") } \
	     /^static int rtw_cfg80211_add_monitor_if\(_adapter \*padapter, char \*name, struct net_device \*\*ndev\)$$/ || \
	     /^static int cfg80211_rtw_del_virtual_intf\(struct wiphy \*wiphy,$$/ { p = 1 } \
	     /^\tcfg80211_rtw_add_virtual_intf\($$/ { p = 1; print "static struct wireless_dev *" } \
	     p { print } p && /^}/ { p = 0; print "" }' $^ > $@
	@[ "$$(grep -c '^}' $@)" = 12 ] && grep -q '^	cfg80211_rtw_add_virtual_intf($$' $@ || \
		{ echo "vif_extract.h: not all twelve functions found in the sources"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(BINS) vif_extract.h *.dSYM mutant.tmp
