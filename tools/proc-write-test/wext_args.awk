# SPDX-License-Identifier: GPL-2.0
#
# awk -f wext_args.awk ioctl_linux.c
#     cut out of _rtw_ioctl_wext_private() (a private command by name, the
#     SIOCDEVPRIVATE way in) the parse of the command: its name split off the
#     caller's string, and its set arguments parsed into the block the
#     handler gets and handed on (in the request, or copied back to the
#     caller's buffer), both whole, as one function wext_set_args(); the
#     get side, the arguments the handler returned printed into the reply
#     and copied to the caller's buffer, whole, as wext_get_args(); and the
#     helpers of the parse (rtw_priv_parse_nums(), RTW_WEXT_PRIV_BUF_SIZE,
#     get_priv_size())
# awk -v check=1 -f wext_args.awk ioctl_linux.c
#     the block the arguments are parsed into is allocated and freed at the
#     size the parse is bounded by, RTW_WEXT_PRIV_BUF_SIZE, and a parse
#     that refuses the command ends it before the handler runs

!check && /^#define RTW_WEXT_PRIV_BUF_SIZE[ \t]/ { print; next }
!check && /^static const char iw_priv_type_size\[\] = \{$/ { g = 1 }
!check && g { print; if ($0 ~ /^}$/) { g = 0; print "" } next }
!check && /^static int rtw_priv_parse_nums\(/ { h = 1 }
!check && h { print; if ($0 ~ /^}/) { h = 0; print "" } next }

/^static int _rtw_ioctl_wext_private\(/ { f = 1; next }

!check && f && /^\tinput\[input_len - 1\] = '\\0';$/ {
	print "static int wext_set_args(u8 *input, u32 input_len, const struct iw_priv_args *priv_args,"
	print "\t\t\t u8 *user, u8 *buffer, union iwreq_data *res, u32 *res_len)"
	print "{"
	print "\tint err = 0;"
	print "\tconst char delim[] = \" \";"
	print "\tu32 count = 0;"
	print "\tu32 buffer_len = 0;"
	print "\tchar *ptr = NULL;"
	print "\tu8 cmdname[17] = {0};"
	print "\tu32 cmdlen;"
	print "\ts32 len;"
	print "\tint temp = 0;"
	print "\ts32 k = 0;"
	print "\tunion iwreq_data wdata;"
	print "\tu8 *str = NULL;"
	print "\tint offset = 0;"
	print "\tint subcmd = 0;"
	print ""
	print "\tmemset(&wdata, 0, sizeof(wdata));"
	print "\twdata.data.pointer = user;"
	print "\twdata.data.length = (__u16)input_len;"
	print "\t(void)delim; (void)temp; (void)str; (void)count;"
	head = 1
}
!check && f && head { print; if ($0 ~ /^\tRTW_DBG\("%s: parameters=%s\\n", __func__, ptr\);$/) { head = 0; heads++ } next }

!check && f && /^\t\/\* If we have to set some data \*\/$/ { sw = 1 }
!check && f && sw && /^\trtw_mfree\(input, input_len\);$/ {
	sw = 0; sws++
	print "\t*res = wdata;"
	print "\t*res_len = buffer_len;"
	print "exit:"
	print "\treturn err;"
	print "}"
}
!check && f && sw { print; next }

!check && f && /^\t\/\* If we have to get some data \*\/$/ {
	print ""
	print "static int wext_get_args(const struct iw_priv_args *priv_args, union iwreq_data wdata, u8 *extra,"
	print "\t\t\t u32 extra_size, u32 input_len, union iwreq_data *wrq_data)"
	print "{"
	print "\tint err = 0;"
	print "\ts32 k = 0;"
	print "\tu8 *output = NULL;"
	print "\tu32 output_len = 0;"
	print "\ts32 len;"
	print ""
	print "\t(void)extra_size; (void)input_len;"
	get = 1
}
!check && f && get && /^exit:$/ {
	get = 0; gets++
	print "exit:"
	print "\tif (output)"
	print "\t\trtw_mfree(output, 4096);"
	print "\treturn err;"
	print "}"
	next
}
!check && f && get { print; next }

check && /^#define RTW_WEXT_PRIV_BUF_SIZE\t4096$/ { defd++ }
check && f && /rtw_zmalloc\(4096\)|rtw_mfree\(buffer, 4096\)/ && !/output/ { raw = raw "\n" $0 }
check && f && /^\tbuffer = rtw_zmalloc\(RTW_WEXT_PRIV_BUF_SIZE\);$/ { allocs++ }
check && f && /rtw_mfree\(buffer, RTW_WEXT_PRIV_BUF_SIZE\);$/ { frees++ }
check && f && p == 1 { p = /^\t\t\t\t\t\t  &count, &buffer_len\);$/ ? 2 : 0; next }
check && f && p == 2 { p = /^\t\t\tif \(err\)$/ ? 3 : 0; next }
check && f && p == 3 { if (/^\t\t\t\tgoto exit;$/) refused++; p = 0; next }
check && f && /^\t\t\terr = rtw_priv_parse_nums\(ptr, priv_args\[k\]\.set_args, buffer, RTW_WEXT_PRIV_BUF_SIZE,$/ { parses++; p = 1 }

f && /^}/ { f = 0 }

END {
	if (check) {
		if (defd != 1 || allocs != 1 || frees != 2 || parses != 1 || refused != 1 || raw != "") {
			print "wext_args: the argument block of _rtw_ioctl_wext_private() is not allocated, freed and bounded at" \
			      " RTW_WEXT_PRIV_BUF_SIZE (4096), or a refused parse goes on to the handler: define " defd + 0 \
			      ", alloc " allocs + 0 ", free " frees + 0 ", parse " parses + 0 ", refused " refused + 0 raw
			exit 1
		}
		print "wext_args: the argument block is allocated, freed and bounded at RTW_WEXT_PRIV_BUF_SIZE; a refused parse ends the command"
		exit 0
	}
	if (heads != 1 || sws != 1 || gets != 1) {
		print "#error the parse of a private command by name not found (" heads + 0 " " sws + 0 " " gets + 0 ")"
		exit 1
	}
}
