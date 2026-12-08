#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# known.sh <tree>: the CONFIG_ symbols some build of the tree can set, one per
# line: every one the sources and the Makefiles name twice or more. A symbol
# named once is one nothing defines and nothing else tests: code under it is
# code no build compiles (rules.awk fails a checked statement under one).
cd "${1:-../..}" || exit 2
{ find include core hal os_dep platform -name '*.[ch]' -exec cat {} + 2>/dev/null; cat Makefile ./*.mk 2>/dev/null; } |
	LC_ALL=C tr -cs 'A-Za-z0-9_' '\n' | LC_ALL=C awk '/^CONFIG_/ { n[$0]++ } END { for (s in n) if (n[s] >= 2) print s }'
