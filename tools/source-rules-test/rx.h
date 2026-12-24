/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The rule files' patterns are extended regular expressions as awk (the
 * one-true-awk of the tool's first engine) reads them in a dynamic regular
 * expression. rx_translate() writes the same expression for regcomp(3) with
 * REG_EXTENDED: what matches is the same, byte for byte.
 */
#ifndef RX_H
#define RX_H

#include <stddef.h>

/* awk: the pattern as awk reads it; out: room for outsz bytes. 0 and the
 * POSIX expression in out, or -1 and why in err (a construct whose meaning
 * differs between the two, or that awk itself refuses). strict: refuse the
 * escapes awk reads as a plain letter or a control character where another
 * regular expression dialect reads an operator (\b \B \d \D \s \S \w \W \y
 * \< \>): a pattern that holds one does not say what its author meant. */
int rx_translate(const char *awk, int strict, char *out, size_t outsz, char *err, size_t errsz);

/* What a string must hold for the pattern to match it, so that most strings
 * are answered without the regular expression machine: lit gets the longest
 * run of characters every match contains (empty when the pattern has an
 * alternative at its top level or no such run). The return value says more
 * when the whole pattern is that run: RX_LIT_ANY (the run anywhere),
 * RX_LIT_START (^run), RX_LIT_END (run$), RX_LIT_ALL (^run$): then the run
 * alone answers. 0: the run is only a necessary condition. -1: a pattern
 * rx_translate() refuses. */
enum { RX_LIT_SOME = 0, RX_LIT_ANY = 1, RX_LIT_START = 2, RX_LIT_END = 3, RX_LIT_ALL = 4 };
int rx_literal(const char *awk, char *lit, size_t litsz);

#endif
