# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The independent readback: what sysfs says about this driver's wiphys and interfaces.

Never through the SDK: these are plain reads of the kernel's files, so a case
can hold the SDK's answer against them.
"""
import os

from ..discovery import module_name
from ..manifest import load

# the driver's module name: a fact of its build (api/params.json module, from the Makefile), read the way the SDK
# reads it; a case checks it against the module sysfs binds the adapter to
MODULE = module_name(load())
SYS_MOD = 'sys/module/' + MODULE
ARPHRD_ETHER = 1
ARPHRD_IEEE80211_RADIOTAP = 803
IFF_UP = 0x1


def bound_phys(ctx):
    """{phy name: wiphy index} of every wiphy whose device is bound to the driver's module (MODULE)."""
    out = {}
    for phy in ctx.listdir('sys/class/ieee80211'):
        mod = ctx.realpath('sys/class/ieee80211/%s/device/driver/module' % phy)
        if mod and os.path.basename(mod) == MODULE:
            idx = ctx.read('sys/class/ieee80211/%s/index' % phy)
            out[phy] = int(idx) if idx is not None else None
    return out


def other_phys(ctx):
    return sorted(set(ctx.listdir('sys/class/ieee80211')) - set(bound_phys(ctx)))


def net_iface(ctx, name):
    """{ifindex, type, up, address, phy, wiphy} of interface NAME from sysfs, or None when it does not exist."""
    base = 'sys/class/net/%s' % name
    ifindex = ctx.read(base + '/ifindex')
    if ifindex is None:
        return None
    flags = ctx.read(base + '/flags')
    phy = ctx.realpath(base + '/phy80211')
    wiphy = ctx.read(base + '/phy80211/index')
    return {'ifindex': int(ifindex), 'type': int(ctx.read(base + '/type', '0')),
            'up': bool(int(flags, 16) & IFF_UP) if flags else None, 'address': ctx.read(base + '/address'),
            'phy': os.path.basename(phy) if phy else None, 'wiphy': int(wiphy) if wiphy is not None else None}


def our_ifaces(ctx):
    """{name: net_iface} of every interface on a wiphy bound to the driver's module (MODULE)."""
    phys = bound_phys(ctx)
    out = {}
    for name in ctx.listdir('sys/class/net'):
        i = net_iface(ctx, name)
        if i is not None and i['phy'] in phys:
            out[name] = i
    return out


def adapter_ifname(ctx):
    """The first interface of an 8814au wiphy that is not a radiotap (monitor) device, else the first one."""
    ifs = our_ifaces(ctx)
    for name in sorted(ifs):
        if ifs[name]['type'] != ARPHRD_IEEE80211_RADIOTAP:
            return name
    return sorted(ifs)[0] if ifs else None
