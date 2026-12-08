# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The manifest the SDK carries: the packaged copy, else the checkout's api/."""
import json
import os
import shutil

import pytest

from rtl8814au import manifest

HERE = os.path.dirname(os.path.abspath(__file__))
CHECKOUT_API = os.path.normpath(os.path.join(HERE, '..', '..', 'api'))


def test_loads_the_checkout_manifest():
    m = manifest.load()
    assert os.path.samefile(m.root, CHECKOUT_API)
    assert len(m.methods) == 18
    assert m.methods['iface.set_channel']['x-safety'] == 'reversible'
    with open(os.path.join(CHECKOUT_API, 'id.json')) as f:
        assert m.rtw_api == json.load(f)['rtw_api']


def test_packaged_copy_wins(tmp_path):
    pkg = tmp_path / 'rtl8814au'
    shutil.copytree(CHECKOUT_API, str(pkg / '_api'))
    assert manifest.api_dir(str(pkg)) == str(pkg / '_api')


def test_no_manifest_is_an_error(tmp_path):
    with pytest.raises(manifest.ManifestError):
        manifest.api_dir(str(tmp_path / 'a' / 'b' / 'rtl8814au'))


def test_enum_numbers_and_canonical_names():
    m = manifest.load()
    assert m.value('nl80211_commands', 'NL80211_CMD_SET_INTERFACE') == 6
    assert m.value('nl80211_attrs', 'NL80211_ATTR_MNTR_FLAGS') == 23
    # NEW_BEACON is an alias of START_AP: a number maps back to the first name
    assert m.value('nl80211_commands', 'NL80211_CMD_NEW_BEACON') == m.value('nl80211_commands', 'NL80211_CMD_START_AP')
    assert m.name('nl80211_commands', m.value('nl80211_commands', 'NL80211_CMD_START_AP')) == 'NL80211_CMD_START_AP'
    with pytest.raises(manifest.ManifestError):
        m.value('nl80211_commands', 'NL80211_CMD_NOPE')
    # a real attribute whose name ends in _MAX is a name, not a bound
    assert m.name('nl80211_iface_limit_attrs', 1) == 'NL80211_IFACE_LIMIT_MAX'


def test_facts_are_there():
    m = manifest.load()
    assert m.params['count'] == len(m.params['params'])
    assert m.counters['counters'][0]['name'].startswith('rx_')
    assert 'monitor_flags_read' in m.nl80211
    assert m.radiotap['rx']['max_len'] == 64
