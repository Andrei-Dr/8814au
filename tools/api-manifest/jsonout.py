# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""One deterministic JSON text for every generated file.

Objects keep the order they were built in (the generators sort where order is
not meaning), two-space indent, ASCII only, a trailing newline. A list whose
items are all scalars or short lists of scalars goes on one line per item, so
a diff of a generated file shows one changed entry per changed line.
"""
import json


def _scalar(v):
    return v is None or isinstance(v, (str, int, float, bool))


def _flat(v):
    return _scalar(v) or (isinstance(v, list) and all(_scalar(x) for x in v))


def _enc(v):
    return json.dumps(v, ensure_ascii=True, separators=(', ', ': '))


def _dump(v, ind):
    pad = '  ' * (ind + 1)
    end = '  ' * ind
    if isinstance(v, dict):
        if not v:
            return '{}'
        items = [pad + _enc(str(k)) + ': ' + _dump(x, ind + 1) for k, x in v.items()]
        return '{\n' + ',\n'.join(items) + '\n' + end + '}'
    if isinstance(v, list):
        if not v:
            return '[]'
        if all(_scalar(x) for x in v) and len(_enc(v)) <= 100:
            return _enc(v)
        if all(_flat(x) for x in v):
            return '[\n' + ',\n'.join(pad + _enc(x) for x in v) + '\n' + end + ']'
        return '[\n' + ',\n'.join(pad + _dump(x, ind + 1) for x in v) + '\n' + end + ']'
    if _scalar(v):
        return _enc(v)
    raise TypeError('not JSON: %r' % (v,))


def dumps(v):
    """The text of a generated file."""
    return _dump(v, 0) + '\n'
