# SPDX-License-Identifier: GPL-2.0
#
# awk -f rrm_dbg.awk rtw_rm.h rtw_rm.c
#     cut out of core/rtw_rm.c the debug commands of the "rrm" private ioctl
#     whole: from rm_dbg_print(), the appender every reply goes through (or,
#     in a source without it, the first command), to the end of
#     rm_dbg_cmd(), their entry, with the macros of the file; and out of
#     include/rtw_rm.h the events (enum RM_EV_ID), the capability format and
#     the size of the reply block, RM_DBG_REPLY_SIZE
# awk -v check=1 -f rrm_dbg.awk rtw_rm.h rtw_rm.c ioctl_linux.c
#     the rules no run here can hold: the reply block is the 1024 bytes the
#     ioctl declares both ways; nothing in core/rtw_rm.c appends to a string
#     without that bound; and the handler, rtw_wx_priv_rrm(), ends the
#     command inside its stated length before anything reads it, and
#     returns when it could not

FILENAME ~ /rtw_rm\.h$/ && !check && /^enum RM_EV_ID \{$/ { e = 1 }
FILENAME ~ /rtw_rm\.h$/ && !check && e { print; if ($0 ~ /^};$/) { e = 0; print "" } next }
FILENAME ~ /rtw_rm\.h$/ && !check && /^#define (RM_CAP_ARG|RM_CAP_FMT|RM_DBG_REPLY_SIZE)[ \t(]/ { print; next }
FILENAME ~ /rtw_rm\.h$/ && /^#define RM_DBG_REPLY_SIZE\t1024$/ { size++ }

FILENAME ~ /rtw_rm\.c$/ && !check && (/^#define / || def) { print; def = /\\$/; next }
FILENAME ~ /rtw_rm\.c$/ && !check && !p && !cmds && (/^static __printf\(2, 3\) void rm_dbg_print\(/ || /^#if \(RM_SUPPORT_IWPRIV_DBG\)$/) { p = 1 }
FILENAME ~ /rtw_rm\.c$/ && !check && p {
	print
	if ($0 ~ /^void rm_dbg_cmd\(/)
		c = 1
	if (c && $0 ~ /^}/) {
		p = 0; c = 0; cmds++
	}
	next
}
FILENAME ~ /rtw_rm\.c$/ && /sprintf\(|strcat\(|strcpy\(|pstr\(/ { unbounded = unbounded "\n" FNR ": " $0 }
FILENAME ~ /rtw_rm\.c$/ && /^static __printf\(2, 3\) void rm_dbg_print\(char \*s, const char \*fmt, \.\.\.\)$/ { printer++ }

FILENAME ~ /ioctl_linux\.c$/ && /IW_PRIV_TYPE_CHAR \| 1024, IW_PRIV_TYPE_CHAR \| 1024 , "rrm"/ { table++ }
FILENAME ~ /ioctl_linux\.c$/ && /^static int rtw_wx_priv_rrm\(/ { h = 1; handlers++; next }
FILENAME ~ /ioctl_linux\.c$/ && h && s == 0 && /^\tret = rtw_priv_set_str\(b, wrqu->data\.length, RM_DBG_REPLY_SIZE\);$/ { s = 1; next }
FILENAME ~ /ioctl_linux\.c$/ && h && s == 0 && /[^A-Za-z0-9_]b[^A-Za-z0-9_]/ && !/char \*b\)$/ { early = early "\n" FNR ": " $0 }
FILENAME ~ /ioctl_linux\.c$/ && h && s == 1 { s = /^\tif \(ret\)$/ ? 2 : -1; next }
FILENAME ~ /ioctl_linux\.c$/ && h && s == 2 { s = /^\t\treturn ret;$/ ? 3 : -1; next }
FILENAME ~ /ioctl_linux\.c$/ && h && /^}/ { h = 0 }

END {
	if (check) {
		if (size != 1 || table != 1 || handlers != 1 || s != 3 || early != "" || printer != 1 || unbounded != "") {
			print "rrm_dbg: the reply block is not RM_DBG_REPLY_SIZE (1024) in include/rtw_rm.h and the ioctl's table," \
			      " a reply in core/rtw_rm.c is appended without rm_dbg_print(), or rtw_wx_priv_rrm() reads its block" \
			      " before rtw_priv_set_str() has ended the command, or goes on when it did not: size " size + 0 \
			      ", table " table + 0 ", handler " handlers + 0 ", rule " s + 0 ", appender " printer + 0 early unbounded
			exit 1
		}
		print "rrm_dbg: the reply block is the ioctl's 1024 bytes, every reply goes through rm_dbg_print(), the handler ends the command first"
		exit 0
	}
	if (cmds != 1) {
		print "#error the debug commands of rrm not found in rtw_rm.c (" cmds + 0 ")"
		exit 1
	}
}
