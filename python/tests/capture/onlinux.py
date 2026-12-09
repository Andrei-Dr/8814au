# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Tests that need the Linux kernel: skipped elsewhere, and failed elsewhere when a gate forbids skipping."""
import functools
import os
import sys

LINUX = sys.platform.startswith('linux')


def linux_only(test):
    @functools.wraps(test)
    def run(self):
        if not LINUX:
            if os.environ.get('RTL8814AU_REQUIRE_LINUX') == '1':
                self.fail('this test needs Linux, and RTL8814AU_REQUIRE_LINUX=1 forbids skipping it')
            self.skipTest('needs Linux: the kernel is the oracle')
        return test(self)
    return run
