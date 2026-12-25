# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Adapters and interfaces of this driver: adapter.list, adapter.capabilities, iface.list, iface.info."""
import re

from .op_power_save import power_save, power_save_state
from .op_txpower import channel_max
from .ops import op

EXT_PREFIX = 'NL80211_EXT_FEATURE_'


def _width(ctx, value, field):
    """An NL80211_CHAN_WIDTH_* value as MHz (an int) where its word is a plain number, else the word (ChanWidth), or
    unknown:<N> with a warning for a value the vendored names lack."""
    if value is None:
        return None
    w = ctx.manifest.uapi_word('nl80211_chan_width', value, ctx.warnings, field)
    return int(w) if re.fullmatch(r'\d+', w) else w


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
                'width': _width(ctx, a.get('NL80211_ATTR_CHANNEL_WIDTH'), 'width of %s' % ifname)
                if 'NL80211_ATTR_WIPHY_FREQ' in a else None,
                'center_freq1': a.get('NL80211_ATTR_CENTER_FREQ1'),
                'tx_power_mbm': a.get('NL80211_ATTR_WIPHY_TX_POWER_LEVEL'),
                'channel_max_mbm': channel_max(live, now)[1],
                # the monitor vif has no power save (the driver refuses it): cfg80211's flag there means nothing.
                # The state is the driver's own answer (its ethtool -S row), the request is cfg80211's echo
                'power_save': None if live.role(ifname) == 'vif' else power_save_state(ctx, now),
                'power_save_requested': None if live.role(ifname) == 'vif' else power_save(ctx, now),
                'up':bool(link and link['up'])})
    return out


def _cipher(selectors, suite):
    """A cipher suite selector (u32: OUI << 8 | type) as the driver's name for it, else as OUI:type text."""
    text = '%02x-%02x-%02x:%d' % (suite >> 24 & 0xff, suite >> 16 & 0xff, suite >> 8 & 0xff, suite & 0xff)
    name = selectors.get(text)
    return name[len('WLAN_CIPHER_SUITE_'):] if name else text


@op('adapter.capabilities')
def adapter_capabilities(ctx, adapter):
    m = ctx.manifest
    live = ctx.live
    idx = live.adapter(adapter)
    w = live.wiphys()[idx]

    def types(attr, field):
        # the codec keeps the number of a type the vendored names lack (a newer kernel): it reads unknown:<N>
        vals = sorted(set(n if isinstance(n, int) else m.value('nl80211_iftype', n) for n in w.get(attr, [])))
        return [m.uapi_word('nl80211_iftype', v, ctx.warnings, field) for v in vals]

    selectors = dict((sel, name) for name, sel in m.map.get('ciphers', {}).items())
    feats = w.get('NL80211_ATTR_FEATURE_FLAGS') or 0
    features = [n[len('NL80211_FEATURE_'):] for n, v in m.enums['nl80211_feature_flags'] if feats & v]
    ext_features = []
    for n in live.ext_features(idx) or []:
        name = m.name('nl80211_ext_feature_index', n)
        ext_features.append(name[len(EXT_PREFIX):] if name else m.unknown('nl80211_ext_feature_index', n,
                                                                           ctx.warnings, 'ext_features'))
    bands = {}
    for key, b in live.channels(idx).items():
        fs = b['freqs']
        bands[key] = {'freqs': [f for f in fs if not fs[f]['disabled']],
                      'disabled': [f for f in fs if fs[f]['disabled']],
                      'widths': b['widths'],
                      'flags': dict((str(f), fs[f]['flags']) for f in fs if fs[f]['flags'])}
    return {'wiphy': idx, 'phy': w.get('NL80211_ATTR_WIPHY_NAME'),
            'iftypes': types('NL80211_ATTR_SUPPORTED_IFTYPES', 'iftypes'),
            'software_iftypes': types('NL80211_ATTR_SOFTWARE_IFTYPES', 'software_iftypes'),
            'commands': sorted(set(m.name('nl80211_commands', c) or m.unknown('nl80211_commands', c, ctx.warnings,
                                                                               'commands')
                                   for c in w.get('NL80211_ATTR_SUPPORTED_COMMANDS', []))),
            'ciphers': [_cipher(selectors, s) for s in w.get('NL80211_ATTR_CIPHER_SUITES', [])],
            'features': features, 'ext_features': ext_features, 'bands': bands}
