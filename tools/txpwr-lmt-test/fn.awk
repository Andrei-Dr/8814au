# SPDX-License-Identifier: GPL-2.0
#
# Prints the definitions of the functions named in "names" (separated by
# spaces) from the files read, each whole up to its closing brace in the
# first column, with the line of its return type when that stands on the
# line before the name. "inline" at the start of a definition is dropped:
# the host build has no other definition to fall back on.
#   awk -v names="a b" -f fn.awk file.c...
BEGIN {
	n = split(names, w, " ")
	for (i = 1; i <= n; i++)
		want[w[i]] = 1
}
FNR == 1 { prev = ""; p = 0 }
!p {
	for (f in want) {
		if ($0 ~ ("^" f "\\($")) {
			sub(/^inline /, "", prev)
			print prev
			p = 1
		} else if ($0 ~ ("^[A-Za-z_][A-Za-z0-9_ ]*[ *]" f "\\(") && $0 !~ /;[ \t]*$/) {
			p = 1
		}
		if (p) {
			found[f]++
			break
		}
	}
}
p {
	line = $0
	sub(/^inline /, "", line)
	print line
	if ($0 ~ /^}/)
		p = 0
}
{ prev = $0 }
END {
	for (f in want)
		if (found[f] != 1) {
			print "fn.awk: " f "() is defined " (found[f] + 0) " times in the files read" > "/dev/stderr"
			bad = 1
		}
	exit bad
}
