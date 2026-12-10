# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The manifest this package carries: api/ of the driver repository.

A wheel has it as rtl8814au/_api (force-included at build time); a checkout
or an editable install reads <repo>/api through the relative path. The files:
openrpc.json (the op catalog), the generated facts (params, counters,
nl80211, radiotap, id), the nl80211 map and the vendored uAPI names. The
package never types an nl80211 number: value() and name() read them here.
"""
import functools
import json
import os

_HERE = os.path.dirname(os.path.abspath(__file__))


class ManifestError(Exception):
    pass


def api_dir(pkg_dir=_HERE):
    packaged = os.path.join(pkg_dir, '_api')
    if os.path.isfile(os.path.join(packaged, 'openrpc.json')):
        return packaged
    checkout = os.path.normpath(os.path.join(pkg_dir, '..', '..', '..', 'api'))
    if os.path.isfile(os.path.join(checkout, 'openrpc.json')):
        return checkout
    raise ManifestError('no manifest: neither %s nor %s has openrpc.json' % (packaged, checkout))


class Manifest(object):
    def __init__(self, root):
        self.root = root
        self.catalog = self._load('openrpc.json')
        self.params = self._load('params.json')
        self.counters = self._load('counters.json')
        self.nl80211 = self._load('nl80211.json')
        self.radiotap = self._load('radiotap.json')
        self.map = self._load('nl80211.map.json')
        self.ident = self._load('id.json')
        self.names = self._load(os.path.join('vendor', 'nl80211.names.json'))
        self.enums = self.names['enums']
        self.rtw_api = self.ident['rtw_api']
        self.methods = dict((m['name'], m) for m in self.catalog['methods'])
        self.schemas = self.catalog['components']['schemas']
        self._by_value = {}
        self._words = {}

    def _load(self, rel):
        try:
            with open(os.path.join(self.root, rel), encoding='utf-8') as f:
                return json.load(f)
        except (OSError, ValueError) as e:
            raise ManifestError('%s: %s' % (rel, e))

    def value(self, enum, name):
        for n, v in self.enums.get(enum, ()):
            if n == name:
                return v
        raise ManifestError('%s is not in the uAPI enum %s' % (name, enum))

    def name(self, enum, value):
        """The first name of ENUM with VALUE (aliases come after their canonical name), or None."""
        table = self._by_value.get(enum)
        if table is None:
            table = {}
            for n, v in self.enums.get(enum, ()):
                if v not in table and not n.startswith(('__', 'NUM_')):
                    table[v] = n
            self._by_value[enum] = table
        return table.get(value)

    def uapi_word(self, enum, value, warnings=None, field=None):
        """The word the catalog writes for VALUE of the closed uAPI enum ENUM (the x-uapi-enum component that mirrors
        it), or 'unknown:<VALUE>' for a value the vendored names do not have: a kernel newer than them may send
        one. The unknown case appends to WARNINGS, once per FIELD and value, the warning that names both."""
        table = self._words.get(enum)
        if table is None:
            table = self._words[enum] = self._word_table(enum)
        word = table.get(value)
        return word if word is not None else self.unknown(enum, value, warnings, field)

    @staticmethod
    def unknown(enum, value, warnings=None, field=None):
        """'unknown:<VALUE>', what a result reports for a kernel VALUE of the uAPI enum ENUM that the vendored names
        lack; appends to WARNINGS, once per FIELD and value, the warning that names both."""
        word = 'unknown:%d' % value
        if warnings is not None:
            msg = ('%s: the kernel sent %s value %d, which the uAPI names this SDK vendors do not have; it reads %s'
                   % (field, enum, value, word))
            if msg not in warnings:
                warnings.append(msg)
        return word

    def _word_table(self, enum):
        comps = [s for s in self.schemas.values() if isinstance(s, dict) and s.get('x-uapi-enum') == enum]
        if len(comps) != 1:
            raise ManifestError('%s: %d catalog components mirror it (x-uapi-enum), not one' % (enum, len(comps)))
        words = comps[0]['enum']
        # the names rule C3 compares the words with (closure.uapi_words): sentinels left out, in uAPI order
        names = [(n, v) for n, v in self.enums.get(enum, ()) if not n.startswith(('__', 'NUM_'))
                 and not n.endswith(('_MAX', '_AFTER_LAST'))]
        if len(names) != len(words):
            raise ManifestError('%s: the catalog has %d words for %d vendored names' % (enum, len(words), len(names)))
        table = {}
        for (_, v), w in zip(names, words):
            table.setdefault(v, w)
        return table

    def part(self, name):
        return {'params': self.params, 'counters': self.counters, 'nl80211': self.nl80211,
                'radiotap': self.radiotap, 'catalog': self.catalog}[name]


@functools.lru_cache(maxsize=None)
def load(root=None):
    return Manifest(root or api_dir())
