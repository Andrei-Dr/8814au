# rtl8814au: Python control API for the rtl8814au driver

A low-level client for this driver: nl80211, ethtool, sysfs and monitor
calls from Python, with no `iw`, `ethtool` or `ip` subprocess. Every call
goes through `rtl8814au.call(op, args)` and returns a JSON envelope; the
operations are the catalog `api/openrpc.json` of this repository.

Install from the repository URL, or editable from a checkout. The package is
built from the repository root and carries the driver's `api/` manifest as
`rtl8814au/_api`; nothing of the driver itself goes into a wheel or an sdist.

    pip install "git+https://github.com/Andrei-Dr/8814au.git"
    pip install -e .

Requires Linux, Python 3.11 or newer and pyroute2 0.9. License: MIT (this package and the api/ manifest); the driver keeps GPL-2.0.
