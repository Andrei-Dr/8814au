# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Kernel answers recorded on a real adapter, replayed through the SDK's own codec.

A fixture (python/tests/fixtures/nl80211/*.json, recorded and scrubbed by rtl8814au.conformance.record)
holds one request as the kernel received it and the replies or the error the kernel sent. `Recordings`
indexes them by (command, dump, request attribute bytes as the SDK's Codec encodes them), so a call
matches a recording only when the SDK would send exactly the recorded bytes. A reply is framed as a
generic netlink message and decoded by Codec.decode, the same path the live socket's replies take.
"""
import glob
import json
import os
import struct

from rtl8814au._nl80211 import Codec
from rtl8814au.transport import TransportError

HERE = os.path.dirname(os.path.abspath(__file__))
FIXTURES = os.path.join(HERE, 'fixtures', 'nl80211')
GENL_ID = 0x1c  # any family id: the codec decodes by command and attributes, never by the header's type
# the message the live socket carries when the kernel sent no extack: Linux's strerror (os.strerror differs on macOS)
LINUX_STRERROR = {'ENODEV': 'No such device', 'EOPNOTSUPP': 'Operation not supported', 'EINVAL': 'Invalid argument',
                  'EBUSY': 'Device or resource busy', 'EPERM': 'Operation not permitted',
                  'ENOTSUP': 'Operation not supported',
                  'ENOENT': 'No such file or directory'}


def frame(manifest, cmd, version, attrs):
    """The bytes of a generic netlink message carrying ATTRS (bytes) for CMD."""
    genl = struct.pack('=BBH', manifest.value('nl80211_commands', cmd), version, 0)
    return struct.pack('=IHHII', 16 + 4 + len(attrs), GENL_ID, 0, 0, 0) + genl + attrs


class Recordings(object):
    def __init__(self, manifest, directory=FIXTURES, source='recorded'):
        self.m = manifest
        self.codec = Codec(manifest)
        self.by_request = {}
        self.names = []
        for p in sorted(glob.glob(os.path.join(directory, '*.json'))):
            with open(p, encoding='utf-8') as f:
                fx = json.load(f)
            if fx['source'] != source:
                continue
            r = fx['request']
            key = (r['cmd'], r['dump'], r['attrs'])
            if key in self.by_request:
                raise ValueError('%s and %s record the same request' % (self.by_request[key]['fixture'], fx['fixture']))
            self.by_request[key] = fx
            self.names.append(fx['fixture'])

    def key(self, cmd, attrs, dump):
        """The index key of a call: its attribute bytes as the SDK's Codec encodes them."""
        return (cmd, bool(dump), self.codec.encode(cmd, attrs or {})[20:].hex())

    def find(self, cmd, attrs=None, dump=False):
        """The fixture recording this exact call, or None."""
        return self.by_request.get(self.key(cmd, attrs, dump))

    def replay(self, fx):
        """The decoded replies of FX, or its error as a TransportError (errno, message, extack as recorded)."""
        err = fx['error']
        if err is not None:
            msg = (err.get('extack') or {}).get('msg')
            raise TransportError(err['errno'], msg or LINUX_STRERROR[err['errno_name']], extack=msg)
        return [self.codec.decode(frame(self.m, r['cmd'], r['version'], bytes.fromhex(r['attrs'])))
                for r in fx['replies']]
