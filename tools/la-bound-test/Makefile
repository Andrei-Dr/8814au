# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the bounds of the phydm LA capture: the copy of the
# chip's ADC samples may never write past its buffer, whatever the chip
# reports, and the repeat count may never nest the capture. It compiles the
# real hal/phydm/phydm_la_bound.h and the real header of the capture
# structures, and cuts the capture functions out of the module's source; the
# copy itself (phydm_la_access_tx_pkt_buf) is never a stub.
#
#   make check          every case under ASan and UBSan
#   make mutants        break a bound one way at a time in a scratch copy;
#                       every one must fail
#
CC ?= cc
HAL ?= ../../hal
PHYDM ?= $(HAL)/phydm
TOPMK ?= ../../Makefile

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
# -Wno-unused-parameter: the cut functions take the driver's plumbing
# (used, output, out_len) that the printed cases here do not fill
WARN := -Wall -Wextra -Werror -Wshadow -Wno-unused-parameter
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote $(PHYDM)
OUT := la_bound_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c la_shim.h la_extract.h $(PHYDM)/phydm_adc_sampling.h $(PHYDM)/phydm_la_bound.h
	$(CC) $(CFLAGS) -o $@ main.c

# The capture functions, cut out whole, and the facts of the tree the test
# reads through its shim. Every constant the shim hardcodes is checked here;
# every premise a case rests on is checked against the cut source, so the
# test cannot silently rot when the driver moves.
la_extract.h: $(PHYDM)/phydm_adc_sampling.c $(PHYDM)/phydm_adc_sampling.h la_shim.h \
	$(TOPMK) $(PHYDM)/phydm_features_ce.h $(PHYDM)/phydm_types.h \
	$(PHYDM)/phydm_pre_define.h $(PHYDM)/phydm_regtable.h $(PHYDM)/phydm.h
	@# the module builds for the CE host, the 8814A alone, and takes the
	@# capture only through CONFIG_RTW_LA_CAPTURE_UNSAFE
	@grep -Fq 'DM_ODM_SUPPORT_TYPE=0x04' $(TOPMK) || \
		{ echo "the module is not built with DM_ODM_SUPPORT_TYPE=0x04"; exit 1; }
	@grep -Eq '^CONFIG_RTL8814A[[:space:]]*=[[:space:]]*y' $(TOPMK) || \
		{ echo "the default build is not the 8814A"; exit 1; }
	@for c in RTL8822B RTL8821C RTL8814B RTL8192F; do \
		grep -Eq "^CONFIG_$$c[[:space:]]*=[[:space:]]*n" $(TOPMK) || \
			{ echo "the default build no longer leaves $$c out"; exit 1; }; done
	@for c in RTL8197F RTL8198F RTL8195B RTL8812F; do \
		! grep -Eq "^CONFIG_$$c[[:space:]]*=[[:space:]]*y" $(TOPMK) || \
			{ echo "the default build no longer leaves $$c out"; exit 1; }; done
	@grep -Eq 'RTL8814A_SUPPORT[[:space:]]*&&[[:space:]]*defined\(CONFIG_RTW_LA_CAPTURE_UNSAFE\)' \
		$(PHYDM)/phydm_features_ce.h || \
		{ echo "the 8814A capture is no longer gated on CONFIG_RTW_LA_CAPTURE_UNSAFE"; exit 1; }
	@# the shim's host, chip identity and registers are the tree's
	@grep -Eq '^#[[:space:]]*define[[:space:]]+ODM_AP[[:space:]]+0x01' $(PHYDM)/phydm_types.h || \
		{ echo "phydm_types.h: ODM_AP is not 0x01"; exit 1; }
	@grep -Eq '^#[[:space:]]*define[[:space:]]+ODM_WIN[[:space:]]+0x08' $(PHYDM)/phydm_types.h || \
		{ echo "phydm_types.h: ODM_WIN is not 0x08"; exit 1; }
	@grep -Eq '^#[[:space:]]*define[[:space:]]+ODM_CE[[:space:]]+0x04' $(PHYDM)/phydm_types.h || \
		{ echo "phydm_types.h: ODM_CE is not 0x04"; exit 1; }
	@for ic in 8814A:5 8822B:7 8197F:12 8821C:13 8814B:14 8198F:15 8192F:17 8822C:18 8195B:19 8812F:20 8197G:21; do \
		n=$${ic%%:*}; b=$${ic##*:}; \
		grep -Eq "^[[:space:]]*ODM_RTL$$n[[:space:]]*=[[:space:]]*BIT\($$b\)," $(PHYDM)/phydm_pre_define.h || \
			{ echo "phydm_pre_define.h: ODM_RTL$$n is not BIT($$b)"; exit 1; }; done
	@for r in 0x0106 0x0140 0x7c0 0x7f0 0x8000; do \
		grep -Eq "^#[[:space:]]*define[[:space:]]+R_$$r[[:space:]]+$$r" $(PHYDM)/phydm_regtable.h || \
			{ echo "phydm_regtable.h: R_$$r moved"; exit 1; }; done
	@tr -s '\t ' ' ' < $(PHYDM)/phydm.h | \
		grep -Fq '#define DIFF_2(_x_, _y_) ((_x_ >= _y_) ? (_x_ - _y_) : (_y_ - _x_))' || \
		{ echo "phydm.h: DIFF_2 is not the absolute difference"; exit 1; }
	@# the buffer fields are bytes, and the 8814A geometry is the one the
	@# cases copy into a heap buffer of exactly that size
	@for f in '\*octet;' 'length;' 'buffer_size;' 'start_pos;' 'end_pos;'; do \
		grep -Eq "u32[[:space:]]+$$f" $(PHYDM)/phydm_adc_sampling.h || \
			{ echo "phydm_adc_sampling.h: no u32 field for $$f"; exit 1; }; done
	@awk '/case ODM_RTL8814A:/ { f = NR } \
	     f && NR == f + 1 && /buff_size_base = 0x10000;/ { a = 1 } \
	     f && NR == f + 2 && /end_pos_tmp = 0x40000;/ { b = 1 } \
	     END { exit !(a && b) }' $(PHYDM)/phydm_adc_sampling.c || \
		{ echo "phydm_adc_sampling.c: the 8814A geometry is not 0x10000 below 0x40000"; exit 1; }
	@awk '/^phydm_la_(access_tx_pkt_buf|get_tx_pkt_buf|buffer_print|adc_smp_start|set)\(/ { p = 1; print "void " $$0; next } \
	     /^void phydm_la_(access_tx_pkt_buf|get_tx_pkt_buf|buffer_print|adc_smp_start|set)\(/ { p = 1 } \
	     p { print } \
	     p && /^}/ { p = 0; print "" }' $(PHYDM)/phydm_adc_sampling.c > $@
	@grep -q '^void phydm_la_access_tx_pkt_buf' $@ && grep -q '^void phydm_la_get_tx_pkt_buf' $@ && \
	 grep -q '^void phydm_la_buffer_print' $@ && grep -q '^void phydm_la_adc_smp_start' $@ && \
	 grep -q '^void phydm_la_set' $@ || { echo "la_extract.h: markers not found"; rm -f $@; exit 1; }
	@awk '/^void phydm_la_get_tx_pkt_buf/,/^}/' $@ | \
		grep -qF 'odm_memory_set(dm, buf->octet, 0, buf->length);' || \
		{ echo "the copy no longer zeroes the buffer first"; rm -f $@; exit 1; }
	@awk '/^void phydm_la_get_tx_pkt_buf/,/^}/' $@ | \
		grep -qF 'value32 = odm_read_4byte(dm, R_0x7c0);' || \
		{ echo "the LA report is no longer read from 0x7c0"; rm -f $@; exit 1; }

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) la_extract.h *.dSYM mutant.*
