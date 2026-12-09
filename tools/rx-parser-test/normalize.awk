# SPDX-License-Identifier: GPL-2.0
#
# Put first in front of a source rule (awk -f normalize.awk -f rule.awk, or
# its text at the start of an inline program, see NORM in the Makefile): the
# rule sees every line with no blank at its end and its indentation as tabs,
# one for every 8 columns and the rest as spaces, so a reformat that keeps the code (spaces for
# tabs, a blank at the end of a line) does not decide a rule. Its variables
# start with nz_ so that no rule's own is taken. The text between the code
# lines has no comment and every statement ends with a ";".
{ sub(/[ \t]+$/, ""); if (match($0, /^[ \t]+/)) { nz_w = substr($0, 1, RLENGTH); nz_r = substr($0, RLENGTH + 1); nz_c = 0; for (nz_k = 1; nz_k <= length(nz_w); nz_k++) nz_c = (substr(nz_w, nz_k, 1) == "\t") ? nz_c - nz_c % 8 + 8 : nz_c + 1; nz_i = ""; for (nz_k = 0; nz_k < int(nz_c / 8); nz_k++) nz_i = nz_i "\t"; for (nz_k = 0; nz_k < nz_c % 8; nz_k++) nz_i = nz_i " "; $0 = nz_i nz_r } }
