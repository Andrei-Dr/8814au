# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Modeled wpa_supplicant and hostapd control interfaces (owed: wpa_ctrl), for the fake transport.

The replies follow the daemons' ctrl_iface code (wpa_supplicant/ctrl_iface.c, hostapd/ctrl_iface.c): STATUS as
key=value lines, ADD_NETWORK the new id, OK / FAIL, LIST_NETWORKS a header and tab-separated rows, GET_NETWORK the
value, STA-FIRST / STA-NEXT one station each (an empty reply after the last). Nothing here is a recording: SSIDs,
passphrases, addresses and IPs are made up (02:00:00:xx:xx:xx, 192.0.2.0/24).

FakeConn is the SDK's own client (rtl8814au._wpactrl.Conn) with its socket replaced by a model, so the client's
logic (event queueing, errors, redaction) runs unchanged over the model.
"""
import errno
import socket

from rtl8814au import _wpactrl

SUPPLICANT_SOCKET = '/run/wpa_supplicant/wlan0'
HOSTAPD_SOCKET = '/run/hostapd/wlan0'
# the networks in range of the modeled station: ssid -> what the AP takes and answers
NETWORK = 'example-net'
PASSPHRASE = 'example passphrase'
APS = {
    NETWORK: {'bssid': '02:00:00:00:00:a1', 'freq': 2437, 'key_mgmt': {'WPA-PSK', 'SAE'}, 'passphrase': PASSPHRASE},
    'example-open': {'bssid': '02:00:00:00:00:a2', 'freq': 5180, 'key_mgmt': {'NONE'}, 'passphrase': None},
    'example-full': {'bssid': '02:00:00:00:00:a3', 'freq': 2412, 'key_mgmt': {'WPA-PSK'}, 'passphrase': PASSPHRASE,
                     'assoc_status': 17},
    'example-quiet': {'bssid': '02:00:00:00:00:a4', 'freq': 2462, 'key_mgmt': {'WPA-PSK'}, 'passphrase': PASSPHRASE,
                      'silent': True},
    'example-sae': {'bssid': '02:00:00:00:00:a5', 'freq': 5200, 'key_mgmt': {'SAE'}, 'passphrase': PASSPHRASE},
}
NETWORK_FIELDS = ('ssid', 'key_mgmt', 'psk', 'sae_password', 'ieee80211w', 'bssid', 'scan_freq', 'freq_list',
                  'id_str', 'proto', 'disabled')


def _unhex(v):
    return bytes.fromhex(v).decode('utf-8')


_HEX = b'0123456789abcdefABCDEF'


def _printf_decode(s):
    """src/utils/common.c printf_decode: the escapes it consumes (\\ \\ \ " \\n \\r \\t \\e \\b \\f \\v,
    \\xHH or \\xH - the lowercase x only, \\X is no escape - octal \\NNN up to three digits); any
    other escaped byte is that byte, and a bare byte passes through. Its data is NUL-terminated: a
    decoded NUL byte ends the value every consumer of it reads."""
    esc = {ord('n'): 10, ord('r'): 13, ord('t'): 9, ord('e'): 27, ord('b'): 8, ord('f'): 12, ord('v'): 11}
    out, b, i = bytearray(), s.encode('utf-8'), 0
    while i < len(b):
        if b[i] != 0x5c:
            out.append(b[i])
            i += 1
            continue
        i += 1
        if i >= len(b):
            break                                   # a trailing backslash decodes to nothing, as in the daemon
        c = b[i]
        if c in esc:
            val, nxt = esc[c], i + 1
        elif 0x30 <= c <= 0x37:                     # octal: up to three digits all together
            val, n = 0, 0
            while i < len(b) and n < 3 and 0x30 <= b[i] <= 0x37:
                val = val * 8 + (b[i] - 0x30)
                i, n = i + 1, n + 1
            val, nxt = val & 0xff, i                # as in the daemon, a past-byte value truncates to one
        elif c == 0x78:                             # the hex escape is the lowercase 'x' only (printf_decode
            i += 1                                  # has no case 'X': \X41 copies X, 4, 1 as bare bytes)
            if i + 1 < len(b) and b[i] in _HEX and b[i + 1] in _HEX:
                val, nxt = int(b[i:i + 2], 16), i + 2
            elif i < len(b) and b[i] in _HEX:       # the decoder's one-hex-digit fallback
                val, nxt = int(b[i:i + 1], 16), i + 1
            else:
                continue        # no hex digit follows the \x: it is consumed and the next byte passes through
        else:
            out.append(c)                           # an unknown escape decodes to the escaped byte
            i += 1
            continue
        if val == 0:
            return bytes(out)                       # NUL-terminated data: what a C consumer reads ends here
        out.append(val)
        i = nxt
    return bytes(out)


def _parse_psk(value):
    """wpa_config_parse_psk (wpa_supplicant/config.c): the raw span between the first quote and the last,
    8..63 bytes with no control character (has_ctrl_char); otherwise 64 hex digits or no value at all."""
    if value.startswith('"'):
        v = value[1:]
        j = v.rfind('"')                            # the span runs to the LAST quote: none is escaped
        span = (v if j < 0 else v[:j]).encode('utf-8')
        if not 8 <= len(span) <= 63 or any(b < 32 or b == 127 for b in span):
            return None
        return span.decode('utf-8', 'replace')
    if len(value) == 64 and all(c in '0123456789abcdefABCDEF' for c in value):
        return bytes.fromhex(value).decode('utf-8', 'replace')
    return None


def _parse_string(value):
    """wpa_config_parse_string (src/utils/common.c): "..." is the raw span whose closing quote must be the
    value's last character, P"..." is printf_decode over the span, anything else is hex bytes or nothing."""
    if value.startswith('P"'):
        rest, decoded = value[2:], True
    elif value.startswith('"'):
        rest, decoded = value[1:], False
    else:
        if len(value) % 2 or not all(c in '0123456789abcdefABCDEF' for c in value):
            return None
        return bytes.fromhex(value).decode('utf-8', 'replace')
    if not rest.endswith('"'):
        return None
    span = rest[:-1]
    return (_printf_decode(span) if decoded else span.encode('utf-8')).decode('utf-8', 'replace')


class Supplicant(object):
    """A wpa_supplicant on one interface: its networks (all ours to model), its state, and the APs in range."""

    def __init__(self, address='02:00:00:00:00:01', aps=None, connected=None):
        self.address = address
        self.aps = dict(APS if aps is None else aps)
        self.networks = {}
        self.next_id = 0
        self.state = 'DISCONNECTED'
        self.current = None       # the id of the network in use
        self.disconnected = False
        self.pending = []         # events the daemon will send, in order
        self.silent = set()       # commands it never answers (a hung daemon)
        self.fail = set()         # commands it answers FAIL
        if connected is not None:
            nid = self._add()
            self.networks[nid].update(connected)
            self._connect(nid)

    def _add(self):
        nid = self.next_id
        self.next_id += 1
        self.networks[nid] = {'disabled': '1'}
        return nid

    def _connect(self, nid):
        n = self.networks[nid]
        ap = self.aps[n['ssid']]
        self.current, self.state, self.disconnected = nid, 'COMPLETED', False
        n['disabled'] = '0'
        return ap

    def handle(self, cmd):
        name = cmd.split(' ')[0]
        # a command name, or one whole command, it never answers or answers FAIL
        if name in self.silent or cmd in self.silent:
            return None
        if name in self.fail or cmd in self.fail:
            return 'FAIL\n'
        if cmd == 'PING':
            return 'PONG\n'
        if cmd == 'STATUS':
            return self._status()
        if cmd == 'ADD_NETWORK':
            return '%d\n' % self._add()
        if cmd == 'LIST_NETWORKS':
            rows = ['network id / ssid / bssid / flags']
            for nid, n in sorted(self.networks.items()):
                flags = '[CURRENT]' if nid == self.current else ('[DISABLED]' if n.get('disabled') == '1' else '')
                rows.append('%d\t%s\t%s\t%s' % (nid, n.get('ssid', ''), n.get('bssid', 'any'), flags))
            return '\n'.join(rows) + '\n'
        parts = cmd.split(' ', 3)
        if name == 'SET_NETWORK' and len(parts) == 4:
            return self._set(parts[1], parts[2], parts[3])
        if name == 'GET_NETWORK' and len(parts) == 3:
            n = self.networks.get(int(parts[1])) if parts[1].isdigit() else None
            if n is None or parts[2] not in n or parts[2] in ('psk', 'sae_password'):
                return 'FAIL\n'
            v = n[parts[2]]
            return '"%s"' % v if parts[2] in ('ssid', 'id_str') else v
        if name == 'REMOVE_NETWORK' and len(parts) == 2:
            nid = int(parts[1]) if parts[1].isdigit() else None
            if nid not in self.networks:
                return 'FAIL\n'
            del self.networks[nid]
            if nid == self.current:
                self._drop(3)
            return 'OK\n'
        if name == 'SELECT_NETWORK' and len(parts) == 2:
            nid = int(parts[1]) if parts[1].isdigit() else None
            if nid not in self.networks:
                return 'FAIL\n'
            for k, n in self.networks.items():
                n['disabled'] = '0' if k == nid else '1'
            self._try(nid)
            return 'OK\n'
        if name == 'ENABLE_NETWORK' and len(parts) == 2:
            nid = int(parts[1]) if parts[1].isdigit() else None
            if nid not in self.networks:
                return 'FAIL\n'
            self.networks[nid]['disabled'] = '0'
            return 'OK\n'
        if cmd == 'DISCONNECT':
            if self.current is not None:
                self._drop(3)
            self.disconnected = True
            self.state = 'DISCONNECTED'
            return 'OK\n'
        return 'UNKNOWN COMMAND\n'

    def _set(self, sid, field, value):
        n = self.networks.get(int(sid)) if sid.isdigit() else None
        if n is None or field not in NETWORK_FIELDS:
            return 'FAIL\n'
        if field == 'ssid':
            try:
                n['ssid'] = _unhex(value)
            except ValueError:
                return 'FAIL\n'
        elif field in ('psk', 'sae_password', 'id_str'):
            # each field parsed as the daemon parses it (F-WPA-QUOTE's test teeth: a mangled value fails
            # the model exactly where it would fail wpa_supplicant)
            v = _parse_psk(value) if field == 'psk' else _parse_string(value)
            if v is None:
                return 'FAIL\n'
            n[field] = v
        else:
            n[field] = value
        return 'OK\n'

    def _drop(self, reason):
        n = self.networks.get(self.current) or {}
        ap = self.aps.get(n.get('ssid'), {})
        self.pending.append('CTRL-EVENT-DISCONNECTED bssid=%s reason=%d locally_generated=1'
                            % (ap.get('bssid', '00:00:00:00:00:00'), reason))
        self.current, self.state = None, 'DISCONNECTED'

    def _try(self, nid):
        """What SELECT_NETWORK leads to: the events of the attempt, from what the AP takes."""
        n = self.networks[nid]
        if self.current is not None:
            self._drop(3)
        self.pending.append('CTRL-EVENT-SCAN-STARTED ')
        ap = self.aps.get(n.get('ssid'))
        mgmt = set(n.get('key_mgmt', 'WPA-PSK').split())
        if ap is not None and ap.get('silent'):
            return  # an AP that never answers: the attempt sends no event
        if ap is None or not mgmt & ap['key_mgmt']:
            self.pending.append('CTRL-EVENT-NETWORK-NOT-FOUND')
            self.state = 'SCANNING'
            return
        if ap.get('assoc_status'):
            self.pending.append('CTRL-EVENT-ASSOC-REJECT bssid=%s status_code=%d' % (ap['bssid'], ap['assoc_status']))
            self.state = 'SCANNING'
            return
        key = n.get('psk') or n.get('sae_password')
        if ap['passphrase'] is not None and key != ap['passphrase']:
            self.pending.append('CTRL-EVENT-SSID-TEMP-DISABLED id=%d ssid="%s" auth_failures=1 duration=10 '
                                'reason=WRONG_KEY' % (nid, n['ssid']))
            self.state = 'DISCONNECTED'
            return
        self._connect(nid)
        self.pending.append('CTRL-EVENT-CONNECTED - Connection to %s completed [id=%d id_str=%s]'
                            % (ap['bssid'], nid, n.get('id_str', '')))

    def _status(self):
        if self.current is None:
            return 'wpa_state=%s\naddress=%s\nuuid=00000000-0000-4000-8000-000000000001\n' % (self.state,
                                                                                            self.address)
        n = self.networks[self.current]
        ap = self.aps[n['ssid']]
        mgmt = n.get('key_mgmt', 'WPA-PSK')
        km = {'NONE': 'NONE', 'WPA-PSK': 'WPA2-PSK', 'SAE': 'SAE', 'WPA-PSK SAE': 'SAE'}.get(mgmt, mgmt)
        cipher = 'NONE' if km == 'NONE' else 'CCMP'
        ssid = n['ssid'].encode('utf-8')
        esc = ''.join(chr(b) if 32 <= b < 127 and b not in (0x22, 0x5c) else
                      ('\\' + chr(b) if b in (0x22, 0x5c) else '\\x%02x' % b) for b in ssid)
        lines = ['bssid=%s' % ap['bssid'], 'freq=%d' % ap['freq'], 'ssid=%s' % esc, 'id=%d' % self.current]
        if n.get('id_str'):
            lines.append('id_str=%s' % n['id_str'])
        lines += ['mode=station', 'pairwise_cipher=%s' % cipher, 'group_cipher=%s' % cipher, 'key_mgmt=%s' % km,
                  'wpa_state=COMPLETED', 'ip_address=192.0.2.10', 'address=%s' % self.address,
                  'uuid=00000000-0000-4000-8000-000000000001']
        return '\n'.join(lines) + '\n'


class Hostapd(object):
    """A hostapd running one BSS on one interface, with its associated stations."""

    def __init__(self, ssid='example-ap', bssid='02:00:00:00:00:01', freq=2437, channel=6, stations=None,
                 state='ENABLED'):
        self.ssid, self.bssid, self.freq, self.channel, self.state = ssid, bssid, freq, channel, state
        self.stations = list(stations if stations is not None else [
            ('02:00:00:00:00:10', '[AUTH][ASSOC][AUTHORIZED][WMM][HT]', 1, -41),
            ('02:00:00:00:00:11', '[AUTH][ASSOC]', 2, -67)])
        self.pending = []
        self.silent = set()
        self.fail = set()

    def _sta(self, i):
        if i >= len(self.stations):
            return ''
        mac, flags, aid, signal = self.stations[i]
        return ('%s\nflags=%s\naid=%d\ncapability=0x431\nlisten_interval=10\nsupported_rates=82 84 8b 96\n'
                'timeout_next=NULLFUNC POLL\nrx_packets=120\ntx_packets=80\nrx_bytes=9000\ntx_bytes=7000\n'
                'inactive_msec=300\nsignal=%d\nconnected_time=42\n' % (mac, flags, aid, signal))

    def handle(self, cmd):
        name = cmd.split(' ')[0]
        if name in self.silent:
            return None
        if name in self.fail:
            return 'FAIL\n'
        if cmd == 'PING':
            return 'PONG\n'
        if cmd == 'STATUS':
            return ('state=%s\nphy=phy0\nfreq=%d\nnum_sta_non_erp=0\nnum_sta_no_short_slot_time=0\n'
                    'num_sta_no_short_preamble=0\nolbc=0\nnum_sta_ht_no_gf=0\nnum_sta_no_ht=0\nnum_sta_ht_20_mhz=0\n'
                    'num_sta_ht40_intolerant=0\nolbc_ht=0\nht_op_mode=0x0\ncac_time_seconds=0\n'
                    'cac_time_left_seconds=N/A\nchannel=%d\nsecondary_channel=0\nieee80211n=1\nieee80211ac=0\n'
                    'beacon_int=100\ndtim_period=2\nsupported_rates=02 04 0b 16\nmax_txpower=20\nbss[0]=wlan0\n'
                    'bssid[0]=%s\nssid[0]=%s\nnum_sta[0]=%d\n'
                    % (self.state, self.freq, self.channel, self.bssid, self.ssid, len(self.stations)))
        if cmd == 'STA-FIRST':
            return self._sta(0)
        if name == 'STA-NEXT':
            macs = [s[0] for s in self.stations]
            arg = cmd[len('STA-NEXT '):]
            return self._sta(macs.index(arg) + 1) if arg in macs else 'FAIL\n'
        return 'UNKNOWN COMMAND\n'


# the commands that change a daemon's state (the rest read it)
WRITES = ('ADD_NETWORK', 'SET_NETWORK', 'SELECT_NETWORK', 'ENABLE_NETWORK', 'REMOVE_NETWORK', 'DISCONNECT')


class FakeSock(object):
    """The client's socket, answered by MODEL in process: send() queues the reply (and, once attached, the
    model's pending events); recv() hands them out, or times out when there is nothing left."""

    def __init__(self, model, log, writes=None):
        self.model = model
        self.inbox = []
        self.attached = False
        self.sent = log  # every command, shared with the fake transport (FakeTransport.ctrl_sent)
        self.writes = writes  # the commands that change the daemon, as FakeTransport.sent records a write

    def settimeout(self, t):
        pass

    def send(self, data):
        cmd = data.decode('utf-8')
        self.sent.append(cmd)
        if self.writes is not None and cmd.split(' ')[0] in WRITES:
            self.writes.append({'wpa_ctrl': cmd})
        if cmd == 'ATTACH':
            self.attached = True
            self.model.pending[:] = []  # a monitor hears only what happens after it attached
            reply = 'OK\n'
        elif cmd == 'DETACH':
            self.attached = False
            reply = 'OK\n'
        else:
            reply = self.model.handle(cmd)
        if reply is not None:
            self.inbox.append(reply.encode('utf-8'))
        return len(data)

    def recv(self, n):
        if not self.inbox and self.attached and self.model.pending:
            self.inbox.append(('<2>' + self.model.pending.pop(0)).encode('utf-8'))
        if not self.inbox:
            raise socket.timeout('timed out')
        return self.inbox.pop(0)

    def close(self):
        pass


class FakeConn(_wpactrl.Conn):
    """The SDK's client over MODEL (None: no daemon listens at PATH). The socket primitives are the model's:
    _open builds a fresh FakeSock (a reconnect starts from an empty queue, as the real one does)."""

    def __init__(self, path, missing_hint, model, log, writes=None):
        self.path, self.attached, self.events, self.local_dir = path, False, [], None
        self.stale = False
        self.sock = None
        self.model, self.log, self.writes = model, log, writes
        if model is None:
            raise self._connect_error(OSError(errno.ENOENT, 'No such file or directory'), missing_hint)
        self._open()

    def _open(self):
        self.sock = FakeSock(self.model, self.log, self.writes)

    def _discard(self):
        if self.sock is not None:
            self.sock.close()
            self.sock = None
