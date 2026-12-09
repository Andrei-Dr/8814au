#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
#
# Run by build.sh inside a privileged Debian container: a Raspbian bullseye armhf root file system from the
# distribution's own archive, with a compiler and what CPython's build needs, as /cache/rootfs.tar.
set -eu
export DEBIAN_FRONTEND=noninteractive
export QEMU_CPU=arm1176
MIRROR=http://raspbian.raspberrypi.org/raspbian/
KEY_URL=https://archive.raspbian.org/raspbian.public.key
KEY_FINGERPRINT=A0DA38D0D76E8B5D638872819165938D90FDDD2E

apt-get update -qq
apt-get install -y -qq --no-install-recommends debootstrap gnupg ca-certificates curl >/dev/null
# the archive key is fetched, and believed only with the fingerprint written here
curl -fsSL -o /tmp/raspbian.public.key "$KEY_URL"
gpg --dearmor </tmp/raspbian.public.key >/tmp/raspbian.gpg
gpg --show-keys --with-colons /tmp/raspbian.gpg | grep -q "^fpr:::::::::$KEY_FINGERPRINT:" || {
	echo "the Raspbian archive key does not have the expected fingerprint"; exit 1; }
debootstrap --arch=armhf --variant=minbase --keyring=/tmp/raspbian.gpg bullseye /rootfs "$MIRROR"
echo "deb $MIRROR bullseye main" >/rootfs/etc/apt/sources.list
mount -t proc proc /rootfs/proc
chroot /rootfs apt-get update -qq
chroot /rootfs apt-get install -y -qq --no-install-recommends \
	build-essential pkg-config file binutils xz-utils ca-certificates \
	libssl-dev libffi-dev zlib1g-dev libbz2-dev liblzma-dev libsqlite3-dev
chroot /rootfs apt-get clean
umount /rootfs/proc
rm -rf /rootfs/var/lib/apt/lists/*
tar -C /rootfs --numeric-owner -cpf /cache/rootfs.tar.part .
mv /cache/rootfs.tar.part /cache/rootfs.tar
echo "rootfs: $(du -sh /rootfs | cut -f1)"
