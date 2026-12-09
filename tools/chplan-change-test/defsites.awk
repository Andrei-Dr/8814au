# SPDX-License-Identifier: GPL-2.0
#
# The "#define" lines of the symbol SYM in the given files, or with LINE
# set, the lines that match that expression, one line each:
#
#   <file>:<line> fenced|bare
#
# fenced: the line is inside a conditional that asks for one of the symbols
# of VIA (a comma-separated list), by "#ifdef V" or "defined(V)", and not in
# the #else part of it. bare: it is not.
function asks(cond, v) {
	if (cond ~ ("#[ \t]*ifdef[ \t]+" v "([^A-Za-z0-9_]|$)"))
		return 1
	if (cond ~ ("(^|[^!])defined[ \t]*\\([ \t]*" v "[ \t]*\\)"))
		return 1
	return 0
}
BEGIN { nv = split(VIA, via, ",") }
FNR == 1 { n = 0 }
/^[ \t]*#[ \t]*if/ { n++; cond[n] = $0; neg[n] = 0; next }
/^[ \t]*#[ \t]*(else|elif)/ { neg[n] = 1; next }
/^[ \t]*#[ \t]*endif/ { if (n > 0) n--; next }
(LINE != "" ? $0 ~ LINE : $0 ~ ("^[ \t]*#[ \t]*define[ \t]+" SYM "([ \t]|$)")) {
	ok = 0
	for (i = 1; i <= n && !ok; i++) {
		if (neg[i])
			continue
		for (j = 1; j <= nv && !ok; j++)
			if (asks(cond[i], via[j]))
				ok = 1
	}
	print FILENAME ":" FNR, ok ? "fenced" : "bare"
}
