#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
#
# The rtl8814au wheel with the C capture helper for ARMv6 Linux (Raspberry Pi 1 and Zero), tag
# cp311-abi3-linux_armv6l. No manylinux image exists for that architecture and Debian's armhf is ARMv7, so the
# wheel is built where such a board's own software is built: in a Raspbian userland, under emulation with the
# board's CPU model (QEMU_CPU=arm1176, on which an ARMv7 instruction traps), against a CPython built there
# from python.org's source.
#
#   sh python/armv6/build.sh OUT [CACHE]
#
# OUT gets the wheel; CACHE (default OUT/cache) keeps the two slow parts between runs: the Raspbian root file
# system (rootfs.tar) and the CPython built in it (python-armv6.tar.xz). Needs docker and qemu-user for ARM
# registered with the kernel (binfmt), which Docker Desktop has and docker/setup-qemu-action provides.
#
# Every input from the network is checked: the Raspbian archive key by its fingerprint, the packages by that
# key (debootstrap), CPython's source by its SHA-256, the helper image by its digest.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=${1:?usage: build.sh OUT [CACHE]}
mkdir -p "$out"
out=$(cd "$out" && pwd)
cache=${2:-$out/cache}
mkdir -p "$cache"
cache=$(cd "$cache" && pwd)

IMAGE=rtl8814au-armv6-build:bullseye
HELPER=debian:bookworm-slim@sha256:e67eeead736ff7bbe258ef088bff683635c561b1fcfefad0806c1df4ab49ce0e
PYTHON=3.12.16
PYTHON_SHA256=b5796915dc45ff745cfb4e990a7e7c93d6f546328a102ce31448d69ebc37575c

# 1. The Raspbian bullseye root file system, as an image for linux/arm/v6.
if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
	if [ ! -s "$cache/rootfs.tar" ]; then
		docker run --rm --privileged -v "$here":/recipe:ro -v "$cache":/cache "$HELPER" sh /recipe/rootfs-in.sh
	fi
	docker import --platform linux/arm/v6 "$cache/rootfs.tar" "$IMAGE" >/dev/null
fi

# 2. CPython, built in that userland.
if [ ! -s "$cache/python-armv6.tar.xz" ]; then
	src=$cache/Python-$PYTHON.tar.xz
	[ -s "$src" ] || curl -fsSL -o "$src" "https://www.python.org/ftp/python/$PYTHON/Python-$PYTHON.tar.xz"
	echo "$PYTHON_SHA256  $src" | sha256sum -c - >/dev/null || { echo "CPython's source does not have the expected SHA-256"; exit 1; }
	docker run --rm --platform linux/arm/v6 -e QEMU_CPU=arm1176 -e PYTHON="$PYTHON" \
		-v "$here":/recipe:ro -v "$cache":/cache "$IMAGE" sh /recipe/python-in.sh
fi

# 3. The wheel: built, read back, installed and run there.
# (without the right to open a packet socket: see wheel-in.sh)
docker run --rm --platform linux/arm/v6 --cap-drop NET_RAW -e QEMU_CPU=arm1176 \
	-v "$root":/src:ro -v "$cache":/cache:ro -v "$out":/out "$IMAGE" sh /src/python/armv6/wheel-in.sh
ls -l "$out"/*.whl
