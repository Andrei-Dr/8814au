# SPDX-License-Identifier: GPL-2.0
#
# The C source on stdin or in the files given, with every comment cut out and
# the blanks at the end of each line, one line out for each line in: a line
# that was a comment is empty, so that a statement that starts with a
# dereference ("* p = x;", "*p = x;") is code and the lines of a block
# comment are not, wherever the text comes from. A block comment is carried
# from line to line, and ends with its file. String contents are not looked
# at: the sources these tools read have no "/*" in a string.
function strip(s,    out, i, k) {
	out = ""
	while (s != "") {
		if (in_comment) {
			i = index(s, "*/")
			if (!i)
				return out
			s = substr(s, i + 2)
			in_comment = 0
			continue
		}
		i = index(s, "/*")
		k = index(s, "//")
		if (k && (!i || k < i))
			return out substr(s, 1, k - 1)
		if (!i)
			return out s
		out = out substr(s, 1, i - 1)
		s = substr(s, i + 2)
		in_comment = 1
	}
	return out
}
FNR == 1 { in_comment = 0 }
{
	$0 = strip($0)
	sub(/[ \t]+$/, "")
	print
}
