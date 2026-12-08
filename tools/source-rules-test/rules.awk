# SPDX-License-Identifier: GPL-2.0
#
# Checks rules about the driver source that no host test can compile: a
# handler of an ioctl, a proc file, a parameter file or the teardown, whose
# behavior rests on a check the module must keep, with what the check does
# when it trips, ahead of what it protects.
#
#   awk -f rules.awk <file>.rules...         check the rules (SRC: the tree,
#                                            default ../..; OVERLAY: a
#                                            directory whose files replace
#                                            the tree's)
#   GEN=1 awk -f rules.awk <file>.rules...   print the mutants that prove the
#                                            rules (mutants.sh applies them)
#
# The source is read as statements: lines joined up to ";", "{" or "}" and
# comments dropped; an if/while/for/switch header is a statement of its own
# (up to its closing parenthesis), so "if (x) return;" is two. Patterns
# match the statement text with its whitespace squeezed to single spaces;
# patterns marked ^$ below are anchored at both ends, the others match
# anywhere in a statement.
#
# A rule file holds records; a record starts at "rule" and its checks follow:
#
#   rule <what the driver does, as one sentence>
#   in <file> [<function>]   the statements the next checks look at: those of
#                            every definition of <function> in <file>, or of
#                            the whole file
#   guard <C> => <R> [=> <R2>...] [before <O>]
#                            every header matching ^if \(...\)$ = <C> (one at
#                            least; "\{" at its end tells one with braces) is
#                            live (not the body of another header), has the
#                            statements ^<R>$, ^<R2>$... of its own in its
#                            body (not under a nested if or else), holds no
#                            if (0) there, and comes before the first
#                            statement matching <O>
#   then <C> => <S1> [=> <S2>]
#                            the statements right behind the body of the
#                            header ^<C>$ are ^<S1>$ (then ^<S2>$)
#   call <S> [before <O>]    a statement ^<S>$ is there, before the first
#                            statement matching <O>
#   order <S1> => <S2> [=> <S3>...]
#                            statements ^<S1>$, ^<S2>$... in that order
#   need <P>                 some statement matches <P>
#   never <P>                no statement matches <P>
#   count <n> <P>            exactly n statements match <P>
#
# A function or file that is not found fails its rule, and so does a rule
# without checks: a rule cannot pass because what it names was renamed.
#
# The mutants (GEN=1), one or more per check, each of which must fail the
# rules: a guard's condition made false (if (0 && (...))), its consequence
# replaced by an empty statement, its consequence put under an if (0), the
# guard moved behind what it protects, the guard taken out; a call or an
# ordered statement taken out or moved past its neighbor; the statement a
# then, need or count check stands on taken out.

function slurp(file,    n, line, path) {
	if (file in nlines)
		return nlines[file] >= 0
	path = src "/" file
	if (overlay != "" && (getline line < (overlay "/" file)) >= 0) {
		close(overlay "/" file)
		path = overlay "/" file
	}
	n = 0
	while ((getline line < path) > 0)
		lines[file, ++n] = line
	close(path)
	nlines[file] = n ? n : -1
	return n > 0
}

# the lines of every definition of fn in file (all of the file for ""), with
# their line numbers, into body[1..nbody] and bline[]
function select(file, fn,    i, n, in_fn, l, start) {
	nbody = 0
	if (!slurp(file))
		return "file " file " not found"
	n = nlines[file]
	start = "(^|[^A-Za-z0-9_])" fn "[ \t]*\\("
	in_fn = fn == ""
	for (i = 1; i <= n; i++) {
		l = lines[file, i]
		if (fn != "" && !in_fn) {
			if (l ~ /^[A-Za-z_]/ && l ~ start && l !~ /;[ \t]*$/ && l !~ /^(#|\/\*| \*)/)
				in_fn = 1
			else
				continue
		}
		body[++nbody] = l
		bline[nbody] = i
		if (fn != "" && l ~ /^}/)
			in_fn = 0
	}
	return nbody ? "" : "no definition of " fn "() in " file
}

# code with the insides of string and character literals blanked out, at
# the same length (for counting brackets and finding the ";" of a statement)
function bare(s,    out, lit, k) {
	if (s !~ /["']/)
		return s
	out = ""
	while (match(s, /"([^"\\]|\\.)*"|'([^'\\]|\\.)*'/)) {
		lit = substr(s, RSTART + 1, RLENGTH - 2)
		gsub(/./, "_", lit)
		out = out substr(s, 1, RSTART) lit substr(s, RSTART + RLENGTH - 1, 1)
		s = substr(s, RSTART + RLENGTH)
	}
	return out s
}

function parens(s,    t, a, b) {
	t = bare(s)
	a = gsub(/\(/, "", t)
	b = gsub(/\)/, "", t)
	return a - b
}

# the position of the parenthesis that closes the first "(" of s, 0 if none
function closing(s,    b, t, p, off, pre, a, c) {
	b = bare(s)
	t = b
	off = 0
	while ((p = index(t, ")"))) {
		off += p
		pre = substr(b, 1, off)
		a = gsub(/\(/, "", pre)
		c = gsub(/\)/, "", pre)
		if (a && a == c)
			return off
		t = substr(t, p + 1)
	}
	return 0
}

function emit(s, first, last,    t) {
	gsub(/[ \t]+/, " ", s)
	sub(/^ /, "", s)
	sub(/ $/, "", s)
	if (s == "")
		return
	nst++
	st[nst] = s
	sfirst[nst] = first
	slast[nst] = last
	sdepth[nst] = depth
	t = bare(s)
	depth += gsub(/\{/, "", t) - gsub(/\}/, "", t)
}

# cut acc into statements; a header ends at its closing parenthesis
function flush(first, last,    p, rest, t) {
	while (acc != "") {
		sub(/^[ \t]+/, "", acc)
		if (acc ~ /^(\} )?(else )?(if|while|for|switch) ?\(/) {
			p = closing(acc)
			if (!p)
				return 0
			rest = substr(acc, p + 1)
			sub(/^[ \t]+/, "", rest)
			if (rest ~ /^\{/) {
				emit(substr(acc, 1, p) " {", first, last)
				rest = substr(rest, 2)
			} else
				emit(substr(acc, 1, p), first, last)
			acc = rest
			continue
		}
		if (acc ~ /^(\} )?else( \{)?$/ || acc ~ /^(\} )?else[ \t]/) {
			t = acc ~ /else \{/ ? "else {" : "else"
			if (acc ~ /^\}/)
				t = "} " t
			emit(t, first, last)
			p = index(acc, "else") + 4
			acc = substr(acc, p)
			sub(/^ ?\{/, "", acc)
			continue
		}
		if (acc ~ /^#/ || acc ~ /^[A-Za-z_][A-Za-z0-9_]*:$/ || acc ~ /^(case .*|default):$/ || acc ~ /^[{}]/) {
			if (acc ~ /^[{}]/ && length(acc) > 1 && acc !~ /^\}[ \t]*(;|while|else)/) {
				emit(substr(acc, 1, 1), first, last)
				acc = substr(acc, 2)
				continue
			}
			emit(acc, first, last)
			acc = ""
			return 1
		}
		# up to the first ";" outside parentheses, or a "{" or "}" at the end
		t = bare(acc)
		p = topsemi(t)
		if (p) {
			emit(substr(acc, 1, p), first, last)
			acc = substr(acc, p + 1)
			continue
		}
		if (acc ~ /[{}][ \t]*$/ && parens(acc) == 0) {
			emit(acc, first, last)
			acc = ""
			return 1
		}
		return 0
	}
	return 1
}

# the first ";" of t outside parentheses (t is bare), 0 if none
function topsemi(t,    u, p, off, pre, a, c) {
	u = t
	off = 0
	while ((p = index(u, ";"))) {
		off += p
		pre = substr(t, 1, off)
		a = gsub(/\(/, "", pre)
		c = gsub(/\)/, "", pre)
		if (a == c)
			return off
		u = substr(u, p + 1)
	}
	return 0
}

# body[] -> statements st[1..nst]
function parse(    i, l, incom, p, first) {
	nst = 0
	depth = 0
	acc = ""
	incom = 0
	first = 0
	for (i = 1; i <= nbody; i++) {
		l = body[i]
		if (incom) {
			p = index(l, "*/")
			if (!p)
				continue
			l = substr(l, p + 2)
			incom = 0
		}
		while ((p = index(l, "/*"))) {
			rest = substr(l, p + 2)
			q = index(rest, "*/")
			if (q)
				l = substr(l, 1, p - 1) " " substr(rest, q + 2)
			else {
				l = substr(l, 1, p - 1)
				incom = 1
			}
		}
		if (l !~ /"/)
			sub(/\/\/.*$/, "", l)
		if (l ~ /^[ \t]*#/ && acc == "") {
			emit(l, bline[i], bline[i])
			while (l ~ /\\[ \t]*$/ && i < nbody)
				l = body[++i]
			continue
		}
		if (l ~ /^[ \t]*$/)
			continue
		if (acc == "")
			first = bline[i]
		acc = acc " " l
		if (flush(first, bline[i]))
			first = 0
		else if (first == 0)
			first = bline[i]
	}
	if (acc != "")
		emit(acc, first, bline[nbody])
}

function anchored(re) {
	return "^" re "$"
}

# the header as a pattern sees it: without "} else ", and without its " {"
# unless the pattern ends in one (so "if \(x\) \{" tells a header with braces)
function header_text(s, re) {
	sub(/^\} /, "", s)
	sub(/^else /, "", s)
	if (re !~ /\\\{\$$/)
		sub(/ \{$/, "", s)
	return s
}

# the statements of the body of header h: from bfirst to blast; bclose is
# the closing "}" statement (0 for a body without braces)
# the depth outside a header ("} else if (x) {" starts inside the block it closes)
function hdepth(h) {
	return sdepth[h] - (st[h] ~ /^\}/ ? 1 : 0)
}

function block(h,    k, d) {
	bclose = 0
	if (st[h] ~ /\{$/) {
		d = hdepth(h) + 1
		for (k = h + 1; k <= nst; k++)
			if (sdepth[k] == d && st[k] ~ /^\}/) {
				bclose = k
				break
			}
		bfirst = h + 1
		blast = bclose ? bclose - 1 : nst
		return
	}
	bfirst = h + 1
	blast = h + 1
	while (blast <= nst && st[blast] ~ /^((else )?(if|while|for) ?\(.*\)|else)$/)
		blast++
}

# is statement k a statement of the body of h of its own (not under a
# nested header without braces)
function direct(h, k,    p) {
	if (st[h] !~ /\{$/)
		return k == h + 1
	if (sdepth[k] != hdepth(h) + 1)
		return 0
	p = k - 1
	if (p > h && st[p] ~ /^((\} )?(else )?(if|while|for) ?\(.*\)|(\} )?else)$/)
		return 0
	return 1
}

function first_match(re,    k) {
	for (k = 1; k <= nst; k++)
		if (st[k] ~ re)
			return k
	return 0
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
	if (!checks)
		bad("no checks")
	if (rule_failed)
		nfail++
}

# a mutant: <name> <file> <op> <args>, tab-separated, for mutants.sh
function mut(kind, op, a, b, c) {
	if (gen)
		printf "%s:%d: %s\t%s\t%s\t%s\t%s\t%s\n", FILENAME, FNR, kind, cur_file, op, a, b, c
}

function split_arrows(s, parts,    n) {
	return split(s, parts, /[ \t]+=>[ \t]+/)
}

BEGIN {
	src = ENVIRON["SRC"] != "" ? ENVIRON["SRC"] : "../.."
	overlay = ENVIRON["OVERLAY"]
	only = ENVIRON["ONLY"]
	gen = ENVIRON["GEN"] != ""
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
	checks = 0
	where = ""
	next
}

op == "in" {
	cur_file = $2
	fn = NF >= 3 ? $3 : ""
	where = cur_file (fn != "" ? " " fn "()" : "")
	nst = 0
	# ONLY=<file>: the other files are as they were when the rules held
	if (only != "" && cur_file != only)
		next
	key = cur_file SUBSEP fn
	if (key in cn) {
		nst = cn[key]
		for (k = 1; k <= nst; k++) {
			st[k] = cst[key, k]
			sfirst[k] = cfirst[key, k]
			slast[k] = clast[key, k]
			sdepth[k] = cdepth[key, k]
		}
		next
	}
	err = select(cur_file, fn)
	if (err != "") {
		bad(err)
		next
	}
	parse()
	cn[key] = nst
	for (k = 1; k <= nst; k++) {
		cst[key, k] = st[k]
		cfirst[key, k] = sfirst[k]
		clast[key, k] = slast[k]
		cdepth[key, k] = sdepth[k]
	}
	if (ENVIRON["DUMP"] != "")
		for (k = 1; k <= nst; k++)
			printf "%s %d-%d d%d: %s\n", where, sfirst[k], slast[k], sdepth[k], st[k]
	next
}

rule == "" || where == "" { printf "%s:%d: a check outside a rule or before its \"in\"\n", FILENAME, FNR; nfail++; nrules++; next }

{ checks++ }

op == "guard" {
	o = ""
	g = arg
	if (match(g, /[ \t]+before[ \t]+/)) {
		o = substr(g, RSTART + RLENGTH)
		g = substr(g, 1, RSTART - 1)
	}
	np = split_arrows(g, p)
	cre = anchored(p[1])
	ok = 0
	oi = o != "" ? first_match(o) : 0
	if (nst && o != "" && !oi)
		bad(where " has no statement matching /" o "/")
	for (h = 1; h <= nst; h++) {
		if (st[h] !~ /^(\} )?(else )?if ?\(/ || header_text(st[h], cre) !~ cre)
			continue
		ok++
		if (h > 1 && st[h - 1] ~ /^((\} )?(else )?(if|while|for) ?\(.*\)|(\} )?else)$/)
			bad(where ": \"" header_text(st[h]) "\" is the body of \"" st[h - 1] "\"")
		block(h)
		# every consequence named is a statement of the body of its own
		for (j = 2; j <= np; j++) {
			r[j] = 0
			for (k = bfirst; k <= blast; k++)
				if (st[k] ~ anchored(p[j]) && direct(h, k)) {
					r[j] = k
					break
				}
			if (!r[j])
				bad(where ": \"" header_text(st[h]) "\" does not end in /" p[j] "/")
		}
		# no part of the body is made dead
		for (k = bfirst; k <= blast; k++)
			if (st[k] ~ /^(\} )?(else )?(if|while) ?\( *(0|false|FALSE|_FALSE) *\)/ || st[k] ~ /^#if 0/)
				bad(where ": the body of \"" header_text(st[h]) "\" holds \"" st[k] "\"")
		if (oi && h > oi)
			bad(where ": \"" header_text(st[h]) "\" comes after \"" st[oi] "\"")
		# the mutants of this guard
		hl = sfirst[h]
		ll = slast[h]
		mut("check put under if (0)", "sub", hl, "if (", "if (0) if (")
		f = (st[h] ~ /^\} else/ ? "} else " : "") "if (0)" (st[h] ~ /\{$/ ? " {" : "")
		mut("condition made false", "repl", hl, ll, f)
		for (j = 2; j <= np; j++)
			if (r[j]) {
				mut("consequence emptied", "repl", sfirst[r[j]], slast[r[j]], ";")
				mut("consequence put under if (0)", "ins", sfirst[r[j]], "if (0)", "")
			}
		e = bclose ? slast[bclose] : slast[blast]
		if (oi)
			mut("check moved behind what it protects", "move", hl, e, slast[oi])
		mut("check taken out", "del", hl, e, "")
	}
	if (nst && !ok)
		bad(where " has no header matching /" cre "/")
	next
}

op == "then" {
	n = split_arrows(arg, p)
	cre = anchored(p[1])
	ok = 0
	for (h = 1; h <= nst; h++) {
		if (st[h] !~ /^(\} )?(else )?if ?\(/ || header_text(st[h], cre) !~ cre)
			continue
		ok = 1
		block(h)
		k = bclose ? bclose + 1 : blast + 1
		while (k <= nst && st[k] ~ /^#/)
			k++
		for (i = 2; i <= n; i++) {
			if (k > nst || st[k] !~ anchored(p[i])) {
				bad(where ": behind \"" header_text(st[h]) "\" comes \"" (k <= nst ? st[k] : "nothing") "\", not /" p[i] "/")
				break
			}
			mut("statement behind the check taken out", "del", sfirst[k], slast[k], "")
			k++
		}
	}
	if (nst && !ok)
		bad(where " has no header matching /" cre "/")
	next
}

op == "call" {
	o = ""
	g = arg
	if (match(g, /[ \t]+before[ \t]+/)) {
		o = substr(g, RSTART + RLENGTH)
		g = substr(g, 1, RSTART - 1)
	}
	k = first_match(anchored(g))
	oi = o != "" ? first_match(o) : 0
	if (nst && !k)
		bad(where " has no statement matching /" anchored(g) "/")
	else if (nst && o != "" && !oi)
		bad(where " has no statement matching /" o "/")
	else if (nst && oi && k > oi)
		bad(where ": \"" st[k] "\" comes after \"" st[oi] "\"")
	if (k) {
		mut("statement taken out", "del", sfirst[k], slast[k], "")
		if (oi && oi > k)
			mut("statement moved behind what it protects", "move", sfirst[k], slast[k], slast[oi])
	}
	next
}

op == "order" {
	n = split_arrows(arg, p)
	from = 1
	for (i = 1; i <= n; i++) {
		idx[i] = 0
		for (k = from; k <= nst; k++)
			if (st[k] ~ anchored(p[i])) {
				idx[i] = k
				break
			}
		if (nst && !idx[i]) {
			bad(where ": no /" anchored(p[i]) "/" (i > 1 ? " after \"" st[idx[i - 1]] "\"" : ""))
			break
		}
		from = idx[i] + 1
	}
	for (i = 1; i <= n; i++) {
		if (!idx[i])
			break
		mut("ordered statement taken out", "del", sfirst[idx[i]], slast[idx[i]], "")
		if (i < n && idx[i + 1])
			mut("ordered statement moved past the next", "move", sfirst[idx[i]], slast[idx[i]], slast[idx[i + 1]])
	}
	next
}

op == "need" {
	k = first_match(arg)
	if (nst && !k)
		bad(where " has no statement matching /" arg "/")
	if (k)
		mut("statement taken out", "del", sfirst[k], slast[k], "")
	next
}

op == "never" {
	k = first_match(arg)
	if (nst && k)
		bad(where " has the statement \"" st[k] "\"")
	next
}

op == "count" {
	want = $2
	re = arg
	sub(/^[0-9]+[ \t]+/, "", re)
	c = 0
	k1 = 0
	for (k = 1; k <= nst; k++)
		if (st[k] ~ re) {
			c++
			if (!k1)
				k1 = k
		}
	if (nst && c != want)
		bad(where " has " c " statements matching /" re "/, not " want)
	if (k1)
		mut("counted statement taken out", "del", sfirst[k1], slast[k1], "")
	next
}

{ printf "%s:%d: unknown check \"%s\"\n", FILENAME, FNR, op; nfail++; nrules++ }

END {
	done_rule()
	if (gen)
		exit nfail ? 1 : 0
	if (nfail) {
		printf "source rules: %d of %d failed\n", nfail, nrules
		exit 1
	}
	printf "source rules: %d of %d held\n", nrules, nrules
}
