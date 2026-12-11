# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The write ops: link.set_state, iface.set_type, iface.set_monitor_flags, iface.set_channel, iface.add_monitor,
iface.del. Each is idempotent (nothing is sent when the state already holds; changed false), reports the state
it replaced in `previous`, and changes nothing but what its name says (no type change on the side)."""
from .errors import Rtl8814auError
from .op_counters import _stats
from .op_iface import _iface_item, _width
from .ops import Result, op

# IEEE 802.11-2020 Annex E, 5 GHz channelization: the center channel of every 40, 80 and 160 MHz block. A
# protocol table: it only COMPUTES center_freq1; whether the adapter offers a width or a channel is the live
# wiphy's to say (_live_channel).
CENTERS = {40: (38, 46, 54, 62, 102, 110, 118, 126, 134, 142, 151, 159, 167, 175),
           80: (42, 58, 106, 122, 138, 155, 171),
           160: (50, 114, 163)}


def _iftype(m, name):
    return m.value('nl80211_iftype', 'NL80211_IFTYPE_' + name.upper())


@op('link.set_state')
def link_set_state(ctx, ifname, up):
    i = ctx.live.iface(ifname)
    now = ctx.transport.link(ifname)
    if now is not None and now['up'] == up:
        return Result({'ifname': ifname, 'up': up}, changed=False, previous={'up': up})
    ctx.write('rtnetlink', {'msg': 'RTM_NEWLINK', 'ifindex': i['ifindex'], 'up': up},
              lambda: ctx.transport.set_link(i['ifindex'], up))
    return Result({'ifname': ifname, 'up': up}, changed=True, previous={'up': bool(now and now['up'])})


@op('iface.set_type')
def iface_set_type(ctx, ifname, iftype):
    live = ctx.live
    live.iface(ifname)
    if live.role(ifname) == 'vif':
        raise Rtl8814auError('invalid_argument', '%s is the adapter\'s monitor vif, which stays a monitor; nothing '
                             'was sent' % ifname, hint='iface.del removes the vif; iface.set_type changes the type of '
                             'the adapter\'s own interface (iface.list)')
    now = live.refresh_iface(ifname)
    if now['iftype'] == iftype:
        return Result(_iface_item(now), changed=False, previous={'iftype': iftype})
    ctx.nl80211('NL80211_CMD_SET_INTERFACE', {'NL80211_ATTR_IFINDEX': now['ifindex'],
                                              'NL80211_ATTR_IFTYPE': _iftype(ctx.manifest, iftype)})
    after = dict(now, iftype=iftype) if ctx.dry_run else live.refresh_iface(ifname)
    return Result(_iface_item(after), changed=True, previous={'iftype': now['iftype']})


def _gauges(ctx, i):
    """{'fcsfail_if', 'fcsfail_vif'}: the adapter's two fcsfail gauges, 'unknown' when the module has none."""
    src, names, values = _stats(ctx, i)
    have = dict(zip(names, values))
    names = ctx.manifest.catalog['x-gauges']  # role -> the driver's gauge name (C3 pins each to the facts)
    return src, dict((k, bool(have[n]) if n in have else 'unknown') for k, n in sorted(names.items()))


@op('iface.set_monitor_flags')
def iface_set_monitor_flags(ctx, ifname, flags):
    i = ctx.live.iface(ifname)
    want = sorted(set(flags))
    src, active = _gauges(ctx, i)
    mine = active['fcsfail_if' if src['ifname'] == ifname else 'fcsfail_vif']
    if (mine == 'unknown' and ctx.live.match() in ('exact', 'same_major')
            and not ctx.manifest.nl80211.get('monitor_flags_read')):
        # the build reads no monitor flag (x-requires already refused any flag asked for), so none is in force and
        # [] changes nothing; sending it anyway would not be harmless: the driver's change_iface re-opens the netdev
        return Result({'ifname': ifname, 'flags': want, 'active': active}, changed=False, previous={'flags': []})
    if mine == 'unknown':
        before = 'unknown'
        ctx.warnings.append('the module reports no fcsfail gauges, so the flags in force before and after are '
                            'unknown; the request %s sent' % ('would be' if ctx.dry_run else 'was'))
    else:
        before = ['fcsfail'] if mine else []
        if before == want:
            return Result({'ifname': ifname, 'flags': want, 'active': active}, changed=False,
                          previous={'flags': before})
    # no NL80211_ATTR_IFTYPE: nl80211 keeps the interface's type and refuses monitor flags on any other type
    # (nl80211_parse_mon_options, EINVAL), so a type can never change on the side, whatever happened since the check
    ctx.nl80211('NL80211_CMD_SET_INTERFACE', {
        'NL80211_ATTR_IFINDEX': i['ifindex'],
        'NL80211_ATTR_MNTR_FLAGS': ['NL80211_MNTR_FLAG_' + f.upper() for f in want]})
    if not ctx.dry_run:
        src, active = _gauges(ctx, i)
    return Result({'ifname': ifname, 'flags': want, 'active': active},
                  changed=None if before == 'unknown' else True, previous={'flags': before})


def _center(freq, width, center_freq1, band):
    """The center frequency of the channel FREQ at WIDTH on BAND (the wiphy's band key), or invalid_argument."""
    def bad(msg):
        return Rtl8814auError('invalid_argument', msg, hint='iface.set_channel takes the primary channel\'s freq; '
                              'on 2.4 GHz a 40 MHz channel also needs center_freq1')
    if width == 20:
        if center_freq1 not in (None, freq):
            raise bad('a 20 MHz channel is centered on its own frequency, not %s' % center_freq1)
        return freq
    if band == '2ghz':
        if width != 40:
            raise bad('2.4 GHz has no %d MHz channels' % width)
        if center_freq1 is None:
            raise bad('a 40 MHz channel on 2.4 GHz needs center_freq1 (freq + 10 or freq - 10)')
        if abs(center_freq1 - freq) != 10:
            raise bad('center_freq1 %d is not 10 MHz from %d' % (center_freq1, freq))
        return center_freq1
    if band != '5ghz':
        raise bad('the SDK knows no %d MHz channel blocks on the %s band' % (width, band))
    ch = (freq - 5000) // 5
    for c in CENTERS.get(width, ()):
        if abs(ch - c) < width // 10 and (ch - c) % 4 == 2:
            center = 5000 + 5 * c
            if center_freq1 not in (None, center):
                raise bad('the %d MHz block of %d MHz is centered on %d, not %s' % (width, freq, center, center_freq1))
            return center
    raise bad('%d MHz is the primary channel of no %d MHz block' % (freq, width))


def _offered(bands):
    return '; '.join('%s: %s' % (k, ', '.join(str(f) for f in sorted(b['freqs']) if not b['freqs'][f]['disabled']))
                     for k, b in sorted(bands.items()))


def _live_channel(ctx, wiphy, freq, width, center_freq1):
    """FREQ at WIDTH against the adapter's channels now (Live.channels): its center, or the refusal, nothing sent.
    Not listed, a width the band's capabilities do not offer, listed but disabled under the regulatory domain in
    force, or a block over a disabled channel or one the kernel flags against this width: invalid_argument (the
    kernel answers EINVAL to each; none is interface state an op could fix). A monitor may listen on a radar or no-IR channel (nl80211 refuses only a disabled one there), so
    those only warn."""
    bands = ctx.live.channels(wiphy)
    band = [k for k, b in bands.items() if freq in b['freqs']]
    if not band:
        raise Rtl8814auError('invalid_argument', '%d MHz is not a channel of this adapter; nothing was sent' % freq,
                             hint='its channels now (adapter.capabilities): %s' % _offered(bands))
    band = band[0]
    b = bands[band]
    if width not in b['widths']:
        raise Rtl8814auError('invalid_argument', 'this adapter offers no %d MHz channels on %s; nothing was sent'
                             % (width, band), hint='it offers %s MHz there' % ', '.join(str(x) for x in b['widths']))
    center = _center(freq, width, center_freq1, band)
    span = range(center - width // 2 + 10, center + width // 2, 20)
    # as _cfg80211_chandef_usable: every channel of the block present and not disabled, unless (v6.12) the kernel
    # says a monitor may use it (can_monitor)
    gone = [f for f in span if f not in b['freqs'] or (b['freqs'][f]['disabled']
                                                       and 'can_monitor' not in b['freqs'][f]['flags'])]
    if gone:
        raise Rtl8814auError('invalid_argument', 'the %d MHz channel at %d MHz takes %s MHz, which this adapter %s now; '
                             'nothing was sent' % (width, freq, ', '.join(str(f) for f in gone),
                                                   'lists as disabled' if all(f in b['freqs'] for f in gone)
                                                   else 'does not list'),
                             hint='the regulatory domain in force disables it; pick another channel (its channels: '
                             '%s)' % _offered({band: b}))
    # the width's own flag: NO_HT40MINUS/PLUS on the control channel only; NO_20/80/160MHZ on every channel of the block
    if width == 40:
        no = 'no_ht40_plus' if center > freq else 'no_ht40_minus'
        flagged = [freq] if no in b['freqs'][freq]['flags'] else []
    else:
        no = {20: 'no_20mhz', 80: 'no_80mhz', 160: 'no_160mhz'}.get(width)
        flagged = [f for f in span if no and no in b['freqs'][f]['flags']]
    if flagged:
        raise Rtl8814auError('invalid_argument', 'the kernel flags %s MHz %s, so this %d MHz channel cannot be used now; '
                             'nothing was sent' % (', '.join(str(f) for f in flagged), no, width),
                             hint='a narrower width, or another channel')
    radar = [f for f in span if set(b['freqs'][f]['flags']) & {'radar', 'no_ir'}]
    if radar:
        ctx.warnings.append('%s MHz is a radar or no-IR channel here: a monitor listens there; nothing transmits'
                            % ', '.join(str(f) for f in radar))
    return center


def _request_width(width):
    """(MHz, no-HT) for WIDTH as the op takes it: MHz, or a width word iface.info reports, so a read or a previous
    can be written back. 20_noht is 20 MHz without HT; a word that is a number is that many MHz; any other word
    (80p80) needs a second center frequency, which this op does not take."""
    if isinstance(width, int):
        return width, False
    if width == '20_noht':
        return 20, True
    if width.isdigit():
        return int(width), False
    raise Rtl8814auError('invalid_argument', 'a %s channel needs a second center frequency, which iface.set_channel '
                         'does not take; nothing was sent' % width,
                         hint='a width in MHz this adapter offers: adapter.capabilities bands.<band>.widths')


@op('iface.set_channel')
def iface_set_channel(ctx, ifname, freq, width=20, center_freq1=None):
    live = ctx.live
    m = ctx.manifest
    i = live.iface(ifname)
    width, noht = _request_width(width)
    center = _live_channel(ctx, i['wiphy'], freq, width, center_freq1)
    now = live.refresh_iface(ifname)
    before = _channel(ctx, now)
    want = {'freq': freq, 'width': width, 'center_freq1': center}
    result = dict(want, ifname=ifname)
    if _held(before) == want:
        return Result(result, changed=False, previous=before)
    ctx.nl80211('NL80211_CMD_SET_CHANNEL', {
        'NL80211_ATTR_IFINDEX': now['ifindex'], 'NL80211_ATTR_WIPHY_FREQ': freq,
        'NL80211_ATTR_CHANNEL_WIDTH': m.value('nl80211_chan_width', 'NL80211_CHAN_WIDTH_20_NOHT' if noht
                                              else _chan_width(ctx, i['wiphy'], freq, width)),
        'NL80211_ATTR_CENTER_FREQ1': center})
    if not ctx.dry_run:
        # the driver answers 0 whatever its channel command did: what counts is the channel it reports now
        after = _channel(ctx, live.refresh_iface(ifname))
        if _held(after) != want:
            raise Rtl8814auError('kernel', 'the driver took the request for %d MHz at %d MHz (center %d) and now '
                                 'reports %s MHz at %s MHz (center %s)' % (freq, width, center, after['freq'],
                                                                         after['width'], after['center_freq1']),
                                 hint='iface.info shows the channel in force; the driver log says why')
    return Result(result, changed=True, previous=before)


def _chan_width(ctx, wiphy, freq, width):
    """The NL80211_CHAN_WIDTH_* name for WIDTH: 20 MHz is HT20 only on a band with HT capabilities (nl80211 refuses
    HT20 without them), else 20 MHz no-HT."""
    if width == 20:
        band = [b for b in ctx.live.channels(wiphy).values() if freq in b['freqs']]
        if band and band[0]['ht_capa'] is None:
            return 'NL80211_CHAN_WIDTH_20_NOHT'
    return 'NL80211_CHAN_WIDTH_%d' % width


def _channel(ctx, view):
    a = view['attrs']
    return {'freq': a.get('NL80211_ATTR_WIPHY_FREQ'),
            'width': _width(ctx, a.get('NL80211_ATTR_CHANNEL_WIDTH'), 'width of %s' % view['ifname'])
            if 'NL80211_ATTR_WIPHY_FREQ' in a else None,
            'center_freq1': a.get('NL80211_ATTR_CENTER_FREQ1')}


def _held(ch):
    """CH as a request would name it: the driver reports a monitor channel as 20 MHz no-HT and programs 20 MHz
    and 20 MHz no-HT the same way."""
    return dict(ch, width=20 if ch['width'] == '20_noht' else ch['width'])


@op('iface.add_monitor')
def iface_add_monitor(ctx, adapter, name, flags=()):
    live = ctx.live
    idx = live.adapter(adapter)
    have = live.ifaces().get(name)
    if have is not None:
        if have['wiphy'] == idx and have['iftype'] == 'monitor' and live.role(name) == 'vif':
            src, active = _gauges(ctx, have)
            now = active['fcsfail_vif']
            want = 'fcsfail' in flags
            if now == 'unknown' and want:
                raise Rtl8814auError('invalid_argument', '%s exists, and the module reports no fcsfail gauges, so '
                                     'whether its flags hold cannot be read; nothing was sent' % name,
                                     hint='iface.set_monitor_flags sets the flags of an existing vif')
            if now != 'unknown' and now != want:
                raise Rtl8814auError('invalid_argument', '%s exists with fcsfail %s; nothing was sent'
                                     % (name, 'on' if now else 'off'),
                                     hint='iface.set_monitor_flags {"ifname": "%s", "flags": %s} changes them'
                                     % (name, '["fcsfail"]' if want else '[]'))
            return Result(_iface_item(have), changed=False, previous={'exists': True})
        raise Rtl8814auError('invalid_argument', '%s already exists as a %s interface' % (name, have['iftype']),
                             hint='pick another name, or delete it first with iface.del')
    if live.netdev(name):
        raise Rtl8814auError('invalid_argument', '%s already exists as a network interface that is not a wireless '
                             'one; nothing was sent' % name, hint='pick another name')
    vifs = sorted(n for n, x in live.ifaces().items() if x['wiphy'] == idx and live.role(n) == 'vif')
    # how many vifs an adapter takes is a fact of the driver source (api/nl80211.json monitor_vif), so it holds for
    # a module this manifest describes; any other module answers for itself
    limit = ctx.manifest.nl80211.get('monitor_vif')
    if vifs and limit and live.match() in ('exact', 'same_major') and len(vifs) >= limit['max_per_adapter']:
        raise Rtl8814auError('busy', 'the adapter already has %d monitor vif (%s), as many as this module takes; '
                             'nothing was sent' % (len(vifs), ', '.join(vifs)),
                             hint='use %s, or remove it first with iface.del {"ifname": "%s"}' % (vifs[0], vifs[0]))
    attrs = {'NL80211_ATTR_WIPHY': idx, 'NL80211_ATTR_IFNAME': name,
             'NL80211_ATTR_IFTYPE': _iftype(ctx.manifest, 'monitor')}
    if flags:
        attrs['NL80211_ATTR_MNTR_FLAGS'] = ['NL80211_MNTR_FLAG_' + f.upper() for f in sorted(set(flags))]
    ctx.nl80211('NL80211_CMD_NEW_INTERFACE', attrs)
    if ctx.dry_run:
        item = None  # the call path answers a dry run with no result
    else:
        live._ifaces = None
        item = _iface_item(live.iface(name))
    return Result(item, changed=True, previous={'exists': False})


@op('iface.del')
def iface_del(ctx, ifname):
    live = ctx.live
    if ifname not in live.ifaces() and not live.netdev(ifname):
        return Result({'ifname': ifname, 'deleted': False}, changed=False, previous={'exists': False})
    i = live.iface(ifname)  # another driver's interface, or not a wireless one: not_our_driver
    if live.role(ifname) != 'vif':
        # nl80211 closes the netdev before the driver refuses, so a request would leave the adapter down
        raise Rtl8814auError('invalid_argument', '%s is the adapter\'s own interface; iface.del removes the monitor '
                             'vif only, and nothing was sent' % ifname,
                             hint='iface.list shows the vif (the adapter\'s second interface), if any')
    ctx.nl80211('NL80211_CMD_DEL_INTERFACE', {'NL80211_ATTR_IFINDEX': i['ifindex']})
    return Result({'ifname': ifname, 'deleted': True}, changed=True, previous={'exists': True})
