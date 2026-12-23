#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the checks can fail: take one bound or rule at a time out of a
# scratch copy of the driver's source, and require "make check" on that copy
# to fail. A mutant that survives means the bound is not held by anything; a
# pattern that no longer matches the source is an error too, so this list
# cannot silently rot.
#
# The scratch copy is a small tree of its own (the test directory and the
# files it reads), so that nothing a run cuts out of a mutated source is left
# behind in this directory.
#
# Each entry: name | file | perl substitution applied to the whole file.
set -u
cd "$(dirname "$0")" || exit 2
drv=${DRV:-../..}
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: C: main.c:30,
# wow_test.c:69,74, efuse_cmd_test.c:38, efuse_raw_test.c:87,
# p2p_set_test.c:51, priv_gate_test.c:80, ioctl_entry_test.c:104,111,
# rrm_dbg_test.c:251, set_priv_test.c:126-171,224-236, wext_args_test.c:136;
# Makefile:129-378 extract checks, 383,386 reject, 395-404 sources;
# efuse_raw.awk:75-94; wext_args.awk:103,112; rrm_dbg.awk:47,57
# a sanitizer report counts too: the test is built with -fsanitize, and
# mutants here remove a bound, a check or a free
MV_FAIL='^FAIL |^set_priv: (a second block|a block freed|[0-9]+ bytes copied)|^[a-z_0-9]+_(extract|names)\.h: |^wow_pattern_test: the sizes|^reject: (the control|REJECT=)|^sources: (.* missing$|a copy_from_user|a bound above)|^efuse_raw: (rtw_mp_efuse_get\(\) frees [a-z_]+(, | blocks, not 2)|[0-9]+ of the 5 |a pointer of )|^wext_args: the argument block of |^rrm_dbg: the reply block is not |^#error the (debug commands of rrm|parse of a private command) '
MV_FAIL=$MV_FAIL'|^==[0-9]+==ERROR: (Address|Leak)Sanitizer|: runtime error: '
. ../lib/mutant-verdict.sh
mv_init
only=${MUTANT_ONLY:-}

scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/t" "$tmp/src/core" "$tmp/src/os_dep/linux" "$tmp/src/include" || exit 2
	cp Makefile main.c reject.c shim.h wow_test.c efuse_cmd_test.c efuse_raw_test.c efuse_raw.awk wext_args_test.c wext_args.awk rrm_dbg_test.c rrm_dbg.awk p2p_set_test.c priv_gate_test.c ioctl_entry_test.c set_priv_test.c "$tmp/t/" || exit 2
	cp "$drv"/core/rtw_debug.c "$drv"/core/rtw_wlan_util.c "$drv"/core/rtw_rm.c "$tmp/src/core/" || exit 2
	cp "$drv"/os_dep/linux/rtw_proc.c "$drv"/os_dep/linux/ioctl_linux.c "$drv"/os_dep/linux/rtw_android.c "$tmp/src/os_dep/linux/" || exit 2
	cp "$drv"/include/rtw_proc_write.h "$drv"/include/rtw_pwrctrl.h "$drv"/include/ieee80211.h "$drv"/include/rtw_efuse.h "$drv"/include/rtw_rm.h "$drv"/include/rtw_android.h "$tmp/src/include/" || exit 2
}
# a removed rule may leave a variable unused: warnings are not the point here
passes() {
	make -s -C "$tmp/t" DRV=../src INC=../src/include CORE=../src/core OSDEP=../src/os_dep/linux WARN=-w check \
		>"$tmp/run.log" 2>&1
}

# The scratch copy must pass before anything is taken out of it: a copy that
# fails by itself would count every mutant as killed.
scratch
if ! passes; then
	echo "the scratch copy fails with nothing taken out (see $tmp/run.log)"
	exit 2
fi

mutant() {
	name=$1 file=$2 subst=$3
	case $name in *"$only"*) ;; *) return ;; esac
	scratch
	perl -0pi -e "$subst" "$tmp/src/$file"
	if cmp -s "$drv/$file" "$tmp/src/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
		return
	fi
	passes
	rc=$?
	mv_judge "$name" "$rc" "$tmp/run.log" "$tmp/build.log"
}

L=os_dep/linux/ioctl_linux.c
mutant "efuse: a command that fills the reply block taken" $L \
	's/if \(wrqu->length >= RTW_EFUSE_EXTRA_SIZE\)/if (wrqu->length > RTW_EFUSE_EXTRA_SIZE)/'
mutant "efuse: the command copied by the length the caller states" $L \
	's/\tif \(wrqu->length >= RTW_EFUSE_EXTRA_SIZE\)\n\t\treturn -E2BIG;\n//'
mutant "efuse: a handler copies its command itself" $L \
	's/(\tpEfuseHal = &pHalData->EfuseHal;\n\n)\terr = rtw_efuse_cmd_from_user\(extra, wrqu\);\n\tif \(err\)\n\t\treturn err;\n/$1\tif (copy_from_user(extra, wrqu->pointer, wrqu->length))\n\t\treturn -EFAULT;\n/'
mutant "efuse: rmap prints any count of bytes" $L \
	's/\t\t\/\* "0xNN " for each byte \*\/\n\t\tif \(cnts > RTW_EFUSE_REPLY_BYTES\(5\)\) \{\n\t\t\terr = -E2BIG;\n\t\t\tgoto exit;\n\t\t\}\n//'
mutant "efuse: wlwfake writes at any address" $L \
	's/\t\tif \(addr \+ cnts > sizeof\(pEfuseHal->fakeEfuseModifiedMap\)\) \{\n\t\t\terr = -EINVAL;\n\t\t\tgoto exit;\n\t\t\}\n//'
mutant "efuse: btwfake writes at any address" $L \
	's/\t\tif \(addr \+ cnts > sizeof\(pEfuseHal->fakeBTEfuseModifiedMap\)\) \{\n\t\t\terr = -EINVAL;\n\t\t\tgoto exit;\n\t\t\}\n//'
mutant "efuse: btwfake goes on to write behind a refused bound" $L \
	's/(\t\tif \(addr \+ cnts > sizeof\(pEfuseHal->fakeBTEfuseModifiedMap\)\) \{\n\t\t\terr = -EINVAL;\n)\t\t\tgoto exit;\n/$1/'
mutant "efuse: btwfake bounded by the size of the other map" $L \
	's/\t\tif \(addr \+ cnts > sizeof\(pEfuseHal->fakeBTEfuseModifiedMap\)\) \{/\t\tif (addr + cnts > sizeof(pEfuseHal->fakeEfuseModifiedMap)) {/'
mutant "p2p_set: the command is not ended inside its stated length" $L \
	's/\textra\[length - 1\] = .\\0.;\n//'
mutant "p2p_set: a stated length of 0 taken" $L \
	's/if \(length == 0 \|\| length > size\)/if (length > size)/'
mutant "p2p_set: a stated length past the block taken" $L \
	's/if \(length == 0 \|\| length > size\)/if (length == 0)/'
mutant "p2p_set: an ssid= of any length copied" $L \
	's/\tif \(len > sizeof\(pwdinfo->nego_ssid\)\)\n\t\treturn -EINVAL;\n//'
mutant "p2p_set: an invite= SSID of any length copied" $L \
	's/ \|\| wrqu->data\.length - 36 > sizeof\(pinvite_req_info->go_ssid\)//'
mutant "p2p_get: the name read at the caller's pointer" $L \
	's/if \(_rtw_memcmp\(cmd, "status", 6\)\)/if (_rtw_memcmp(wrqu->data.pointer, "status", 6))/'
mutant "p2p_get2: the command in a block of the caller's length" $L \
	's/\tchar buffer\[64\] = "";\n/\tchar buffer[1024] = "";\n/'
mutant "p2p_get2: the device name printed to its first zero byte" $L \
	's/sprintf\(dev_name_str, "\\n\\nN=%\.\*s", \(int\)dev_len, dev_name\);/sprintf(dev_name_str, "\\n\\nN=%s", dev_name);/'
mutant "p2p_get2: the device name printed by a length past its array" $L \
	's/\t\t\t\t\tif \(dev_len > sizeof\(dev_name\)\)\n\t\t\t\t\t\tdev_len = sizeof\(dev_name\);\n//'
mutant "tdls: a handler writes a terminator behind the stated length" $L \
	's/(static int rtw_tdls_dump_ch\([\s\S]*?)\t\/\* extra is a string: rtw_tdls\(\) ended it inside the stated length \*\/\n/$1\textra[wrqu->data.length] = 0x00;\n/'
mutant "tdls_get: the name read at the caller's pointer" $L \
	's/if \(_rtw_memcmp\(cmd, "ip", 2\)\)/if (_rtw_memcmp(wrqu->data.pointer, "ip", 2))/'
mutant "tdls_get: the address of tdls_sta= in an array with no room for a terminator" $L \
	's/\tchar charmac\[17 \+ 1\] = "";\n/\tchar charmac[17];\n/'
mutant "tdls_get: the address of tdls_sta= copied over its terminator" $L \
	's/copy_from_user\(charmac, wrqu->data\.pointer \+ 9, sizeof\(charmac\) - 1\)/copy_from_user(charmac, wrqu->data.pointer + 9, sizeof(charmac))/'
mutant "apinfo: the caller's bytes in an array with no room for a terminator" $L \
	's/\tchar data\[32 \+ 1\] = "";\n/\tchar data[32];\n/'
mutant "apinfo: the caller's bytes copied over the terminator" $L \
	's/copy_from_user\(data, pdata->pointer, 32\)/copy_from_user(data, pdata->pointer, sizeof(data))/'
mutant "read: the caller's bytes parsed in a block with no room for a terminator" $L \
	's/\tptmp = \(u8 \*\)rtw_zmalloc\(len \+ 1\);\n/\tptmp = (u8 *)rtw_zmalloc(len);\n/'
mutant "read: the byte behind the caller's is whatever the block held" $L \
	's/\tptmp = \(u8 \*\)rtw_zmalloc\(len \+ 1\);\n/\tptmp = (u8 *)rtw_malloc(len + 1);\n/'
mutant "read: the caller's bytes copied over the terminator" $L \
	's/\tif \(copy_from_user\(ptmp, p->pointer, len\)\) \{\n/\tif (copy_from_user(ptmp, p->pointer, len + 1)) {\n/'
mutant "write: the block parsed with nothing ending the string" $L \
	's/\tret = rtw_priv_set_str\(extra, wrqu->data\.length, RTW_WRITE_SET_SIZE\);\n\tif \(ret\)\n\t\treturn ret;\n//'
mutant "write: a refused length parsed all the same" $L \
	's/(\tret = rtw_priv_set_str\(extra, wrqu->data\.length, RTW_WRITE_SET_SIZE\);\n)\tif \(ret\)\n\t\treturn ret;\n/$1/'
mutant "write: the rule goes by a larger block than the ioctl declares" $L \
	's/#define RTW_WRITE_SET_SIZE\t0x7FF\n/#define RTW_WRITE_SET_SIZE\t0xFFF\n/'

# the one capability check of the private ioctls
mutant "private ioctl: no capability asked for" $L \
	's/\tif \(!capable\(CAP_NET_ADMIN\)\)\n\t\treturn -EPERM;\n\n(\treturn handler\(dev, info, wrqu, extra\);\n)/$1/'
mutant "private ioctl: another capability asked for" $L \
	's/\tif \(!capable\(CAP_NET_ADMIN\)\)\n(\t\treturn -EPERM;\n\n\treturn handler\(dev, info, wrqu, extra\);\n)/\tif (!capable(CAP_NET_RAW))\n$1/'
mutant "private ioctl: the capability asked for after the handler ran" $L \
	's/\tif \(!capable\(CAP_NET_ADMIN\)\)\n\t\treturn -EPERM;\n\n\treturn handler\(dev, info, wrqu, extra\);\n/\tif (handler(dev, info, wrqu, extra) < 0 || !capable(CAP_NET_ADMIN))\n\t\treturn -EPERM;\n\n\treturn 0;\n/'
mutant "private ioctl: an odd number's handler in the kernel's table itself" $L \
	's/\t\[0x1D\] = rtw_private_gate,\n/\t[0x1D] = rtw_test,\n/'
mutant "private ioctl: an even number's handler in the kernel's table itself" $L \
	's/\t\[0x00 \.\.\. 0x01\] = rtw_private_gate,\n/\t[0x00] = rtw_wx_write32,\n\t[0x01] = rtw_private_gate,\n/'
mutant "private ioctl: hostapd's number given an entry" $L \
	's/\t\[0x19 \.\.\. 0x1B\] = rtw_private_gate,\n/\t[0x19 ... 0x1C] = rtw_private_gate,\n/'
mutant "private ioctl: a number with a handler left out of the kernel's table" $L \
	's/\t\[0x13 \.\.\. 0x17\] = rtw_private_gate,\n/\t[0x13 ... 0x16] = rtw_private_gate,\n/'
mutant "private ioctl: a number without a handler is called" $L \
	's/(\thandler = rtw_private_impl\[cmd - SIOCIWFIRSTPRIV\];\n)\tif \(handler == NULL\)\n\t\treturn -EOPNOTSUPP;\n/$1/'
mutant "private ioctl: the number behind the table is looked up" $L \
	's/cmd - SIOCIWFIRSTPRIV >= ARRAY_SIZE\(rtw_private_impl\)\)/cmd - SIOCIWFIRSTPRIV > ARRAY_SIZE(rtw_private_impl))/'
mutant "private ioctl: a number below the first private one is looked up" $L \
	's/\tif \(cmd < SIOCIWFIRSTPRIV \|\| cmd - SIOCIWFIRSTPRIV >= /\tif ((int)(cmd - SIOCIWFIRSTPRIV) >= (int)/'
mutant "private ioctl: the dispatch by name calls the handler itself" $L \
	's/\terr = rtw_private_call\(dev, NULL, priv_args\[k\]\.cmd, &wdata, extra\);\n/\terr = rtw_private_impl[priv_args[k].cmd - SIOCIWFIRSTPRIV](dev, NULL, &wdata, extra);\n/'
mutant "private ioctl: the kernel is given the handlers' table" $L \
	's/\t\.private = rtw_private_handler,\n/\t.private = rtw_private_impl,\n/'

# the capability check of the old-style ioctl entry
mutant "ioctl entry: no capability asked for" $L \
	's/\tif \(!capable\(CAP_NET_ADMIN\)\)\n\t\treturn -EPERM;\n\n(\tswitch \(cmd\) \{\n\tcase RTL_IOCTL_WPA_SUPPLICANT:\n)/$1/'
mutant "ioctl entry: another capability asked for" $L \
	's/\tif \(!capable\(CAP_NET_ADMIN\)\)\n(\t\treturn -EPERM;\n\n\tswitch \(cmd\) \{\n\tcase RTL_IOCTL_WPA_SUPPLICANT:\n)/\tif (!capable(CAP_NET_RAW))\n$1/'
mutant "ioctl entry: the capability asked for ahead of the commands by name only" $L \
	's/\tif \(!capable\(CAP_NET_ADMIN\)\)\n\t\treturn -EPERM;\n\n(\tswitch \(cmd\) \{\n\tcase RTL_IOCTL_WPA_SUPPLICANT:\n.*?\tcase SIOCDEVPRIVATE:\n)/$1\t\tif (!capable(CAP_NET_ADMIN))\n\t\t\treturn -EPERM;\n/s'
mutant "ioctl entry: the capability asked for ahead of the Android commands only" $L \
	's/\tif \(!capable\(CAP_NET_ADMIN\)\)\n\t\treturn -EPERM;\n\n(\tswitch \(cmd\) \{\n\tcase RTL_IOCTL_WPA_SUPPLICANT:\n.*?\tcase \(SIOCDEVPRIVATE\+1\):\n)/$1\t\tif (!capable(CAP_NET_ADMIN))\n\t\t\treturn -EPERM;\n/s'
mutant "ioctl entry: the commands by name parsed from a second place" $L \
	's/(\tcase SIOCSIWMODE:\n\t\tret = rtw_wx_set_mode\(dev, NULL, &wrq->u, NULL\);\n)/\tcase SIOCSIWMODE:\n\t\tret = rtw_ioctl_wext_private(dev, rq);\n/'

# the paged efuse dumps of rtw_mp_efuse_get(): the block freed is the one allocated
mutant "efuse realraw: the map pointer moved to the page" $L \
	's/(\t\trtw_efuse_dump_page\(extra, rawdata, mapLen, &raw_order\);\n)/\t\trawdata += RTW_EFUSE_DUMP_PAGE * raw_order;\n\t\trtw_efuse_dump_page(extra, rawdata - RTW_EFUSE_DUMP_PAGE * raw_order, mapLen, &raw_order);\n/'
mutant "efuse btrealraw: the map pointer moved to the page" $L \
	's/(\t\trtw_efuse_dump_page\(extra, rawdata, mapLen, &bt_raw_order\);\n)/\t\trawdata += RTW_EFUSE_DUMP_PAGE * bt_raw_order;\n$1/'
mutant "efuse get: a freed block set a second time" $L \
	's/(\trawdata = rtw_zmalloc\(EFUSE_BT_MAX_MAP_LEN\);\n)/$1\tdata = data + 0;\n/'
mutant "efuse wlrfkmap: the page printed outside the helper" $L \
	's/\t\trtw_efuse_dump_page\(extra, efuse, mapLen, &fk_order\);\n/\t\tsprintf(extra, "\\n");\n/'
mutant "efuse dump: a page past the map is printed" $L \
	's/\tif \(shift >= map_len\)\n\t\tshift = 0;\n//'
mutant "efuse dump: a row read past the map" $L \
	's/for \(j = 0; j < 16 && i \+ j < cnt; j\+\+\)/for (j = 0; j < 16; j++)/'
mutant "efuse dump: the last page leaves the dump at a page" $L \
	's/(\t\t\*order = shift \/ RTW_EFUSE_DUMP_PAGE \+ 1;\n\t\} else\n)\t\t\*order = 0;/$1\t\t*order = 1;/'
mutant "efuse dump: a page larger than the reply holds" $L \
	's/^#define RTW_EFUSE_DUMP_PAGE\t0x200$/#define RTW_EFUSE_DUMP_PAGE\t0x400/m'

# the set arguments of a private command by name: the declared count and the block bound the parse
mutant "wext args: more numbers than the command declares are taken" $L \
	's/\tu32 max = set_args & IW_PRIV_SIZE_MASK;\n/\tu32 max = size;\n/'
mutant "wext args: more numbers than the block holds are taken" $L \
	's/\tif \(max > size \/ elem\)\n\t\tmax = size \/ elem;\n//'
mutant "wext args: one number past the bound is taken" $L \
	's/\t\tif \(n == max\)\n\t\t\treturn -E2BIG;\n/\t\tif (n > max)\n\t\t\treturn -E2BIG;\n/'
mutant "wext args: a token that is not a number is taken" $L \
	's/(\t\terr = kstrtoint\(str, 0, &temp\);\n)\t\tif \(err\)\n\t\t\treturn err;\n/$1/'
mutant "wext args: a run of spaces is a token" $L \
	's/\t\tif \(\*str == .\\0.\)\n\t\t\tcontinue;\n//'
mutant "wext args: the handler is told another count" $L \
	's/(\t\t\t\tgoto exit;\n)\t\t\twdata\.data\.length = count;\n/$1\t\t\twdata.data.length = count + 1;\n/'
mutant "wext args: a refused parse goes on to the handler" $L \
	's/(\t\t\t\t\t\t  &count, &buffer_len\);\n)\t\t\tif \(err\)\n\t\t\t\tgoto exit;\n/$1/'
mutant "wext args: a space skipped behind a name that ends the command" $L \
	's/\tif \(cmdlen > 0 && ptr\[cmdlen\] != .\\0.\)\n/\tif (cmdlen > 0)\n/'
mutant "wext args: arguments copied back past the caller's length" $L \
	's/\t\t\tif \(buffer_len > input_len\) \{\n\t\t\t\terr = -E2BIG;\n\t\t\t\tgoto exit;\n\t\t\t\}\n//'
mutant "wext args: the caller's length bound two bytes too far" $L \
	's/\t\t\tif \(buffer_len > input_len\) \{\n/\t\t\tif (buffer_len > input_len + 2) {\n/'
mutant "wext args: arguments past the caller's length copied back after the refusal" $L \
	's/(\t\t\tif \(buffer_len > input_len\) \{\n\t\t\t\terr = -E2BIG;\n)\t\t\t\tgoto exit;\n/$1/'
mutant "wext args: the block allocated smaller than the bound" $L \
	's/\tbuffer = rtw_zmalloc\(RTW_WEXT_PRIV_BUF_SIZE\);\n/\tbuffer = rtw_zmalloc(2048);\n/'
mutant "wext get: more arguments than the command declares printed" $L \
	's/\t\tif \(n > \(priv_args\[k\]\.get_args & IW_PRIV_SIZE_MASK\)\n\t\t    \|\| /\t\tif (/'
mutant "wext get: arguments past the block printed" $L \
	's/\n\t\t    \|\| \(u32\)n \* iw_priv_type_size\[\(priv_args\[k\]\.get_args & IW_PRIV_TYPE_MASK\) >> 12\] >\n\t\t       \(extra_size \? RTW_WEXT_PRIV_BUF_SIZE : sizeof\(wdata\)\)\) \{/) {/'
mutant "wext get: arguments in the request bounded by the argument block" $L \
	's/\(extra_size \? RTW_WEXT_PRIV_BUF_SIZE : sizeof\(wdata\)\)/(RTW_WEXT_PRIV_BUF_SIZE)/'
mutant "wext get: arguments counted as bytes" $L \
	's/\(u32\)n \* iw_priv_type_size\[\(priv_args\[k\]\.get_args & IW_PRIV_TYPE_MASK\) >> 12\] >/(u32)n >/'
mutant "wext get: a reply copied past the caller's length" $L \
	's/\t\tif \(output_len > input_len\) \{\n\t\t\terr = -E2BIG;\n\t\t\tgoto exit;\n\t\t\}\n//'
mutant "wext get: the caller's length bound one byte too far" $L \
	's/\t\tif \(output_len > input_len\) \{/\t\tif (output_len > input_len + 1) {/'

# pm_set parses its block as a string the stated length ends
mutant "pm_set: the string not ended" $L \
	's/\tret = rtw_priv_set_str\(extra, wrqu->data\.length, RTW_PM_SET_SIZE\);\n\tif \(ret\)\n\t\treturn ret;\n\n//'
mutant "pm_set: the string ended at another block's size" $L \
	's/rtw_priv_set_str\(extra, wrqu->data\.length, RTW_PM_SET_SIZE\)/rtw_priv_set_str(extra, wrqu->data.length, RTW_P2P_SET_SIZE)/'
mutant "pm_set: the block size one past the ioctl's" $L \
	's/^#define RTW_PM_SET_SIZE\t\t64$/#define RTW_PM_SET_SIZE\t\t65/m'
mutant "pm_set: a refused string goes on to the commands" $L \
	's/(\tret = rtw_priv_set_str\(extra, wrqu->data\.length, RTW_PM_SET_SIZE\);\n)\tif \(ret\)\n\t\treturn ret;\n/$1/'
mutant "pm_set: the block printed before the string is ended" $L \
	's/(\tret = rtw_priv_set_str\(extra, wrqu->data\.length, RTW_PM_SET_SIZE\);\n)/\tRTW_INFO("%s\\n", extra);\n$1/'
# rrm: the command ends inside its stated length; every reply is appended
# inside the block the ioctl declares
R=core/rtw_rm.c
H=include/rtw_rm.h
mutant "rrm: the command not ended" $L \
	's/\tret = rtw_priv_set_str\(b, wrqu->data\.length, RM_DBG_REPLY_SIZE\);\n\tif \(ret\)\n\t\treturn ret;\n\n//'
mutant "rrm: a refused command goes on to the commands" $L \
	's/(\tret = rtw_priv_set_str\(b, wrqu->data\.length, RM_DBG_REPLY_SIZE\);\n)\tif \(ret\)\n\t\treturn ret;\n/$1/'
mutant "rrm: the command ended at another block's size" $L \
	's/rtw_priv_set_str\(b, wrqu->data\.length, RM_DBG_REPLY_SIZE\)/rtw_priv_set_str(b, wrqu->data.length, RTW_PM_SET_SIZE)/'
mutant "rrm: the block read before the command is ended" $L \
	's/(\tret = rtw_priv_set_str\(b, wrqu->data\.length, RM_DBG_REPLY_SIZE\);\n)/\tRTW_INFO("%s\\n", b);\n$1/'
mutant "rrm: the reply block twice the ioctl's" $H \
	's/^#define RM_DBG_REPLY_SIZE\t1024$/#define RM_DBG_REPLY_SIZE\t2048/m'
mutant "rrm: the reply bound one past the block" $R \
	's/vsnprintf\(s \+ len, RM_DBG_REPLY_SIZE - len, fmt, args\)/vsnprintf(s + len, RM_DBG_REPLY_SIZE + 1 - len, fmt, args)/'
mutant "rrm: an event line of help appended with no bound" $R \
	's/\t\trm_dbg_print\(s, "\\t%2d %s\\n",i, rm_event_name\(i\) \);/\t\tsprintf(s + strlen(s), "\\t%2d %s\\n",i, rm_event_name(i) );/'
mutant "rrm: a station line appended with no bound" $R \
	's/\t\t\trm_dbg_print\(s, "mac=" MAC_FMT "\\n",/\t\t\tsprintf(s + strlen(s), "mac=" MAC_FMT "\\n",/'
mutant "rrm: a measurement line appended with no bound" $R \
	's/\trm_dbg_print\(s, "clock=%d, state=%s, rpt=%u\/%u\\n",/\tsprintf(s + strlen(s), "clock=%d, state=%s, rpt=%u\/%u\\n",/'
mutant "rrm: the activation's reply bounded from behind the reply" $R \
	's/\t\trm_dbg_activate_meas\(padapter, s\);/\t\trm_dbg_activate_meas(padapter, s + strlen(s));/'
mutant "rrm: the reply of a disabled command appended with no bound" $R \
	's/\trm_dbg_print\(s, "rrm debug command was disabled\\n"\);/\tsprintf(s + strlen(s), "rrm debug command was disabled\\n");/'
mutant "rrm: del_meas frees the pointer it has just cleared" $R \
	's/\t\tprmpriv->prm_sel = NULL;\n\t\trm_free_rmobj\(prm\);/\t\tprmpriv->prm_sel = NULL;\n\t\trtw_mfree(prmpriv->prm_sel, sizeof(struct rm_obj));/'
mutant "rrm: del_meas frees the selected measurement and leaves it selected" $R \
	's/\t\tprmpriv->prm_sel = NULL;\n(\t\trm_free_rmobj\(prm\);)/$1/'

I=os_dep/linux/ioctl_linux.c
mutant "set_priv: the caller's text not terminated" $I \
	's/\text\[len\] = \x27\\0\x27;\n//'
mutant "set_priv: the block of the caller's exact length" $I \
	's/\text = rtw_vmalloc\(len \+ 1\);/\text = rtw_vmalloc(len);/'
mutant "set_priv: the RSSI reply written into the caller's block" $I \
	's/\t\t\tsnprintf\(reply, sizeof\(reply\), "%\.\*s rssi %d"/\t\t\tsprintf(ext, "%.*s rssi %d"/'
mutant "set_priv: the reply copied back past the caller's length" $I \
	's/min_t\(size_t, len, strlen\(reply\) \+ 1\)/strlen(reply) + 1/'
mutant "set_priv: the SSID printed with a plain %s" $I \
	's/"%\.\*s rssi %d",\n\t\t\t\t \(int\)rtw_min\(pcur_network->network\.Ssid\.SsidLength,\n\t\t\t\t\t      sizeof\(pcur_network->network\.Ssid\.Ssid\)\),\n/"%s rssi %d",\n/'


rm -rf "$tmp"
mv_summary
