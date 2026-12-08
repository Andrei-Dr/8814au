# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""errors.py: the capture engine's error is an op error like any other."""
import errno

import pytest

from rtl8814au.errors import CaptureError, Rtl8814auError


def test_capture_error_is_an_op_error_on_the_packet_transport():
    e = CaptureError('permission', 'AF_PACKET needs CAP_NET_RAW', errno=errno.EPERM, hint='run with CAP_NET_RAW')
    assert isinstance(e, Rtl8814auError)
    j = e.to_json()
    assert j['code'] == 'permission' and j['errno_name'] == 'EPERM' and j['hint'] == 'run with CAP_NET_RAW'
    assert j['transport'] == {'kind': 'packet'}
    assert j['retryable'] is False


def test_capture_error_takes_only_catalog_codes():
    with pytest.raises(ValueError):
        CaptureError('ring_full', 'x')


def test_capture_error_keeps_a_given_transport():
    e = CaptureError('unsupported', 'not radiotap', transport={'kind': 'packet', 'arphrd': 1})
    assert e.to_json()['transport'] == {'kind': 'packet', 'arphrd': 1}
