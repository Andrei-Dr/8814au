# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The session prime: python -m rtl8814au prime, and the MCP prompts start-session and handoff.

One plain-text block of what the discovery calls answer, for an agent to start a session (or come back after a
compaction) with the rules' discover-first sequence already run. Not an op: no catalog entry, nothing it reads is
new; it runs driver.identity, driver.doctor, ops.list, adapter.list, iface.list and iface.info through the
caller, and reads who controls each interface from the daemons' control sockets in their default directories
(op_ctrl's), nothing else: no process list, no guess at a network manager. Deterministic: no clock, no PID.

Its budget is 1500 tokens, counted as UTF-8 bytes / 4 (the standard library has no tokenizer): MAX_BYTES, 6000. The
interface lines stop at MAX_IFACES, the rest counted; a discovery call that answers an error is named in place of
what it would have given. The budget is held at run time: when the lines do not fit, whole lines are kept from
the front and the block ends in a marked truncated line naming what was dropped - never a block past the budget
and never one cut in the middle of a line.
"""
from . import __version__
from .op_ctrl import HOSTAPD_DIR, SUPPLICANT_DIR
from .transport import TransportError

MAX_BYTES = 1500 * 4
_MARKER_ROOM = 200   # bytes kept for the truncated line itself (its count of digits has generous headroom)
MAX_IFACES = 16
NEXT = ('next: driver.identity, driver.doctor and ops.list answer in full; read the skill reference ownership before '
        'any write.')
_DAEMONS = (('wpa_supplicant', SUPPLICANT_DIR), ('hostapd', HOSTAPD_DIR))


def owners(transport):
    """Who controls an interface, as a function of its name: the daemons whose control socket directory (op_ctrl's
    default ctrl_interface, the socket at DIR/IFNAME) lists exactly that name. Each directory is listed once,
    through TRANSPORT; one this process may not read reads as unknown, naming it."""
    listed, denied = {}, []
    for daemon, directory in _DAEMONS:
        try:
            listed[daemon] = set(transport.listdir(directory) or ())
        except TransportError:
            listed[daemon] = set()
            denied.append(directory)

    def owner(ifname):
        found = [d for d, _ in _DAEMONS if ifname in listed[d]]
        if len(found) == 2:
            text = 'wpa_supplicant and hostapd (control sockets)'
        elif found:
            text = '%s (control socket)' % found[0]
        else:
            text = None
        unreadable = ['unknown (%s is not readable by this process)' % d for d in denied]
        if unreadable:
            return '; '.join(([text] if text else []) + unreadable)
        if text:
            return text
        return ('unknown (no wpa_supplicant or hostapd control socket in their default directories; see the '
                'ownership reference)')
    return owner


def _failed(op, env):
    e = env.get('error') or {}
    # a message of several lines (a kernel text, a traceback's last line) on the one line the block gives a fact
    return '%s: error %s: %s' % (op, e.get('code'), ' '.join(str(e.get('message', '')).split())[:80])


def _module(env):
    if not env['ok']:
        return [_failed('driver.identity', env)]
    r = env['result']
    mod = r['module']
    if not mod['loaded']:
        return ['module: not loaded']
    return ['module: loaded, version %s, srcversion %s, rtw_api %s, match %s'
            % (mod['version'], mod['srcversion'], mod['rtw_api'], r['match'])]


def _privileges(env):
    if not env['ok']:
        return [_failed('driver.doctor', env)]
    r = env['result']
    caps = ', '.join('%s %s' % (k, 'yes' if v else 'no') for k, v in sorted(r['capabilities'].items()))
    return ['privileges: ' + caps] + ['problem: %s' % p for p in r.get('problems', [])]


def _ops(m, env):
    """Per safety class (the catalog's Safety enum order) the ops that may run, then per distinct reason the ops
    that may not, catalog order inside a line."""
    if not env['ok']:
        return [_failed('ops.list', env)]
    listed = env['result']['ops']
    out = ['ops by safety class:']
    for c in m.schemas['Safety']['enum']:
        names = [o['name'] for o in listed if o['safety'] == c and o['available']]
        if names:
            out.append('  %s: %s' % (c, ', '.join(names)))
    reasons = []
    for o in listed:
        if not o['available'] and o['reason'] not in reasons:
            reasons.append(o['reason'])
    for why in reasons:
        out.append('  unavailable (%s): %s' % (why, ', '.join(
            o['name'] for o in listed if not o['available'] and o['reason'] == why)))
    return out


def _adapters(listing, ident):
    if not listing['ok']:
        return [_failed('adapter.list', listing)]
    usb = dict((a['phy'], a.get('usb')) for a in ident['result']['adapters']) if ident['ok'] else {}
    out = ['adapters:']
    for a in listing['result']['adapters']:
        u = usb.get(a['phy'])
        out.append('  %s wiphy %d usb %s' % (a['phy'], a['wiphy'],
                                             '%s:%s' % (u['id_vendor'], u['id_product']) if u else 'unknown'))
    return out


def _interfaces(caller, env, listing):
    if not env['ok']:
        return [_failed('iface.list', env)]
    phy = dict((a['wiphy'], a['phy']) for a in listing['result']['adapters']) if listing['ok'] else {}
    owner = owners(caller.t)
    found = env['result']['interfaces']
    out = ['interfaces:']
    for i in found[:MAX_IFACES]:
        info = caller.call('iface.info', {'ifname': i['ifname']})
        link = ('up' if info['result']['up'] else 'down') if info['ok'] else 'link unknown'
        out.append('  %s ifindex %d %s %s %s owner: %s' % (i['ifname'], i['ifindex'],
                                                          phy.get(i['wiphy'], 'wiphy %d' % i['wiphy']),
                                                          i['iftype'], link, owner(i['ifname'])))
    if len(found) > MAX_IFACES:
        out.append('  and %d more: iface.list lists them' % (len(found) - MAX_IFACES))
    return out


def prime(caller):
    """The prime block of CALLER (an ops.Caller: its manifest m, its transport t, its call): text, one line each,
    ending in a newline."""
    m = caller.m
    ident = caller.call('driver.identity', {})
    doctor = caller.call('driver.doctor', {})
    listed = caller.call('ops.list', {})
    adapters = caller.call('adapter.list', {})
    ifaces = caller.call('iface.list', {})
    lines = ['# rtl8814au session prime'] + _module(ident)
    lines.append('sdk: %s, catalog %s, api %d.%d' % (__version__, m.catalog['info']['version'], m.ident['major'],
                                                     m.ident['minor']))
    lines += _privileges(doctor) + _ops(m, listed) + _adapters(adapters, ident) + _interfaces(caller, ifaces, adapters)
    lines.append(NEXT)
    return _fit(lines)


def _fit(lines):
    """The rendered LINES joined inside MAX_BYTES. Lines that fit join whole; when they all do, that is the
    block. When they do not, the block keeps the whole lines from the front that fit (the marker's room
    counted) and ends in a truncated line naming what was dropped."""
    text = '\n'.join(lines) + '\n'
    if len(text.encode('utf-8')) <= MAX_BYTES:
        return text
    kept, used = [], 0
    for line in lines:
        size = len(line.encode('utf-8')) + 1
        if used + size > MAX_BYTES - _MARKER_ROOM:
            break
        kept.append(line)
        used += size
    kept.append('truncated: %d of %d lines dropped at the %d byte budget'
                % (len(lines) - len(kept), len(lines), MAX_BYTES))
    return '\n'.join(kept) + '\n'
