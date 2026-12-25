# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Rule C7: the SDK's netlink fixtures and goldens, and the hand-written docs, carry nothing from the machine
that recorded or wrote them.

Fixtures and goldens (the directories named by "scan" in leakscan.json) are
JSON. Every object with a "cmd" naming an nl80211 command and an "attrs"
string is a netlink message: "attrs" is the hex of its attribute stream, and
this walk decodes it attribute by attribute, typed by api/nl80211.map.json and
numbered by api/vendor/nl80211.names.json:

  - an attribute typed "mac" holds 02:00:00:xx:xx:xx (a locally administered
    address of the scrubber's range), nothing else;
  - an attribute named in "ssid_attrs" holds an SSID of the "ssids" allowlist;
  - a "binary" attribute, or one the map does not type, passes only when the
    reviewed "opaque" list names it with a reason; names matching
    "never_opaque" (information elements, frames, beacons, keys) can never be
    on that list;
  - scalars, flags and containers must have the size their type says, a flag
    set may only name values of its enum, and every number must be named;
  - strings go through the text scan below.

Every other string in those files gets the text scan: no colon or dash MAC
outside 02:00:00 (broadcast and zero are allowed), no IPv4 address, no
wlx<mac> interface name, no home or root path, no .local host name, and no
bare run of 12 or more hex digits (raw bytes outside a decoded message), except
under the keys of "hex_keys" (srcversion, rtw_api, module sha). Any other file
in those directories gets the text scan line by line.

Two more kinds of fixture are decoded before they are believed. An object
with a "frames" list holds captured 802.11 frames (Scanner.frame: radiotap
and the MAC header only, scrubber addresses). An object with "module",
"parameters" and "usb" is a snapshot of the module's files (Scanner._files:
the USB ids and speed only, no country code but ZZ).

The trees and files named by "docs" (the docs, the skill, the READMEs; one absent
from a checkout is skipped) get the same text scan line by line, without the
bare hex rule: a doc quotes hashes, API ids and element hex on purpose. A
binary file there is named, since the text scan cannot read it.

This walker shares no code with the SDK's own scrubber on purpose: the scan is
an independent check of what the recorder wrote. Standard library only.
"""
import argparse
import json
import os
import re
import struct
import sys

NLA_TYPE_MASK = 0x3fff
SCALAR = {'u8': 1, 'u16': 2, 'u32': 4, 'u64': 8, 's32': 4}

TEXT_RULES = (
    ('a MAC address', re.compile(r'(?<![0-9A-Fa-f])(?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}(?![0-9A-Fa-f])')),
    ('an IPv4 address', re.compile(r'(?<![\w.])(?:\d{1,3}\.){3}\d{1,3}(?![\w.])')),
    ('a wlx<mac> interface name', re.compile(r'wlx[0-9A-Fa-f]{12}')),
    ('a home or root path', re.compile(r'/(?:Users|home|root)/')),
    ('a .local host name', re.compile(r'[\w-]\.local\b')),
)
USB_KEEP = frozenset(('idVendor', 'idProduct', 'bcdDevice', 'speed'))
COUNTRY = re.compile(r'^[A-Za-z]{2}$')
HEX_RUN = re.compile(r'(?<![0-9A-Fa-f])[0-9A-Fa-f]{12,}(?![0-9A-Fa-f])')
MAC_OK = re.compile(r'^(?:02[:-]00[:-]00[:-][0-9A-Fa-f]{2}[:-][0-9A-Fa-f]{2}[:-][0-9A-Fa-f]{2}'
                    r'|(?:ff[:-]){5}ff|(?:00[:-]){5}00)$', re.I)
# in a doc only: the IPv4 blocks RFC 5737 reserves for documentation (TEST-NET-1, -2, -3) and loopback (an example
# talking to a local service), no machine's address
DOC_IP_OK = re.compile(r'^(?:(?:192\.0\.2|198\.51\.100|203\.0\.113)\.\d{1,3}|127\.\d{1,3}\.\d{1,3}\.\d{1,3})$')


class PolicyError(Exception):
    pass


def by_value(rows):
    """{value: name} of an enum's [name, value] rows: the first name wins, so an alias that the uAPI header
    puts after its canonical name (NL80211_ATTR_MAX, MAX_NL80211_IFACE_LIMIT, ...) never replaces it, and the
    __ and NUM_ bookkeeping names are never names."""
    out = {}
    for n, v in rows:
        if not n.startswith(('__', 'NUM_')):
            out.setdefault(int(v), n)
    return out


class Scanner:
    def __init__(self, names, nlmap, policy):
        self.enums = {}
        for enum, rows in names['enums'].items():
            self.enums[enum] = by_value(rows)
        self.sets = nlmap['sets']
        self.ssid_attrs = frozenset(policy.get('ssid_attrs', ()))
        self.ssids = frozenset(s.encode() for s in policy.get('ssids', ()))
        self.hex_keys = frozenset(policy.get('hex_keys', ()))
        never = re.compile(policy['never_opaque'])
        self.opaque = {}
        for st, attrs in policy.get('opaque', {}).items():
            for name, why in attrs.items():
                if never.search(name):
                    raise PolicyError('%s.%s matches never_opaque: information elements, frames and keys are '
                                      'never opaque-listed' % (st, name))
                if not isinstance(why, str) or not why.strip():
                    raise PolicyError('%s.%s is opaque-listed without a reason' % (st, name))
                self.opaque.setdefault(st, set()).add(name)
        self.attrs = 0
        self.messages = 0
        self.frames = 0

    # -- text -----------------------------------------------------------------
    @staticmethod
    def _rules(text, where, doc):
        out = []
        for what, rx in TEXT_RULES:
            for m in rx.finditer(text):
                if what == 'a MAC address' and MAC_OK.match(m.group(0)):
                    continue
                if doc and what == 'an IPv4 address' and DOC_IP_OK.match(m.group(0)):
                    continue
                out.append('%s: %s %r' % (where, what, m.group(0)))
        return out

    def scan_doc_text(self, text, where):
        """A line of a hand-written doc: the address, host and path rules (an RFC 5737 documentation address
        passes); not the bare hex rule, since a doc quotes hashes, API ids and element hex on purpose."""
        return self._rules(text, where, True)

    def scan_text(self, text, where, key=None):
        out = self._rules(text, where, False)
        if key not in self.hex_keys:
            for m in HEX_RUN.finditer(text):
                out.append('%s: a bare hex run outside a decoded netlink message %r' % (where, m.group(0)[:24]))
        return out

    # -- netlink --------------------------------------------------------------
    def _tlvs(self, data, where):
        off, out = 0, []
        while off < len(data):
            if len(data) - off < 4:
                raise ValueError('%s: %d trailing bytes, not an attribute' % (where, len(data) - off))
            n, t = struct.unpack_from('=HH', data, off)
            if n < 4 or off + n > len(data):
                raise ValueError('%s: attribute length %d overruns the stream at offset %d' % (where, n, off))
            out.append((t & NLA_TYPE_MASK, data[off + 4:off + n]))
            off += (n + 3) & ~3
        return out

    def walk(self, st, data, where):
        if st not in self.sets:
            return ['%s: attribute set %s is not in api/nl80211.map.json' % (where, st)]
        if st not in self.enums:
            return ['%s: attribute set %s has no enum in api/vendor/nl80211.names.json' % (where, st)]
        try:
            tlvs = self._tlvs(data, where)
        except ValueError as e:
            return [str(e)]
        out = []
        for num, val in tlvs:
            self.attrs += 1
            name = self.enums[st].get(num)
            if name is None:
                out.append('%s: attribute number %d is not named in %s' % (where, num, st))
                continue
            out += self._attr(st, name, self.sets[st].get(name), val, '%s/%s' % (where, name))
        return out

    def _attr(self, st, name, typ, val, where):
        if typ == 'binary-items':
            # each child is judged as the attribute's binary value: an SSID of the allowlist, or a reviewed opaque;
            # an empty child carries nothing (an empty SSID is the wildcard of an active scan)
            try:
                kids = self._tlvs(val, where)
            except ValueError as e:
                return [str(e)]
            out = []
            for num, kv in kids:
                self.attrs += 1
                if kv:
                    out += self._attr(st, name, 'binary', kv, '%s[%d]' % (where, num))
            return out
        if name in self.ssid_attrs:
            if val not in self.ssids:
                return ['%s: SSID %r is not on the allowlist' % (where, val[:32])]
            return []
        if typ is None or typ == 'binary':
            if name in self.opaque.get(st, ()):
                return []
            what = 'untyped' if typ is None else 'binary'
            return ['%s: %s attribute is neither typed nor on the reviewed opaque list' % (where, what)]
        if typ == 'mac':
            if len(val) != 6:
                return ['%s: a MAC of %d bytes' % (where, len(val))]
            if val[:3] != b'\x02\x00\x00':
                return ['%s: MAC %s is not 02:00:00:xx:xx:xx' % (where, ':'.join('%02x' % b for b in val))]
            return []
        if typ in SCALAR:
            return [] if len(val) == SCALAR[typ] else ['%s: %s of %d bytes' % (where, typ, len(val))]
        if typ == 'flag':
            return [] if not val else ['%s: flag with a %d-byte payload' % (where, len(val))]
        if typ == 'string':
            s = val[:-1] if val.endswith(b'\0') else val
            try:
                text = s.decode('utf-8')
            except UnicodeDecodeError:
                return ['%s: string that is not UTF-8' % where]
            if any(ord(c) < 0x20 for c in text):
                return ['%s: string with control characters' % where]
            return self.scan_text(text, where)
        if typ == 'u32-list' or typ.startswith('bitmask:'):
            ok = len(val) % 4 == 0 if typ == 'u32-list' else len(val) == 4
            return [] if ok else ['%s: %s of %d bytes' % (where, typ, len(val))]
        kind, _, sub = typ.partition(':')
        if kind == 'nested':
            return self.walk(sub, val, where)
        try:
            kids = self._tlvs(val, where)
        except ValueError as e:
            return [str(e)]
        out = []
        for num, kv in kids:
            self.attrs += 1
            w = '%s[%d]' % (where, num)
            if kind in ('list', 'indexed'):
                out += self.walk(sub, kv, w)
            elif kind == 'u32-items' and not sub:
                if len(kv) != 4:
                    out.append('%s: u32 item of %d bytes' % (w, len(kv)))
            elif kind == 's8-indexed' and not sub:
                if len(kv) != 1:
                    out.append('%s: s8 item of %d bytes' % (w, len(kv)))
            elif kind == 'u16-items-indexed' and not sub:
                try:
                    items = self._tlvs(kv, w)
                except ValueError as e:
                    return [str(e)]
                for k, (inum, iv) in enumerate(items):
                    self.attrs += 1
                    if len(iv) != 2:
                        out.append('%s[%d]: u16 item of %d bytes' % (w, k, len(iv)))
            elif kind == 'flags':
                if sub not in self.enums:
                    return ['%s: enum %s is not in api/vendor/nl80211.names.json' % (where, sub)]
                if num not in self.enums[sub]:
                    out.append('%s: value %d is not in %s' % (w, num, sub))
                elif kv:
                    out.append('%s: flag with a %d-byte payload' % (w, len(kv)))
            else:
                return ['%s: type %r is not one this scan knows' % (where, typ)]
        return out

    # -- 802.11 frames -------------------------------------------------------
    def frame(self, data, where):
        """A captured frame must be a radiotap header (version 0, no vendor namespace) and an 802.11 MAC header of
        exactly the length its frame control gives, nothing after it, every address field a scrubber address
        (02:00:00:xx:xx:xx individual, 03:00:00:xx:xx:xx group), broadcast or zero."""
        self.frames += 1
        if len(data) < 8 or data[0] != 0:
            return ['%s: not a radiotap version 0 header' % where]
        rt = struct.unpack_from('<H', data, 2)[0]
        off = 4
        while True:
            if off + 4 > rt or off + 4 > len(data):
                return ['%s: radiotap present words overrun the header' % where]
            word = struct.unpack_from('<I', data, off)[0]
            if word & (1 << 30):
                return ['%s: a radiotap vendor namespace (opaque bytes)' % where]
            off += 4
            if not word & (1 << 31):
                break
        if len(data) < rt + 2:
            return ['%s: no 802.11 header after radiotap' % where]
        fc = struct.unpack_from('<H', data, rt)[0]
        ftype, sub, ds, order = (fc >> 2) & 3, (fc >> 4) & 15, (fc >> 8) & 3, (fc >> 15) & 1
        if fc & 3 or ftype == 3:
            return ['%s: frame control %04x is no frame a fixture keeps' % (where, fc)]
        if ftype == 0:
            n, addrs = 24 + 4 * order, (4, 10, 16)
        elif ftype == 1:
            n = {12: 10, 13: 10}.get(sub, 16 if 8 <= sub <= 15 else None)
            if n is None:
                return ['%s: control subtype %d is no frame a fixture keeps' % (where, sub)]
            addrs = (4,) if n == 10 else (4, 10)
        else:
            qos = sub >> 3 & 1
            n = 24 + (6 if ds == 3 else 0) + 2 * qos + 4 * (qos & order)
            addrs = (4, 10, 16, 24) if ds == 3 else (4, 10, 16)
        if len(data) != rt + n:
            return ['%s: %d bytes after radiotap, the header is %d: a body or FCS was kept' % (where, len(data) - rt, n)]
        out = []
        for a in addrs:
            mac = data[rt + a:rt + a + 6]
            if not (mac[:3] in (b'\x02\x00\x00', b'\x03\x00\x00') or mac in (b'\xff' * 6, b'\0' * 6)):
                out.append('%s: address at %d is %s, not a scrubber address' % (where, a, mac.hex(':')))
        return out

    def _frames(self, obj, where):
        out = []
        for k, v in obj.items():
            if k != 'frames':
                out += self.scan_json(v, '%s.%s' % (where, k), k)
        for i, f in enumerate(obj['frames']):
            w = '%s.frames[%d]' % (where, i)
            if not isinstance(f, dict) or sorted(f) != ['data', 'nsec', 'sec', 'wire']:
                out.append('%s: a frame is {data, wire, sec, nsec}' % w)
                continue
            try:
                data = bytes.fromhex(f['data']) if isinstance(f['data'], str) else None
            except ValueError:
                data = None
            if data is None:
                out.append('%s.data: not a hex string' % w)
                continue
            out += self.frame(data, w)
            out += [('%s.%s: not an integer' % (w, k)) for k in ('wire', 'sec', 'nsec') if not isinstance(f[k], int)]
        return out

    # -- the module's files ---------------------------------------------------
    def _files(self, obj, where):
        """A snapshot of the module's files ({module, parameters, usb, ...}): the USB device gives only its ids and
        speed (never a serial or a bus path), and no parameter holds a country code but the placeholder ZZ.
        Everything else goes through the text scan (addresses, paths, hex runs)."""
        out = []
        usb = obj.get('usb')
        if not isinstance(usb, dict) or set(usb) - USB_KEEP:
            out.append('%s.usb: only %s are kept, not %s' % (where, ', '.join(sorted(USB_KEEP)),
                                                                sorted(set(usb or ()) - USB_KEEP) or usb))
        params = obj.get('parameters')
        for name, v in sorted(params.items()) if isinstance(params, dict) else ():
            if isinstance(v, str) and COUNTRY.match(v.strip()) and v.strip() != 'ZZ':
                out.append('%s.parameters.%s: a country code %r (the recorder writes ZZ)' % (where, name, v))
        for k, v in obj.items():
            out += self.scan_text(k, '%s: key' % where)
            out += self.scan_json(v, '%s.%s' % (where, k), k)
        return out

    # -- JSON -----------------------------------------------------------------
    def scan_json(self, obj, where, key=None):
        if isinstance(obj, dict):
            cmd = obj.get('cmd')
            if isinstance(cmd, str) and cmd.startswith('NL80211_CMD_') and 'attrs' in obj:
                return self._message(obj, where)
            if isinstance(obj.get('frames'), list):
                return self._frames(obj, where)
            if {'module', 'parameters', 'usb'} <= set(obj):
                return self._files(obj, where)
            out = []
            for k, v in obj.items():
                out += self.scan_text(k, '%s: key' % where)
                out += self.scan_json(v, '%s.%s' % (where, k), k)
            return out
        if isinstance(obj, list):
            out = []
            for i, v in enumerate(obj):
                out += self.scan_json(v, '%s[%d]' % (where, i), key)
            return out
        if isinstance(obj, str):
            return self.scan_text(obj, where, key)
        return []

    def _message(self, obj, where):
        self.messages += 1
        out = []
        for k, v in obj.items():
            if k != 'attrs':
                out += self.scan_json(v, '%s.%s' % (where, k), k)
        raw = obj['attrs']
        try:
            data = bytes.fromhex(raw) if isinstance(raw, str) else None
        except ValueError:
            data = None
        if data is None:
            return out + ['%s.attrs: not a hex string' % where]
        return out + self.walk('nl80211_attrs', data, '%s(%s)' % (where, obj['cmd']))


def load(path):
    with open(path, encoding='utf-8') as f:
        return json.load(f)


def scan_tree(root):
    here = os.path.dirname(os.path.abspath(__file__))
    policy = load(os.path.join(here, 'leakscan.json'))
    s = Scanner(load(os.path.join(root, 'api/vendor/nl80211.names.json')),
                load(os.path.join(root, 'api/nl80211.map.json')), policy)
    out, files = [], 0
    for top in policy['scan']:
        base = os.path.join(root, top)
        for d, dirs, names in os.walk(base):
            dirs.sort()
            for n in sorted(names):
                p = os.path.join(d, n)
                rel = os.path.relpath(p, root)
                files += 1
                if n.endswith('.json'):
                    try:
                        obj = load(p)
                    except ValueError as e:
                        out.append('%s: not JSON (%s)' % (rel, e))
                        continue
                    out += s.scan_json(obj, rel)
                else:
                    try:
                        with open(p, encoding='utf-8') as f:
                            lines = f.read().splitlines()
                    except UnicodeDecodeError:
                        out.append('%s: a binary file; fixtures are JSON with hex' % rel)
                        continue
                    for i, line in enumerate(lines, 1):
                        out += s.scan_text(line, '%s:%d' % (rel, i))
    docs = 0
    for top in policy.get('docs', ()):
        base = os.path.join(root, top)
        # __pycache__: the bytecode running an example leaves behind, never a doc and never committed
        paths = [base] if os.path.isfile(base) else sorted(
            os.path.join(d, n) for d, _, names in os.walk(base) for n in names
            if '__pycache__' not in os.path.relpath(d, base).split(os.sep))
        for p in paths:
            rel = os.path.relpath(p, root)
            docs += 1
            try:
                with open(p, encoding='utf-8') as f:
                    lines = f.read().splitlines()
            except UnicodeDecodeError:
                out.append('%s: a binary file in a docs tree: the text scan cannot read it' % rel)
                continue
            for i, line in enumerate(lines, 1):
                out += s.scan_doc_text(line, '%s:%d' % (rel, i))
    return out, '%d files, %d netlink messages, %d attributes decoded, %d frames, %d doc file%s, nothing leaks' % (
        files, s.messages, s.attrs, s.frames, docs, '' if docs == 1 else 's')


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    a = ap.parse_args(argv)
    try:
        out, summary = scan_tree(os.path.abspath(a.root))
    except (OSError, ValueError, KeyError, PolicyError) as e:
        print('leakscan: %s' % e)
        return 1
    for line in out:
        print(line)
    if out:
        print('leakscan: %d problems' % len(out))
        return 1
    print(summary)
    return 0


if __name__ == '__main__':
    sys.exit(main())
