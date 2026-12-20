# SPDX-License-Identifier: GPL-2.0
#
#
# Host test of the phydm tick's copy (include/rtw_phydm_tele.h): the record,
# the setup it gets at allocation, the fill that runs at the end of the tick
# and the reader that takes it whole through one seq section. It compiles
# those functions of the module itself, cut out of hal/hal_dm.c (not a copy
# of them), over a fake phydm state, and it runs readers against the fill
# and the reset to model the torn reads a 32-bit or multi-CPU host shows and
# the Pi cannot. The rows of ethtool -S that show the record are checked
# against the table by name, columns, signedness and value, and against the
# reader struct field by field.
#
#   make check    fixed cases and the racing readers, under ASan and UBSan
#   make mutants  break the fill, the reader, the section or the table one
#                 way at a time in a scratch copy; every one must fail
#
CC ?= cc
INC ?= ../../include
HAL ?= ../../hal
CORE ?= ../../core
OSDEP ?= ../../os_dep
PHYDM ?= $(HAL)/phydm

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -pthread -I. -iquote $(INC) -iquote $(HAL)
OUT := phydm_tele_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c tele_shim.h tele_extract.h linux/atomic.h linux/seqlock.h $(INC)/rtw_phydm_tele.h $(INC)/rtw_ethtool_stats.h
	$(CC) $(CFLAGS) -o $@ main.c

# The module's functions, cut out of hal_dm.c whole, and the things a test
# cannot re-check after cutting: the place they are called from (the fill
# runs after the phydm tick, behind the holds; the record is set up before
# phydm first runs), the constants the record sizes itself by (if the phydm
# headers move, a record field silently measures the wrong thing), the
# ability gate the fill skips on (phydm's own statistics return untouched
# without it), and the tick's period: the record stamps
# RTW_DYNAMIC_CHECK_MS and the driver rearms dynamic_chk_timer with the
# same name, so a hand-written number or a rearm that drifts fails here.
tele_extract.h: $(HAL)/hal_dm.c $(HAL)/hal_intf.c $(CORE)/rtw_mlme.c $(CORE)/rtw_sreset.c \
		$(OSDEP)/linux/os_intfs.c $(INC)/rtw_mlme.h \
		$(PHYDM)/phydm.h $(PHYDM)/phydm_dig.h $(PHYDM)/phydm_ccx.h \
		$(PHYDM)/phydm_cfotracking.h $(PHYDM)/phydm_pre_define.h $(PHYDM)/phydm_dig.c tele_shim.h
	@for c in 'NHM_RPT_NUM[[:space:]]+12' 'NHM_TH_NUM[[:space:]]+11'; do \
		grep -Eq "^#define[[:space:]]+$$c([[:space:]]|$$)" $(PHYDM)/phydm_ccx.h || \
			{ echo "tele_extract: phydm_ccx.h: $$c no longer says what tele_shim.h does"; exit 1; }; done
	@grep -Eq "^#define[[:space:]]+PHYDM_MAX_RF_PATH[[:space:]]+4([[:space:]]|$$)" $(PHYDM)/phydm_pre_define.h || \
		{ echo "tele_extract: PHYDM_MAX_RF_PATH is no longer 4"; exit 1; }
	@grep -Eq "^#define[[:space:]]+RTW_DYNAMIC_CHECK_MS[[:space:]]+2000([[:space:]]|$$)" $(INC)/rtw_mlme.h || \
		{ echo "tele_extract: the tick's period is no longer RTW_DYNAMIC_CHECK_MS = 2000"; exit 1; }
	@grep -Eq 'dynamic_chk_timer,[[:space:]]*RTW_DYNAMIC_CHECK_MS\)' $(CORE)/rtw_mlme.c || \
		{ echo "tele_extract: dynamic_chk_timer no longer rearms with RTW_DYNAMIC_CHECK_MS"; exit 1; }
	@cat $(CORE)/rtw_mlme.c $(CORE)/rtw_sreset.c $(OSDEP)/linux/os_intfs.c | tr -d ' \t\n' | \
		grep -q 'dynamic_chk_timer,2000)' && \
		{ echo "tele_extract: a dynamic_chk_timer arm still uses a hand-written 2000"; exit 1; }; true
	@grep -Eq "^#define[[:space:]]+RTW_DYNAMIC_CHECK_MS[[:space:]]+2000([[:space:]]|$$)" tele_shim.h || \
		{ echo "tele_extract: tele_shim.h does not say the same period the driver says"; exit 1; }
	@grep -Eq "F03_FA_CNT[[:space:]]+=[[:space:]]+3([[:space:]]|,)" $(PHYDM)/phydm.h || \
		{ echo "tele_extract: F03_FA_CNT is no longer bit 3, which tele_shim.h's ODM_BB_FA_CNT copies"; exit 1; }
	@grep -Eq "ODM_BB_FA_CNT[[:space:]]+=[[:space:]]+BIT\(F03_FA_CNT\)" $(PHYDM)/phydm.h || \
		{ echo "tele_extract: ODM_BB_FA_CNT is no longer BIT(F03_FA_CNT)"; exit 1; }
	@grep -Eq "\(1ULL << 3\)" tele_shim.h || \
		{ echo "tele_extract: tele_shim.h's ODM_BB_FA_CNT is not bit 3 anymore"; exit 1; }
	@grep -Eq "^#define KERNEL_VERSION\(a, b, c\)" tele_shim.h && \
		grep -Eq "^#define LINUX_VERSION_CODE KERNEL_VERSION\(6, 6, 0\)" tele_shim.h || \
		{ echo "tele_extract: tele_shim.h no longer holds the fill's boottime helper on the ktime branch it shims"; exit 1; }
	@awk '/^void phydm_false_alarm_counter_statistics\(/ { p = 1 } \
	     p && /support_ability & ODM_BB_FA_CNT/ { g = NR } \
	     p && /^}/ { exit } END { exit !g }' $(PHYDM)/phydm_dig.c || \
		{ echo "tele_extract: phydm's statistics no longer return untouched without ODM_BB_FA_CNT, which the fill skips on"; exit 1; }
	@for f in cnt_cck_fail cnt_ofdm_fail cnt_cck_cca cnt_ofdm_cca cnt_cck_crc32_ok cnt_cck_crc32_error \
		 cnt_ofdm_crc32_ok cnt_ofdm_crc32_error cnt_ht_crc32_ok cnt_ht_crc32_error \
		 cnt_vht_crc32_ok cnt_vht_crc32_error cnt_crc32_ok_all cnt_crc32_error_all edcca_flag; do \
		grep -Eq "[[:space:]](u32|u8|boolean)[[:space:]]+$$f;" $(PHYDM)/phydm_dig.h || \
			{ echo "tele_extract: phydm_dig.h has no field $$f the fill reads"; exit 1; }; done
	@for f in nhm_result nhm_th nhm_period nhm_igi nhm_ratio nhm_rpt_sum nhm_rpt_stamp nhm_include_cca \
		 nhm_include_txon nhm_divider_opt clm_ratio clm_result clm_period clm_rpt_stamp; do \
		grep -Eq "[[:space:]](u8|u16|u32|boolean|enum [a-z_]+)[[:space:]]+$$f(;|\[)" $(PHYDM)/phydm_ccx.h || \
			{ echo "tele_extract: phydm_ccx.h has no field $$f the fill reads"; exit 1; }; done
	@for f in 's32:CFO_ave_pre' 'u8:crystal_cap' 'boolean:is_adjust'; do \
		grep -Eq "[[:space:]]$${f%%:*}[[:space:]]+$${f##*:}(;|[[:space:]])" $(PHYDM)/phydm_cfotracking.h || \
			{ echo "tele_extract: phydm_cfotracking.h has no field $${f##*:} the fill reads"; exit 1; }; done
	@grep -Eq "[[:space:]]u8[[:space:]]+disable_phydm_watchdog;" $(PHYDM)/phydm.h || \
		{ echo "tele_extract: phydm.h has no disable_phydm_watchdog the fill gates on"; exit 1; }
	@awk '/^void rtw_phydm_watchdog\(/ { p = 1 } \
	     p && /^\trtw_phydm_hold_sync\(adapter\);/ && !h { h = NR } \
	     p && /phydm_watchdog(_lps)?\(&pHalData->odmpriv\);/ && !w { w = NR } \
	     p && /^\trtw_phydm_tele_fill\(&pHalData->phydm_tele, &pHalData->odmpriv\);/ && !f { fi_ = NR } \
	     p && /^}/ { exit } \
	     END { exit !(h && w && fi_ && h < w && w < fi_) }' $(HAL)/hal_dm.c || \
		{ echo "tele_extract: rtw_phydm_watchdog() does not fill the record after the phydm tick (and behind the holds)"; exit 1; }
	@awk '/^u8 rtw_hal_data_init\(/ { p = 1 } \
	     p && /rtw_phydm_priv_init\(padapter\);/ { pi = NR } \
	     p && /rtw_phydm_tele_setup\(&GET_HAL_DATA\(padapter\)->phydm_tele\);/ { s = NR } \
	     p && /^}/ { exit } END { exit !(pi && s && pi < s) }' $(HAL)/hal_intf.c || \
		{ echo "tele_extract: the record is not set up at allocation, right after phydm's own private init"; exit 1; }
	@awk '/^void rtw_phydm_init\(/ { p = 1 } \
	     p && /rtw_phydm_tele_reset\(&hal_data->phydm_tele\);/ { r = NR } \
	     p && /^}/ { exit } END { exit !r }' $(HAL)/hal_dm.c || \
		{ echo "tele_extract: rtw_phydm_init does not fresh the record for the new phydm state"; exit 1; }
	@awk '/^void rtw_phydm_tele_setup\(/ || /^void rtw_phydm_tele_reset\(/ || \
	     /^void rtw_phydm_tele_fill\(/ || /^void rtw_phydm_tele_copy\(/ || \
	     /^static u64 rtw_phydm_tele_boottime_ns\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(HAL)/hal_dm.c > $@

mutants:
	sh ./mutants.sh

clean:
	rm -f $(OUT) tele_extract.h
	rm -rf *.dSYM mutant.*
