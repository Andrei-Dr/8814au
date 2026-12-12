# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The ops that drive wpa_supplicant and hostapd over their control interface: sta.status, sta.connect,
ap.status.

The SDK never does what the daemons do (no key handling, no EAPOL in Python), never starts or configures them and
never saves their configuration: it sends control commands (rtl8814au._wpactrl) to the daemon already running on
an interface of this driver, whose socket is CTRL_DIR/IFNAME.
"""
import os
import re
import time

from .errors import Rtl8814auError
from .op_write import _offered
from .ops import REDACTED, Result, op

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


# the escapes printf_decode consumes back to one byte (the decoder unescape() mirrors): an encoder that
# emits only these, and passes every other byte through as the decoder does, round-trips exactly
_P_ESCAPES = {'\\': '\\\\', '"': '\\"', '\n': '\\n', '\r': '\\r', '\t': '\\t', '\x1b': '\\e'}


def p_quote(text):
    """TEXT as a wpa_supplicant P"..." string: the form wpa_config_parse_string runs through printf_decode
    (src/utils/common.c), so the daemon reads back exactly these bytes. A control byte - which no plain
    quoted span survives (has_ctrl_char) - travels as \\xHH, the two hex digits the decoder eats as it."""
    out = []
    for ch in text:
        if ch in _P_ESCAPES:
            out.append(_P_ESCAPES[ch])
        elif any(b < 32 or b == 127 for b in ch.encode('utf-8')):
            out.extend('\\x%02x' % b for b in ch.encode('utf-8'))
        else:
            out.append(ch)
    return 'P"%s"' % ''.join(out)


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


def station(ctx, conn, ifname, timeout_s=None):
    """StaStatus of IFNAME from wpa_supplicant's STATUS (within the op's deadline, or TIMEOUT_S when given)."""
    reply = conn.request('STATUS', left(ctx) if timeout_s is None else timeout_s)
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


# security -> (key_mgmt, the network field that carries the passphrase, ieee80211w, the key_mgmt STATUS reports)
SECURITY = {
    'open': ('NONE', None, None, ('NONE',)),
    'wpa2-psk': ('WPA-PSK', 'psk', 1, ('WPA2-PSK',)),
    'sae': ('SAE', 'sae_password', 2, ('SAE',)),
    'wpa2-psk+sae': ('WPA-PSK SAE', 'psk', 1, ('WPA2-PSK', 'SAE')),
}
# how long a command that cleans up (REMOVE_NETWORK) or reads the outcome may take past the op's deadline
GRACE_S = 2.0
# the bound of one control command: wpa_supplicant/ctrl_iface.h CTRL_IFACE_MAX_LEN, the size the daemon
# receives a command into (wpa_supplicant/ctrl_iface_unix.c) - what is longer never reaches its parser
CTRL_IFACE_MAX_LEN = 8192
PREVIOUS = ('wpa_state', 'ssid', 'bssid', 'network_id', 'ours')


def _previous(st):
    return dict((k, st[k]) for k in PREVIOUS)


def _send(ctx, conn, command, shown=None, grace=False):
    """Send the write COMMAND (recorded, and under dry_run only recorded) as SHOWN: a command that carries the
    passphrase is shown redacted everywhere (would_send, the error's transport, a timeout's message)."""
    shown = command if shown is None else shown

    def thunk():
        if command == 'ADD_NETWORK':
            reply = conn.request(command, left(ctx), shown)
            if not reply.strip().isdigit():
                raise daemon_error(conn, 'wpa_supplicant refused ADD_NETWORK', shown, reply)
            return int(reply.strip())
        return conn.request_ok(command, GRACE_S if grace else left(ctx), shown)
    return ctx.write('wpa_ctrl', {'socket': conn.path, 'request': shown}, thunk)


def _networks(ctx, conn):
    """[(id, enabled, ours)] of the daemon's networks: enabled when LIST_NETWORKS flags it neither [DISABLED] nor
    [P2P-PERSISTENT] (disabled=2; the flags may run together, as [CURRENT][DISABLED]); ours when an earlier
    sta.connect added it (id_str rtl8814au), in any process."""
    out = []
    for line in conn.request('LIST_NETWORKS', left(ctx)).splitlines()[1:]:
        cols = line.split('\t')
        if cols[0].isdigit():
            flags = cols[3] if len(cols) > 3 else ''
            ours = conn.request('GET_NETWORK %s id_str' % cols[0], left(ctx)).strip() == '"%s"' % ID_STR
            out.append((int(cols[0]), '[DISABLED]' not in flags and '[P2P-PERSISTENT]' not in flags, ours))
    return out


def _ours(ctx, conn):
    """The ids of the networks an earlier sta.connect added (id_str rtl8814au), in any process."""
    return [nid for nid, _, ours in _networks(ctx, conn) if ours]


def _check_freq(ctx, wiphy, freq):
    """FREQ against the adapter's channels now (Live.channels): not listed or disabled under the regulatory domain in
    force -> invalid_argument, nothing sent (a station cannot join there; unlike a monitor, can_monitor does not
    help); a radar or no-IR channel only warns: the station joins an AP that already beacons there."""
    bands = ctx.live.channels(wiphy)
    band = [b for b in bands.values() if freq in b['freqs']]
    if not band:
        raise Rtl8814auError('invalid_argument', '%d MHz is not a channel of this adapter; nothing was sent' % freq,
                             hint='its channels now (adapter.capabilities): %s' % _offered(bands))
    c = band[0]['freqs'][freq]
    if c['disabled']:
        raise Rtl8814auError('invalid_argument', '%d MHz is a channel this adapter lists as disabled now; nothing was '
                             'sent' % freq, hint='the regulatory domain in force disables it; its channels now: %s'
                             % _offered(bands))
    if set(c['flags']) & {'radar', 'no_ir'}:
        ctx.warnings.append('%d MHz is a radar or no-IR channel here: the station joins only an AP that already '
                            'beacons there' % freq)


def _check_args(ssid, security, passphrase):
    """invalid_argument for what the security does not take; never with the passphrase in it."""
    n = len(ssid.encode('utf-8'))
    if not 1 <= n <= 32:
        raise Rtl8814auError('invalid_argument', 'ssid is %d bytes; an SSID holds 1 to 32 bytes; nothing was sent'
                             % n, hint='give the SSID as its UTF-8 text')
    field = SECURITY[security][1]
    if field is None and passphrase is not None:
        raise Rtl8814auError('invalid_argument', 'an open network takes no passphrase; nothing was sent',
                             hint='leave passphrase out, or name the security the network uses')
    if field is not None and passphrase is None:
        raise Rtl8814auError('invalid_argument', 'security %s needs a passphrase; nothing was sent' % security,
                             hint='give passphrase (the CLI: --passphrase-env NAME)')
    if field is not None:
        nbytes = len(passphrase.encode('utf-8'))        # what the daemon counts: the bytes, not the characters
        if field == 'psk' and not 8 <= nbytes <= 63:
            # wpa_supplicant/config.c wpa_config_parse_psk: the raw span between the quotes, 8..63 bytes
            raise Rtl8814auError('invalid_argument', 'a WPA2 passphrase is 8 to 63 bytes, and this one '
                                     '(not shown) is %d; nothing was sent' % nbytes,
                                 hint='give the network\'s passphrase')
        if field == 'sae_password' and not 1 <= nbytes <= CTRL_IFACE_MAX_LEN:
            # sae_password is a string field (wpa_supplicant/config.c STR_KEY): no 8..63 rule; its bound is
            # the control command's own - one command, one CTRL_IFACE_MAX_LEN buffer - and a 0-byte one is
            # no password at all (wpa_supplicant/sme.c: 'SAE: No password available')
            raise Rtl8814auError('invalid_argument', 'an SAE password holds 1 to %d bytes (the bound of one '
                                 'control command), and this one (not shown) is %d; nothing was sent'
                                 % (CTRL_IFACE_MAX_LEN, nbytes),
                                 hint='give the network\'s SAE password')


def _network(security, ssid, passphrase, bssid, freq):
    """(field, shown) of each SET_NETWORK field: the text after the network's id; shown is None when it holds no
    secret. Never run through str.format: a passphrase may hold { or }."""
    key_mgmt, field, pmf, _ = SECURITY[security]
    out = [('ssid %s' % ssid.encode('utf-8').hex(), None), ('key_mgmt %s' % key_mgmt, None)]
    if field is not None:
        if field == 'sae_password':
            # STR_KEY: wpa_config_parse_string - the P"..." form decodes back to the exact bytes whatever
            # they are; a plain span is raw and cannot carry a rule for what the receipt must re-read
            value, shown = p_quote(passphrase), 'P"%s"' % REDACTED
        else:
            # psk: wpa_config_parse_psk copies the span between the first quote and the last without
            # decoding - the raw form is exact (and has no P form: one would reach its hex branch and fail)
            value, shown = '"%s"' % passphrase, '"%s"' % REDACTED
        out.append(('%s %s' % (field, value), '%s %s' % (field, shown)))
    if pmf is not None:
        out.append(('ieee80211w %d' % pmf, None))
    if bssid is not None:
        out.append(('bssid %s' % bssid.lower(), None))
    if freq is not None:
        out += [('scan_freq %d' % freq, None), ('freq_list %d' % freq, None)]
    out.append(('id_str "%s"' % ID_STR, None))
    return out


def _outcome(ctx, conn, nid):
    """(kind, event) of the attempt: connected, or the failure event wpa_supplicant sent first; (None, None) when the
    op's deadline passes first."""
    while True:
        s = ctx.deadline - time.monotonic()
        ev = conn.event(s) if s > 0 else None
        if ev is None:
            return None, None
        m = re.search(r'\bid=(\d+)', ev)
        mine = m is None or int(m.group(1)) == nid
        if ev.startswith('CTRL-EVENT-CONNECTED') and mine:
            return 'connected', ev
        if ev.startswith('CTRL-EVENT-SSID-TEMP-DISABLED') and mine:
            return 'temp_disabled', ev
        for kind in ('ASSOC-REJECT', 'AUTH-REJECT', 'NETWORK-NOT-FOUND'):
            if ev.startswith('CTRL-EVENT-' + kind):
                return kind.lower().replace('-', '_'), ev


def _failure(conn, kind, ev, request):
    """The error of a failed attempt: its code and the daemon's reason in the transport."""
    t = {'kind': 'wpa_ctrl', 'socket': conn.path, 'request': request, 'event': ev[:200] if ev else None}
    status = re.search(r'\bstatus_code=(\d+)', ev or '')
    if kind is None:
        return Rtl8814auError('timeout', 'wpa_supplicant reported no outcome of the connection before the op\'s '
                              'timeout', retryable=True, hint='give the op more time (timeout_ms); sta.status shows '
                              'the station now', transport=dict(t, reason='no_outcome'))
    if kind == 'temp_disabled':
        why = (re.search(r'\breason=(\S+)', ev) or [None, None])[1]
        if why == 'WRONG_KEY':
            return Rtl8814auError('invalid_argument', 'the network refused the passphrase (wpa_supplicant: WRONG_KEY)',
                                  hint='give the network\'s passphrase', transport=dict(t, reason='wrong_key'))
        return Rtl8814auError('kernel', 'wpa_supplicant gave up on the network (reason %s)' % why,
                              hint='the event names the daemon\'s reason; its log says more',
                              transport=dict(t, reason='auth_failed', daemon_reason=why))
    if kind == 'network_not_found':
        return Rtl8814auError('not_found', 'wpa_supplicant found no network with this SSID and security in range',
                              hint='check the SSID and the security (a scan shows what is in range)',
                              transport=dict(t, reason='network_not_found'))
    reason = 'assoc_rejected' if kind == 'assoc_reject' else 'auth_rejected'
    return Rtl8814auError('kernel', 'the access point rejected the %s (status code %s)'
                          % ('association' if kind == 'assoc_reject' else 'authentication',
                             status.group(1) if status else 'unknown'),
                          hint='the status code is the 802.11 reason the AP gave (17: the AP has no room)',
                          transport=dict(t, reason=reason, status_code=int(status.group(1)) if status else None))


def _remove(ctx, conn, nid):
    """REMOVE_NETWORK NID even past the op's deadline: True when the daemon removed it."""
    try:
        _send(ctx, conn, 'REMOVE_NETWORK %d' % nid, grace=True)
        return True
    except Rtl8814auError:
        return False


def _restore(ctx, conn, ids):
    """ENABLE_NETWORK each of IDS even past the op's deadline, best effort: (restored, failed), failed holding
    those the daemon answered FAIL or did not answer."""
    restored, failed = [], []
    for k in ids:
        try:
            _send(ctx, conn, 'ENABLE_NETWORK %d' % k, grace=True)
            restored.append(k)
        except Rtl8814auError:
            failed.append(k)
    return restored, failed


@op('sta.connect')
def sta_connect(ctx, ifname, ssid, security, passphrase=None, bssid=None, freq=None, ctrl_dir=SUPPLICANT_DIR):
    _check_args(ssid, security, passphrase)
    if freq is not None:
        _check_freq(ctx, ctx.live.iface(ifname)['wiphy'], freq)
    conn = connect(ctx, ifname, ctrl_dir, supplicant_hint(ifname, ctrl_dir))
    try:
        before = station(ctx, conn, ifname)
        nets = _networks(ctx, conn)
        # the daemon's own networks enabled now: SELECT_NETWORK leaves them disabled (in memory) after it
        prev = dict(_previous(before), enabled_networks=[nid for nid, on, ours in nets if on and not ours])
        if (before['wpa_state'] == 'COMPLETED' and before['ssid'] == ssid
                and before['key_mgmt'] in SECURITY[security][3]
                and (bssid is None or (before['bssid'] or '').lower() == bssid.lower())
                and (freq is None or before['freq'] == freq)):
            return Result(before, changed=False, previous=prev, warnings=[
                'already connected to %s (%s): nothing was sent; the passphrase was not compared (the daemon never '
                'shows it): to connect anew with it, run sta.disconnect first' % (ssid, before['key_mgmt'])])
        old = [nid for nid, _, ours in nets if ours]
        if not ctx.dry_run:
            conn.attach(left(ctx))
        nid, selected = None, False
        try:
            nid = _send(ctx, conn, 'ADD_NETWORK')
            tag = '<new>' if nid is None else str(nid)
            for command, shown in _network(security, ssid, passphrase, bssid, freq):
                # the bound of a line is the bound of one whole command: the daemon receives a command
                # into CTRL_IFACE_MAX_LEN + 1 bytes (wpa_supplicant/ctrl_iface.h, ctrl_iface_unix.c)
                # and drops a longer datagram unread, answering nothing - the prefix, the id's digits
                # and p_quote's escaping all count against it, so the passphrase's own length (the
                # quick bound of _check_args) is not it
                length = len(('SET_NETWORK %s %s' % (tag, command)).encode('utf-8'))
                if length > CTRL_IFACE_MAX_LEN:
                    raise Rtl8814auError('invalid_argument', 'one control command is %d bytes: the daemon '
                                             'reads %d and drops a longer one without answering, and the '
                                             '%s line of this attempt would be %d bytes (the passphrase, '
                                             'not shown, is %d of them)'
                                             % (CTRL_IFACE_MAX_LEN, CTRL_IFACE_MAX_LEN,
                                                command.split(' ')[0], length,
                                                len(passphrase.encode('utf-8'))),
                                         hint='shorten the passphrase: its quoted form is as long as it '
                                              'or longer, and the command carries a prefix and the '
                                              'network\'s id around it')
                _send(ctx, conn, 'SET_NETWORK %s %s' % (tag, command),
                      None if shown is None else 'SET_NETWORK %s %s' % (tag, shown))
            selected = not ctx.dry_run  # from here on, a failure leaves the daemon's other networks disabled
            _send(ctx, conn, 'SELECT_NETWORK %s' % tag)
            if ctx.dry_run:
                for k in old:
                    _send(ctx, conn, 'REMOVE_NETWORK %d' % k)
                return Result(None, changed=True, previous=prev)
            kind, ev = _outcome(ctx, conn, nid)
            if kind != 'connected':
                raise _failure(conn, kind, ev, 'SELECT_NETWORK %d' % nid)
        except BaseException as e:  # a bug or an interrupt too: never leave the network behind
            report = {}
            if nid is not None:
                report['removed'] = _remove(ctx, conn, nid)
            if selected:
                # all or nothing: the daemon's networks enabled as the op found them (ENABLE_NETWORK of one that
                # SELECT_NETWORK never disabled is harmless)
                restored, failed = _restore(ctx, conn, prev['enabled_networks'])
                report['restored'] = restored
                if failed:
                    report['restore_failed'] = failed
            if report and isinstance(e, Rtl8814auError):
                e.transport = dict(e.transport or {'kind': 'wpa_ctrl', 'socket': conn.path}, **report)
            raise
        for k in old:
            if k != nid:
                _remove(ctx, conn, k)
        return Result(station(ctx, conn, ifname, GRACE_S), changed=True, previous=prev)
    finally:
        conn.close()


# the states of a station that is not connected and not trying to: DISCONNECT has nothing to stop
IDLE = ('DISCONNECTED', 'INACTIVE', 'INTERFACE_DISABLED')


@op('sta.disconnect')
def sta_disconnect(ctx, ifname, ctrl_dir=SUPPLICANT_DIR):
    conn = connect(ctx, ifname, ctrl_dir, supplicant_hint(ifname, ctrl_dir))
    try:
        before = station(ctx, conn, ifname)
        ours = _ours(ctx, conn)
        busy = before['wpa_state'] not in IDLE
        if not busy and not ours:
            return Result(before, changed=False, previous=_previous(before))
        if busy:
            _send(ctx, conn, 'DISCONNECT')
        for nid in ours:
            _send(ctx, conn, 'REMOVE_NETWORK %d' % nid)
        if ctx.dry_run:
            return Result(None, changed=True, previous=_previous(before))
        return Result(station(ctx, conn, ifname, GRACE_S), changed=True, previous=_previous(before))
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
