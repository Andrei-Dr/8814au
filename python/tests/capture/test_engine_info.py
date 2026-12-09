# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""engine_info(): which implementation serves a capture, said in the catalog's CaptureEngine shape.

"Present" and "used" are separate facts: a helper that is installed and switched off by RTL8814AU_FORCE_PY=1
reads present-but-disabled, and every job then reads python.
"""
import os
import sys
import types
import unittest
import warnings

from rtl8814au import _capture
from rtl8814au import _schema
from rtl8814au import manifest
from rtl8814au._capture import _impl, _py
from rtl8814au._capture.frame import Frame, PyFrame

FAST = 'rtl8814au._capture._fast'
PURE = {'c_extension': 'absent', 'c_extension_version': None, 'parser': 'python', 'harvest': 'python',
        'writer': 'python'}


class FakeBase(object):
    __slots__ = ('ts_ns', 'len', 'cap_len', 'data', '_rtap')


def fake_helper(abi=None, jobs=('apply', 'harvest', 'frames', 'FrameBase', 'write_records')):
    mod = types.ModuleType(FAST)
    mod.ABI = _impl.ABI if abi is None else abi
    mod.VERSION = '9.9'
    for name in jobs:
        setattr(mod, name, FakeBase if name == 'FrameBase' else lambda *a: None)
    return mod


class EngineInfo(unittest.TestCase):
    def setUp(self):
        self.env = os.environ.pop('RTL8814AU_FORCE_PY', None)
        self.mod = sys.modules.pop(FAST, None)
        self.attr = _capture.__dict__.pop('_fast', None)
        _impl.forget()

    def tearDown(self):
        os.environ.pop('RTL8814AU_FORCE_PY', None)
        if self.env is not None:
            os.environ['RTL8814AU_FORCE_PY'] = self.env
        sys.modules.pop(FAST, None)
        _capture.__dict__.pop('_fast', None)
        if self.mod is not None:
            sys.modules[FAST] = self.mod
        if self.attr is not None:
            _capture._fast = self.attr
        _impl.forget()

    def install(self, mod):
        sys.modules[FAST] = mod
        _impl.forget()

    def block(self):
        sys.modules[FAST] = None        # makes "from . import _fast" raise ImportError
        _impl.forget()

    def test_without_a_helper_everything_is_python(self):
        self.block()
        self.assertEqual(_capture.engine_info(), PURE)
        self.assertIsNone(_impl.helper())

    def test_the_result_is_the_catalogs_capture_engine(self):
        m = manifest.load()
        shape = m.schemas['CaptureEngine']
        self.block()
        self.assertEqual(_schema.validate(_capture.engine_info(), shape, m.schemas), [])
        self.install(fake_helper())
        self.assertEqual(_schema.validate(_capture.engine_info(), shape, m.schemas), [])
        os.environ['RTL8814AU_FORCE_PY'] = '1'
        self.assertEqual(_schema.validate(_capture.engine_info(), shape, m.schemas), [])

    def test_a_loaded_helper_is_present_and_named_per_job(self):
        self.install(fake_helper())
        self.assertEqual(_capture.engine_info(), {'c_extension': 'present', 'c_extension_version': '9.9',
                                                  'parser': 'c', 'harvest': 'c', 'writer': 'c'})
        self.assertIs(_impl.helper(), sys.modules[FAST])

    def test_a_job_the_helper_lacks_is_python(self):
        self.install(fake_helper(jobs=('harvest', 'frames', 'FrameBase')))
        info = _capture.engine_info()
        self.assertEqual((info['c_extension'], info['parser'], info['harvest'], info['writer']),
                         ('present', 'python', 'c', 'python'))

    def test_a_job_the_helper_has_only_a_part_of_is_python(self):
        for part in (('harvest',), ('frames', 'FrameBase'), ('harvest', 'frames')):
            self.install(fake_helper(jobs=part))
            self.assertEqual(_capture.engine_info()['harvest'], 'python', part)
            self.assertEqual(_impl.frame_maker(), (_py.frames, PyFrame), part)

    # what a capture is handed is what engine_info() names, job by job

    def test_the_frame_maker_is_the_helpers_when_the_helper_does_the_harvest(self):
        mod = fake_helper(jobs=('harvest', 'frames', 'FrameBase'))
        self.install(mod)
        make, cls = _impl.frame_maker()
        self.assertEqual(_capture.engine_info()['harvest'], 'c')
        self.assertIs(make, mod.frames)
        self.assertTrue(issubclass(cls, FakeBase) and issubclass(cls, Frame), cls.__mro__)
        self.assertFalse(issubclass(cls, PyFrame))
        self.assertIs(_impl.frame_maker()[1], cls)             # the class is made once per helper

    def test_the_frame_maker_is_pythons_without_a_helper_and_when_it_is_switched_off(self):
        self.block()
        self.assertEqual(_impl.frame_maker(), (_py.frames, PyFrame))
        self.install(fake_helper())
        os.environ['RTL8814AU_FORCE_PY'] = '1'
        self.assertEqual(_capture.engine_info()['harvest'], 'python')
        self.assertEqual(_impl.frame_maker(), (_py.frames, PyFrame))

    def test_the_record_writer_is_what_the_writer_job_names(self):
        for jobs in (('harvest', 'frames', 'FrameBase'), ()):
            self.install(fake_helper(jobs=jobs))
            self.assertEqual(_capture.engine_info()['writer'], 'python')
            self.assertIs(_impl.record_writer(), _py.write_records)

    def test_force_py_disables_a_present_helper(self):
        self.install(fake_helper())
        os.environ['RTL8814AU_FORCE_PY'] = '1'
        self.assertEqual(_capture.engine_info(), {'c_extension': 'present-but-disabled',
                                                  'c_extension_version': '9.9', 'parser': 'python',
                                                  'harvest': 'python', 'writer': 'python'})
        self.assertIsNone(_impl.helper())

    def test_force_py_is_read_at_every_call_and_only_1_counts(self):
        self.install(fake_helper())
        for value, state in (('1', 'present-but-disabled'), ('0', 'present'), ('', 'present'),
                             ('true', 'present'), ('1', 'present-but-disabled')):
            os.environ['RTL8814AU_FORCE_PY'] = value
            self.assertEqual(_capture.engine_info()['c_extension'], state, value)

    def test_force_py_without_a_helper_stays_absent(self):
        self.block()
        os.environ['RTL8814AU_FORCE_PY'] = '1'
        self.assertEqual(_capture.engine_info(), PURE)

    def test_a_helper_of_another_layout_is_refused_with_a_warning(self):
        self.install(fake_helper(abi=_impl.ABI + 1))
        with warnings.catch_warnings(record=True) as seen:
            warnings.simplefilter('always')
            self.assertEqual(_capture.engine_info(), PURE)
            self.assertIsNone(_impl.helper())
        self.assertEqual(len(seen), 1, [str(w.message) for w in seen])
        self.assertIn('ABI', str(seen[0].message))

    def test_engine_info_opens_nothing_and_imports_nothing_heavy(self):
        self.block()
        before = set(sys.modules)
        _capture.engine_info()
        self.assertEqual(set(sys.modules) - before, set())

    # equivalence(): the check a conformance run makes on the box, "do the helper and pure Python agree"

    def test_without_a_helper_there_is_nothing_to_compare_and_that_passes(self):
        self.block()
        self.assertEqual(_capture.equivalence(), {
            'status': 'absent', 'inputs': 0, 'differences': 0, 'first': None,
            'verdict': 'c_extension absent: nothing to compare'})

    def test_a_helper_that_cannot_be_checked_is_not_vouched_for(self):
        # Until the comparison exists for a job, an installed helper is not called equivalent: also when
        # RTL8814AU_FORCE_PY=1 has switched it off, because the question is about what is installed.
        for force in (None, '1'):
            self.install(fake_helper())
            if force:
                os.environ['RTL8814AU_FORCE_PY'] = force
            result = _capture.equivalence()
            self.assertEqual((result['status'], result['inputs']), ('fail', 0))
            self.assertTrue(result['verdict'].startswith('capture broken: '), result['verdict'])


if __name__ == '__main__':
    unittest.main()
