# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The adapters' packaging contract: an absent library names its extra, the core never imports one, and an
adapter test that can run is never skipped."""
import importlib
import importlib.util
import os
import subprocess
import sys

import ext_frames
import pytest

PY_SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src')


@pytest.mark.parametrize('lib', ['scapy', 'dpkt'])
def test_absent_library_names_the_extra(lib):
    code = ('import sys; sys.path.insert(0, %r); sys.modules[%r] = None\n'
            'try:\n    import rtl8814au.ext.%s\nexcept ImportError as e:\n    print(e)\n' % (PY_SRC, lib, lib))
    out = subprocess.run([sys.executable, '-I', '-c', code], capture_output=True, text=True).stdout
    assert 'rtl8814au[%s]' % lib in out and 'pip install' in out


@pytest.mark.parametrize('lib', ['scapy', 'dpkt'])
def test_the_core_does_not_import_the_library(lib):
    code = ('import sys; sys.path.insert(0, %r)\n'
            'import rtl8814au, rtl8814au.ops, rtl8814au.cli, rtl8814au.pcap\nprint(%r in sys.modules)'
            % (PY_SRC, lib))
    out = subprocess.run([sys.executable, '-I', '-c', code], capture_output=True, text=True).stdout.strip()
    assert out == 'False'


@pytest.mark.parametrize('lib', ['scapy', 'dpkt'])
def test_an_installed_library_is_never_a_skip(lib, monkeypatch):
    installed = importlib.util.find_spec(lib) is not None
    if installed:
        assert ext_frames.library(lib).__name__ == lib      # runs, does not skip
    monkeypatch.setenv('RTL8814AU_REQUIRE_EXT', '1')
    monkeypatch.setitem(sys.modules, lib, None)             # as if it were absent
    with pytest.raises(ImportError):                         # required: a failure, not a skip
        ext_frames.library(lib)


def test_an_absent_library_skips_the_whole_module(monkeypatch):
    # The adapter tests call library() at module level: the skip must be one pytest takes there, not a
    # collection error.
    monkeypatch.delenv('RTL8814AU_REQUIRE_EXT', raising=False)
    with pytest.raises(pytest.skip.Exception) as skipped:
        ext_frames.library('rtl8814au_no_such_library')
    assert skipped.value.allow_module_level
