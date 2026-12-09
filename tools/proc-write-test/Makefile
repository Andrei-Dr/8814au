# SPDX-License-Identifier: GPL-2.0
#
# User-space test of rtw_proc_write_str() (include/rtw_proc_write.h), the
# copy of a write to a proc file into the handler's string buffer. It
# compiles the driver's header as it is.
#
#   make check          every count around the buffer size (0, 1, size - 2,
#                       size - 1, size, size + 1) for the buffer sizes the
#                       handlers declare, a NULL user pointer and a failing
#                       copy, on heap blocks of exact size under ASan and
#                       UBSan: a byte past either block ends the run; a
#                       pointer or a wide array as the buffer must not
#                       compile; and in the two files of proc write
#                       handlers no copy_from_user() is left outside the
#                       helper but the RX self-test's copy into its skb, and
#                       no "count > sizeof(" bound (a write of the buffer's
#                       exact size has no room for the terminator)
#                       and rtw_wowlan_parser_pattern_cmd(), cut out of its
#                       source file, on patterns up to and past
#                       MAX_WKFM_PATTERN_SIZE bytes, with the content and
#                       mask in heap blocks of their exact size
#                       and rtw_efuse_cmd_from_user(), cut out of its source
#                       file, on command strings up to and past the reply
#                       block of the efuse private ioctls, a heap block of
#                       its exact size; the two efuse handlers have no copy
#                       from user space left outside it, and the ioctls they
#                       are called through declare a reply of that size;
#                       the most bytes a read command prints fill the block
#                       and no more, and each of the four read commands that
#                       print a caller's count of bytes has that bound
#                       and rtw_priv_set_str(), cut out of its source file,
#                       on every stated length and every command name of the
#                       p2p_set, tdls and pm_set dispatchers (read out of the source
#                       with what they take off the length), in a heap block
#                       of the size the ioctl declares that holds no
#                       terminator; and in the source of the private ioctl
#                       handlers, the bounds no test here can run: the two
#                       fake efuse map writes of the MP build, the length
#                       of the p2p_get2 device name, the SSIDs and command
#                       copies of p2p_set, p2p_get and p2p_get2, the tdls
#                       handlers
#                       and rtw_private_call(), rtw_private_gate() and the
#                       two tables of the private ioctls, cut out of their
#                       source file, with stub handlers: every number, odd
#                       and even, by the entry the kernel calls and by the
#                       driver's own dispatch by name, is refused without
#                       CAP_NET_ADMIN before a handler runs; a number with no
#                       handler has no entry; nothing else names the tables
#                       and rtw_ioctl(), the old-style ioctl entry, cut out
#                       of its source file: no number reaches anything
#                       without CAP_NET_ADMIN
#                       and the "realraw" and "btrealraw" commands of the
#                       efuse_get ioctl, cut out of their source file, three
#                       calls each, each with the map block the handler
#                       allocates and frees: every page is the map's bytes
#                       and the block freed is the one allocated; the page
#                       the five paged efuse dumps print, on every map length
#                       around the page size; and in the source, the blocks
#                       rtw_mp_efuse_get() frees are the pointers its
#                       allocations returned
#                       and the parse of a private command by name
#                       ("dbg 0 1", the SIOCDEVPRIVATE way in), cut out of
#                       _rtw_ioctl_wext_private() whole, on the declared
#                       count of numbers and past it, past the argument
#                       block, runs of spaces and tokens that are no number,
#                       and arguments copied back to the caller's buffer
#                       past the length it states, the caller's string and
#                       buffer and the block heap blocks of their exact
#                       sizes; and in the source, the block is
#                       allocated and freed at the size that bounds the
#                       parse, and a refused parse ends the command
#                       and the debug commands of the "rrm" private ioctl
#                       (CONFIG_RTW_80211K), cut out of core/rtw_rm.c whole,
#                       built with and without them: every command at every
#                       length the block holds, with the stations and
#                       measurements it lists, in a heap block of the
#                       ioctl's 1024 bytes; and in the source, the block is
#                       that size, every reply goes through the bounded
#                       rm_dbg_print(), and rtw_wx_priv_rrm() ends the
#                       command before anything reads it
#   make mutants      take one bound or rule at a time out of a scratch
#                       copy of the handlers' source file; every such run
#                       of make check must fail
#
CC ?= cc
INC ?= ../../include
DRV ?= ../..
HANDLERS := $(DRV)/core/rtw_debug.c $(DRV)/os_dep/linux/rtw_proc.c

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
CFLAGS := -std=gnu11 -O1 -g -fno-omit-frame-pointer $(WARN) $(SAN) -iquote . -iquote $(INC)
OUT := proc_write_test
WOW := wow_pattern_test
EFUSE := efuse_cmd_test
P2P := p2p_set_test
CORE ?= ../../core
OSDEP ?= ../../os_dep/linux

PRIV := priv_gate_test
RAW := efuse_raw_test
WEXT := wext_args_test
ENTRY := ioctl_entry_test
RRM := rrm_dbg_test
SETPRIV := set_priv_test

.PHONY: check reject sources privgate ioctlentry mutants clean

check: $(OUT) $(WOW) $(EFUSE) $(P2P) $(RAW) $(WEXT) reject sources privgate ioctlentry $(RRM) $(SETPRIV)
	./$(OUT)
	./$(WOW)
	./$(EFUSE)
	./$(P2P)
	./$(RAW)
	@awk -v check=1 -f efuse_raw.awk $(OSDEP)/ioctl_linux.c
	./$(WEXT)
	@awk -v check=1 -f wext_args.awk $(OSDEP)/ioctl_linux.c
	./$(RRM)
	./$(RRM)0
	@awk -v check=1 -f rrm_dbg.awk $(INC)/rtw_rm.h $(CORE)/rtw_rm.c $(OSDEP)/ioctl_linux.c
	./$(SETPRIV)

$(OUT): main.c shim.h $(INC)/rtw_proc_write.h
	$(CC) $(CFLAGS) -o $@ main.c

$(WOW): wow_test.c wow_extract.h $(INC)/rtw_pwrctrl.h
	@grep -q '^#define MAX_WKFM_SIZE[[:space:]]*16[[:space:]]' $(INC)/rtw_pwrctrl.h && \
	grep -q '^#define MAX_WKFM_PATTERN_SIZE[[:space:]]*128$$' $(INC)/rtw_pwrctrl.h || \
		{ echo "$(WOW): the sizes in $(INC)/rtw_pwrctrl.h are not the test's"; exit 1; }
	$(CC) $(CFLAGS) -Wno-pointer-sign -Wno-unused-variable -o $@ wow_test.c

# The parser, cut out of its source file whole.
wow_extract.h: $(CORE)/rtw_wlan_util.c
	awk '/^bool rtw_wowlan_parser_pattern_cmd\(/ { p = 1; sub(/^bool/, "static bool") } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q 'rtw_wowlan_parser_pattern_cmd(' $@ && grep -q '^}' $@ || \
		{ echo "wow_extract.h: the parser not found in $<"; rm -f $@; exit 1; }

$(EFUSE): efuse_cmd_test.c efuse_cmd_extract.h shim.h $(INC)/rtw_proc_write.h
	$(CC) $(CFLAGS) -o $@ efuse_cmd_test.c

# The bound and the copy, cut out of their source file whole. The handlers
# that use them must have no copy of their own left, and the private ioctls
# they are called through (SIOCIWFIRSTPRIV + 0x0F, and + 0x1B outside MP
# builds) must declare the reply size the bound is.
efuse_cmd_extract.h: $(OSDEP)/ioctl_linux.c
	awk '/^#define RTW_EFUSE_(EXTRA_SIZE|REPLY_BYTES)/ { print } /^static int rtw_efuse_cmd_from_user\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^#define RTW_EFUSE_EXTRA_SIZE[[:space:]]*IW_PRIV_SIZE_MASK$$' $@ && grep -q '^static int rtw_efuse_cmd_from_user(' $@ && grep -q '^}' $@ || \
		{ echo "efuse_cmd_extract.h: the copy not found in $<"; rm -f $@; exit 1; }
	@if grep -n 'copy_from_user(extra' $<; then \
		echo "efuse_cmd_extract.h: a copy into the reply block outside rtw_efuse_cmd_from_user()"; rm -f $@; exit 1; fi
	@n=$$(grep -c 'rtw_efuse_cmd_from_user(extra, wrqu)' $<); [ "$$n" = 2 ] || \
		{ echo "efuse_cmd_extract.h: $$n efuse handlers copy through rtw_efuse_cmd_from_user(), not 2"; rm -f $@; exit 1; }
	@n=$$(grep -c 'if (cnts > RTW_EFUSE_REPLY_BYTES(' $<); [ "$$n" = 4 ] || \
		{ echo "efuse_cmd_extract.h: $$n of the 4 efuse read commands that print a caller's count of bytes bound it by the reply block"; rm -f $@; exit 1; }
	@grep -q '{ SIOCIWFIRSTPRIV + 0x0F, IW_PRIV_TYPE_CHAR | 1024, IW_PRIV_TYPE_CHAR | IW_PRIV_SIZE_MASK , ""}' $< && \
	grep -q '{SIOCIWFIRSTPRIV + 0x1B, IW_PRIV_TYPE_CHAR | 128, IW_PRIV_TYPE_CHAR | IW_PRIV_SIZE_MASK, "efuse_get"}' $< || \
		{ echo "efuse_cmd_extract.h: the reply size of the efuse ioctls in $< is not IW_PRIV_SIZE_MASK"; rm -f $@; exit 1; }
	@awk '/^static int rtw_mp_efuse_set\(/ { p = 1 } \
	     p && /^\t\tif \(addr \+ cnts > sizeof\(pEfuseHal->fake(BT)?EfuseModifiedMap\)\) \{$$/ { \
	          m = $$0; sub(/^.*pEfuseHal->/, "", m); sub(/\).*$$/, "", m); c = 1; next } \
	     p && c == 1 { c = /^\t\t\terr = -EINVAL;$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\t\tgoto exit;$$/ ? 3 : 0; next } \
	     p && c == 3 { c = /^\t\t\}$$/ ? 4 : 0; next } \
	     p && /ModifiedMap\[addr \+ jj\] = key_2char2num\(tmp\[2\]/ { \
	          n++; w = $$0; sub(/^.*pEfuseHal->/, "", w); sub(/\[.*$$/, "", w); if (c >= 4 && w == m) ok++; c = 0; next } \
	     p && c >= 4 { if (++c > 6) c = 0 } \
	     p && /^}/ { exit } \
	     END { exit !(n == 2 && ok == 2) }' $< || \
		{ echo "efuse_cmd_extract.h: a fake efuse map is written at the caller's address without the bound of that map right ahead of the loop (wlwfake, btwfake)"; rm -f $@; exit 1; }

$(RAW): efuse_raw_test.c efuse_raw_extract.h
	$(CC) $(CFLAGS) -o $@ efuse_raw_test.c

# The two raw dump commands of rtw_mp_efuse_get(), cut out of their source
# file whole, and the page they print (efuse_raw.awk).
efuse_raw_extract.h: $(OSDEP)/ioctl_linux.c efuse_raw.awk
	awk -f efuse_raw.awk $< > $@
	@[ "$$(grep -c '^static int efuse_get_' $@)" = 2 ] || \
		{ echo "efuse_raw_extract.h: the realraw and btrealraw commands not found in $<"; rm -f $@; exit 1; }
	@grep -Eq '^#define[[:space:]]+EFUSE_BT_MAX_MAP_LEN[[:space:]]+1024$$' $(INC)/rtw_efuse.h || \
		{ echo "efuse_raw_extract.h: EFUSE_BT_MAX_MAP_LEN in $(INC)/rtw_efuse.h is not the test's 1024"; rm -f $@; exit 1; }

# With the debug commands and without them (RM_SUPPORT_IWPRIV_DBG 0, where
# the stubs and the command's locals are unused). The commands leave a
# parameter and a variable unused, as the kernel's warnings allow.
RRM_WARN := -Wno-unused-parameter -Wno-unused-but-set-variable
$(RRM): rrm_dbg_test.c rrm_dbg_extract.h
	$(CC) $(CFLAGS) $(RRM_WARN) -o $@ rrm_dbg_test.c
	$(CC) $(CFLAGS) $(RRM_WARN) -Wno-unused-function -Wno-unused-variable -DRM_SUPPORT_IWPRIV_DBG=0 -o $@0 rrm_dbg_test.c

# The debug commands of the "rrm" private ioctl, cut out of core/rtw_rm.c
# whole (rrm_dbg.awk).
rrm_dbg_extract.h: $(INC)/rtw_rm.h $(CORE)/rtw_rm.c rrm_dbg.awk
	awk -f rrm_dbg.awk $(INC)/rtw_rm.h $(CORE)/rtw_rm.c > $@ || { cat $@; rm -f $@; exit 1; }

$(WEXT): wext_args_test.c wext_args_extract.h
	$(CC) $(CFLAGS) -o $@ wext_args_test.c

# The parse of a private command by name in _rtw_ioctl_wext_private(), cut
# out of its source file whole, and its helpers (wext_args.awk).
wext_args_extract.h: $(OSDEP)/ioctl_linux.c wext_args.awk
	awk -f wext_args.awk $< > $@ || { cat $@; rm -f $@; exit 1; }

$(P2P): p2p_set_test.c p2p_set_extract.h p2p_set_names.h tdls_names.h pm_set_names.h
	$(CC) $(CFLAGS) -o $@ p2p_set_test.c

# The rule that makes a "p2p_set", "tdls" or "pm_set" command a string inside
# its stated length, cut out of its source file whole, and the three
# dispatchers' tables: each command name they compare with and what they take
# off the length for that name.
p2p_set_extract.h: $(OSDEP)/ioctl_linux.c
	awk '/^#define RTW_(P2P|TDLS|PM)_SET_SIZE/ { print } /^static int rtw_priv_set_str\(/ { p = 1 } p { print } p && /^}/ { p = 0 }' $< > $@
	@grep -q '^#define RTW_P2P_SET_SIZE[[:space:]]*1024$$' $@ && grep -q '^#define RTW_TDLS_SET_SIZE[[:space:]]*64$$' $@ && \
	grep -q '^#define RTW_PM_SET_SIZE[[:space:]]*64$$' $@ && \
	grep -q '^static int rtw_priv_set_str(' $@ && grep -q '^}' $@ || \
		{ echo "p2p_set_extract.h: the rule not found in $<"; rm -f $@; exit 1; }
	@grep -q 'IW_PRIV_TYPE_CHAR | 1024, 0, "p2p_set"' $< && grep -q 'IW_PRIV_TYPE_CHAR  | 64, 0, "tdls"' $< && \
	grep -q 'IW_PRIV_TYPE_CHAR | 64, 0, "pm_set"' $< || \
		{ echo "p2p_set_extract.h: the blocks of p2p_set, tdls and pm_set in $< are not 1024, 64 and 64 bytes"; rm -f $@; exit 1; }
	@if awk '/^static int rtw_tdls_(dump_ch|off_ch_num|ch_offset)\(/,/^}/' $< | grep -n 'extra\[wrqu->data.length\]'; then \
		echo "p2p_set_extract.h: a tdls handler writes a terminator one byte behind the stated length"; rm -f $@; exit 1; fi
	@if awk '/^static int rtw_tdls_get(sta)?\(/,/^}/' $< | grep -n 'memcmp(wrqu->data.pointer\|(char \*) *wrqu->data.pointer'; then \
		echo "p2p_set_extract.h: tdls_get reads its caller's pointer without a copy from user space"; rm -f $@; exit 1; fi
	@awk '/^static int rtw_tdls_getsta\(/ { p = 1 } \
	     p && /^\tchar charmac\[17 \+ 1\] = "";$$/ { ended = 1 } \
	     p && /copy_from_user\(charmac, wrqu->data\.pointer \+ 9, sizeof\(charmac\) - 1\)/ { copied = 1; next } \
	     p && /charmac\[|\(charmac,|charmac =|&charmac/ && !/^\tchar charmac\[17 \+ 1\] = "";$$/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ended && copied && !bad) }' $< || \
		{ echo "p2p_set_extract.h: tdls_get tdls_sta= prints the address it copied from its caller as a string with no terminator behind it"; rm -f $@; exit 1; }
	@awk '/^static int rtw_get_ap_info\(/ { p = 1 } \
	     p && /^\tchar data\[32 \+ 1\] = "";$$/ { ended = 1; next } \
	     p && /copy_from_user\(data, / { n++; if (/copy_from_user\(data, pdata->pointer, 32\)/) copied = 1; next } \
	     p && /[^a-z_>.]data\[|\(data, [^b]|[^a-z_>.]data = / { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ended && copied && n == 1 && !bad) }' $< || \
		{ echo "p2p_set_extract.h: apinfo prints the bytes it copied from its caller as a string with no terminator behind them"; rm -f $@; exit 1; }
	@awk '/^static int rtw_wx_read32\(/ { p = 1 } \
	     p && /^\tptmp = \(u8 \*\)rtw_zmalloc\(len \+ 1\);$$/ { ended = 1; next } \
	     p && /^\tif \(copy_from_user\(ptmp, p->pointer, len\)\) \{$$/ { copied = 1; next } \
	     p && /ptmp = |copy_from_user\(/ { bad = 1 } \
	     p && /rtw_mfree\(ptmp, len \+ 1\);/ { freed = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ended && copied && freed && !bad) }' $< || \
		{ echo "p2p_set_extract.h: the read ioctl parses the bytes it copied from its caller as a string with no terminator behind them"; rm -f $@; exit 1; }
	@grep -q '^#define RTW_WRITE_SET_SIZE[[:space:]]*0x7FF$$' $< && grep -q 'IW_PRIV_TYPE_CHAR | 0x7FF, 0, "write"' $< && \
	awk '/^static int rtw_wx_write32\(/ { p = 1 } \
	     p && /^\tret = rtw_priv_set_str\(extra, wrqu->data\.length, RTW_WRITE_SET_SIZE\);$$/ { c = 1; next } \
	     p && c == 1 { c = /^\tif \(ret\)$$/ ? 2 : 0; next } \
	     p && c == 2 { c = /^\t\treturn ret;$$/ ? 3 : 0; next } \
	     p && /sscanf\(extra,/ { if (c == 3) ok = 1; else bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $< || \
		{ echo "p2p_set_extract.h: the write ioctl parses its block as a string before the stated length has ended it, or the block is not the size the ioctl declares"; rm -f $@; exit 1; }
	@grep -q 'if (len > sizeof(pwdinfo->nego_ssid))' $< && \
	grep -q 'wrqu->data.length - 36 > sizeof(pinvite_req_info->go_ssid)' $< || \
		{ echo "p2p_set_extract.h: an SSID of a p2p_set command in $< is copied without the size of its field"; rm -f $@; exit 1; }
	@awk '/^static int rtw_p2p_get2\(/,/^}/' $< > $@.get2; \
	grep -q 'char buffer\[64\] = "";' $@.get2 && grep -q 'if (!rtw_proc_write_str(buffer, wrqu->data.pointer, wrqu->data.length))' $@.get2 && \
	! grep -q 'copy_from_user\|rtw_malloc' $@.get2 && grep -q 'IW_PRIV_TYPE_CHAR | 64, IW_PRIV_TYPE_CHAR | 64 , "p2p_get2"' $<; r=$$?; rm -f $@.get2; [ $$r = 0 ] || \
		{ echo "p2p_set_extract.h: p2p_get2 in $< does not copy its command into a zeroed array of the declared size"; rm -f $@; exit 1; }
	@if awk '/^static int rtw_p2p_get\(/,/^}/' $< | grep -n 'memcmp(wrqu->data.pointer\|(char \*) wrqu->data.pointer'; then \
		echo "p2p_set_extract.h: p2p_get reads its caller's pointer without a copy from user space"; rm -f $@; exit 1; fi
	@awk '/^static int rtw_p2p_get_device_name\(/ { p = 1 } \
	     p && /^\t\t\t\t\tif \(dev_len > sizeof\(dev_name\)\)$$/ { c = 1; next } \
	     p && c == 1 { c = /^\t\t\t\t\t\tdev_len = sizeof\(dev_name\);$$/ ? 2 : 0; next } \
	     p && c == 2 { if (/^\t\t\t\t\tsprintf\(dev_name_str, "\\n\\nN=%\.\*s", \(int\)dev_len, dev_name\);$$/) ok = 1; c = 0 } \
	     p && /N=%s/ { bad = 1 } \
	     p && /^}/ { exit } \
	     END { exit !(ok && !bad) }' $< || \
		{ echo "p2p_set_extract.h: p2p_get2 devN prints the device name, which has no terminator, without its length"; rm -f $@; exit 1; }

# NAMES_AWK, with fn (the dispatcher) and size (its block) set: one line
# "{ name, characters compared, taken off the length }" for each name.
NAMES_AWK = $$0 ~ "^static int " fn "\\(" { p = 1 } \
	p && /ret = rtw_priv_set_str\(extra, wrqu->data.length, / { if (index($$0, size)) ruled = 1 } \
	p && /_rtw_memcmp\(extra, "/ { \
		if (!ruled) { print "\#error a name compared before the rule"; } \
		if (name != "") printf "\t{ %s, %s, 0 },\n", name, n; \
		name = $$0; sub(/^.*_rtw_memcmp\(extra, /, "", name); n = name; \
		sub(/,.*$$/, "", name); sub(/^[^,]*, /, "", n); sub(/\).*$$/, "", n) } \
	p && /wrqu->data.length -= [0-9]+;/ { \
		off = $$0; sub(/^.*-= /, "", off); sub(/;.*$$/, "", off); \
		printf "\t{ %s, %s, %s },\n", name, n, off; name = "" } \
	p && /^}/ { if (name != "") printf "\t{ %s, %s, 0 },\n", name, n; p = 0 }

p2p_set_names.h: $(OSDEP)/ioctl_linux.c
	awk -v fn=rtw_p2p_set -v size=RTW_P2P_SET_SIZE '$(NAMES_AWK)' $< > $@
	@[ "$$(grep -c '^	{ "' $@)" -ge 14 ] && ! grep -q '#error' $@ || \
		{ echo "p2p_set_names.h: the dispatcher of p2p_set in $< is not as expected"; cat $@; rm -f $@; exit 1; }

tdls_names.h: $(OSDEP)/ioctl_linux.c
	awk -v fn=rtw_tdls -v size=RTW_TDLS_SET_SIZE '$(NAMES_AWK)' $< > $@
	@[ "$$(grep -c '^	{ "' $@)" -ge 13 ] && ! grep -q '#error' $@ || \
		{ echo "tdls_names.h: the dispatcher of tdls in $< is not as expected"; cat $@; rm -f $@; exit 1; }

pm_set_names.h: $(OSDEP)/ioctl_linux.c
	awk -v fn=rtw_pm_set -v size=RTW_PM_SET_SIZE '$(NAMES_AWK)' $< > $@
	@[ "$$(grep -c '^	{ "' $@)" -ge 7 ] && ! grep -q '#error' $@ || \
		{ echo "pm_set_names.h: the dispatcher of pm_set in $< is not as expected"; cat $@; rm -f $@; exit 1; }
	@awk '/^static int rtw_pm_set\(/ { p = 1; next } \
	     p && c == 0 && /^\tret = rtw_priv_set_str\(extra, wrqu->data\.length, RTW_PM_SET_SIZE\);$$/ { c = 1; next } \
	     p && c == 0 && /extra/ && !/char \*extra\)$$/ { bad = 1 } \
	     p && c == 1 { c = /^\tif \(ret\)$$/ ? 2 : -1; next } \
	     p && c == 2 { c = /^\t\treturn ret;$$/ ? 3 : -1; next } \
	     p && /^}/ { exit } \
	     END { exit !(c == 3 && !bad) }' $< || \
		{ echo "pm_set_names.h: pm_set reads its block before the stated length has ended the string, or goes on when it did not"; rm -f $@; exit 1; }

# The dispatch of the private ioctls, cut out of its source file whole: the
# handlers' table, the table the kernel calls through, rtw_private_call() and
# rtw_private_gate(). The test runs once for each set of options the handlers'
# table depends on. In the source, nothing outside the cut names the handlers'
# table, the kernel's table is named only where it is registered, and the
# driver's own dispatch by name calls rtw_private_call().
privgate: priv_gate_test.c priv_gate_extract.h
	@for o in "" "-DCONFIG_MP_INCLUDED" "-DMP_IOCTL_HDL -DCONFIG_RTW_80211K"; do \
		$(CC) $(CFLAGS) $$o -o $(PRIV) priv_gate_test.c && ./$(PRIV) || exit 1; done

priv_gate_extract.h: $(OSDEP)/ioctl_linux.c
	awk '/^static iw_handler rtw_private_impl\[\] = \{$$/ { p = 1 } p { print } \
	     p && /^\treturn rtw_private_call\(dev, info, info->cmd, wrqu, extra\);$$/ { e = 1; next } \
	     p && e && /^}/ { exit }' $< > $@
	@grep -q '^static int rtw_private_call(' $@ && grep -q '^static iw_handler rtw_private_handler\[\] = {$$' $@ && \
	[ "$$(tail -1 $@)" = "}" ] || \
		{ echo "priv_gate_extract.h: the dispatch of the private ioctls not found in $<"; rm -f $@; exit 1; }
	@a=$$(grep -c 'rtw_private_impl' $<); b=$$(grep -c 'rtw_private_impl' $@); [ "$$a" = "$$b" ] || \
		{ echo "priv_gate_extract.h: the handlers of the private ioctls are reached outside rtw_private_call():"; \
		  grep -n 'rtw_private_impl' $<; rm -f $@; exit 1; }
	@a=$$(grep -c 'rtw_private_handler' $<); b=$$(grep -c 'rtw_private_handler' $@); \
	k=$$(grep -cE '^[[:space:]]+\.(private = rtw_private_handler|num_private = sizeof\(rtw_private_handler\) / sizeof\(iw_handler\)),$$' $<); \
	[ "$$k" = 2 ] && [ "$$a" = "$$((b + 2))" ] || \
		{ echo "priv_gate_extract.h: the table of gates is named elsewhere than where the kernel is given it:"; \
		  grep -n 'rtw_private_handler' $<; rm -f $@; exit 1; }
	@n=$$(awk '/^static int _rtw_ioctl_wext_private\(/ { p = 1 } \
	          p && /^\terr = rtw_private_call\(dev, NULL, priv_args\[k\]\.cmd, &wdata, extra\);$$/ { n++ } \
	          p && /^}/ { exit } END { print n + 0 }' $<); [ "$$n" = 1 ] || \
		{ echo "priv_gate_extract.h: the dispatch of a private ioctl by name does not call rtw_private_call()"; rm -f $@; exit 1; }

# The old-style ioctl entry, cut out of its source file whole. The kernel asks
# for no capability on the two device-private numbers it serves, so the check
# is its own, ahead of everything. The numbers the test goes by are checked
# against the source, and the two things behind those numbers have no other
# caller.
ioctlentry: ioctl_entry_test.c rtw_ioctl_extract.h
	@$(CC) $(CFLAGS) -o $(ENTRY) ioctl_entry_test.c && ./$(ENTRY)

rtw_ioctl_extract.h: $(OSDEP)/ioctl_linux.c $(INC)/ieee80211.h
	awk '/^int rtw_ioctl\(struct net_device \*dev, struct ifreq \*rq, int cmd\)$$/ { p = 1; sub(/^int/, "static int") } \
	     p { print } p && /^}/ { exit }' $< > $@
	@grep -q '^static int rtw_ioctl(' $@ && [ "$$(tail -1 $@)" = "}" ] || \
		{ echo "rtw_ioctl_extract.h: rtw_ioctl() not found in $<"; rm -f $@; exit 1; }
	@grep -Eq '^#define RTL_IOCTL_WPA_SUPPLICANT[[:space:]]+\(SIOCIWFIRSTPRIV\+30\)$$' $< && \
	grep -Eq '^#define RTL_IOCTL_HOSTAPD \(SIOCIWFIRSTPRIV \+ 28\)$$' $(INC)/ieee80211.h || \
		{ echo "rtw_ioctl_extract.h: the ioctl numbers of the test are not the source's"; rm -f $@; exit 1; }
	@a=$$(grep -c 'rtw_android_priv_cmd(' $<); b=$$(grep -c 'rtw_ioctl_wext_private(dev, rq)' $<); \
	c=$$(grep -c '_rtw_ioctl_wext_private(dev, &wrq_data)' $<); \
	[ "$$a" = 1 ] && [ "$$b" = 1 ] && [ "$$c" = 2 ] || \
		{ echo "rtw_ioctl_extract.h: the private commands by name or the Android commands have a caller besides rtw_ioctl() ($$a $$b $$c)"; \
		  rm -f $@; exit 1; }

# rtw_wx_set_priv(), the SIOCSIWPRIV handler, cut out of its source file whole
# as a CONFIG_ANDROID build compiles it, with the Android command names and
# rtw_android_cmdstr_to_num() it looks them up by.
$(SETPRIV): set_priv_test.c set_priv_extract.h
	$(CC) $(CFLAGS) -Wno-pointer-sign -Wno-unused-parameter -Wno-deprecated-declarations -o $@ set_priv_test.c

set_priv_extract.h: $(OSDEP)/ioctl_linux.c $(OSDEP)/rtw_android.c $(INC)/rtw_android.h
	{ awk '/^enum ANDROID_WIFI_CMD \{$$/ { p = 1 } p { print } p && /^};$$/ { exit }' $(INC)/rtw_android.h; \
	  awk '/^const char \*android_wifi_cmd_str\[ANDROID_WIFI_CMD_MAX\] = \{$$/ { p = 1; $$0 = "static " $$0 } \
	       p { print } p && /^};$$/ { p = 0 } \
	       /^int rtw_android_cmdstr_to_num\(char \*cmdstr\)$$/ { f = 1; $$0 = "static " $$0 } \
	       f { print } f && /^}/ { exit }' $(OSDEP)/rtw_android.c; \
	  awk '/^static int rtw_wx_set_priv\(struct net_device \*dev,$$/ { p = 1 } p { print } p && /^}/ { exit }' $<; } > $@
	@grep -q '^enum ANDROID_WIFI_CMD {' $@ && grep -q '^static const char \*android_wifi_cmd_str\[' $@ && \
	grep -q '^static int rtw_android_cmdstr_to_num(' $@ && grep -q '^static int rtw_wx_set_priv(' $@ && \
	[ "$$(tail -1 $@)" = "}" ] || \
		{ echo "set_priv_extract.h: the handler or the Android command table not found"; rm -f $@; exit 1; }

# The control must compile and each misuse must not.
reject: reject.c shim.h $(INC)/rtw_proc_write.h
	@$(CC) $(CFLAGS) -fsyntax-only -DREJECT=0 reject.c || \
		{ echo "reject: the control (a byte array) does not compile"; exit 1; }
	@for r in 1 2; do \
		if $(CC) $(CFLAGS) -fsyntax-only -DREJECT=$$r reject.c 2>/dev/null; then \
			echo "reject: REJECT=$$r compiles; the buffer bound is not taken from an array"; \
			exit 1; \
		fi; \
	done
	@echo "reject: a pointer and a wide array do not compile"

# The one copy left in the handler files is the RX self-test's, which copies
# into an skb under its own bound and parses nothing as a string.
sources:
	@for f in $(HANDLERS); do test -f $$f || { echo "sources: $$f missing"; exit 1; }; done
	@n=$$(cat $(HANDLERS) | grep -c 'copy_from_user('); \
	k=$$(cat $(HANDLERS) | grep -c 'copy_from_user(skb->data, buffer, count)'); \
	if [ "$$n" != 1 ] || [ "$$k" != 1 ]; then \
		echo "sources: a copy_from_user() outside rtw_proc_write_str():"; \
		grep -n 'copy_from_user(' $(HANDLERS) | grep -v 'copy_from_user(skb->data'; \
		exit 1; \
	fi
	@if grep -n 'count > sizeof(' $(HANDLERS); then \
		echo "sources: a bound above lets a write fill its buffer with no terminator"; \
		exit 1; \
	fi
	@echo "sources: every proc write handler copies through rtw_proc_write_str()"

mutants:
	sh ./mutants.sh

clean:
	rm -rf $(OUT) $(OUT).dSYM $(WOW) $(WOW).dSYM wow_extract.h $(EFUSE) $(EFUSE).dSYM efuse_cmd_extract.h \
		$(P2P) $(P2P).dSYM p2p_set_extract.h p2p_set_names.h tdls_names.h pm_set_names.h \
		$(PRIV) $(PRIV).dSYM priv_gate_extract.h $(RAW) $(RAW).dSYM efuse_raw_extract.h $(WEXT) $(WEXT).dSYM wext_args_extract.h $(ENTRY) $(ENTRY).dSYM rtw_ioctl_extract.h $(RRM) $(RRM).dSYM $(RRM)0 $(RRM)0.dSYM rrm_dbg_extract.h $(SETPRIV) $(SETPRIV).dSYM set_priv_extract.h mutant.*
