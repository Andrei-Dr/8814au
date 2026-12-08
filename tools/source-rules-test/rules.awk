# SPDX-License-Identifier: GPL-2.0
#
# Checks rules about the driver source that no host test can compile: a
# handler of an ioctl, a proc file, a parameter file or the teardown, whose
# behavior rests on a line the module must keep.
#
#   awk -f rules.awk <file>.rules...      (SRC: the tree, default ../..)
#
# A rule file holds records; a record starts at "rule" and its checks follow:
#
#   rule <what the driver does, as one sentence>
#   in <file> [<function>]      the text the next checks look at: the body of
#                               every definition of <function> in <file> (from
#                               its line at column 0 to the next "}" there), or
#                               the whole file
#   need <ERE>                  some line of the text matches
#   never <ERE>                 no line of the text matches
#   count <n> <ERE>             exactly n lines of the text match
#   order <ERE> => <ERE>        the first line matching the left one comes
#                               before the first line matching the right one,
#                               and both are there
#   near <n> <ERE> => <ERE>     some line matching the left one has a line
#                               matching the right one within n lines after it
#
# A function or file that is not found fails its rule: a rule cannot pass
# because what it names was renamed.

function slurp(file,    n, line) {
	if (file in nlines)
		return nlines[file] >= 0
	n = 0
	while ((getline line < (src "/" file)) > 0)
		lines[file, ++n] = line
	close(src "/" file)
	nlines[file] = n ? n : -1
	return n > 0
}

# the body of every definition of fn in file, into text[1..ntext]
function select(file, fn,    i, n, in_fn, l, start) {
	ntext = 0
	if (!slurp(file))
		return "file " file " not found"
	n = nlines[file]
	if (fn == "") {
		for (i = 1; i <= n; i++)
			text[++ntext] = lines[file, i]
		return ""
	}
	start = "(^|[^A-Za-z0-9_])" fn "[ \t]*\\("
	in_fn = 0
	for (i = 1; i <= n; i++) {
		l = lines[file, i]
		if (!in_fn) {
			if (l ~ /^[A-Za-z_]/ && l ~ start && l !~ /;[ \t]*$/ && l !~ /^(#|\/\*| \*)/)
				in_fn = 1
			else
				continue
		}
		text[++ntext] = l
		if (l ~ /^}/)
			in_fn = 0
	}
	return ntext ? "" : "no definition of " fn "() in " file
}

function first(re,    i) {
	for (i = 1; i <= ntext; i++)
		if (text[i] ~ re)
			return i
	return 0
}

function matches(re,    i, c) {
	c = 0
	for (i = 1; i <= ntext; i++)
		if (text[i] ~ re)
			c++
	return c
}

function bad(why) {
	if (!rule_failed)
		printf "FAIL %s:%d: %s: %s\n", FILENAME, rule_line, rule, why
	rule_failed = 1
}

function done_rule() {
	if (rule == "")
		return
	nrules++
	if (rule_failed)
		nfail++
}

BEGIN {
	src = ENVIRON["SRC"] != "" ? ENVIRON["SRC"] : "../.."
}

/^[ \t]*(#|$)/ { next }

{
	op = $1
	arg = $0
	sub(/^[ \t]*[a-z]+[ \t]+/, "", arg)
}

op == "rule" {
	done_rule()
	rule = arg
	rule_line = FNR
	rule_failed = 0
	where = ""
	next
}

op == "in" {
	f = $2
	fn = NF >= 3 ? $3 : ""
	where = f (fn != "" ? " " fn "()" : "")
	err = select(f, fn)
	if (err != "")
		bad(err)
	next
}

rule == "" || where == "" { printf "%s:%d: a check outside a rule or before its \"in\"\n", FILENAME, FNR; nfail++; nrules++; next }

op == "need" {
	if (ntext && !first(arg))
		bad(where " has no line matching /" arg "/")
	next
}

op == "never" {
	if (ntext && (i = first(arg)))
		bad(where " has the line \"" text[i] "\"")
	next
}

op == "count" {
	want = $2
	re = arg
	sub(/^[0-9]+[ \t]+/, "", re)
	if (ntext && (c = matches(re)) != want)
		bad(where " has " c " lines matching /" re "/, not " want)
	next
}

op == "order" {
	split(arg, p, /[ \t]+=>[ \t]+/)
	a = first(p[1])
	b = first(p[2])
	if (ntext && (!a || !b || a >= b))
		bad(where ": /" p[1] "/ " (a ? "at line " a : "missing") " is not before /" p[2] "/ " (b ? "at line " b : "missing"))
	next
}

op == "near" {
	n = $2
	re = arg
	sub(/^[0-9]+[ \t]+/, "", re)
	split(re, p, /[ \t]+=>[ \t]+/)
	ok = 0
	for (i = 1; i <= ntext && !ok; i++)
		if (text[i] ~ p[1])
			for (j = i + 1; j <= i + n && j <= ntext; j++)
				if (text[j] ~ p[2]) {
					ok = 1
					break
				}
	if (ntext && !ok)
		bad(where ": no line matching /" p[2] "/ within " n " lines after one matching /" p[1] "/")
	next
}

{ printf "%s:%d: unknown check \"%s\"\n", FILENAME, FNR, op; nfail++; nrules++ }

END {
	done_rule()
	if (nfail) {
		printf "source rules: %d of %d failed\n", nfail, nrules
		exit 1
	}
	printf "source rules: %d of %d held\n", nrules, nrules
}
