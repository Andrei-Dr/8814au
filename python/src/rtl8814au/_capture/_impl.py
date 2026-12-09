# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Which implementation serves a capture: the optional C helper (_fast) or pure Python.

The pure-Python path is complete by itself and is what every box without a built helper runs. The helper does
the same jobs faster. This module is the one place that decides between them, and the only place that reads
RTL8814AU_FORCE_PY: the value "1" switches a present helper off, for a whole process or for one test run.
"""
import os
import warnings

# The layouts the helper and the Python side share (the harvest table, the raw radiotap record, the frame
# shape). A helper built for another number is not loaded: a stale binary can never read with an old layout.
ABI = 1

# job name in engine_info() -> the helper function that does it
_JOBS = (('parser', 'apply'), ('harvest', 'harvest'), ('writer', 'write_records'))

_UNSET = object()
_found = _UNSET          # the helper module when one is installed and its layout matches, else None


def forget():
    """Drop what was learned about the helper; the next call looks again (tests, and after an install)."""
    global _found
    _found = _UNSET


def _installed():
    global _found
    if _found is _UNSET:
        try:
            from . import _fast
        except ImportError:
            _found = None
        else:
            if getattr(_fast, 'ABI', None) == ABI:
                _found = _fast
            else:
                _found = None
                warnings.warn('rtl8814au: the C capture helper has ABI %r, this package needs %r; using pure '
                              'Python (reinstall the package to rebuild the helper)'
                              % (getattr(_fast, 'ABI', None), ABI), RuntimeWarning, stacklevel=3)
    return _found


def helper():
    """The helper module to use now, or None for pure Python. Ask once per capture, never per frame."""
    mod = _installed()
    if mod is None or os.environ.get('RTL8814AU_FORCE_PY') == '1':
        return None
    return mod


def frame_maker():
    """(the function that makes a block's frames, the frame class it makes) for a capture that opens now."""
    from . import _py
    from .frame import PyFrame
    return _py.frames, PyFrame


def engine_info():
    """The catalog's CaptureEngine: is the helper there, and which implementation does each job."""
    mod = _installed()
    used = helper()
    info = {
        'c_extension': 'absent' if mod is None else ('present' if used is not None else 'present-but-disabled'),
        'c_extension_version': None if mod is None else str(getattr(mod, 'VERSION', '')),
    }
    for job, function in _JOBS:
        info[job] = 'c' if used is not None and hasattr(used, function) else 'python'
    return info
