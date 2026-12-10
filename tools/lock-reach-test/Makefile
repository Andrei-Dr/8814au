# SPDX-License-Identifier: GPL-2.0
#
# asoc_list_lock, the AP's list of associated stations, read from the driver
# source (rules.sh, ../lock-reach.awk):
#
#   make check          nothing that runs while it is held takes it again, or a
#                       reorder queue lock; a station removed under it has the
#                       end of its receive reordering done after the lock, and
#                       only while it is still the association its DELBA went to
#   make mutants        put each bug back in a scratch copy of the tree, or
#                       break the rule's reading of it, in turn; every one must
#                       fail rules.sh
#
check:
	sh ./rules.sh
mutants:
	sh ./mutants.sh
clean:
	rm -rf mutant.*

.PHONY: check mutants clean
