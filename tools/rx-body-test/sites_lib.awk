# SPDX-License-Identifier: GPL-2.0
#
# What the wiring checks of this directory read of the C sources: the code of
# the functions they name, without comments and with the whitespace squeezed
# out. One space is left only where it separates two identifier characters
# ("return _FAIL", "goto exit", but "if(!x){"). A check asks for code, and for
# its order, never for its layout: indentation, line breaks and alignment can
# change without a check noticing, while a changed token cannot.
#
# A check names the functions it reads in want[] (BEGIN) and finds the code of
# each in body[name] (END): everything between the braces of its definition.
# Functions are found by their braces at file level, so a signature may span
# lines. Comments (/* */ and //) are left out; string and character literals
# are kept, and a brace inside one is not counted. Preprocessor lines at file
# level (with their continuation lines) are left out; inside a function they
# are kept as code. A function defined more than once (#ifdef variants) has
# the code of every definition in body[], in the order of the source. Each
# file is read on its own: what one leaves open does not carry into the next.
#
# usage: awk -f sites_lib.awk -f <checks>.awk <source files>
#        awk -v dump=<function> -f sites_lib.awk <source files>   (prints body[])

function fail(msg) { print "wiring: " msg; bad = 1 }

function idch(c) { return c ~ /[A-Za-z0-9_]/ }

# whitespace out, but for one space between two identifier characters
function squeeze(s,    out, n, i, c, last, gap) {
	out = ""; last = ""; gap = 0
	n = length(s)
	for (i = 1; i <= n; i++) {
		c = substr(s, i, 1)
		if (c == " " || c == "\t" || c == "\n" || c == "\r") {
			gap = 1
			continue
		}
		if (gap && idch(last) && idch(c))
			out = out " "
		out = out c
		last = c
		gap = 0
	}
	return out
}

# the name of the function whose header (squeezed) this is
function fn_name(hdr) {
	if (!match(hdr, /[A-Za-z_][A-Za-z0-9_]*\(/))
		return ""
	return substr(hdr, RSTART, RLENGTH - 1)
}

# where t first occurs in s at or after position from (1-based), 0 if not
function pos_from(s, t, from,    i) {
	if (from < 1)
		from = 1
	i = index(substr(s, from), t)
	return i ? from + i - 1 : 0
}

# pos_from(), but only where t starts a token: t that begins with an
# identifier character is not taken as the tail of a longer identifier
function pos_tok(s, t, from,    i) {
	while ((i = pos_from(s, t, from)) > 0) {
		if (i == 1 || !idch(substr(t, 1, 1)) || !idch(substr(s, i - 1, 1)))
			return i
		from = i + 1
	}
	return 0
}

# how often t occurs in s
function count(s, t,    n, i) {
	n = 0
	while ((i = index(s, t)) > 0) {
		n++
		s = substr(s, i + length(t))
	}
	return n
}

# how often s assigns to v ("v=", not "v=="), v a token of its own
function assigns(s, v,    n, i, from) {
	n = 0; from = 1
	while ((i = pos_tok(s, v "=", from)) > 0) {
		if (substr(s, i + length(v) + 1, 1) != "=")
			n++
		from = i + 1
	}
	return n
}

# where t last occurs in s before position before, 0 if not
function pos_last(s, t, before,    i, p, from) {
	p = 0; from = 1
	while ((i = pos_from(s, t, from)) > 0 && i < before) {
		p = i
		from = i + 1
	}
	return p
}

# one character of code (c) or of a literal (lit): file level or function
function take(c, lit) {
	if (depth == 0) {
		if (pp)
			return
		if (!lit && c == "{") {
			depth = 1
			cur = fn_name(squeeze(pending))
			if (!(cur in want))
				cur = ""
			acc = ""
			pending = ""
		} else if (!lit && (c == ";" || c == "}")) {
			pending = ""
		} else {
			pending = pending c
		}
		return
	}
	if (!lit && c == "{") {
		depth++
	} else if (!lit && c == "}" && --depth == 0) {
		if (cur != "")
			body[cur] = body[cur] squeeze(acc)
		cur = ""
		return
	}
	if (cur != "")
		acc = acc c
}

BEGIN {
	if (dump != "")
		want[dump] = 1
}

FNR == 1 {
	depth = 0; incomment = 0; ppcont = 0
	pending = ""; acc = ""; cur = ""
}

{
	line = $0
	# a preprocessor line at file level, or the continuation of one
	pp = ppcont || (depth == 0 && !incomment && line ~ /^[ \t]*#/)
	ppcont = pp && line ~ /\\$/
	if (pp && depth == 0)
		pending = ""
	n = length(line)
	quote = ""
	for (i = 1; i <= n; i++) {
		c = substr(line, i, 1)
		if (incomment) {
			if (c == "*" && substr(line, i + 1, 1) == "/") {
				incomment = 0
				i++
				take(" ", 1)
			}
			continue
		}
		if (quote != "") {
			take(c, 1)
			if (c == "\\" && i < n) {
				i++
				take(substr(line, i, 1), 1)
			} else if (c == quote) {
				quote = ""
			}
			continue
		}
		if (c == "/" && substr(line, i + 1, 1) == "*") {
			incomment = 1
			i++
			continue
		}
		if (c == "/" && substr(line, i + 1, 1) == "/")
			break
		if (c == "\"" || c == "'") {
			quote = c
			take(c, 1)
			continue
		}
		take(c, 0)
	}
	take("\n", 1)
}

END {
	if (dump != "")
		print body[dump]
}
