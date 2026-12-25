# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""iface.send_frame: every case here is a dry run, so no case sends a frame on any adapter. A dry run on the
adapter's interface made a station (its type and link are put back) names the one NL80211_CMD_FRAME it would send,
the frame as given, and a frequency of the adapter other than the interface's as given; the op refuses a frame shorter than cfg80211 takes and one that is not a management frame
(invalid_argument), a wait where the wiphy does not advertise off-channel transmit (unsupported), and the
interface in monitor mode (wrong_state, the hint names monitor.inject), each with nothing sent. The frame is an
opaque placeholder: its first two octets name a management subtype, the rest is filler."""
from ._setup import a_freq, monitor, station

OP = 'iface.send_frame'
FRAME = 'd000' + 'ee' * 30
ALLOW = ('disruptive',)  # the interface's type changes; the op itself runs as a dry run and transmits nothing


def _dry(ctx, args, code=None):
    """The op's dry-run answer for ARGS on the case's interface: ok, or the error CODE with nothing sent."""
    args = dict({'ifname': ctx.ifname, 'frame': FRAME}, **args)
    if code is None:
        return ctx.ok(OP, args, dry_run=True, allow=ALLOW)
    env = ctx.error(OP, args, code, dry_run=True, allow=ALLOW)
    ctx.expect('nothing was sent' in env['error']['message'], 'the refusal %r says nothing of what was sent'
               % env['error']['message'])
    return env


def _station(ctx):
    ctx.need_iface()
    ctx.need_admin()
    station(ctx)


def case_a_dry_run_names_the_frame_as_given(ctx):
    """The dry run answers no result and one would_send: NL80211_CMD_FRAME to the interface, the frame's hex as
    given, and no flag the call did not ask for."""
    _station(ctx)
    env = _dry(ctx, {})
    ctx.expect(env['result'] is None and env.get('dry_run') is True, 'not a dry-run answer: %r' % env)
    sends = env.get('would_send') or []
    ctx.expect(len(sends) == 1 and sends[0].get('cmd') == 'NL80211_CMD_FRAME', 'would_send %r' % sends)
    attrs = sends[0].get('attrs') or {}
    ctx.expect(attrs.get('NL80211_ATTR_FRAME') == FRAME, 'the frame would go out other than given: %r' % attrs)
    ctx.expect(not set(attrs) & {'NL80211_ATTR_OFFCHANNEL_TX_OK', 'NL80211_ATTR_DURATION',
                                 'NL80211_ATTR_DONT_WAIT_FOR_ACK'}, 'a flag the call did not ask for: %r' % attrs)


def case_a_frequency_other_than_the_interfaces_is_named_as_given(ctx):
    """A channel of the adapter other than the interface's own (both read live): the dry run names it
    (WIPHY_FREQ) and asks for no wait; the op refuses no frequency the adapter lists as enabled, and where the
    wiphy does not advertise off-channel transmit (this driver) the frequency goes alone, for the kernel and the
    driver to answer."""
    _station(ctx)
    own = ctx.result('iface.info', {'ifname': ctx.ifname}).get('freq')
    _, freq = a_freq(ctx, avoid=(own,))
    env = _dry(ctx, {'freq': freq})
    sends = env.get('would_send') or []
    ctx.expect(len(sends) == 1, 'would_send %r' % sends)
    attrs = sends[0].get('attrs') or {}
    ctx.expect(attrs.get('NL80211_ATTR_WIPHY_FREQ') == freq, 'the frequency would go out other than given: %r'
               % attrs)
    ctx.expect(not set(attrs) & {'NL80211_ATTR_DURATION', 'NL80211_ATTR_DONT_WAIT_FOR_ACK'},
               'a flag the call did not ask for: %r' % attrs)


def case_a_frame_shorter_than_cfg80211_takes_is_refused(ctx):
    _station(ctx)
    env = _dry(ctx, {'frame': FRAME[:48]}, 'invalid_argument')
    ctx.expect('24 octets' in env['error']['message'], 'the refusal names no length: %r' % env['error']['message'])


def case_a_frame_that_is_not_a_management_frame_is_refused(ctx):
    _station(ctx)
    _dry(ctx, {'frame': '0800' + FRAME[4:]}, 'invalid_argument')


def case_a_wait_needs_the_wiphys_off_channel_transmit(ctx):
    """A wait of 20 ms: refused as unsupported, naming the wiphy's NL80211_ATTR_OFFCHANNEL_TX_OK, where the wiphy
    does not advertise it (this driver); where it does, the dry run names the wait (DURATION)."""
    _station(ctx)
    env = ctx.call(OP, {'ifname': ctx.ifname, 'frame': FRAME, 'wait_ms': 20}, dry_run=True, allow=ALLOW)
    if env.get('ok'):
        attrs = (env.get('would_send') or [{}])[0].get('attrs') or {}
        ctx.expect(attrs.get('NL80211_ATTR_DURATION') == 20, 'the wait would go out other than asked: %r' % attrs)
        return
    e = env.get('error') or {}
    ctx.expect(e.get('code') == 'unsupported' and 'OFFCHANNEL_TX_OK' in (e.get('message') or ''),
               'a wait was refused other than for the off-channel flag: %r' % e)
    ctx.expect('nothing was sent' in e['message'], 'the refusal %r says nothing of what was sent' % e['message'])


def case_the_interface_in_monitor_mode_is_refused_naming_monitor_inject(ctx):
    ctx.need_iface()
    ctx.need_admin()
    monitor(ctx)
    env = _dry(ctx, {}, 'wrong_state')
    ctx.expect('monitor.inject' in (env['error'].get('hint') or ''), 'the hint %r names no monitor.inject'
               % env['error'].get('hint'))


def case_unprivileged_is_refused(ctx):
    ctx.only_when(not ctx.cap_net_admin, 'runs without CAP_NET_ADMIN only')
    ctx.error(OP, {'ifname': ctx.need_iface(), 'frame': FRAME}, 'permission', dry_run=True)
