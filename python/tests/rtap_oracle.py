# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The oracle of the radiotap tests: the driver's own header builder, run when the tests run.

tools/rx-parser-test (in the driver repository this SDK lives in) builds every header the driver can emit and
prints each with the values that went in. vectors() compiles and runs that program in a temporary directory, so
nothing is stored and a change of the builder reaches these tests by itself. Nothing of the driver's code is
used by the SDK: its output is.

Outside a checkout (an sdist carries no tools/) the oracle tests skip, unless RTL8814AU_REQUIRE_LINUX=1 says
this run is a gate, where nothing may skip: then they fail. Inside a checkout a build that fails is a failure,
never a skip.

expected() says, from the builder's INPUTS and the meaning the driver documents for them, what the catalog's
Rtap must read for a header. It never looks at the header's bytes.
"""
import atexit
import json
import os
import shutil
import subprocess
import tempfile
import unittest

_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
_TOOL = os.path.join(_ROOT, 'tools', 'rx-parser-test')
LINES = 27840            # rates 0..0x56 x 5 bandwidth states x A-MPDU x 16 chain masks x signal
LAYOUTS = 80             # 4 rate classes x signal x A-MPDU x 0..4 chains

# RX descriptor rate codes: CCK 0..3, OFDM 4..11 (kb/s), HT MCS0..31 from 0x0c, VHT 1..4 SS MCS0..9 from 0x2c
LEGACY_KBPS = (1000, 2000, 5500, 11000, 6000, 9000, 12000, 18000, 24000, 36000, 48000, 54000)
_BW_MHZ = (20, 40, 80, 160)

_cache = None


def vectors():
    """Every header of the builder as (bytes, inputs dict), in the program's order."""
    global _cache
    if _cache is not None:
        return _cache
    if not os.path.isfile(os.path.join(_TOOL, 'rtap_vectors.c')):
        if os.environ.get('RTL8814AU_REQUIRE_LINUX') == '1':
            raise AssertionError('RTL8814AU_REQUIRE_LINUX=1 (a gate, where nothing may skip) and no '
                                 'tools/rx-parser-test beside this package: the radiotap oracle cannot run')
        raise unittest.SkipTest('no tools/rx-parser-test beside this package (not a checkout of the driver repository)')
    tmp = tempfile.mkdtemp(prefix='rtap-oracle-')
    atexit.register(shutil.rmtree, tmp, True)
    run = subprocess.run(['make', '-s', '-C', _TOOL, 'rtap-vectors', 'SAN=', 'RTAP_OUT=' + os.path.join(tmp, 'rtap_vectors')],
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if run.returncode != 0:
        raise AssertionError('the radiotap oracle did not build or run (make rtap-vectors in %s): %s'
                             % (_TOOL, run.stderr.decode('utf-8', 'replace')[-800:]))
    out = []
    for line in run.stdout.splitlines():
        v = json.loads(line)
        out.append((bytes.fromhex(v.pop('hex')), v))
    _cache = out
    return out


def expected(header, v):
    """The catalog's Rtap for a header built from the inputs v."""
    rate, flags = v['rate'], v['flags']
    legacy, ht, vht = rate <= 0x0b, 0x0c <= rate <= 0x2b, 0x2c <= rate <= 0x53
    bw = _BW_MHZ[v['bw']] if v['have_bw'] else None
    chains = [i for i in range(4) if v['chain_mask'] >> i & 1]
    return {
        'it_len': len(header),
        'flags': flags,
        'fcs_included': bool(flags & 0x10),
        'fcs_ok': not flags & 0x40,
        'wep': bool(flags & 0x04),
        'frag': bool(flags & 0x08),
        'freq': v['chan_freq'],
        'band': {0x0080: '2ghz', 0x0100: '5ghz'}[v['chan_band']],
        'modulation': 'cck' if rate <= 0x03 else 'ofdm' if legacy else 'dyn',
        'rate_kbps': LEGACY_KBPS[rate] if legacy else None,
        # the chip reports no guard interval; an HT bandwidth is claimed only for 20 and 40 MHz
        'mcs': {'index': rate - 0x0c, 'bw': bw if bw in (20, 40) else None, 'sgi': None} if ht else None,
        'vht': {'mcs': (rate - 0x2c) % 10, 'nss': (rate - 0x2c) // 10 + 1, 'bw': bw, 'sgi': None} if vht else None,
        'signal_dbm': v['signal'] if v['have_signal'] else None,
        # the common antenna field is there only when no chain reports its own
        'antenna': None if chains else 0,
        'chains': [{'antenna': i, 'signal_dbm': v['chain_signal'][i]} for i in chains] or None,
        'ampdu_ref': v['ampdu_ref'] if v['in_ampdu'] else None,
        'rx_flags': 0,
        # the builder is run without quality values, so no vendor namespace
        'vendor': None,
        'quality': None,
    }
