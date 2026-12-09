# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Tests that need the C helper: skipped where none is built, and failed there when a gate forbids skipping.

    RTL8814AU_REQUIRE_C=1      a test of the helper fails without one instead of skipping (a run that
                               claims the helper was tested sets it)

In a checkout the helper is built in place with `python python/hatch_build.py`.
"""
import os

from rtl8814au._capture import _impl


def helper(test):
    """The installed helper module for this test, whatever RTL8814AU_FORCE_PY says; skips or fails the test
    when there is none."""
    mod = _impl._installed()
    if mod is None:
        if os.environ.get('RTL8814AU_REQUIRE_C') == '1':
            test.fail('this test needs the C helper, and RTL8814AU_REQUIRE_C=1 forbids skipping it '
                      '(build it: python python/hatch_build.py)')
        test.skipTest('needs the C helper (python python/hatch_build.py)')
    return mod
