/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The corpus every write in the grammar test is put through: one list, read
 * twice. tools/phydm-hold-test/main.c runs every string through the parser of
 * include/rtw_phydm_hold.h and through the grammar define
 * RTW_PHYDM_HOLD_PATTERN compiled with regcomp(REG_EXTENDED), and the
 * python SDK's test of the same corpus reads this file from the repository
 * and runs it against the pattern api/params.json carries. One corpus, not
 * two lists that can rot apart.
 *
 * The format is for a machine as much as for a person: one case per line,
 * `{ "the write", parser_ok, pattern_ok }`, where parser_ok is whether
 * rtw_phydm_hold_parse takes it and pattern_ok whether the grammar define
 * matches it. Strings hold no NUL byte. Escapes: \\, \", \n, \t and \xNN of
 * exactly two hex digits (the byte after \xNN is never a hex digit, so the
 * reader that takes exactly two agrees with the C compiler, which would take
 * more; split the literals when you need that). A HOLD_LONG_* macro stands
 * for one string too long to read in a row; python expands the #define.
 */

#ifndef RTW_PHYDM_HOLD_TEST_CORPUS_H
#define RTW_PHYDM_HOLD_TEST_CORPUS_H

/* Grammar-valid writes over RTW_PHYDM_HOLD_MAX_LEN: the syntax has no length. */
#define HOLD_LONG_132 "igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30"
#define HOLD_LONG_139 "igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30,igi=30"

struct grammar_case {
	const char *s;	/* the write, without a NUL inside it */
	int parser_ok;	/* 1: rtw_phydm_hold_parse takes it */
	int pattern_ok;	/* 1: RTW_PHYDM_HOLD_PATTERN matches it */
};

static const struct grammar_case grammar_cases[] = {
	/* nothing, and `none` only ever alone */
	{ "", 0, 0 },
	{ "none", 1, 1 },
	{ "none,igi=30", 0, 0 },
	{ "igi=30,none", 0, 0 },
	{ "none,none", 0, 0 },
	{ "none=", 0, 0 },
	{ "NONE", 0, 0 },
	{ "None", 0, 0 },
	{ "igi=none", 0, 0 },
	/* named twice: syntax the grammar cannot say, refused all-or-nothing */
	{ "igi=30,igi=31", 0, 1 },
	{ "igi=30,igi=auto", 0, 1 },
	{ "igi=auto,igi=auto", 0, 1 },
	{ "edcca=00:ff,edcca=01:02", 0, 1 },
	{ "dtp=hold,dtp=auto", 0, 1 },
	{ "ra=auto,ra=hold", 0, 1 },
	{ HOLD_LONG_132, 0, 1 },
	{ HOLD_LONG_139, 0, 1 },
	/* commas with nothing between or after */
	{ "igi=30,", 0, 0 },
	{ ",igi=30", 0, 0 },
	{ "igi=30,,edcca=7f:7f", 0, 0 },
	{ ",", 0, 0 },
	/* whitespace is not in the grammar, not even the newline `cat` leaves */
	{ " igi=30", 0, 0 },
	{ "igi =30", 0, 0 },
	{ "igi= 30", 0, 0 },
	{ "igi=30 ", 0, 0 },
	{ "igi=30, edcca=7f:7f", 0, 0 },
	{ "igi=30\n", 0, 0 },
	{ "igi=30\t", 0, 0 },
	/* the names and the words are lowercase */
	{ "IGI=30", 0, 0 },
	{ "Igi=30", 0, 0 },
	{ "igi=AUTO", 0, 0 },
	{ "igi=Auto", 0, 0 },
	{ "ra=HOLD", 0, 0 },
	/* no such subsystem, and a name must be whole */
	{ "foo=1", 0, 0 },
	{ "foo=30", 0, 0 },
	{ "ig=30", 0, 0 },
	{ "igi2=30", 0, 0 },
	{ "edcc=7f:7f", 0, 0 },
	{ "edccaa=7f:7f", 0, 0 },
	/* a part left empty */
	{ "igi=", 0, 0 },
	{ "=30", 0, 0 },
	{ "=", 0, 0 },
	{ "igi", 0, 0 },
	{ "auto", 0, 0 },
	{ "hold", 0, 0 },
	/* a value that is not two hex digits */
	{ "igi=zz", 0, 0 },
	{ "igi=0x30", 0, 0 },
	{ "igi=3g", 0, 0 },
	{ "igi=3", 0, 0 },
	{ "igi=030", 0, 0 },
	{ "igi=3 ", 0, 0 },
	{ "igi=-1", 0, 0 },
	{ "igi=+3", 0, 0 },
	{ "igi=30:30", 0, 0 },
	{ "igi==30", 0, 0 },
	{ "igi=30=", 0, 0 },
	/* more than the register field holds: igi is 7 bits, cfo 6 */
	{ "igi=80", 0, 0 },
	{ "igi=ff", 0, 0 },
	{ "igi=7g", 0, 0 },
	{ "cfo=40", 0, 0 },
	{ "cfo=ff", 0, 0 },
	{ "cfo=3g", 0, 0 },
	/* dtp and ra have no value to write */
	{ "dtp=00", 0, 0 },
	{ "dtp=07", 0, 0 },
	{ "dtp=ff", 0, 0 },
	{ "dtp=", 0, 0 },
	{ "dtp=hold1", 0, 0 },
	{ "ra=30", 0, 0 },
	{ "ra=", 0, 0 },
	{ "ra=hold1", 0, 0 },
	{ "ra=hol", 0, 0 },
	/* edcca is two bytes joined by `:`, and only edcca takes the pair */
	{ "edcca=7f", 0, 0 },
	{ "edcca=7f:7f:7f", 0, 0 },
	{ "edcca=7f:", 0, 0 },
	{ "edcca=:7f", 0, 0 },
	{ "edcca=7f7f", 0, 0 },
	{ "edcca=7f;7f", 0, 0 },
	{ "edcca=7f:7", 0, 0 },
	{ "edcca=7:7f", 0, 0 },
	{ "edcca=7f:7g", 0, 0 },
	{ "edcca=:", 0, 0 },
	{ "edcca=7f:7f:", 0, 0 },
	{ "edcca=gg:00", 0, 0 },
	/* hold is for the two without a value, and for them only */
	{ "igi=hold", 0, 0 },
	{ "edcca=hold", 0, 0 },
	{ "cckpd=hold", 0, 0 },
	{ "cfo=hold", 0, 0 },
	/* a separator that is not the comma */
	{ "igi=30;edcca=7f:7f", 0, 0 },
	/* bytes outside ASCII */
	{ "igi=30\xc3\xa9", 0, 0 },
	{ "\xff", 0, 0 },
	{ "ig\xe9=30", 0, 0 },
	{ "igi=3\x80", 0, 0 },
	{ "\x80igi=30", 0, 0 },
	/* the writes a caller of the parameter sends */
	{ "edcca=7f:7f", 1, 1 },
	{ "edcca=12:ab", 1, 1 },
	{ "edcca=00:00", 1, 1 },
	{ "edcca=ff:ff", 1, 1 },
	{ "edcca=7F:Ab", 1, 1 },
	{ "edcca=1a:b2", 1, 1 },
	{ "igi=30", 1, 1 },
	{ "igi=00", 1, 1 },
	{ "igi=7f", 1, 1 },
	{ "igi=3F", 1, 1 },
	{ "igi=20", 1, 1 },
	{ "cckpd=00", 1, 1 },
	{ "cckpd=ff", 1, 1 },
	{ "cckpd=CD", 1, 1 },
	{ "cfo=00", 1, 1 },
	{ "cfo=3f", 1, 1 },
	{ "dtp=hold", 1, 1 },
	{ "ra=hold", 1, 1 },
	{ "igi=auto", 1, 1 },
	{ "edcca=auto", 1, 1 },
	{ "cckpd=auto", 1, 1 },
	{ "cfo=auto", 1, 1 },
	{ "dtp=auto", 1, 1 },
	{ "ra=auto", 1, 1 },
	{ "edcca=7f:7f,igi=30", 1, 1 },
	{ "igi=30,edcca=7f:7f", 1, 1 },
	{ "igi=3F,edcca=7F:Ab,cckpd=CD", 1, 1 },
	{ "edcca=00:ff,igi=7f,cckpd=ff,cfo=3f,dtp=hold,ra=hold", 1, 1 },
	{ "ra=auto,igi=20,dtp=auto", 1, 1 },
};

#endif /* RTW_PHYDM_HOLD_TEST_CORPUS_H */
