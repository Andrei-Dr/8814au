#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
#
# Run by build.sh inside the Raspbian userland (linux/arm/v6 under qemu-user, QEMU_CPU=arm1176): CPython
# $PYTHON built from /cache/Python-$PYTHON.tar.xz for /opt/python3, as /cache/python-armv6.tar.xz. It is the
# interpreter the wheel is built and tried with; nothing of it goes into the wheel (the helper uses the limited
# API and links no libpython).
set -eu
: "${PYTHON:?the CPython version}"
# The emulated core must be the board's: an ARMv7 instruction has to trap, or code that cannot run on an
# ARMv6 board would pass every test here.
cd /tmp
printf 'int main(void){int r; __asm__ volatile("movw %%0, #1" : "=r"(r)); return r - 1;}\n' >v7.c
gcc -march=armv7-a -marm -o v7 v7.c
set +e; ./v7 2>/dev/null; rc=$?; set -e
[ "$rc" -eq 132 ] || { echo "an ARMv7 instruction ran (rc $rc): this is not an emulated ARMv6 core"; exit 3; }
echo "ARMv6 core: an ARMv7 instruction traps; $(gcc --version | head -1)"

mkdir -p /build && cd /build
tar -xJf "/cache/Python-$PYTHON.tar.xz"
cd "Python-$PYTHON"
CFLAGS="-march=armv6 -mfpu=vfp -mfloat-abi=hard" ./configure --prefix=/opt/python3 --with-ensurepip=install \
	--build=arm-linux-gnueabihf >/tmp/configure.log 2>&1 || { tail -30 /tmp/configure.log; exit 1; }
make -j"$(nproc)" >/tmp/make.log 2>&1 || { tail -40 /tmp/make.log; exit 1; }
make install DESTDIR=/stage >/tmp/install.log 2>&1 || { tail -30 /tmp/install.log; exit 1; }
/stage/opt/python3/bin/python3 -c 'import ssl, zlib, ctypes, venv, sys; print("built", sys.version.split()[0])'
tar -C /stage/opt -cf - python3 | xz -T0 -6 >/cache/python-armv6.tar.xz.part
mv /cache/python-armv6.tar.xz.part /cache/python-armv6.tar.xz
