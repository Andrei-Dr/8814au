# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The depth bound of every JSON line the SDK takes from another process (_jsonline): counted on the line's own
bytes before it is decoded, so a line nested too deep is refused the same way on every interpreter, whatever
depth its decoder would reach before a RecursionError."""
import json
import threading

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
