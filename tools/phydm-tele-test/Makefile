# SPDX-License-Identifier: GPL-2.0
#
#
# Host test of the phydm tick's copy (include/rtw_phydm_tele.h): the record,
# the fill that runs at the end of the tick and the reader that takes the
# NHM set whole. It compiles the three functions of the module itself, cut
# out of hal/hal_dm.c (not a copy of them), over a fake phydm state, and it
# runs a reader against a writer to model the torn reads a 32-bit or
# multi-CPU host shows and the Pi cannot. The rows of ethtool -S that show
# the record are checked against the table by name, columns and value, and
# against the reader struct field by field.
#
#   make check    fixed cases, the racing reader, under ASan and UBSan
#   make mutants  break the fill, the reader or the place of the tick one
#                 way at a time in a scratch copy; every one must fail
#
CC ?= cc
INC ?= ../../include
HAL ?= ../../hal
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

# The module's three functions, cut out of hal_dm.c whole, and the two
# things a test cannot re-check after cutting: the place they are called
# from (the fill runs after the phydm tick, and behind the holds that keep
# that tick's decisions), and the constants the record sizes itself by
# (NHM_RPT_NUM, NHM_TH_NUM, PHYDM_MAX_RF_PATH: if the phydm headers move,
# a record field silently measures the wrong thing).
tele_extract.h: $(HAL)/hal_dm.c $(PHYDM)/phydm_dig.h $(PHYDM)/phydm_ccx.h $(PHYDM)/phydm_cfotracking.h $(PHYDM)/phydm_pre_define.h tele_shim.h
	@for c in 'NHM_RPT_NUM[[:space:]]+12' 'NHM_TH_NUM[[:space:]]+11'; do \
		grep -Eq "^#define[[:space:]]+$$c([[:space:]]|$$)" $(PHYDM)/phydm_ccx.h || \
			{ echo "tele_extract: phydm_ccx.h: $$c no longer says what tele_shim.h does"; exit 1; }; done
	@grep -Eq "^#define[[:space:]]+PHYDM_MAX_RF_PATH[[:space:]]+4([[:space:]]|$$)" $(PHYDM)/phydm_pre_define.h || \
		{ echo "tele_extract: PHYDM_MAX_RF_PATH is no longer 4"; exit 1; }
	@for f in cnt_cck_fail cnt_ofdm_fail cnt_cck_cca cnt_ofdm_cca cnt_cck_crc32_ok cnt_cck_crc32_error \
		 cnt_ofdm_crc32_ok cnt_ofdm_crc32_error cnt_ht_crc32_ok cnt_ht_crc32_error \
		 cnt_ht_crc32_ok_agg cnt_ht_crc32_error_agg cnt_vht_crc32_ok cnt_vht_crc32_error \
		 cnt_crc32_ok_all cnt_crc32_error_all edcca_flag; do \
		grep -Eq "[[:space:]](u32|u8|boolean)[[:space:]]+$$f;" $(PHYDM)/phydm_dig.h || \
			{ echo "tele_extract: phydm_dig.h has no field $$f the fill reads"; exit 1; }; done
	@for f in nhm_result nhm_th nhm_period nhm_igi nhm_ratio nhm_rpt_sum nhm_rpt_stamp nhm_include_cca \
		 nhm_include_txon nhm_divider_opt clm_ratio clm_result clm_period clm_rpt_stamp; do \
		grep -Eq "[[:space:]](u8|u16|u32|boolean|enum [a-z_]+)[[:space:]]+$$f(;|\[)" $(PHYDM)/phydm_ccx.h || \
			{ echo "tele_extract: phydm_ccx.h has no field $$f the fill reads"; exit 1; }; done
	@for f in CFO_tail CFO_cnt packet_count; do \
		grep -Eq "[[:space:]](s32|u32)[[:space:]]+$$f" $(PHYDM)/phydm_cfotracking.h || \
			{ echo "tele_extract: phydm_cfotracking.h has no field $$f the fill reads"; exit 1; }; done
	@awk '/^void rtw_phydm_watchdog\(/ { p = 1 } \
	     p && /^\trtw_phydm_hold_sync\(adapter\);/ && !h { h = NR } \
	     p && /phydm_watchdog(_lps)?\(&pHalData->odmpriv\);/ && !w { w = NR } \
	     p && /^\trtw_phydm_tele_fill\(&pHalData->phydm_tele, &pHalData->odmpriv\);/ && !f { fi_ = NR } \
	     p && /^}/ { exit } \
	     END { exit !(h && w && fi_ && h < w && w < fi_) }' $(HAL)/hal_dm.c || \
		{ echo "tele_extract: rtw_phydm_watchdog() does not fill the record after the phydm tick (and behind the holds)"; exit 1; }
	@awk '/^void rtw_phydm_tele_init\(/ || /^void rtw_phydm_tele_fill\(/ || /^void rtw_phydm_tele_copy\(/ { p = 1 } \
	     p { print } p && /^}/ { p = 0; print "" }' $(HAL)/hal_dm.c > $@

mutants:
	sh ./mutants.sh

clean:
	rm -f $(OUT) tele_extract.h
	rm -rf *.dSYM mutant.*
