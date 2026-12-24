# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The loaded module's API (rtw_api MAJOR.MINOR+id), for the cases of ops whose x-requires names a minimum."""
import re

from ..kernel import SYS_MOD


def has_api(ctx, need):
    """True when the module's rtw_api has NEED's MAJOR and at least its MINOR; False without rtw_api."""
    mm = re.match(r'(\d+)\.(\d+)', (ctx.read(SYS_MOD + '/parameters/rtw_api') or '').strip())
    return bool(mm) and int(mm.group(1)) == need[0] and int(mm.group(2)) >= need[1]
