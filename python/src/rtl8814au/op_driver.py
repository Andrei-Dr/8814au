# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""driver.identity and driver.doctor: the loaded module, its manifest, its adapters, and what this process may do."""
import errno

from . import _capture
from .discovery import module_name
from .op_local import availability
from .ops import CAPS, op
from .transport import TransportError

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


def _firmware(ctx, wiphy):
    """The version of the firmware WIPHY's chip runs, as the driver reports it in ethtool's driver information
    (fw_version), or None when it reports none: the chip runs none (the driver loads it when the adapter's first
    interface is brought up and powers an idle adapter off), the module was built before it reported the firmware,
    or no interface of the adapter answers ethtool (a monitor vif answers none)."""
    for x in sorted((x for x in ctx.live.ifaces().values() if x['wiphy'] == wiphy), key=lambda x: x['ifindex']):
        try:
            info = ctx.transport.ethtool_drvinfo(x['ifname'])
        except TransportError as e:
            if e.errno in (errno.EOPNOTSUPP, errno.ENODEV) and e.code is None:
                continue  # no ethtool on this interface (a vif), or it went away: ask the next
            raise
        return info['fw_version'] or None
    return None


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
            adapters.append({'phy': phy, 'wiphy': idx, 'usb': _usb(t, phy), 'firmware': _firmware(ctx, idx),
                             'chip_cut': None})
    return {'module': dict(live.module()), 'kernel': osrel.strip() if osrel else None, 'match': live.match(),
            'adapters': adapters, 'capture_engine': _capture.engine_info()}


@op('driver.doctor')
def driver_doctor(ctx):
    live = ctx.live
    caps = set(ctx.transport.caps())
    mod = live.module()
    match = live.match()
    problems = []
    if not mod['loaded']:
        problems.append('module {0} is not loaded: load it (modprobe {0}) to use the ops that need it'.format(
            module_name(ctx.manifest)))
    elif match == 'absent':
        problems.append('the module reports no rtw_api: it is not a build of this tree, so counters and parameters '
                        'come unlabeled and ops whose needs it cannot prove are refused')
    elif match == 'other_major':
        problems.append('the module was built from API %s, another MAJOR than this SDK\'s %s: writes are refused '
                        'in strict mode' % (mod['rtw_api'], ctx.manifest.rtw_api))
    if mod['loaded'] and not any(live.ours(i) for i in live.wiphys()):
        problems.append('no adapter of module %s is present' % module_name(ctx.manifest))
    for c in CAPS:
        if c not in caps:
            problems.append('this process lacks %s: the ops that need it are refused (run them with it, or as root)'
                            % c)
    ops = dict((m['name'], {'may_run': why is None, 'reason': why}) for m, why in availability(ctx))
    return {'capabilities': dict((c, c in caps) for c in CAPS),
            'module': {'loaded': mod['loaded'], 'rtw_api': mod['rtw_api'], 'match': match},
            'ops': ops, 'problems': problems}
