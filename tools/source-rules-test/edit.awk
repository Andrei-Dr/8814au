# SPDX-License-Identifier: GPL-2.0
#
# One line edit of a source file, for mutants.sh:
#   awk -v op=<op> -v a=<n> -v b=<arg> -v c=<arg> -f edit.awk <file>
#   del  a b     drop lines a to b
#   repl a b c   put the text c (with line a's indentation) in place of lines a to b
#   ins  a b     put the line b (with line a's indentation) before line a
#   sub  a b c   in line a, the first b becomes c (literal text)
#   move a b c   lines a to b go behind line c (c > b)

function indent(s) {
	match(s, /^[ \t]*/)
	return substr(s, 1, RLENGTH)
}

{ line[NR] = $0 }

END {
	for (i = 1; i <= NR; i++) {
		if (op == "del" && i >= a && i <= b)
			continue
		if (op == "repl" && i >= a && i <= b) {
			if (i == a)
				print indent(line[a]) c
			continue
		}
		if (op == "ins" && i == a)
			print indent(line[a]) b
		if (op == "sub" && i == a && (p = index(line[i], b))) {
			print substr(line[i], 1, p - 1) c substr(line[i], p + length(b))
			continue
		}
		if (op == "move") {
			if (i >= a && i <= b)
				continue
			print line[i]
			if (i == c)
				for (j = a; j <= b; j++)
					print line[j]
			continue
		}
		print line[i]
	}
}
