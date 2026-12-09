# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.set_channel: a monitor interface reads back the channel it was given; requests the live adapter cannot
take are refused before anything is sent, naming what it offers. Every channel comes from adapter.capabilities."""
import re

from ...manifest import load
from ._setup import a_freq, bands, block_80, monitor, quiet, station

OP = 'iface.set_channel'


def _set(ctx, ifname, before, args, center=None):
    env = ctx.ok(OP, dict(args, ifname=ifname))
    info = ctx.result('iface.info', {'ifname': ifname})
    ctx.expect(env['result']['freq'] == args['freq'] and info['freq'] == args['freq'],
               'asked %s: result %s, iface.info %s' % (args, env['result'], info.get('freq')))
    ctx.expect(env['result']['width'] == args.get('width', 20), 'asked %s: width %s' % (args, env['result']['width']))
    if center is not None:
        ctx.expect(env['result'].get('center_freq1') == center and info.get('center_freq1') == center,
                   'asked %s: center %s, iface.info %s, the 802.11 block says %d'
                   % (args, env['result'].get('center_freq1'), info.get('center_freq1'), center))
    ctx.expect(env['previous'].get('freq') == before.get('freq'),
               'previous %r, before %r' % (env['previous'], before.get('freq')))
    again = ctx.ok(OP, dict(args, ifname=ifname))
    ctx.expect(again['changed'] is False, 'a repeat of %s reports changed %r' % (args, again['changed']))
    return env


def _widths():
    """The channel widths nl80211 names in whole MHz above 20 (NL80211_CHAN_WIDTH_<MHz>), smallest first."""
    out = []
    for n, _ in load().enums['nl80211_chan_width']:
        mhz = re.match(r'^NL80211_CHAN_WIDTH_(\d+)$', n)
        if mhz and int(mhz.group(1)) > 20:
            out.append(int(mhz.group(1)))
    return sorted(out)


def case_2ghz_20mhz(ctx):
    monitor(ctx)
    ifname = ctx.ifname
    now = ctx.result('iface.info', {'ifname': ifname})
    _, freq = a_freq(ctx, band='2ghz', avoid=(now.get('freq'),))
    _set(ctx, ifname, now, {'freq': freq, 'width': 20})


def case_5ghz_80mhz(ctx):
    monitor(ctx)
    ifname = ctx.ifname
    primary, center = block_80(ctx)
    before = ctx.result('iface.info', {'ifname': ifname})
    _set(ctx, ifname, before, {'freq': primary, 'width': 80}, center=center)


def case_a_width_the_band_does_not_offer_is_refused(ctx):
    """The first nl80211 width above 20 MHz that the band of a quiet channel does not offer (160 MHz on an
    adapter without VHT 160): invalid_argument before sending, the hint naming the widths the band offers."""
    monitor(ctx)
    band, freq = a_freq(ctx)
    offered = bands(ctx)[band]['widths']
    missing = [w for w in _widths() if w not in offered]
    ctx.only_when(missing, 'the %s band offers every nl80211 width' % band)
    env = ctx.error(OP, {'ifname': ctx.ifname, 'freq': freq, 'width': missing[0]}, 'invalid_argument')
    hint = env['error'].get('hint') or ''
    ctx.expect(all(str(w) in hint for w in offered), 'hint %r names not all of %s' % (hint, offered))


def case_frequency_the_adapter_does_not_list_is_refused(ctx):
    """100 MHz below the lowest frequency the adapter lists (enabled or not): no channel of this adapter."""
    monitor(ctx)
    bs = bands(ctx)
    every = sorted(f for b in bs.values() for f in list(b['freqs']) + list(b['disabled']))
    ctx.only_when(every, 'the adapter lists no frequency')
    env = ctx.error(OP, {'ifname': ctx.ifname, 'freq': every[0] - 100}, 'invalid_argument')
    hint = env['error'].get('hint') or ''
    ctx.expect(str(a_freq(ctx)[1]) in hint, 'hint %r does not name the adapter\'s channels' % hint)


def case_a_disabled_channel_is_an_invalid_argument(ctx):
    """A channel the adapter lists as disabled under the domain in force (and not can_monitor, which v6.12 lets a
    monitor use): invalid_argument (the kernel answers EINVAL), nothing sent."""
    monitor(ctx)
    off = sorted(f for b in bands(ctx).values() for f in b['disabled']
                 if 'can_monitor' not in b.get('flags', {}).get(str(f), []))
    ctx.only_when(off, 'the domain in force disables no listed channel')
    before = ctx.result('iface.info', {'ifname': ctx.ifname})
    ctx.error(OP, {'ifname': ctx.ifname, 'freq': off[0]}, 'invalid_argument')
    after = ctx.result('iface.info', {'ifname': ctx.ifname})
    ctx.expect(after.get('freq') == before.get('freq'), 'a refused call moved the channel to %r' % after.get('freq'))


def case_a_radar_or_no_ir_channel_tunes_with_a_warning(ctx):
    """A monitor only listens, so a radar or no-IR channel is tuned (nl80211 refuses a disabled one only) with a
    warning that names it."""
    monitor(ctx)
    loud = [(k, f) for k, b in sorted(bands(ctx).items()) for f in b['freqs'] if not quiet(b, f)]
    ctx.only_when(loud, 'the adapter flags no enabled channel radar or no-IR')
    freq = loud[0][1]
    env = ctx.ok(OP, {'ifname': ctx.ifname, 'freq': freq, 'width': 20})
    ctx.expect(any(str(freq) in w for w in env.get('warnings') or []), 'no warning names %d: %r'
               % (freq, env.get('warnings')))


def case_not_monitor_is_refused(ctx):
    station(ctx)
    ctx.error(OP, {'ifname': ctx.ifname, 'freq': a_freq(ctx)[1]}, 'wrong_state')


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'freq': a_freq(ctx)[1]}, 'permission')


def case_a_monitor_that_is_down_is_refused(ctx):
    """cfg80211 refuses a monitor channel unless an interface of the adapter is up and every up one is a monitor
    (EBUSY): the SDK says wrong_state before sending, and the hint names link.set_state."""
    monitor(ctx)
    freq = a_freq(ctx)[1]
    ctx.ok('link.set_state', {'ifname': ctx.ifname, 'up': False})
    env = ctx.error(OP, {'ifname': ctx.ifname, 'freq': freq}, 'wrong_state')
    ctx.expect('link.set_state' in (env['error'].get('hint') or ''), 'hint %r' % env['error'].get('hint'))
