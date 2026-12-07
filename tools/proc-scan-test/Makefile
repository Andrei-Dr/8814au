# SPDX-License-Identifier: GPL-2.0
#
# User-space test of the word scans of two proc write handlers in
# os_dep/linux/rtw_proc.c that match the word against a list of commands:
# proc_set_sec_cam() and proc_set_kfree_bb_gain(). The declaration of the
# word buffer and the sscanf() line are cut out of the source file as they
# are.
#
#   make check          every command word scans back as itself, and a word
#                       that starts with a command but is longer (one, two
#                       or many more characters) scans to no command, under
#                       ASan and UBSan
#
CC ?= cc
DRV ?= ../..
SRC := $(DRV)/os_dep/linux/rtw_proc.c

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote .
OUT := proc_scan_test

.PHONY: check clean

check: $(OUT)
	./$(OUT)

$(OUT): main.c scan_extract.h
	$(CC) $(CFLAGS) -o $@ main.c

# The buffer and the scan of each handler, wrapped in a function that hands
# back the scanned word.
scan_extract.h: $(SRC)
	@{ \
	echo '/* cut out of $(SRC) by the Makefile */'; \
	echo 'static int cam_scan(const char *tmp, char *out, size_t size)'; \
	echo '{'; \
	echo '	unsigned char id_1 = 0, id_2 = 0;'; \
	awk '/^static ssize_t proc_set_sec_cam\(/ { p = 1 } \
	     p && /^\tchar cmd\[[0-9]+\];/ { print } \
	     p && /^\t\tint num = sscanf\(tmp, "%[0-9]+s %hhu %hhu", cmd, &id_1, &id_2\);$$/ { print } \
	     p && /^}/ { exit }' $<; \
	echo '	snprintf(out, size, "%s", num >= 1 ? cmd : "");'; \
	echo '	return num;'; \
	echo '}'; \
	echo 'static int kfree_scan(const char *c, char *out, size_t size)'; \
	echo '{'; \
	awk '/^static ssize_t proc_set_kfree_bb_gain\(/ { p = 1 } \
	     p && /^\tchar ch_band_Group\[[0-9]+\];/ { print } \
	     p && /^\t\tif \(sscanf\(c, "%[0-9]+s", ch_band_Group\) != 1\) \{$$/ { print } \
	     p && /^}/ { exit }' $<; \
	echo '		return 0;'; \
	echo '	}'; \
	echo '	snprintf(out, size, "%s", ch_band_Group);'; \
	echo '	return 1;'; \
	echo '}'; \
	} > $@
	@test "$$(grep -c 'sscanf(' $@)" = 2 && test "$$(grep -cE '^.char (cmd|ch_band_Group)\[' $@)" = 2 || \
		{ echo "scan_extract.h: a buffer or a scan not found in $(SRC)"; rm -f $@; exit 1; }

clean:
	rm -f $(OUT) scan_extract.h
