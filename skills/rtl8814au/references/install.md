<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors -->
# Install

Installing the `rtl8814au` package in a virtual environment: the supported forms, and the compiled helper.

Parent skill: rtl8814au

Python 3.11 or newer, in a virtual environment. The only dependency is pyroute2. The SDK runs on the Linux host
of the adapter, next to the driver module (installing the driver itself is the repository's README).

```sh
python3 -m venv ~/.venvs/rtl8814au
~/.venvs/rtl8814au/bin/pip install "git+https://github.com/Andrei-Dr/8814au.git"
```

- Pin a release by its tag: `pip install "git+https://github.com/Andrei-Dr/8814au.git@v<version>"`.
- From a checkout of this repository: `pip install -e .` at its root.
- An install from source always works in pure Python. The optional compiled helper is built only when a C
  compiler is there; without one it is skipped, never an install failure ([capture-engine.md](capture-engine.md)).
- Prebuilt wheels (with the compiled helper for x86_64, aarch64, armv7 and armv6) are attached to GitHub
  Releases: `pip install rtl8814au --find-links https://github.com/Andrei-Dr/8814au/releases/expanded_assets/v<version>`
  picks the wheel for your architecture, else the pure-Python one. This form is verified at the first release.
- PyPI: not yet published; when it is, `pip install rtl8814au`.

On a distribution whose system Python is older than 3.11 (Raspberry Pi OS bullseye ships 3.9), install a newer
Python beside it and make the venv from that one; leave the system Python alone.

Check the install with the first calls of [discovery.md](discovery.md): `python -m rtl8814au driver.identity`
says whether the module is loaded and whether its `rtw_api` matches this SDK; `python -m rtl8814au --version`
prints the package version, its `rtw_api` and its URL ([cli.md](cli.md)).
