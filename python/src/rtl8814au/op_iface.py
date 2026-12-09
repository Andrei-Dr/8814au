# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Adapters and interfaces of this driver: adapter.list, iface.list, iface.info."""
import re

from .ops import op


def _width(manifest, value):
    """NL80211_CHAN_WIDTH_* as MHz (an int) where the name is a plain number, else its lowercase word."""
    if value is None:
        return None
    n = manifest.name('nl80211_chan_width', value)
    if n is None:
        return None
    w = n[len('NL80211_CHAN_WIDTH_'):]
    if w == '20_NOHT':
        return '20_noht'
    return int(w) if re.fullmatch(r'\d+', w) else w.lower()


def _ours(live):
    return [i for i in sorted(live.wiphys()) if live.ours(i)]


def _iface_item(i):
    return {'ifname': i['ifname'], 'ifindex': i['ifindex'], 'wiphy': i['wiphy'], 'iftype': i['iftype'],
            'mac': i['mac']}


@op('adapter.list')
def adapter_list(ctx):
    live = ctx.live
    ours = _ours(live)
    by = sorted(live.ifaces().values(), key=lambda i: i['ifindex'])
    adapters = [{'wiphy': w, 'phy': live.wiphys()[w].get('NL80211_ATTR_WIPHY_NAME'),
                 'interfaces': [i['ifname'] for i in by if i['wiphy'] == w]} for w in ours]
    return {'adapters': adapters, 'other_drivers': len(live.wiphys()) - len(ours)}


@op('iface.list')
def iface_list(ctx, adapter=None):
    live = ctx.live
    wiphys = [live.adapter(adapter)] if adapter is not None else _ours(live)
    by = sorted(live.ifaces().values(), key=lambda i: i['ifindex'])
    return {'interfaces': [_iface_item(i) for i in by if i['wiphy'] in wiphys]}


@op('iface.info')
def iface_info(ctx, ifname):
    live = ctx.live
    live.iface(ifname)
    now = live.refresh_iface(ifname) or live.iface(ifname)
    a = now['attrs']
    link = ctx.transport.link(ifname)
    out = _iface_item(now)
    out.update({'freq': a.get('NL80211_ATTR_WIPHY_FREQ'),
                'width': _width(ctx.manifest, a.get('NL80211_ATTR_CHANNEL_WIDTH')) if 'NL80211_ATTR_WIPHY_FREQ' in a
                else None,
                'center_freq1': a.get('NL80211_ATTR_CENTER_FREQ1'),
                'tx_power_mbm': a.get('NL80211_ATTR_WIPHY_TX_POWER_LEVEL'),
                'up': bool(link and link['up'])})
    return out
