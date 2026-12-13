# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The release workflow's promises, read from .github/workflows/release.yml as text (no YAML dependency).

It runs only for a v* tag, builds the sdist and the pure wheel, checks the tag against the package version,
attaches everything to the GitHub Release, and publishes to PyPI through Trusted Publishing: environment
"pypi", an id-token, pypa/gh-action-pypi-publish, and no API token anywhere.
"""
import os
import re

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
WF = os.path.join(ROOT, '.github', 'workflows', 'release.yml')


def text():
    with open(WF, encoding='utf-8') as f:
        return f.read()


def jobs(t):
    """{job name: its text}, for the jobs block's two-space-indented keys."""
    body = t.split('\njobs:\n', 1)[1]
    out, name = {}, None
    for line in body.splitlines():
        m = re.match(r'^  ([a-z0-9-]+):\s*$', line)
        if m:
            name = m.group(1)
            out[name] = ''
        elif name:
            out[name] += line + '\n'
    return out


def test_runs_only_for_version_tags():
    t = text()
    on = t.split('\non:\n', 1)[1].split('\n\n', 1)[0]
    # a version tag only: v1.0.0, v1.0.0rc1; never a work tag that happens to start with v
    assert re.search(r"tags:\s*\[\s*'v\[0-9\]\+\.\[0-9\]\+\.\[0-9\]\+\*'\s*\]", on), on
    assert 'branches' not in on and 'pull_request' not in on and 'schedule' not in on


def test_the_integrator_jobs_exist():
    assert {'sdist', 'wheel-pure', 'release', 'publish'} <= set(jobs(text()))


def test_every_build_job_uploads_a_dist_artifact():
    j = jobs(text())
    for name in ('sdist', 'wheel-pure'):
        assert 'actions/upload-artifact@' in j[name] and 'name: dist-%s' % name in j[name], name


def test_the_pure_wheel_is_built_without_the_c_helper():
    assert "RTL8814AU_BUILD_C: '0'" in jobs(text())['wheel-pure']


def test_the_tag_must_equal_the_package_version():
    sdist = jobs(text())['sdist']
    assert 'v$version' in sdist
    # the version is read where it is written (python/src/rtl8814au/__init__.py), not from pyproject.toml
    assert 'python/src/rtl8814au/__init__.py' in sdist and 'pyproject' not in sdist


def test_the_version_is_written_once():
    with open(os.path.join(ROOT, 'pyproject.toml'), encoding='utf-8') as f:
        py = f.read()
    project = py.split('\n[project]\n', 1)[1].split('\n[', 1)[0]
    assert not re.search(r'^version\s*=', project, re.M), 'pyproject.toml writes a version of its own'
    assert re.search(r'^dynamic\s*=\s*\["version"\]', project, re.M)
    hv = py.split('\n[tool.hatch.version]\n', 1)[1].split('\n[', 1)[0]
    assert re.search(r'^path\s*=\s*"python/src/rtl8814au/__init__.py"', hv, re.M)
    with open(os.path.join(ROOT, 'python', 'src', 'rtl8814au', '__init__.py'), encoding='utf-8') as f:
        assert len(re.findall(r'^__version__ = ', f.read(), re.M)) == 1


def test_release_collects_every_dist_artifact_after_every_build():
    j = jobs(text())
    r = j['release']
    needs = re.search(r'needs:\s*\[([^\]]*)\]', r).group(1)
    builds = [n for n in j if n not in ('release', 'publish', 'check')]
    assert set(x.strip() for x in needs.split(',')) == set(builds), (needs, builds)
    assert 'pattern: dist-*' in r and 'merge-multiple: true' in r
    assert 'contents: write' in r


def test_the_helper_wheels_must_have_the_helper_and_prove_it_where_they_were_built():
    j = jobs(text())
    abi3, armv6 = j['wheels-abi3'], j['wheel-armv6']
    for name in ('wheels-abi3', 'wheel-armv6'):
        assert re.search(r'needs:\s*\[?\s*check', j[name]), name
        assert 'actions/upload-artifact@' in j[name] and 'name: dist-%s' % name in j[name], name
    # a wheel without the helper is an error, never a quiet pure wheel under a helper's job name
    assert 'RTL8814AU_BUILD_C=require' in abi3
    for arch in ('x86_64', 'aarch64', 'armv7l'):
        assert arch in abi3, arch
    # built once with the oldest CPython, tried there and on a newer one; only the limited API inside
    assert re.search(r'CIBW_BUILD:\s*cp311-manylinux_\* cp3\d\d-manylinux_\*', abi3)
    assert 'abi3audit' in abi3 and '--strict' in abi3
    # the installed wheel, not the source tree, runs the engine's comparison and the capture tests
    assert 'equivalence()' in abi3 and "r['status'] == 'pass'" in abi3
    assert 'RTL8814AU_REQUIRE_C=1' in abi3 and '-c /dev/null' in abi3 and 'python/tests/capture' in abi3
    assert 'python/armv6/build.sh' in armv6


def test_the_armv7l_wheel_builds_on_any_arm64_runner_and_one_arch_does_not_cancel_the_other():
    abi3 = jobs(text())['wheels-abi3']
    # an arm64 runner without 32-bit ARM execution answers "exec format error" for the armv7l image (v1.0.1's
    # first run): QEMU's binfmt handler runs it there, before cibuildwheel starts a container
    qemu, cibw = abi3.find('docker/setup-qemu-action@'), abi3.find('pypa/cibuildwheel@')
    assert 0 <= qemu < cibw
    assert re.search(r'platforms:\s*arm\b', abi3[qemu:cibw])
    # one architecture's failure leaves the other's build running, so a re-run repeats only the failed one
    assert re.search(r'strategy:\s*\n\s*fail-fast:\s*false', abi3)


def test_the_armv6_wheel_is_built_for_the_board_and_from_checked_inputs():
    recipe = {}
    for name in ('build.sh', 'rootfs-in.sh', 'python-in.sh', 'wheel-in.sh'):
        with open(os.path.join(ROOT, 'python', 'armv6', name), encoding='utf-8') as f:
            recipe[name] = f.read()
    build, rootfs, python, wheel = (recipe[n] for n in ('build.sh', 'rootfs-in.sh', 'python-in.sh', 'wheel-in.sh'))
    # the board's CPU model wherever target code runs, and the proof that an ARMv7 instruction traps on it
    assert build.count('-e QEMU_CPU=arm1176') == 2 and 'QEMU_CPU=arm1176' in rootfs
    assert 'armv7' in python and '132' in python
    # inputs from the network: the archive key by fingerprint, CPython's source by SHA-256, the image by digest
    assert re.search(r'^KEY_FINGERPRINT=[0-9A-F]{40}$', rootfs, re.M) and '--keyring=' in rootfs
    assert re.search(r'^PYTHON_SHA256=[0-9a-f]{64}$', build, re.M) and 'sha256sum -c' in build
    assert re.search(r'^HELPER=debian:[\w.-]+@sha256:[0-9a-f]{64}$', build, re.M)
    # the wheel: the helper or nothing, the tag said outright, ARMv6 code by its ELF attributes, then run
    assert 'RTL8814AU_BUILD_C=require' in wheel and 'RTL8814AU_WHEEL_PLAT=linux_armv6l' in wheel
    assert 'Tag: cp311-abi3-linux_armv6l' in wheel and 'Tag_CPU_arch' in wheel
    assert 'equivalence()' in wheel and 'RTL8814AU_REQUIRE_C=1' in wheel and '-c /dev/null' in wheel
    assert wheel.index('RTL8814AU_REQUIRE_C=1') < wheel.index('cp "$wheel" /out/')     # nothing leaves untested


def test_the_armv6_build_copies_every_path_the_wheel_forces_in():
    """hatch fails with "Forced include not found" when the build's copy list misses a force-include source."""
    with open(os.path.join(ROOT, 'pyproject.toml'), encoding='utf-8') as f:
        block = f.read().split('[tool.hatch.build.targets.wheel.force-include]', 1)[1].split('\n[', 1)[0]
    sources = re.findall(r'^"([^"]+)"\s*=', block, re.M)
    assert sources, 'no force-include sources found'
    copied = []
    with open(os.path.join(ROOT, 'python', 'armv6', 'wheel-in.sh'), encoding='utf-8') as f:
        for line in f:
            for part in line.split('&&'):
                m = re.match(r'\s*cp -r (.+) /build/src/\s*$', part)
                if m:
                    copied += m.group(1).split()
    for src in sources:
        top = src.split('/')[0]
        assert top in copied, f'wheel-in.sh does not copy {top!r}, which pyproject force-includes as {src!r}'


def test_publish_uses_trusted_publishing_only():
    t = text()
    p = jobs(t)['publish']
    assert re.search(r'environment:\s*\n\s*name: pypi', p) or 'environment: pypi' in p
    assert 'id-token: write' in p
    assert 'pypa/gh-action-pypi-publish@' in p
    assert 'needs: [release]' in p
    for word in ('password', 'PYPI_TOKEN', 'API_TOKEN', 'secrets.'):
        assert word not in t, word


def test_publish_uploads_every_wheel_the_release_has_the_armv6_one_too():
    # PyPI takes linux_armv6l: warehouse a7d49009 (main, 2026-12-08), warehouse/utils/wheel.py:136 lists it in
    # _allowed_platforms, and forklift/legacy.py:1513 checks every tag of an upload against that list
    p = jobs(text())['publish']
    assert 'linux_armv6l' not in p and 'rm ' not in p


def test_every_action_is_pinned_to_a_commit():
    # a tag or branch of an action can move under the release; a commit cannot (the version rides in a comment)
    for line in text().splitlines():
        m = re.search(r'uses:\s*(\S+)', line)
        if m:
            assert re.fullmatch(r'[\w.-]+/[\w.-]+@[0-9a-f]{40}', m.group(1)), line
            assert '#' in line, line


def test_nothing_is_built_or_published_before_the_checks_pass():
    j = jobs(text())
    assert 'check' in j
    check = j['check']
    assert 'make -C tools/api-manifest-test check' in check and 'python/tests' in check
    for name in ('sdist', 'wheel-pure'):
        assert re.search(r'needs:\s*\[?\s*check', j[name]), name


def test_the_checks_run_the_tshark_oracle_and_the_mutants():
    # without tshark the radiotap oracle skips, and the drift rules' mutants prove the rules still bite: the
    # publish path runs both, and a missing tshark fails instead of skipping
    check = jobs(text())['check']
    assert re.search(r'apt-get install[^\n]*\btshark\b', check), check
    assert re.search(r'RTL8814AU_REQUIRE_TSHARK=1[^\n]*python -m pytest[^\n]*python/tests', check), check
    assert 'make -C tools/api-manifest-test mutants' in check, check


def test_the_checks_install_what_the_radiotap_oracle_builds_with():
    # the oracle builds the driver's own header builder (make rtap-vectors) and fails without a compiler: the check
    # job names its toolchain instead of trusting whatever the runner image happens to carry
    check = jobs(text())['check']
    install = re.search(r'apt-get install[^\n]*', check)
    assert install, check
    for tool in ('make', 'gcc', 'libc6-dev', 'tshark'):
        assert re.search(r'(?<![\w-])%s(?![\w-])' % re.escape(tool), install.group(0)), (tool, install.group(0))
