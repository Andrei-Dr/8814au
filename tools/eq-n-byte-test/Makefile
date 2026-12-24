# SPDX-License-Identifier: GPL-2.0
#
# User-space test of eqNByte(), the comparison the power limit table and the
# parameter files are parsed with. It compiles the function cut out of the
# driver's own source file, not a copy.
#
#   make check          every comparison the driver makes, against every
#                       string of the table and strings shorter than the
#                       count, each in a buffer of its exact size, under ASan
#                       and UBSan: a read past a string ends the run; and
#                       ParseQualifiedString() on lines and destinations of
#                       exact size: no byte behind either is touched
#                       and the line parser of the TX power tracking file on
#                       lines with and without a channel group; and the
#                       decoder of the encrypted parameter files on files it
#                       decodes and on bytes it refuses; and the reader of
#                       the MP efuse map and mask files on files that fit its
#                       buffer and files that do not; and the store of a TX
#                       power tracking line's values on lines with fewer and
#                       more values than a table of exact size has entries
#   make mutants        take one rule at a time out of a scratch copy of the
#                       driver's sources and require "make check" on it to
#                       fail with a failure line (mutants.sh)
#
CC ?= cc
HAL ?= ../../hal
CORE ?= ../../core

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := eq_n_byte_test

.PHONY: check mutants clean

check: $(OUT)
	./$(OUT)

mutants:
	sh ./mutants.sh

$(OUT): main.c eq_extract.h pqs_extract.h trk_extract.h dec_extract.h efr_extract.h swg_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# The function, cut out of its source file whole.
eq_extract.h: $(HAL)/hal_com.c
	awk '/^eqNByte\($$/ { p = 1; print "static BOOLEAN" } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^eqNByte($$' $@ && grep -q '^}' $@ || \
		{ echo "eq_extract.h: eqNByte() not found in $<"; rm -f $@; exit 1; }

# ParseQualifiedString(), which cuts the fields out of a line of a parameter
# file into the parsers' fixed buffers.
pqs_extract.h: $(HAL)/hal_com.c
	awk '/^ParseQualifiedString\($$/ { p = 1; print "static BOOLEAN" } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^ParseQualifiedString($$' $@ && grep -q '^}' $@ || \
		{ echo "pqs_extract.h: ParseQualifiedString() not found in $<"; rm -f $@; exit 1; }

# phy_ParseTxPwrTrackLine(), which cuts a line of the TX power tracking file
# into its fields.
trk_extract.h: $(HAL)/hal_com_phycfg.c
	awk '/^phy_ParseTxPwrTrackLine\($$/ { p = 1; print "static BOOLEAN" } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^phy_ParseTxPwrTrackLine($$' $@ && grep -q '^}' $@ || \
		{ echo "trk_extract.h: phy_ParseTxPwrTrackLine() not found in $<"; rm -f $@; exit 1; }

# phy_DecryptBBPgParaFile(), which decodes PHY_REG_PG.txt and TXPWR_LMT.txt
# in place before they are parsed.
dec_extract.h: $(HAL)/hal_com_phycfg.c
	awk '/^phy_DecryptBBPgParaFile\($$/ { p = 1; print "static " prev } p { print } p && /^}/ { p = 0 } { prev = $$0 }' $< > $@
	@grep -q '^phy_DecryptBBPgParaFile($$' $@ && grep -q '^}' $@ || \
		{ echo "dec_extract.h: phy_DecryptBBPgParaFile() not found in $<"; rm -f $@; exit 1; }

# rtw_efuse_file_read(), which reads the hex text of an efuse map or mask
# file for the MP ioctls.
efr_extract.h: $(CORE)/efuse/rtw_efuse.c
	awk '/^u8 rtw_efuse_file_read\(/ { p = 1; sub(/^u8/, "static u8") } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^static u8 rtw_efuse_file_read(' $@ && grep -q '^}' $@ || \
		{ echo "efr_extract.h: rtw_efuse_file_read() not found in $<"; rm -f $@; exit 1; }

# phy_StoreSwingTable(), which stores the values of a line of the TX power
# tracking file in the table the line names. Every store must take its bound
# from the table it is given.
swg_extract.h: $(HAL)/hal_com_phycfg.c
	awk '/^phy_StoreSwingTable\($$/ { p = 1; print "static void" } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^phy_StoreSwingTable($$' $@ && grep -q '^}' $@ || \
		{ echo "swg_extract.h: phy_StoreSwingTable() not found in $<"; rm -f $@; exit 1; }
	@grep -q 'phy_StoreSwingTable(_array, ARRAY_SIZE(_array) + BUILD_BUG_ON_ZERO(sizeof((_array)\[0\]) != 1), Data)' $< && \
	[ "$$(grep -c 'phy_StoreSwingTable(' $<)" = 2 ] && [ "$$(grep -c 'STORE_SWING_TABLE(pRFCalibrateInfo->' $<)" = 24 ] || \
		{ echo "swg_extract.h: a store in $< that does not take its bound from its table"; rm -f $@; exit 1; }

clean:
	rm -rf $(OUT) eq_extract.h pqs_extract.h trk_extract.h dec_extract.h efr_extract.h swg_extract.h *.dSYM mutant.*
