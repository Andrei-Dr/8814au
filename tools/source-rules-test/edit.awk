# SPDX-License-Identifier: GPL-2.0
#
# One edit of a source file, for mutants.sh:
#   awk -v op=<op> -v a=<n> -v b=<arg> -v c=<arg> -f edit.awk <file>
#   del  a b     drop lines a to b
#   repl a b c   put the text c (with line a's indentation) in place of lines a to b
#   ins  a b     put the line b (with line a's indentation) before line a
#   sub  a b c   in line a, the first b becomes c (literal text)
#   move a b c   lines a to b go behind line c (c > b)
#   dup  a b c   a copy of lines a to b goes before line c
#   wrap a b c   c is "<before>~~<after>": the line <before> goes before line
#                a, the line <after> behind line b (with line a's indentation;
#                a line that starts with "#" goes at column 0); "\n" in c
#                (which -v turns into a new line) parts the lines of one
#                that starts with "#"
#   app  a b     a new function at the end of the file holds a copy of lines a to b

function indent(s) {
	match(s, /^[ \t]*/)
	return substr(s, 1, RLENGTH)
}

function put(text, ind) {
	print (text ~ /^#/ ? "" : ind) text
}

{ line[NR] = $0 }

END {
	if (op == "wrap") {
		p = index(c, "~~")
		w1 = substr(c, 1, p - 1)
		w2 = substr(c, p + 2)
	}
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
		if (op == "dup" && i == c)
			for (j = a; j <= b; j++)
				print line[j]
		if (op == "wrap" && i == a)
			put(w1, indent(line[a]))
		print line[i]
		if (op == "wrap" && i == b)
			put(w2, indent(line[a]))
	}
	if (op == "dup" && c > NR)
		for (j = a; j <= b; j++)
			print line[j]
	if (op == "app") {
		print ""
		print "static void rtw_rules_new_site(void)"
		print "{"
		for (j = a; j <= b; j++)
			print line[j]
		print "}"
	}
}
