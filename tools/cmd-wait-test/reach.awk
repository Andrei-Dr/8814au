# SPDX-License-Identifier: GPL-2.0
#
# Which functions of the given C files can reach one of SEEDS (comma
# separated) by direct calls? Prints "<function> <callee on the way>" for each
# one that can, seeds excluded. A definition starts at column 0 and its body is
# indented (the tree's style); every "name(" in a body line counts as a call,
# in every #if branch, so the answer is a superset of the built one. Calls
# through a function pointer are not seen: the caller names those roots.
BEGIN {
	n = split(ENVIRON["SEEDS"], s, ",")
	for (i = 1; i <= n; i++)
		seed[s[i]] = 1
}
FNR == 1 { cur = "" }
/^[A-Za-z_]/ {
	if ($0 ~ /^(if|else|return|typedef|do|while|for|switch|case|default)[^A-Za-z0-9_]/)
		next
	if ($0 ~ /;[ \t]*$/ || $0 !~ /\(/)
		next
	line = $0
	sub(/\(.*/, "", line)
	if (match(line, /[A-Za-z_][A-Za-z0-9_]*[ \t]*$/)) {
		cur = substr(line, RSTART, RLENGTH)
		sub(/[ \t]+$/, "", cur)
	}
	next
}
/^[ \t]/ {
	if (cur == "")
		next
	line = $0
	if (line ~ /^[ \t]*(\/\*|\*|\/\/|#)/)
		next
	gsub(/\/\*.*\*\//, "", line)
	sub(/\/\*.*/, "", line)
	sub(/\/\/.*/, "", line)
	gsub(/"([^"\\]|\\.)*"/, "\"\"", line)
	while (match(line, /[A-Za-z_][A-Za-z0-9_]*[ \t]*\(/)) {
		callee = substr(line, RSTART, RLENGTH)
		sub(/[ \t]*\($/, "", callee)
		line = substr(line, RSTART + RLENGTH)
		key = callee SUBSEP cur
		if (!(key in edge)) {
			edge[key] = 1
			nc[callee]++
			callers[callee, nc[callee]] = cur
		}
	}
}
END {
	qn = 0
	for (x in seed) {
		q[++qn] = x
		via[x] = "-"
	}
	for (h = 1; h <= qn; h++) {
		x = q[h]
		for (i = 1; i <= nc[x]; i++) {
			c = callers[x, i]
			if (!(c in via)) {
				via[c] = x
				q[++qn] = c
			}
		}
	}
	for (x in via)
		if (!(x in seed))
			print x, via[x]
}
