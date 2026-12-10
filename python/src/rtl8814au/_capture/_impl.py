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

# job name in engine_info() -> what a helper must have to do it. A helper does a job with all of these or
# not at all, and engine_info() and the two functions below that hand out the implementation ask the same
# question (_does), so a capture's report names what served it.
# The parser job is the raw radiotap record of a frame the helper made, so it needs the harvest job's names too.
_JOBS = (('parser', ('apply', 'harvest', 'frames', 'FrameBase')), ('harvest', ('harvest', 'frames', 'FrameBase')),
         ('writer', ('write_records',)))
_NEEDS = dict(_JOBS)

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
        except Exception as error:
            # A helper file is there and this interpreter cannot start it: it was built for another kind of
            # interpreter (a free-threaded CPython finds a helper built for the others and fails in its start
            # with SystemError) or for another machine. The package is complete without it.
            _found = None
            warnings.warn('rtl8814au: the C capture helper beside this package cannot be loaded by this '
                          'interpreter (%s: %s); using pure Python' % (type(error).__name__, error),
                          RuntimeWarning, stacklevel=3)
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


def _does(mod, job):
    """Does the helper mod (or None) do this job of engine_info()?"""
    if mod is None:
        return False
    for name in _NEEDS[job]:
        if not hasattr(mod, name):
            return False
    return True


def frame_maker():
    """(the function that makes a block's frames, the frame class it makes) for a capture that opens now."""
    from . import _py
    from .frame import PyFrame, helper_frame
    mod = helper()
    if _does(mod, 'harvest'):
        return mod.frames, helper_frame(mod.FrameBase, mod.apply if _does(mod, 'parser') else None)
    return _py.frames, PyFrame


def land(out, call, *args):
    """Append call(*args) to the list out, with no instruction of Python between the call and the append.

    For a call whose result cannot be asked for twice: one that makes a descriptor, or a read that clears
    what it read. An interrupt arrives between two instructions of Python. With `x = call()` it can arrive
    after the call has returned and before x is set, and the result is gone for good. Here the call and the
    append run inside one call into the interpreter's own code (list.extend over a map object), so the result
    is in the list before an interrupt can be seen. A call that raises appends nothing."""
    out.extend(map(call, *[(arg,) for arg in args]))


def record_writer():
    """The function that writes a block's frames to a file as records, for a capture that opens now."""
    from . import _py
    mod = helper()
    if _does(mod, 'writer'):
        return mod.write_records
    return _py.write_records


def equivalence(rounds=None):
    """Do the installed C helper and the pure-Python implementation agree on this box?

    What a conformance run prints before it trusts a capture. Both are put through the same inputs (ring
    blocks, sound and damaged, made from a fixed seed: _equiv says how; rounds is how many, 2000 unless
    RTL8814AU_EQUIV_N says otherwise) and must give the same tables, the same frames and the same refusals.
    Returns {status, inputs, differences, first, verdict}: status is absent (no helper is installed: nothing
    to compare, and that passes), pass, or fail; first is the first input that differed, as a line that can
    be run again (_equiv.parse); verdict is the line to print. It never raises, opens no socket and needs no
    privilege. It asks about the helper that is installed, so RTL8814AU_FORCE_PY does not change the answer."""
    mod = _installed()
    if mod is None:
        return {'status': 'absent', 'inputs': 0, 'differences': 0, 'first': None,
                'verdict': 'c_extension absent: nothing to compare'}
    from . import _equiv
    jobs = []
    for job, _ in _JOBS:
        if _does(mod, job):
            jobs.append(job)
    return _equiv.run(mod, jobs, rounds)


def engine_info():
    """The catalog's CaptureEngine: is the helper there, and which implementation does each job."""
    mod = _installed()
    used = helper()
    info = {
        'c_extension': 'absent' if mod is None else ('present' if used is not None else 'present-but-disabled'),
        'c_extension_version': None if mod is None else str(getattr(mod, 'VERSION', '')),
    }
    for job, _ in _JOBS:
        info[job] = 'c' if _does(used, job) else 'python'
    return info
