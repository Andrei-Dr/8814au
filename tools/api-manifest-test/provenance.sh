#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# provenance.sh REPO [REV] [ROOT]: the provenance gate on a repository (it needs git and history, so it is not
# part of `make check`, which runs on exports). First the gate itself (every line the generators copy into the
# MIT manifest was last written after the fork point), then its mutant: with the fork point moved to REV, every
# one of those lines counts as upstream and the gate must fail on each of them.
set -u
REPO=${1:?repo}; REV=${2:-HEAD}; ROOT=${3:-$REPO}
PYTHON=${PYTHON:-python3}
here=$(cd "$(dirname "$0")" && pwd)
P=$here/../api-manifest/provenance.py
out=$("$PYTHON" -B "$P" --repo "$REPO" --rev "$REV" --root "$ROOT"); rc=$?
echo "$out" | tail -1
[ $rc -eq 0 ] || { echo "$out" | head -20; echo "FAILED provenance"; exit 1; }
n=$(echo "$out" | sed -n 's/^provenance ok: \([0-9]*\) copied lines.*/\1/p')
mut=$("$PYTHON" -B "$P" --repo "$REPO" --rev "$REV" --root "$ROOT" --fork "$REV"); mrc=$?
bad=$(echo "$mut" | grep -c 'last written upstream')
if [ $mrc -ne 0 ] && [ "$bad" = "$n" ]; then
	echo "killed   provenance mutant: the fork point moved to $REV flags all $n copied lines"
else
	echo "SURVIVED provenance mutant: rc=$mrc, $bad of $n lines flagged"; exit 1
fi
