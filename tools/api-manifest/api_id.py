# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The API id compiled into the module: RTW_API_ID = "MAJOR.MINOR+<12 hex>".

MAJOR.MINOR is api/api.lock, bumped by hand: MINOR for additions, MAJOR for a
removal, a rename or a changed meaning. The hex is the start of a sha256 over
the structural projection of the four facts files (names, types, perms,
guards, kinds, units, domains, defaults, ops, radiotap fields), never their
doc text: a comment-only or conf-text-only commit regenerates the JSON files
and leaves include/rtw_api_id.h, and so the module, as they were.
"""
import hashlib
import json
import re

import facts_counters
import facts_nl80211
import facts_params
import facts_radiotap


class IdError(Exception):
    pass


LOCK = 'api/api.lock'
HEADER = 'include/rtw_api_id.h'

_PROJECT = (
    ('api/params.json', facts_params.structural),
    ('api/counters.json', facts_counters.structural),
    ('api/nl80211.json', facts_nl80211.structural),
    ('api/radiotap.json', facts_radiotap.structural),
)


def structure(facts):
    return {rel: proj(facts[rel]) for rel, proj in _PROJECT}


def digest(facts):
    blob = json.dumps(structure(facts), sort_keys=True, separators=(',', ':'), ensure_ascii=True)
    return hashlib.sha256(blob.encode('ascii')).hexdigest()[:12]


def version(lock):
    if not isinstance(lock, dict) or set(lock) != {'api'} or not isinstance(lock['api'], str) or \
            not re.fullmatch(r'\d+\.\d+', lock['api']):
        raise IdError('%s must be exactly {"api": "MAJOR.MINOR"}' % LOCK)
    return lock['api']


def compute(facts, ver):
    return '%s+%s' % (ver, digest(facts))


ID_FILE = 'api/id.json'


def id_document(api):
    """api/id.json: the same id for the SDK, which carries api/ but not include/."""
    m = re.fullmatch(r'(\d+)\.(\d+)\+([0-9a-f]{12})', api)
    if not m:
        raise IdError('%r is not MAJOR.MINOR+<12 hex>' % api)
    return {'rtw_api': api, 'major': int(m.group(1)), 'minor': int(m.group(2)), 'hash': m.group(3)}


def bump_errors(base, now):
    """Rule C8: BASE and NOW are api/id.json documents (BASE None when the base ref has no manifest yet). A
    structure that changed since the base needs a new MAJOR.MINOR in api/api.lock; the version never goes back.
    A bump with no structural change is allowed (a changed meaning moves no structure; review asks for it)."""
    if base is None:
        return []
    old, new = (base['major'], base['minor']), (now['major'], now['minor'])
    if new < old:
        return ['C8: api/api.lock goes back from %d.%d to %d.%d' % (old + new)]
    if base['hash'] != now['hash'] and new == old:
        return ['C8: the structure of the facts changed since the base (%s -> %s) and api/api.lock is still %d.%d: '
                'bump MINOR for an addition, MAJOR for a removal, a rename or a changed meaning'
                % ((base['hash'], now['hash']) + old)]
    return []


# text an agent reads but a caller's code does not depend on: left out of the catalog's structure (an error code's
# meaning and hint too: a caller branches on the code, never on its text)
CATALOG_TEXT = frozenset(('summary', 'x-signature', 'description', 'title', 'examples', '$comment',
                          'meaning', 'hint'))


def _catalog_structure(v, names=False):
    """V without its text keys. NAMES: V is a schema's properties map, whose keys are property names (structure,
    even one spelled like a text key: OpsList's `summary`), each naming a schema."""
    if isinstance(v, dict):
        return dict((k, _catalog_structure(x, names=k == 'properties' and not names)) for k, x in v.items()
                    if names or k not in CATALOG_TEXT)
    if isinstance(v, list):
        return [_catalog_structure(x) for x in v]
    return v


def catalog_digest(cat):
    """sha256 (12 hex) over the catalog's structure: methods, params, schemas and x- fields, not its text."""
    body = dict((k, v) for k, v in cat.items() if k != 'info')
    blob = json.dumps(_catalog_structure(body), sort_keys=True, separators=(',', ':'), ensure_ascii=True)
    return hashlib.sha256(blob.encode('ascii')).hexdigest()[:12]


def _ver_tuple(v):
    return tuple(int(x) for x in str(v).split('.'))


def catalog_bump_errors(base, now):
    """Rule C8 for api/openrpc.json: a structure changed since BASE (None: the catalog's first landing) needs a
    new info.version; the version never goes back."""
    if base is None:
        return []
    old, new = base['info']['version'], now['info']['version']
    if _ver_tuple(new) < _ver_tuple(old):
        return ['C8: api/openrpc.json info.version goes back from %s to %s' % (old, new)]
    if catalog_digest(base) != catalog_digest(now) and new == old:
        return ['C8: the catalog\'s structure changed since the base (%s -> %s) and info.version is still %s: bump '
                'it (MINOR for an addition, MAJOR for a removal, a rename or a changed meaning)'
                % (catalog_digest(base), catalog_digest(now), old)]
    return []


def header(api):
    # The generated header is driver source (GPL-2.0): REUSE must not read the tag written out below as this
    # file's own license.
    # REUSE-IgnoreStart
    return ('/* SPDX-License-Identifier: GPL-2.0 */\n'
            '/*\n'
            ' * Generated by tools/api-manifest/gen.py from the driver source and\n'
            ' * api/api.lock: do not edit. The API id of the manifest (api/) this module\n'
            ' * is built from; MAJOR.MINOR from api/api.lock, then the start of a sha256\n'
            ' * over the structure of the facts files (not their doc text).\n'
            ' */\n'
            '#ifndef __RTW_API_ID_H__\n'
            '#define __RTW_API_ID_H__\n'
            '\n'
            '#define RTW_API_ID "%s"\n'
            '\n'
            '#endif /* __RTW_API_ID_H__ */\n') % api
    # REUSE-IgnoreEnd
