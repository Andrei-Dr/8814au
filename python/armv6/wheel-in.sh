#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
#
# Run by build.sh inside the Raspbian userland (linux/arm/v6 under qemu-user, QEMU_CPU=arm1176), /src = the
# repository (read-only), /cache = what build.sh keeps, /out = where the wheel goes.
#
# Builds the wheel with the C capture helper, and lets nothing out that is not what it claims: the tag is
# cp311-abi3-linux_armv6l, the helper's code is ARMv6 by its ELF attributes, it needs nothing but the C
# library, and, installed in a fresh environment on the emulated ARMv6 core, it loads, is in use, passes the
# engine's own comparison with the Python implementation, and passes the capture tests.
set -eu
PY=${PY:-/opt/python3/bin/python3}
if [ ! -x "$PY" ]; then
	tar -xJf /cache/python-armv6.tar.xz -C /opt
fi
echo "$(uname -m), QEMU_CPU=${QEMU_CPU:-unset}, $("$PY" -c 'import sys, sysconfig; print("CPython", sys.version.split()[0], sysconfig.get_platform())')"
# the SDK's part of the repository, and what its tests build their radiotap vectors from
rm -rf /build/src && mkdir -p /build/src/tools /build/src/include && cd /src
cp -r pyproject.toml .gitignore api LICENSES python skills /build/src/
cp -r tools/rx-parser-test /build/src/tools/ && cp include/rtw_rx_radiotap.h include/rtw_rx_quality.h /build/src/include/
cd /build/src
find . -name '_fast*.so' -delete
"$PY" -m venv /tmp/build-env
/tmp/build-env/bin/pip install -q --disable-pip-version-check 'hatchling>=1.27' build
rm -rf /tmp/dist
RTL8814AU_BUILD_C=require RTL8814AU_WHEEL_PLAT=linux_armv6l CFLAGS="-Werror ${CFLAGS:-}" \
	/tmp/build-env/bin/python -m build --no-isolation --wheel --outdir /tmp/dist .
wheel=$(ls /tmp/dist/*.whl)
case "$wheel" in *-cp311-abi3-linux_armv6l.whl) ;; *) echo "not the wheel expected: $wheel"; exit 1 ;; esac

rm -rf /tmp/unpacked && mkdir /tmp/unpacked && cd /tmp/unpacked
"$PY" -m zipfile -e "$wheel" .
grep -qx 'Tag: cp311-abi3-linux_armv6l' ./*.dist-info/WHEEL || { echo "the wheel's tag is not cp311-abi3-linux_armv6l"; exit 1; }
grep -qx 'Root-Is-Purelib: false' ./*.dist-info/WHEEL || { echo "the wheel says it is pure"; exit 1; }
so=rtl8814au/_capture/_fast.abi3.so
arch=$(readelf -A "$so" | sed -n 's/.*Tag_CPU_arch: //p')
case "$arch" in v6|v6KZ) ;; *) echo "the helper's CPU architecture is '$arch', not ARMv6"; exit 1 ;; esac
readelf -A "$so" | grep -q 'Tag_ABI_VFP_args: VFP registers' || { echo "the helper is not hard-float"; exit 1; }
needed=$(readelf -d "$so" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | tr '\n' ' ')
[ "$needed" = "libc.so.6 " ] || { echo "the helper needs more than the C library: $needed"; exit 1; }
echo "helper: CPU $arch, hard-float, needs $needed, symbols up to $(objdump -T "$so" | grep -o 'GLIBC_[0-9.]*' | sort -u -V | tail -1)"

"$PY" -m venv /tmp/try-env
/tmp/try-env/bin/pip install -q --disable-pip-version-check "$wheel" pytest
cd /tmp
/tmp/try-env/bin/python -I -c '
from rtl8814au import _capture
engine, check = _capture.engine_info(), _capture.equivalence()
print(engine, check["verdict"])
assert engine == {"c_extension": "present", "c_extension_version": engine["c_extension_version"], "parser": "c",
                  "harvest": "c", "writer": "c"}, engine
assert check["status"] == "pass", check
'
# The capture tests against the installed wheel (not the source tree: no project configuration is read).
# Not the long leak runs, which say nothing about an architecture; and the tests on a real packet ring skip
# here, because build.sh takes the right to open a packet socket away: the emulator does not pass the ring's
# socket options on to the kernel.
RTL8814AU_REQUIRE_C=1 RTL8814AU_FUZZ_N=${RTL8814AU_FUZZ_N:-2000} /tmp/try-env/bin/python -m pytest -q -p no:cacheprovider \
	-c /dev/null --rootdir /build/src/python/tests --ignore /build/src/python/tests/capture/test_leak.py \
	/build/src/python/tests/capture
cp "$wheel" /out/
sha256sum "$wheel"
