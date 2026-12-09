# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""transport_linux.write: one write(2) to a file that exists, its errno as a TransportError, over a temporary root."""
import errno
import os

import pytest

from rtl8814au import transport_linux
from rtl8814au.transport import TransportError

PARAM = 'sys/module/8814au/parameters/rtw_tx_report_poll'


@pytest.fixture
def root(tmp_path):
    (tmp_path / 'sys/module/8814au/parameters').mkdir(parents=True)
    (tmp_path / PARAM).write_text('1\n')
    return tmp_path


def test_write_puts_the_text(root):
    t = transport_linux.LinuxTransport(root=str(root))
    t.write('/' + PARAM, '0')
    assert (root / PARAM).read_text() == '0'


def test_write_never_creates_a_file(root):
    t = transport_linux.LinuxTransport(root=str(root))
    with pytest.raises(TransportError) as e:
        t.write('/sys/module/8814au/parameters/nope', '0')
    assert e.value.errno == errno.ENOENT
    assert not (root / 'sys/module/8814au/parameters/nope').exists()


@pytest.mark.skipif(os.geteuid() == 0, reason='root writes a 0444 file anyway')
def test_a_refused_write_carries_its_errno(root):
    os.chmod(str(root / PARAM), 0o444)
    t = transport_linux.LinuxTransport(root=str(root))
    with pytest.raises(TransportError) as e:
        t.write('/' + PARAM, '0')
    assert e.value.errno == errno.EACCES
    assert (root / PARAM).read_text() == '1\n'
