# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""rtl8814au: the low-level control API of the rtl8814au Wi-Fi driver.

Every operation goes through one path, call(op, args), which returns an
envelope dict; the CLI (python -m rtl8814au) and the LLM tool export are thin
layers over it. The operations, their arguments and results are the catalog
api/openrpc.json of the driver repository, which this package carries.
"""

__version__ = '1.0.0.dev0'
__author__ = 'Andrei'
__url__ = 'https://github.com/Andrei-Dr/8814au'

from . import op_local  # noqa: E402,F401  (registers its ops)
from . import op_driver  # noqa: E402,F401  (registers its ops)
from . import op_iface  # noqa: E402,F401  (registers its ops)
from . import op_counters  # noqa: E402,F401  (registers its ops)
from . import op_write  # noqa: E402,F401  (registers its ops)
from . import op_monitor  # noqa: E402,F401  (registers its ops)
