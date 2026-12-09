# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""driver.identity: the loaded module, the manifest it was built from, its adapters and the capture engine."""
from . import _capture
from .ops import op

USB = (('id_vendor', 'idVendor', str), ('id_product', 'idProduct', str), ('bcd_device', 'bcdDevice', str),
       ('speed_mbps', 'speed', int), ('busnum', 'busnum', int), ('devnum', 'devnum', int))


def _usb(t, phy):
    """The USB device facts of PHY from sysfs (the parent of its USB interface), or None when any is missing."""
    out = {}
    for key, name, conv in USB:
        v = t.read('/sys/class/ieee80211/%s/device/../%s' % (phy, name))
        if v is None:
            return None
        try:
            out[key] = conv(v.strip())
        except ValueError:
            return None
    return out


@op('driver.identity')
def driver_identity(ctx):
    live = ctx.live
    t = ctx.transport
    osrel = t.read('/proc/sys/kernel/osrelease')
    adapters = []
    if live.module()['loaded']:
        for idx in sorted(live.wiphys()):
            if not live.ours(idx):
                continue
            phy = live.wiphys()[idx].get('NL80211_ATTR_WIPHY_NAME')
            adapters.append({'phy': phy, 'wiphy': idx, 'usb': _usb(t, phy), 'firmware': None, 'chip_cut': None})
    return {'module': dict(live.module()), 'kernel': osrel.strip() if osrel else None, 'match': live.match(),
            'adapters': adapters, 'capture_engine': _capture.engine_info()}
