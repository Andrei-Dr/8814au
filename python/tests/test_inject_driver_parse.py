# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The SDK's TX headers read by the driver's own reader, run when the tests run.

tools/inject-raw-test (in the driver repository this SDK lives in) cuts the injection's field reader, the rate
resolver and the attribute fill out of core/rtw_xmit.c; its "parse" mode walks a header as the kernel's radiotap
iterator does and hands each field to them. Each header here is the one build_tx_header writes for a tx dict, so
what the driver takes from it (protection, the part of the channel, the group id, what it passes over) is checked
against what the dict asked and against what ignored_requests() says the driver will pass over. Nothing of the
driver's code is used by the SDK: its output is.

Outside a checkout (an sdist carries no tools/) these tests skip, unless RTL8814AU_REQUIRE_LINUX=1 says this run is
a gate, where nothing may skip: then they fail. Inside a checkout a build that fails is a failure, never a skip.
"""
import atexit
import os
import shutil
import subprocess
import tempfile
import unittest

import pytest

from rtl8814au import _inject
from rtl8814au.manifest import load

_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
_TOOL = os.path.join(_ROOT, 'tools', 'inject-raw-test')
TX = load().radiotap['tx']
UNICAST = bytes.fromhex('d0000000' '020000000001' '020000000002' '020000000002' '0000')
GROUP = bytes.fromhex('d0000000' 'ffffffffffff' '020000000002' '020000000002' '0000')
_bin = None


def _parser():
    global _bin
    if _bin is not None:
        return _bin
    if not os.path.isfile(os.path.join(_TOOL, 'main.c')):
        if os.environ.get('RTL8814AU_REQUIRE_LINUX') == '1':
            raise AssertionError('RTL8814AU_REQUIRE_LINUX=1 (a gate, where nothing may skip) and no '
                                 'tools/inject-raw-test beside this package: the driver\'s reader cannot run')
        raise unittest.SkipTest('no tools/inject-raw-test beside this package (not a checkout of the driver repository)')
    tmp = tempfile.mkdtemp(prefix='inject-parse-')
    atexit.register(shutil.rmtree, tmp, True)
    out = os.path.join(tmp, 'inject_raw_test')
    run = subprocess.run(['make', '-s', '-C', _TOOL, 'SAN=', 'GEN=' + os.path.join(tmp, 'gen'), 'OUT=' + out, out],
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if run.returncode != 0:
        raise AssertionError('the driver\'s reader did not build (make in %s): %s'
                             % (_TOOL, run.stderr.decode('utf-8', 'replace')[-800:]))
    _bin = out
    return out


def driver(cases):
    """What the driver's reader takes from each (tx, band, width, frame): a dict of its answer line."""
    lines = []
    for tx, band, width, frame in cases:
        h = _inject.build_tx_header(_inject.check_tx(tx, band, width))
        lines.append('%d %d %s' % (width, 5 if band == '5ghz' else 2, (h + frame).hex()))
    run = subprocess.run([_parser(), 'parse'], input=('\n'.join(lines) + '\n').encode(), stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, check=True)
    out = []
    for line in run.stdout.decode().splitlines():
        w = line.split()
        assert w[0] != 'bad', line
        if w[0] == 'refused':
            out.append({'refused': int(w[1])})
            continue
        d = dict(zip(w[0::2], w[1::2]))
        d['ignored'] = [] if d['ignored'] == '-' else d['ignored'].split(',')
        for k in ('sc', 'bw', 'rate', 'group_id', 'partial_aid'):
            d[k] = int(d[k])
        out.append(d)
    assert len(out) == len(cases)
    return out


def sdk_ignored(tx, band, width, frame):
    return [r for r, _ in _inject.ignored_requests(_inject.check_tx(tx, band, width), [frame], width, TX)]


RATES = [({}, '2ghz', 20), ({'rate_kbps': 6000}, '5ghz', 20), ({'mcs': {'index': 3}}, '2ghz', 20),
         ({'vht': {'mcs': 4, 'nss': 2}}, '5ghz', 80)]


@pytest.mark.parametrize('base,band,width', RATES)
def test_protection_is_what_the_driver_takes_and_what_the_sdk_says_it_passes_over(base, band, width):
    cases, want = [], []
    for protect in (None, 'rts', 'cts'):
        for no_ack in (False, True):
            for frame in (UNICAST, GROUP, UNICAST[:9] + b'\x00'):
                tx = dict(base, no_ack=no_ack, **({'protect': protect} if protect else {}))
                cases.append((tx, band, width, frame))
                answered = not no_ack and not frame[4] & 1
                want.append('rts' if protect == 'rts' and answered else
                            'cts' if protect == 'cts' else 'none')
    got = driver(cases)
    plain = driver([(base, band, width, UNICAST)])[0]
    for (tx, _, _, frame), g, w in zip(cases, got, want):
        assert g['vcs'] == w, (tx, frame.hex(), g)
        # the rest of the vector is the one asked without protection: protection changes nothing else
        assert (g['rate'], g['bw'], g['sc']) == (plain['rate'], plain['bw'], plain['sc']), (tx, g)
        assert sorted(g['ignored']) == sorted(sdk_ignored(tx, band, width, frame)), (tx, frame.hex(), g)


def test_ht_halves_are_placed_on_40_mhz_and_passed_over_elsewhere():
    cases = [({'mcs': {'index': 3, 'sideband': s}}, '5ghz', w, UNICAST) for w in (20, 40, 80)
             for s in ('lower', 'upper')]
    got = driver(cases)
    for (tx, band, width, frame), g in zip(cases, got):
        assert sorted(g['ignored']) == sorted(sdk_ignored(tx, band, width, frame)), (tx, width, g)
        assert (g['sc'] != 0) == (width == 40), (tx, width, g)
    assert got[2]['sc'] != got[3]['sc']


def test_vht_parts_are_placed_where_the_sdk_says_and_the_others_are_refused_by_both():
    parts = [(20, 'lower', 40), (20, 'upper', 40), (40, 'lower', 80), (40, 'upper', 80),
             (20, 'll', 80), (20, 'lu', 80), (20, 'ul', 80), (20, 'uu', 80)]
    cases = [({'vht': {'mcs': 2, 'nss': 1, 'bw': bw, 'sideband': s}}, '5ghz', w, UNICAST) for bw, s, w in parts]
    got = driver(cases)
    for (tx, _, w, _), g in zip(cases, got):
        assert 'refused' not in g and g['sc'] != 0 and g['ignored'] == [], (tx, w, g)
    assert got[0]['sc'] != got[1]['sc'] and got[2]['sc'] != got[3]['sc']
    assert len(set(g['sc'] for g in got[4:])) == 4
    # what the SDK refuses (a part the tuning does not have) the driver refuses too: the same bytes on another
    # tuning, written past the SDK's check
    for bw, s, w in parts:
        other = 80 if w == 40 else 40
        h = _inject.build_tx_header(_inject.check_tx({'vht': {'mcs': 2, 'nss': 1, 'bw': bw, 'sideband': s}},
                                                     '5ghz', w))
        with pytest.raises(Exception):
            _inject.check_tx({'vht': {'mcs': 2, 'nss': 1, 'bw': bw, 'sideband': s}}, '5ghz', other)
        run = subprocess.run([_parser(), 'parse'], input=('%d 5 %s\n' % (other, (h + UNICAST).hex())).encode(),
                             stdout=subprocess.PIPE, check=True)
        assert run.stdout.decode().startswith('refused '), (bw, s, w, other, run.stdout)


def test_group_id_and_partial_aid_reach_the_descriptor_within_the_facts_and_are_passed_over_past_them():
    gmax, pmax = TX['limits']['group_id_max'], TX['limits']['partial_aid_max']
    vals = [(0, 0), (1, 2), (gmax, pmax), (gmax + 1, 0), (0, pmax + 1), (255, 65535)]
    cases = [({'vht': {'mcs': 4, 'nss': 2, 'group_id': gid, 'partial_aid': paid}}, '5ghz', 80, UNICAST)
             for gid, paid in vals]
    got = driver(cases)
    for (tx, band, width, frame), g in zip(cases, got):
        gid, paid = tx['vht']['group_id'], tx['vht']['partial_aid']
        within = gid <= gmax and paid <= pmax
        assert (g['group_id'], g['partial_aid']) == ((gid, paid) if within else (0, 0)), (tx, g)
        assert sorted(g['ignored']) == sorted(sdk_ignored(tx, band, width, frame)), (tx, g)


def test_a_header_with_none_of_the_new_fields_reads_as_before():
    # the header of nothing new asked: no protection, no part, no group, nothing passed over
    got = driver([(base, band, width, UNICAST) for base, band, width in RATES])
    for g in got:
        assert (g['vcs'], g['sc'], g['group_id'], g['partial_aid'], g['ignored']) == ('none', 0, 0, 0, []), g
