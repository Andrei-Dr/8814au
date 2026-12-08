# SPDX-License-Identifier: MIT
"""rtl8814au: the low-level control API of the rtl8814au Wi-Fi driver.

Every operation goes through one path, call(op, args), which returns an
envelope dict; the CLI (python -m rtl8814au) and the LLM tool export are thin
layers over it. The operations, their arguments and results are the catalog
api/openrpc.json of the driver repository, which this package carries.
"""

__version__ = '1.0.0.dev0'
