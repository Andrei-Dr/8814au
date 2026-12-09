# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Build the optional C helper of the capture engine (rtl8814au/_capture/_fast.abi3.so).

The package is complete without the helper: it only makes a capture cheaper. So a build never fails for want
of it. As the wheel build hook (registered in the root pyproject.toml):

    RTL8814AU_BUILD_C unset     try to compile; without a compiler or Python.h, or on a compile error, say so
                                in one line and build the pure-Python wheel
    RTL8814AU_BUILD_C=0         do not try: the pure-Python wheel
    RTL8814AU_BUILD_C=require   a wheel without the helper is an error (the release's wheel jobs)
    RTL8814AU_WHEEL_PLAT=TAG    the wheel's platform tag, for a build whose host reports another machine than
                                the one the code is for (default: this interpreter's platform)

A wheel with the helper is tagged cp311-abi3-<platform>: the helper uses CPython's limited API of 3.11, so
one binary serves 3.11 and every later version. An editable install gets the helper compiled into the source
tree, where the package is imported from. CC, CPPFLAGS, CFLAGS and LDFLAGS are honored.

As a script, for a checkout that is used in place (the tests, a development tree):

    python python/hatch_build.py            compile into python/src/rtl8814au/_capture/
    python python/hatch_build.py DIR        compile into DIR

Standard library only.
"""
import os
import shlex
import shutil
import subprocess
import sys
import sysconfig
import tempfile

try:
    from hatchling.builders.hooks.plugin.interface import BuildHookInterface
except ImportError:                     # run as a script: no build backend is needed for that
    BuildHookInterface = object

HERE = os.path.dirname(os.path.abspath(__file__))
PACKAGE = os.path.join(HERE, 'src', 'rtl8814au', '_capture')
SOURCES = ('module.c', 'core.c')
HEADERS = ('core.h',)
NAME = '_fast.abi3.so'
IN_WHEEL = 'rtl8814au/_capture/' + NAME
PYTHON_TAG, ABI_TAG = 'cp311', 'abi3'   # Py_LIMITED_API 0x030B0000 in module.c


class NoHelper(Exception):
    """Why this build has no helper, in words for the one line that says so."""


def unfit():
    """Why this interpreter cannot have the helper at all, or None."""
    if sys.implementation.name != 'cpython':
        return 'the helper is for CPython, this is %s' % sys.implementation.name
    if sys.version_info < (3, 11):
        return 'the helper needs CPython 3.11 or later'
    if sysconfig.get_config_var('Py_GIL_DISABLED'):
        return 'a free-threaded CPython does not load limited-API extensions'
    if os.name != 'posix':
        return 'the helper is built on POSIX systems only'
    return None


def platform_tag():
    """The wheel's platform tag: RTL8814AU_WHEEL_PLAT, else this interpreter's platform as a tag."""
    forced = os.environ.get('RTL8814AU_WHEEL_PLAT')
    if forced:
        return forced
    plat = sysconfig.get_platform().replace('-', '_').replace('.', '_')
    if sys.maxsize <= 2 ** 32:          # a 32-bit interpreter on a 64-bit kernel
        plat = {'linux_x86_64': 'linux_i686', 'linux_aarch64': 'linux_armv7l'}.get(plat, plat)
    return plat


def compile_helper(out_dir):
    """Compile the helper into out_dir and return the path of the file. Raises NoHelper when it cannot be
    built here."""
    reason = unfit()
    if reason:
        raise NoHelper(reason)
    include = sysconfig.get_paths()['include']
    if not os.path.exists(os.path.join(include, 'Python.h')):
        raise NoHelper('no Python.h in %s (the Python development headers are not installed)' % include)
    cc = shlex.split(os.environ.get('CC', '')) or ['cc']
    if shutil.which(cc[0]) is None:
        raise NoHelper('no C compiler (%s) on this system' % cc[0])
    src = os.path.join(PACKAGE, '_cfast')
    missing = [name for name in SOURCES + HEADERS if not os.path.exists(os.path.join(src, name))]
    if missing:
        raise NoHelper('the helper\'s sources are not in this tree (%s)' % ', '.join(missing))
    cmd = cc + ['-O2', '-fPIC', '-fvisibility=hidden', '-Wall', '-Wextra', '-I' + include]
    platinclude = sysconfig.get_paths().get('platinclude')
    if platinclude and platinclude != include:
        cmd.append('-I' + platinclude)
    cmd += shlex.split(os.environ.get('CPPFLAGS', '')) + shlex.split(os.environ.get('CFLAGS', ''))
    env = dict(os.environ)
    if sys.platform == 'darwin':
        # no libpython is linked: the interpreter that loads the helper provides the symbols
        cmd += ['-bundle', '-undefined', 'dynamic_lookup']
        target = sysconfig.get_config_var('MACOSX_DEPLOYMENT_TARGET')
        if target:
            env.setdefault('MACOSX_DEPLOYMENT_TARGET', str(target))
    else:
        cmd.append('-shared')
    cmd += shlex.split(os.environ.get('LDFLAGS', ''))
    sources = [os.path.join(src, name) for name in SOURCES]
    os.makedirs(out_dir, exist_ok=True)
    # compiled beside its final name and moved there whole: an import never sees half a file
    fd, scratch = tempfile.mkstemp(prefix='_fast-', suffix='.tmp', dir=out_dir)
    os.close(fd)
    try:
        done = subprocess.run(cmd + ['-o', scratch] + sources, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              env=env)
        if done.returncode != 0:
            said = done.stdout.decode('utf-8', 'replace').strip().splitlines()
            raise NoHelper('the compiler failed (rc %d)%s' % (done.returncode, ': ' + said[-1] if said else ''))
        os.chmod(scratch, 0o755)
        path = os.path.join(out_dir, NAME)
        os.replace(scratch, path)
    finally:
        if os.path.exists(scratch):
            os.unlink(scratch)
    return path


class CustomBuildHook(BuildHookInterface):
    PLUGIN_NAME = 'custom'

    def initialize(self, version, build_data):
        self._scratch = None
        if self.target_name != 'wheel':
            return
        mode = os.environ.get('RTL8814AU_BUILD_C', '')
        if mode == '0':
            return
        try:
            if version == 'editable':
                # the package is imported from the source tree: that is where the helper goes
                compile_helper(PACKAGE)
                return
            self._scratch = tempfile.mkdtemp(prefix='rtl8814au-fast-')
            built = compile_helper(self._scratch)
        except NoHelper as reason:
            if mode == 'require':
                raise RuntimeError('rtl8814au: RTL8814AU_BUILD_C=require, and the C capture helper cannot be '
                                   'built: %s' % reason) from None
            self.app.display_warning('rtl8814au: building without the C capture helper (%s); the package is '
                                     'complete without it' % reason)
            return
        build_data.setdefault('force_include', {})[built] = IN_WHEEL
        build_data['pure_python'] = False
        build_data['tag'] = '%s-%s-%s' % (PYTHON_TAG, ABI_TAG, platform_tag())

    def finalize(self, version, build_data, artifact_path):
        if getattr(self, '_scratch', None):
            shutil.rmtree(self._scratch, ignore_errors=True)
            self._scratch = None


def main(argv):
    out_dir = argv[1] if len(argv) > 1 else PACKAGE
    try:
        path = compile_helper(out_dir)
    except NoHelper as reason:
        print('rtl8814au: no C capture helper: %s' % reason, file=sys.stderr)
        return 1
    print(path)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
