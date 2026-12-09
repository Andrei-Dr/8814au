# SPDX-License-Identifier: GPL-2.0
#
# awk -f efuse_raw.awk ioctl_linux.c
#     cut the "realraw" and "btrealraw" branches of rtw_mp_efuse_get() out of
#     the source whole, each as a function of its own that frees the map
#     block at its end as the handler does (efuse_get_realraw(),
#     efuse_get_btrealraw()), and rtw_efuse_dump_page() with its page size
# awk -v check=1 -f efuse_raw.awk ioctl_linux.c
#     the rules of rtw_mp_efuse_get() no run can show: every block it frees
#     is the pointer its allocation returned, never moved or set again, and
#     the five paged dumps (drvmap, realmap, realraw, btrealraw,
#     wlrfkmap) print their page through rtw_efuse_dump_page(), with no
#     pointer of their own moved to the page

function close_branch() {
	print "\t}"
	print "exit:"
	print "\tif (rawdata)"
	print "\t\trtw_mfree(rawdata, EFUSE_BT_MAX_MAP_LEN);"
	print "\treturn err;"
	print "}"
	print ""
	b = 0
}

!check && /^#define RTW_EFUSE_DUMP_PAGE[ \t]/ { print; next }
!check && /^static void rtw_efuse_dump_page\(/ { h = 1 }
!check && h { print; if ($0 ~ /^}/) { h = 0; print "" } next }

/^static int rtw_mp_efuse_get\(/ { f = 1; next }

!check && f && b && (/^\t\} else if \(strcmp\(tmp\[0\], "/ || /^\t\} else$/) { close_branch() }
!check && f && /^\t\} else if \(strcmp\(tmp\[0\], "(realraw|btrealraw)"\) == 0\) \{$/ {
	name = $0
	sub(/^[^"]*"/, "", name)
	sub(/".*$/, "", name)
	print "static int efuse_get_" name "(PADAPTER padapter, char *extra, u8 *rawdata)"
	print "{"
	print "\tint err = 0;"
	print "\tu16 i = 0, j = 0, mapLen = 0, addr = 0;"
	print "\tchar *pextra = NULL;"
	print ""
	print "\t(void)i; (void)j; (void)addr; (void)pextra;"
	print "\tif (1) {"
	b = 1
	next
}
!check && f && b { print; next }

check && f && !/^[ \t]*(\/\*|\*|\/\/)/ { line[++n] = $0 }
check && f && /rtw_mfree\(/ {
	v = $0
	sub(/^.*rtw_mfree\(/, "", v)
	sub(/,.*$/, "", v)
	if (!(v in freed)) { freed[v] = 1; nfreed++ }
}
check && f && /rtw_efuse_dump_page\(extra, / { pages++ }
check && f && /\+= shift;/ { moved = moved "\n" $0 }

f && /^}/ { f = 0; exit }

END {
	if (!check)
		exit 0
	bad = 0
	for (v in freed) {
		a = 0
		for (i = 1; i <= n; i++) {
			s = line[i]
			if (s ~ ("^\tu8 \\*" v " = NULL;$"))
				continue
			if (s ~ ("(^|[^_[:alnum:]>.])" v "[ \t]*(=[^=]|\\+=|-=|\\+\\+|--)") || s ~ ("(\\+\\+|--|&)" v "([^_[:alnum:]]|$)")) {
				a++
				if (s !~ ("^\t" v " = rtw_zmalloc\\(EFUSE_BT_MAX_MAP_LEN\\);$")) {
					print "efuse_raw: rtw_mp_efuse_get() frees " v ", which is set or moved here: " s
					bad = 1
				}
			}
		}
		if (a != 1) {
			print "efuse_raw: rtw_mp_efuse_get() frees " v ", set " a " times, not once by its allocation"
			bad = 1
		}
	}
	if (nfreed != 2) {
		print "efuse_raw: rtw_mp_efuse_get() frees " nfreed " blocks, not 2 (data, rawdata)"
		bad = 1
	}
	if (pages != 5) {
		print "efuse_raw: " pages + 0 " of the 5 paged efuse dumps print through rtw_efuse_dump_page()"
		bad = 1
	}
	if (moved != "") {
		print "efuse_raw: a pointer of rtw_mp_efuse_get() is moved to a page:" moved
		bad = 1
	}
	if (!bad)
		print "efuse_raw: rtw_mp_efuse_get() frees only the pointers its allocations returned; 5 dumps page through rtw_efuse_dump_page()"
	exit bad
}
