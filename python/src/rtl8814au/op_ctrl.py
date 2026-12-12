# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The ops that drive wpa_supplicant and hostapd over their control interface: sta.status, ap.status.

The SDK never does what the daemons do (no key handling, no EAPOL in Python), never starts or configures them and
never saves their configuration: it sends control commands (rtl8814au._wpactrl) to the daemon already running on
an interface of this driver, whose socket is CTRL_DIR/IFNAME.
"""
import os
import re
import time

from .errors import Rtl8814auError
from .ops import op

SUPPLICANT_DIR = '/run/wpa_supplicant'
# the id_str sta.connect gives the networks it adds: a later call, in any process, removes only these
ID_STR = 'rtl8814au'
_ESCAPES = {'\\': 0x5c, '"': 0x22, 'n': 0x0a, 'r': 0x0d, 't': 0x09, 'e': 0x1b}


def left(ctx):
    """The seconds left before the op's deadline; timeout (nothing more sent) when none are."""
    s = ctx.deadline - time.monotonic()
    if s <= 0:
        raise Rtl8814auError('timeout', 'the op ran past its timeout; nothing more was sent', retryable=True,
                             hint='read the state back, then retry or give the op more time (timeout_ms, '
                             '--timeout-ms)')
    return s


def fields(text):
    """The key=value lines of a reply, as a dict (the first '=' splits)."""
    out = {}
    for line in text.splitlines():
        k, eq, v = line.partition('=')
        if eq:
            out[k] = v
    return out


def unescape(text):
    """The bytes of TEXT the daemon escaped as printf_encode does (utils/common.c): \\\\, \\", \\n, \\r, \\t, \\e,
    \\xHH and octal \\NNN; any other character is itself."""
    out, i = bytearray(), 0
    while i < len(text):
        c = text[i]
        if c != '\\' or i + 1 >= len(text):
            out += c.encode('utf-8')
            i += 1
            continue
        n = text[i + 1]
        if n in _ESCAPES:
            out.append(_ESCAPES[n])
            i += 2
        elif n == 'x' and len(text) >= i + 4:
            try:
                out.append(int(text[i + 2:i + 4], 16))
                i += 4
            except ValueError:
                out += b'\\x'
                i += 2
        elif n in '01234567':
            j = i + 1
            while j < len(text) and j < i + 4 and text[j] in '01234567':
                j += 1
            out.append(int(text[i + 1:j], 8) & 0xff)
            i = j
        else:
            out += c.encode('utf-8')
            i += 1
    return bytes(out)


def ssid_text(escaped):
    """An SSID as text: its bytes as UTF-8 (a byte that is not UTF-8 reads U+FFFD)."""
    return unescape(escaped).decode('utf-8', 'replace')


def _int(v):
    return int(v) if v is not None and v.lstrip('-').isdigit() else None


def supplicant_hint(ifname, ctrl_dir):
    return ('wpa_supplicant is not running on %s with its control interface in %s; the SDK does not start it: '
            'start it with a ctrl_interface (for one: wpa_supplicant -B -i %s -c CONF, with ctrl_interface=%s in '
            'CONF), or name the directory it uses (ctrl_dir)' % (ifname, ctrl_dir, ifname, ctrl_dir))


def connect(ctx, ifname, ctrl_dir, hint):
    """The control connection to the daemon of IFNAME (an interface of this driver: not_found, not_our_driver
    otherwise, with the daemon never asked)."""
    ctx.live.iface(ifname)
    return ctx.transport.ctrl_open(os.path.join(ctrl_dir, ifname), hint)


def daemon_error(conn, message, request, reply, hint=None, code='kernel'):
    """An answer of the daemon the op cannot use: CODE, naming the request and the start of the reply."""
    return Rtl8814auError(code, message, hint=hint, transport={'kind': 'wpa_ctrl', 'socket': conn.path,
                                                               'request': request, 'reply': reply.strip()[:80]})


def station(ctx, conn, ifname):
    """StaStatus of IFNAME from wpa_supplicant's STATUS."""
    reply = conn.request('STATUS', left(ctx))
    st = fields(reply)
    if 'wpa_state' not in st:
        raise daemon_error(conn, 'wpa_supplicant answered STATUS without a wpa_state', 'STATUS', reply,
                           hint='check that ctrl_dir names a wpa_supplicant control directory, not hostapd\'s')
    return {'ifname': ifname, 'wpa_state': st['wpa_state'], 'bssid': st.get('bssid'),
            'ssid': ssid_text(st['ssid']) if 'ssid' in st else None, 'freq': _int(st.get('freq')),
            'network_id': _int(st.get('id')), 'ours': st.get('id_str') == ID_STR,
            'key_mgmt': st.get('key_mgmt'), 'pairwise_cipher': st.get('pairwise_cipher'),
            'group_cipher': st.get('group_cipher'), 'ip_address': st.get('ip_address')}


@op('sta.status')
def sta_status(ctx, ifname, ctrl_dir=SUPPLICANT_DIR):
    conn = connect(ctx, ifname, ctrl_dir, supplicant_hint(ifname, ctrl_dir))
    try:
        return station(ctx, conn, ifname)
    finally:
        conn.close()


HOSTAPD_DIR = '/run/hostapd'
# more stations than an AP can hold (an AID is at most 2007): a station list this long is a daemon that loops
MAX_CLIENTS = 2008


def hostapd_hint(ifname, ctrl_dir):
    return ('hostapd is not running on %s with its control interface in %s; the SDK does not start it: start it '
            'with ctrl_interface=%s in its configuration (for one: hostapd -B CONF, with interface=%s), or name the '
            'directory it uses (ctrl_dir)' % (ifname, ctrl_dir, ctrl_dir, ifname))


def _client(text):
    """One client of STA-FIRST / STA-NEXT: its MAC on the first line, then key=value lines."""
    lines = text.splitlines()
    st = fields('\n'.join(lines[1:]))
    return {'mac': lines[0].strip().lower(), 'flags': re.findall(r'\[([A-Z0-9_]+)\]', st.get('flags', '')),
            'aid': _int(st.get('aid')), 'signal_dbm': _int(st.get('signal')),
            'inactive_ms': _int(st.get('inactive_msec')), 'connected_s': _int(st.get('connected_time'))}


def _last(reply):
    """True when REPLY ends the station list (hostapd_cli stops on an empty reply or FAIL)."""
    return not reply.strip() or reply.startswith('FAIL') or not re.match(r'[0-9a-fA-F]{2}(:[0-9a-fA-F]{2}){5}$',
                                                                         reply.splitlines()[0].strip())


@op('ap.status')
def ap_status(ctx, ifname, ctrl_dir=HOSTAPD_DIR):
    conn = connect(ctx, ifname, ctrl_dir, hostapd_hint(ifname, ctrl_dir))
    try:
        reply = conn.request('STATUS', left(ctx))
        st = fields(reply)
        if 'state' not in st:
            raise daemon_error(conn, 'hostapd answered STATUS without a state', 'STATUS', reply,
                               hint='check that ctrl_dir names a hostapd control directory, not wpa_supplicant\'s')
        clients, request = [], 'STA-FIRST'
        while True:
            reply = conn.request(request, left(ctx))
            if _last(reply):
                break
            c = _client(reply)
            if c['mac'] in set(x['mac'] for x in clients) or len(clients) >= MAX_CLIENTS:
                raise daemon_error(conn, 'hostapd listed station %s twice (or over %d stations): the list was '
                                   'cut' % (c['mac'], MAX_CLIENTS), request, reply)
            clients.append(c)
            request = 'STA-NEXT ' + c['mac']
        return {'ifname': ifname, 'state': st['state'], 'ssid': ssid_text(st['ssid[0]']) if 'ssid[0]' in st else None,
                'bssid': st.get('bssid[0]'), 'freq': _int(st.get('freq')), 'channel': _int(st.get('channel')),
                'clients': clients}
    finally:
        conn.close()
