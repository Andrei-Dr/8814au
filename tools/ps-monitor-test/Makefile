# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the rule that power saving leaves the radio on while a
# monitor interface is up: an interface in monitor mode, or the monitor vif
# of one. It compiles the checks that decide it, cut out of
# core/rtw_pwrctrl.c whole, not copies: rtw_pwr_unassociated_idle(), which
# gates IPS (the radio powered down while no interface is busy), and
# PS_RDY_CHECK(), which gates LPS. Both are reached only in a build with
# CONFIG_POWER_SAVING = y, so the test is built with the configuration that
# setting gives (include/autoconf.h: CONFIG_IPS, CONFIG_LPS) over the default
# one (CONFIG_P2P, CONFIG_IOCTL_CFG80211). With them it compiles the monitor
# vif's open and close, cut out of os_dep/linux/ioctl_cfg80211.c: a vif that
# comes up after power saving was entered must leave it.
#
#   make check          each interface state alone and with a monitor
#                       interface up beside it, on either of two interfaces;
#                       a monitor vif brought up and down under IPS and LPS;
#                       under ASan and UBSan
#   make mutants        break the rule one way at a time in a scratch copy of
#                       the source; every one must fail
#
CC ?= cc
INC ?= ../../include
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux
MK ?= ../../Makefile

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
PS_CONFIG := -DCONFIG_POWER_SAVING -DCONFIG_IPS -DCONFIG_LPS -DCONFIG_P2P -DCONFIG_IOCTL_CFG80211
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) $(PS_CONFIG) -iquote .
OUT := ps_monitor_test
SRC := $(CORE)/rtw_pwrctrl.c
MON_SRC := $(OSDEP)/ioctl_cfg80211.c

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c shim.h extract.h extract_mon.h
	$(CC) $(CFLAGS) -o $@ main.c

extract.h: $(SRC) shim.h $(INC)/rtw_mlme.h $(INC)/autoconf.h $(MK)
	@for c in 'WIFI_ASOC_STATE[[:space:]]+0x00000001' 'WIFI_AP_STATE[[:space:]]+0x00000010' \
		'WIFI_ADHOC_STATE[[:space:]]+0x00000020' 'WIFI_ADHOC_MASTER_STATE[[:space:]]+0x00000040' \
		'WIFI_UNDER_LINKING[[:space:]]+0x00000080' 'WIFI_UNDER_WPS[[:space:]]+0x00000100' \
		'WIFI_MESH_STATE[[:space:]]+0x00000200' 'WIFI_SITE_MONITOR[[:space:]]+0x00000800' \
		'WIFI_MONITOR_STATE[[:space:]]+0x80000000'; do \
		grep -Eq "^#define[[:space:]]+$$c([[:space:]]|$$)" $(INC)/rtw_mlme.h || \
			{ echo "shim.h: $$c differs from rtw_mlme.h"; exit 1; }; done
	@grep -Eq '^#define MLME_IS_MONITOR\(adapter\) CHK_MLME_STATE\(adapter, WIFI_MONITOR_STATE\)$$' $(INC)/rtw_mlme.h || \
		{ echo "shim.h: MLME_IS_MONITOR() differs from rtw_mlme.h"; exit 1; }
	@# The configuration the test is built with is the one CONFIG_POWER_SAVING = y gives.
	@grep -Eq '^ccflags-y \+= -DCONFIG_POWER_SAVING$$' $(MK) || \
		{ echo "Makefile: CONFIG_POWER_SAVING = y no longer sets -DCONFIG_POWER_SAVING"; exit 1; }
	@awk '/^#ifdef CONFIG_POWER_SAVING$$/ { p = 1 } p && /^\t#define CONFIG_IPS\t1$$/ { i++ } \
	     p && /^\t#define CONFIG_LPS\t1$$/ { l++ } p && /^#endif/ { exit } END { exit !(i == 1 && l == 1) }' $(INC)/autoconf.h || \
		{ echo "autoconf.h: CONFIG_POWER_SAVING no longer sets CONFIG_IPS and CONFIG_LPS"; exit 1; }
	@# IPS is entered in one place, rtw_ps_processor(), after the idle check this test runs.
	@[ "$$(grep -Ec '(^|[^_])ips_enter\(padapter\);' $(SRC))" = 1 ] && \
	 awk '/^void rtw_ps_processor\(/ { p = 1 } \
	      p && /^\tif \(rtw_pwr_unassociated_idle\(padapter\) == _FALSE\)$$/ { g = NR } \
	      p && /^\t\t\tips_enter\(padapter\);$$/ { e = NR } p && /^}/ { exit } \
	      END { exit !(g && e > g) }' $(SRC) || \
		{ echo "rtw_pwrctrl.c: IPS is entered other than by rtw_ps_processor() after rtw_pwr_unassociated_idle()"; exit 1; }
	awk '/^static bool rtw_pwr_mon_up\(/ || /^bool rtw_pwr_unassociated_idle\(/ || /^u8 PS_RDY_CHECK\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(SRC) > $@
	@# rtw_pwr_mon_up() is cut out with them when the source has it; what is tested is what the two checks answer.
	@for f in 'bool rtw_pwr_unassociated_idle\(' 'u8 PS_RDY_CHECK\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract.h: '$$f' not found once in $(SRC)"; rm -f $@; exit 1; }; done

# The monitor vif's open and close, which leave power saving for it and give the radio back.
extract_mon.h: $(MON_SRC)
	awk '/^static int rtw_cfg80211_monitor_if_open\(struct net_device \*ndev\)$$/ || \
	     /^static int rtw_cfg80211_monitor_if_close\(struct net_device \*ndev\)$$/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(MON_SRC) > $@
	@for f in 'static int rtw_cfg80211_monitor_if_open\(' 'static int rtw_cfg80211_monitor_if_close\('; do \
		[ "$$(grep -Ec "^$$f" $@)" = 1 ] || { echo "extract_mon.h: '$$f' not found once in $(MON_SRC)"; rm -f $@; exit 1; }; done

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) extract.h extract_mon.h *.dSYM mutant.tmp
