# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The depth bound of every JSON line the SDK takes from another process (_jsonline): counted on the line's own
bytes before it is decoded, so a line nested too deep is refused the same way on every interpreter, whatever
depth its decoder would reach before a RecursionError."""
import json
import sys
import threading
import time

import pytest

from rtl8814au import _jsonline, mcp_relay

LIMIT = _jsonline.MAX_DEPTH


def nested(k):
    return '[' * k + ']' * k


def decodes(text):
    try:
        json.loads(text)
        return True
    except RecursionError:
        return False


def test_the_bound_sits_far_below_what_the_decoder_takes_and_far_above_an_honest_line():
    # the deepest honest line is the catalog document (13 deep) inside an answer's envelope, about 17
    assert 17 * 2 < LIMIT <= 64
    assert mcp_relay.MAX_LINE_DEPTH == LIMIT
    # four times the bound decodes on this interpreter, on the main thread and in a worker thread (3.11 stops at
    # about 990, the lowest of the supported ones): the refusal is the bound's, never the interpreter's
    assert decodes(nested(LIMIT * 4))
    got = []
    t = threading.Thread(target=lambda: got.append(decodes(nested(LIMIT * 4))))
    t.start()
    t.join()
    assert got == [True]


@pytest.mark.parametrize('k,deep', [(1, False), (LIMIT, False), (LIMIT + 1, True), (50000, True), (100000, True)])
def test_the_depth_is_counted_on_the_line_bytes_or_text_closed_or_not(k, deep):
    for text in (nested(k), '[' * k):
        assert _jsonline.deeper_than(text) is deep
        assert _jsonline.deeper_than(text.encode()) is deep


def test_brackets_inside_strings_do_not_count_and_a_string_ends_where_json_says():
    inside = '[' + json.dumps('[' * 500 + '"{' * 100 + '\\') + ']'
    assert not _jsonline.deeper_than(inside) and _jsonline.loads(inside.encode())[0].startswith('[[[')
    # a string ending in an escaped backslash ends at its quote: the brackets after it count
    after = '[' + json.dumps('a\\') + ',' + nested(LIMIT) + ']'
    assert _jsonline.deeper_than(after) and _jsonline.deeper_than(after.encode())
    assert not _jsonline.deeper_than('[' + json.dumps('a\\') + ',' + nested(LIMIT - 1) + ']')


def test_a_line_too_deep_is_a_value_error_and_stray_text_stays_the_decoders_own_error():
    with pytest.raises(_jsonline.TooDeep) as e:
        _jsonline.loads(nested(LIMIT + 1).encode())
    assert isinstance(e.value, ValueError) and str(e.value) == 'nested deeper than %d arrays and objects' % LIMIT
    for stray in (b'stray [[ text', b'\xff\xfe', 'not json'):
        with pytest.raises(ValueError) as e:
            _jsonline.loads(stray)
        assert not isinstance(e.value, _jsonline.TooDeep)
    assert _jsonline.loads(nested(LIMIT).encode()) == json.loads(nested(LIMIT))


DEEP_LINES = [nested(LIMIT + 1).encode(), b'[' * 100000, nested(5000).encode()]


@pytest.mark.parametrize('line', DEEP_LINES, ids=['bound+1', 'open-100000', 'closed-5000'])
def test_the_mcp_server_answers_a_line_nested_too_deep_with_a_parse_error_and_goes_on(line):
    from test_mcp import req, session
    replies, _ = session([line, req(2, 'ping')])
    assert [(r['id'], r.get('error', {}).get('code')) for r in replies] == [(None, -32700), (2, None)]
    assert 'nested deeper than %d' % LIMIT in replies[0]['error']['message']


@pytest.mark.parametrize('line', DEEP_LINES, ids=['bound+1', 'open-100000', 'closed-5000'])
def test_the_radio_host_endpoint_answers_a_line_nested_too_deep_with_a_parse_error_and_goes_on(line):
    from test_mcp_relay import endpoint_lines, req
    code, answers, _ = endpoint_lines([line, req(2, 'hello', {})])
    assert code == 0 and [(a['id'], a.get('error', {}).get('code')) for a in answers] == [(None, -32700), (2, None)]
    assert 'nested deeper than %d' % LIMIT in answers[0]['error']['message']


def test_rtl8814au_do_refuses_args_text_nested_too_deep_in_the_bounds_words():
    from test_mcp import INIT, call, envelope, session
    replies, _ = session([INIT, call('rtl8814au_do', {'op': 'iface.list', 'args': nested(LIMIT + 1)})])
    env = envelope(replies[1])
    assert env['ok'] is False and 'args is not JSON: nested deeper than %d' % LIMIT in env['error']['message']


# The count is linear in the line for every input. Each adversarial family of the string pattern, at 1 MiB and at
# an eighth of the relay's own line limit, comes back within a budget of 0.5 s per MiB: more than ten times what
# its slowest family takes (a million quotes, about 0.04 s per MiB on 3.11, 3.12 and 3.15), and far below the
# quadratic scan of a required closing quote (an unclosed string of escaped quotes: 0.3 s at 10 KB, 27 s at
# 100 KB, about 45 min at 1 MiB).
BUDGET_S_PER_MIB = 0.5
MIB = 1 << 20
OPEN = b'[' * (LIMIT + 6)          # past the shortcut: more openings than the bound


def unclosed_escaped_quotes(n):
    return OPEN + b'"' + b'\\"' * (n // 2)


FAMILIES = {
    'unclosed string of escaped quotes': unclosed_escaped_quotes,
    'closed string of escaped quotes': lambda n: OPEN + b'"' + b'\\"' * (n // 2) + b'"',
    'even backslash run, unclosed': lambda n: OPEN + b'"' + b'\\' * (n - n % 2),
    'odd backslash run, unclosed': lambda n: OPEN + b'"' + b'\\' * (n | 1),
    'even backslash runs between quotes': lambda n: OPEN + (b'"' + b'\\' * 64 + b'"') * (n // 66),
    'odd backslash runs between quotes': lambda n: OPEN + (b'"' + b'\\' * 63 + b'"') * (n // 65),
    'alternating quote and backslash': lambda n: OPEN + b'"\\' * (n // 2),
    'alternating backslash and quote': lambda n: OPEN + b'\\"' * (n // 2),
    'a million quotes': lambda n: OPEN + b'"' * n,
    'openings inside one string': lambda n: b'"' + b'[' * n + b'"',
    'openings inside one unclosed string': lambda n: b'"' + b'[' * n,
    'bracket and quote interleaved': lambda n: b'["' * (n // 2),
    'quote and bracket interleaved': lambda n: b'"[' * (n // 2),
    'brackets, escaped quotes and quotes': lambda n: (b'[\\""' * (n // 4)),
}


@pytest.mark.parametrize('size', [MIB, mcp_relay.MAX_LINE_BYTES // 8], ids=['1MiB', 'limit/8'])
@pytest.mark.parametrize('family', sorted(FAMILIES))
def test_the_count_is_linear_in_the_line_for_every_adversarial_family(family, size):
    line = FAMILIES[family](size)
    assert len(line) >= size // 2
    budget = BUDGET_S_PER_MIB * len(line) / MIB
    for raw in (line, line.decode('latin-1')):
        t0 = time.perf_counter()
        _jsonline.deeper_than(raw)
        took = time.perf_counter() - t0
        assert took < budget, '%s: %.3f s for %d bytes, over %.3f s' % (family, took, len(line), budget)


def test_the_relay_refuses_an_unclosed_string_of_escaped_quotes_in_its_read_at_once(tmp_path):
    # the line the review timed (0.3 s at 10 KB, quadratic): with 100 KB of escaped quotes and over 64 openings
    # before them it is refused as nested too deep at once, never a hang (28 s with the quadratic scan)
    script = tmp_path / 'radio.py'
    script.write_text('import sys\nsys.stdin.readline()\nsys.stdout.buffer.write(%r + b"\\n")\nsys.stdout.flush()\n'
                      'sys.stdin.readline()\n' % unclosed_escaped_quotes(100000))
    caller = mcp_relay.RemoteCaller([sys.executable, str(script)])
    try:
        t0 = time.perf_counter()
        env = caller.call('iface.list', {}, timeout_ms=1000)
        took = time.perf_counter() - t0
    finally:
        caller.close(1)
    assert env['ok'] is False and env['error']['code'] in ('unavailable', 'drift'), env
    assert took < 3.0, took


def reference_deeper(raw, limit):
    """The count as a plain loop over the bytes: outside a string a quote opens one, [ and { go one deeper, ] and }
    one up (never below the line); inside a string a backslash takes the byte after it, a quote closes it. An
    unclosed string runs to the line's end."""
    depth, inside, i, n = 0, False, 0, len(raw)
    while i < n:
        c = raw[i]
        if inside:
            if c == 0x5c:
                i += 1
            elif c == 0x22:
                inside = False
        elif c == 0x22:
            inside = True
        elif c in (0x5b, 0x7b):
            depth += 1
            if depth > limit:
                return True
        elif c in (0x5d, 0x7d) and depth:
            depth -= 1
        i += 1
    return False


def corpus(seed, count):
    """COUNT (line, limit) pairs: valid JSON (nested values with strings full of quotes, backslashes, brackets
    and other text), near-JSON (valid lines with bytes deleted, inserted or swapped) and garbage."""
    import random
    rnd = random.Random(seed)
    words = ['', 'a', '"', '\\', '[', ']', '{', '}', '\\"', '"\\', '\\\\', 'é', '\u2028', '\x00', '\ud800', '[{"']

    def value(d):
        k = rnd.random()
        if d > 0 and k < 0.35:
            return [value(d - 1) for _ in range(rnd.randrange(4))]
        if d > 0 and k < 0.6:
            return dict((''.join(rnd.choice(words) for _ in range(rnd.randrange(3))), value(d - 1))
                        for _ in range(rnd.randrange(3)))
        if k < 0.85:
            return ''.join(rnd.choice(words) for _ in range(rnd.randrange(6)))
        return rnd.choice([0, -1, 2.5, True, None])

    special = b'[]{}"\\ ,:'
    out = []
    for i in range(count):
        kind = i % 3
        line = json.dumps(value(rnd.randrange(12)), ensure_ascii=rnd.random() < 0.5).encode('utf-8', 'surrogatepass')
        if kind == 1:
            b = bytearray(line)
            for _ in range(1 + rnd.randrange(4)):
                at = rnd.randrange(len(b) + 1)
                op = rnd.randrange(3)
                if op == 0 and at < len(b):
                    del b[at]
                elif op == 1:
                    b.insert(at, rnd.choice(special))
                elif at < len(b):
                    b[at] = rnd.choice(special)
            line = bytes(b)
        elif kind == 2:
            line = bytes(rnd.choice(special) if rnd.random() < 0.8 else rnd.randrange(256)
                         for _ in range(rnd.randrange(200)))
        out.append((line, rnd.choice([0, 1, 2, 3, 4, 5, 8])))
    return out


def test_the_count_agrees_with_a_plain_loop_on_valid_near_and_garbage_lines():
    cases = corpus(20261226, 30000)
    deep = 0
    for line, limit in cases:
        want = reference_deeper(line, limit)
        deep += want
        assert _jsonline.deeper_than(line, limit) is want, (line[:120], limit)
    # the corpus tells the two apart where it matters: many lines on each side of their bound
    assert 3000 < deep < len(cases) - 3000, deep


@pytest.mark.parametrize('k', [LIMIT - 1, LIMIT, LIMIT + 1])
@pytest.mark.parametrize('shape', ['arrays', 'objects', 'strings', 'escaped', 'unclosed'])
def test_the_count_agrees_with_a_plain_loop_at_the_bound(k, shape):
    line = {'arrays': '[' * k + ']' * k,
            'objects': '{"a":' * k + '1' + '}' * k,
            'strings': '[' * k + '"[{\\"]"' + ']' * k,
            'escaped': '[' * k + '"\\\\"' + ']' * k,
            'unclosed': '[' * k + '"\\"[[[['}[shape].encode()
    want = reference_deeper(line, LIMIT)
    assert want is (k > LIMIT)
    assert _jsonline.deeper_than(line) is want and _jsonline.deeper_than(line.decode()) is want


# Bytes are taken as json.loads takes them: UTF-8 with a BOM or without, UTF-16 and UTF-32 of either order.
ENCODINGS = ['utf-8', 'utf-8-sig', 'utf-16', 'utf-16-le', 'utf-16-be', 'utf-32', 'utf-32-le', 'utf-32-be']


@pytest.mark.parametrize('encoding', ENCODINGS)
def test_bytes_in_every_encoding_json_takes_are_taken_and_counted_decoded(encoding):
    text = '{"a": ["é ", {"b": "[[[\\"{"}], "\U0001f600": null}'
    raw = text.encode(encoding)
    assert _jsonline.loads(raw) == json.loads(raw) == json.loads(text)
    assert _jsonline.loads(bytearray(raw)) == json.loads(text)
    with pytest.raises(_jsonline.TooDeep):
        _jsonline.loads(nested(LIMIT + 1).encode(encoding))
    assert _jsonline.loads(nested(LIMIT).encode(encoding)) == json.loads(nested(LIMIT))


@pytest.mark.parametrize('encoding', ['utf-16', 'utf-32'])
def test_the_count_of_wide_bytes_is_linear_too(encoding):
    raw = unclosed_escaped_quotes(MIB // 4).decode('ascii').encode(encoding)
    t0 = time.perf_counter()
    with pytest.raises(_jsonline.TooDeep):
        _jsonline.loads(raw)
    took = time.perf_counter() - t0
    assert took < BUDGET_S_PER_MIB * len(raw) / MIB, (encoding, took, len(raw))


@pytest.mark.parametrize('encoding', ['utf-8-sig', 'utf-16', 'utf-32'])
def test_the_exported_tool_input_takes_bytes_as_json_does(encoding):
    from rtl8814au import export, ops
    from rtl8814au.manifest import load
    import fake
    caller = ops.Caller(load(), ops.REGISTRY, fake.FakeTransport())
    env = export.dispatch(export.tool_name('iface.list'), '{}'.encode(encoding), caller)
    assert env['ok'] is True, env


@pytest.mark.parametrize('encoding', ['utf-8-sig', 'utf-16'])
def test_rtl8814au_do_takes_args_bytes_as_json_does(encoding):
    from rtl8814au import meta, ops
    from rtl8814au.manifest import load
    import fake
    env = meta.Meta(ops.Caller(load(), ops.REGISTRY, fake.FakeTransport())).call(
        meta.DO, {'op': 'iface.list', 'args': '{}'.encode(encoding)})
    assert env['ok'] is True, env


@pytest.mark.parametrize('line', ['{"jsonrpc": "2.0", "id": 1, "method": "ping"}'.encode('utf-16'),
                                  '{"jsonrpc": "2.0", "id": 1, "method": "ping"}'.encode('utf-8-sig')],
                         ids=['utf-16', 'utf-8-bom'])
def test_the_mcp_server_and_the_endpoint_still_read_their_lines_as_utf8(line):
    # their lines were UTF-8 before the bound came (a line of another encoding is not JSON there): unchanged
    from test_mcp import req, session
    from test_mcp_relay import endpoint_lines
    replies, _ = session([line, req(2, 'ping')])
    assert [(r['id'], r.get('error', {}).get('code')) for r in replies] == [(None, -32700), (2, None)]
    code, answers, _ = endpoint_lines([line, req(2, 'hello', {})])
    assert [(a['id'], a.get('error', {}).get('code')) for a in answers] == [(None, -32700), (2, None)]
