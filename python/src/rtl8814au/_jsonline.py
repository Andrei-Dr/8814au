# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The depth bound of a JSON line the SDK takes from another process (an MCP client, the relay, the radio host's
endpoint) or as JSON text in an argument. The nesting of arrays and objects is counted on the line's own bytes,
outside its strings, before it is decoded: a line nested deeper than MAX_DEPTH is refused the same way on every
interpreter. The decoder's own limit is not one: 3.11 raises RecursionError at about 990 levels, 3.12 at about
10000, 3.15 at about 65000 on the main thread and 130000 in a worker thread, and below that 3.15 decodes an
unclosed line to its end and answers JSONDecodeError, the error of a line that is simply not JSON."""
import json
import re

# The deepest honest line is the catalog document (13 levels, the answer of manifest.get) inside an answer's
# envelope, about 17; an op's own answer nests at most 7 levels (monitor.exchange, reg.get) plus its envelope.
# 64 leaves that more than three times over and sits more than ten times below the lowest decoder limit (3.11).
MAX_DEPTH = 64

# A JSON string, its escapes included, or an unclosed one to the line's end (a line that is not JSON, which the
# decoder refuses whatever is counted after its quote). The cost is linear in the line for every input, by
# construction: at each byte of a string at most one of the three parts can go on (a byte that is neither quote
# nor backslash, a backslash and the byte after it, the closing quote), so a match never backtracks over what it
# took but for the one step out of a repeat, and with the closing quote optional every match from a quote
# succeeds: no quote starts a failing scan to the end (the closing quote was required, so every escaped quote
# of an unclosed string started one, quadratic), and the matches do not overlap.
_STRING = re.compile(rb'"[^"\\]*(?:\\.[^"\\]*)*"?', re.DOTALL)
_NOT_BRACKETS = bytes(b for b in range(256) if b not in b'[]{}')
_OPEN = frozenset(b'[{')


class TooDeep(ValueError):
    """A line nested deeper than the bound: a ValueError, so every reader that refuses a line that is not JSON
    refuses this one too."""


def deeper_than(raw, limit=MAX_DEPTH):
    """True when RAW (bytes or text) nests arrays and objects deeper than LIMIT outside its strings."""
    if isinstance(raw, str):
        raw = raw.encode('utf-8', 'surrogatepass')
    if raw.count(b'[') + raw.count(b'{') <= limit:     # fewer openings than the bound cannot nest past it
        return False
    depth = 0
    for c in _STRING.sub(b'', raw).translate(None, _NOT_BRACKETS):     # the brackets outside strings, in order
        if c in _OPEN:
            depth += 1
            if depth > limit:
                return True
        elif depth:
            depth -= 1
    return False


def loads(raw, limit=MAX_DEPTH):
    """json.loads of RAW, refused with TooDeep when it nests deeper than LIMIT. RAW is what json.loads takes: text,
    or bytes in UTF-8 (a BOM or not), UTF-16 or UTF-32, decoded as json.loads decodes them, and counted decoded."""
    if isinstance(raw, (bytes, bytearray)):
        raw = raw.decode(json.detect_encoding(raw), 'surrogatepass')
    if deeper_than(raw, limit):
        raise TooDeep('nested deeper than %d arrays and objects' % limit)
    return json.loads(raw)
