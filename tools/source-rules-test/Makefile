# SPDX-License-Identifier: GPL-2.0
#
# Rules about driver code that no host test compiles: handlers of ioctls,
# proc files and parameter files, and teardown steps, whose behavior rests on
# a check the module must keep, with what the check does when it trips, ahead
# of what it protects (rules.awk says how a rule reads).
#
# These rules are TRIPWIRES for accidental regressions, not proofs. The
# classes of change they must catch are:
#   (a) a check dropped;
#   (b) a check moved behind what it protects: held for a check that names
#       what it protects ("before", "ahead", an order, a guard's "before"); a
#       bare call says only that it stands on the function's unconditional
#       path, behind no return or goto that always leaves the function, so
#       it has no "behind" to move to (give it a "before" when something
#       must follow it);
#   (c) a check wrapped in dead or configured-off code (#if 0, an #ifdef that
#       no build sets, an #if of a kernel older than the ones shipped, if (0)),
#       or put inside an unrelated block or under an unrelated if that does
#       not enclose what it protects: every check has a mutant of each of
#       these, a call included (a call may name a header it stands under, and
#       is then held to that header);
#   (d) what a check protects copied once more without the check, or reached
#       from a new place;
#   (e) a lock pair that no longer encloses the reset it protects (the lock
#       let go and taken again in between included);
#   (f) a bound constant or a loop bound changed by one.
# A change outside these classes that the rules miss is a recorded
# limitation, not a defect of the rules. regression.mutants is a fixed list:
# entries are added, never dropped or loosened.
#
#   make check          the release gate: everything of check-fast, then
#                       engine-diff and mutant-diff, then the mutants once
#                       more on the sanitizer build (make mutants-san)
#   make check-fast     the inner loop and the push guard: engine-test, the
#                       tool's own tests (selftest.sh) and the cases of
#                       header-defaults.awk (make selftest), then every rule
#                       of *.rules against the tree, then every mutant (make
#                       mutants): for each check, the mutants rules.awk makes
#                       (one or more per class above), and the broken checks
#                       of regression.mutants; the rules must fail on each
#   make selftest       the tool's own tests alone, then header-defaults.awk
#                       (known.sh reads the headers' defaults with it) on
#                       header-defaults.test/*.h
#   make rules          the rules alone, through the engine (rules-engine,
#                       built from rules.c and rx.c: it needs a C compiler,
#                       as every other tool does)
#   make rules-awk      the rules alone through rules.awk, the reference the
#                       engine answers as
# The engine is C, not awk, for the mutants: awk read the tree again for each
# of them, one process a mutant, about 4.5 h of CPU for the full set; the
# engine reads it once and answers every mutant's pass in its own process,
# with the bytes rules.awk prints (make engine-diff and selftest.sh hold that).
#   make mutants        the mutants alone (MUTANT_ONLY=<text> narrows them,
#                       MUTANT_JOBS=<n> runs n workers) on rules-engine-fast:
#                       -O2, no sanitizers
#   make mutants-san    the same on rules-engine, the sanitizer build
#                       (AddressSanitizer, UndefinedBehaviorSanitizer, and
#                       LeakSanitizer where the system has it): a report ends
#                       the run red, and a worker it stops has its mutant
#                       ABORTED by name. rules-engine also makes make rules,
#                       the selftest and engine-diff; mutated source is the
#                       input most likely to trip the parser, so the release
#                       gate runs the mutants on it as well
#   make engine-test    the tests of rx.c, the translation of the rules'
#                       patterns for regcomp(3): its refusals, and every
#                       pattern and subject of rx-test.c read as awk reads it
#   make engine-diff    the C engine (rules.c) against rules.awk on DIFF_N
#                       random edits of the source (engine-diff.sh), DIFF_JOBS
#                       at once (MUTANT_JOBS when DIFF_JOBS is not set, else 1)
#   make mutant-diff    the engine's mutant passes, with their shortcuts (the
#                       edit made in memory, the groups a mutant cannot
#                       change left out), against plain passes on the same
#                       edits made by edit.awk or perl (mutant-diff.sh):
#                       MDIFF_N mutants of each kind, DIFF_JOBS at once
#
SRC ?= ../..
CC ?= cc

SAN := -fsanitize=address,undefined -fno-sanitize-recover=all
WARN := -Wall -Wextra -Werror -Wshadow
OPT ?= -O2
BASE_CFLAGS := -std=c11 -D_POSIX_C_SOURCE=200809L $(OPT) -g -fno-omit-frame-pointer $(WARN)
CFLAGS := $(BASE_CFLAGS) $(SAN)
ENGINE := rules-engine
FAST := rules-engine-fast

.PHONY: check check-fast selftest rules rules-awk mutants mutants-san engine-test engine-diff mutant-diff clean

check: check-fast engine-diff mutant-diff mutants-san

check-fast: engine-test selftest rules mutants

$(ENGINE): rules.c rx.c rx.h
	$(CC) $(CFLAGS) -o $@ rules.c rx.c

$(FAST): rules.c rx.c rx.h
	$(CC) $(BASE_CFLAGS) -o $@ rules.c rx.c

rx-test: rx-test.c rx.c rx.h
	$(CC) $(CFLAGS) -o $@ rx-test.c rx.c

engine-test: rx-test
	@./rx-test cases
	@sh rx-pairs.sh

engine-diff: $(ENGINE)
	@SRC=$(SRC) DIFF_JOBS=$${DIFF_JOBS:-$${MUTANT_JOBS:-1}} sh engine-diff.sh ./$(ENGINE)

mutant-diff: $(ENGINE)
	@SRC=$(SRC) DIFF_JOBS=$${DIFF_JOBS:-$${MUTANT_JOBS:-1}} sh mutant-diff.sh ./$(ENGINE)

selftest: $(ENGINE)
	@sh selftest.sh
	@LC_ALL=C awk -f header-defaults.awk header-defaults.test/*.h | LC_ALL=C sort -u | \
		diff -u header-defaults.test/expected - && \
		echo "header-defaults: the defaults of header-defaults.test as expected"

rules: $(ENGINE)
	@SRC=$(SRC) ./$(ENGINE) *.rules

rules-awk:
	@SRC=$(SRC) awk -f rules.awk *.rules

mutants: $(FAST)
	@SRC=$(SRC) RULES_ENGINE=./$(FAST) sh mutants.sh

mutants-san: $(ENGINE)
	@SRC=$(SRC) RULES_ENGINE=./$(ENGINE) sh mutants.sh

clean:
	rm -rf mutant.* $(ENGINE) $(FAST) rx-test *.dSYM
