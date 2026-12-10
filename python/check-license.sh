#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
#
# check-license.sh TREE REUSE_VENV: license_check.py on TREE, then its mutant: a copy of TREE whose
# python/src/rtl8814au/errors.py lost its two header lines must fail, naming that file.
set -u
TREE=${1:?tree}; V=${2:?venv with reuse}
here=$(cd "$(dirname "$0")" && pwd)
out=$("$V/bin/python" -B "$here/license_check.py" --root "$TREE" --reuse "$V/bin/reuse"); rc=$?
echo "$out" | tail -12
[ $rc -eq 0 ] || exit 1
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
(cd "$TREE" && tar -cf - --exclude '.venv*' --exclude __pycache__ --exclude .git --exclude 'mutant.tmp' .) | tar -xf - -C "$tmp"
sed -i.bak -e '/SPDX-License-Identifier: MIT/d' -e '/Copyright (c) 2026 Andrei/d' "$tmp/python/src/rtl8814au/errors.py"
rm -f "$tmp/python/src/rtl8814au/errors.py.bak"
out=$("$V/bin/python" -B "$here/license_check.py" --root "$tmp" --reuse "$V/bin/reuse"); rc=$?
# a case, not `echo | grep -q`: grep -q exits at the first match and the echo writing the rest dies of SIGPIPE
named=0
case $out in *python/src/rtl8814au/errors.py*) named=1 ;; esac
if [ $rc -ne 0 ] && [ $named = 1 ]; then
	echo "killed   license mutant: errors.py without its header fails"
else
	echo "SURVIVED license mutant: rc=$rc"; exit 1
fi
