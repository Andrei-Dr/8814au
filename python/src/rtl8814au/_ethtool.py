# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""ethtool -S over the ethtool ioctl (pyroute2's IoctlEthtool): the statistics names and values, in order."""
import errno

from .transport import TransportError


def stats(ifname):
    """(names, values) of IFNAME's ethtool statistics; EOPNOTSUPP when it has none, ENODEV when it is gone."""
    from pyroute2.ethtool.ioctl import IoctlEthtool, NoSuchDevice, NotSupportedError
    e = None
    try:
        e = IoctlEthtool(ifname)
        pairs = e.get_statistics()
    except NotSupportedError:
        raise TransportError(errno.EOPNOTSUPP, '%s has no ethtool statistics' % ifname)
    except NoSuchDevice:
        raise TransportError(errno.ENODEV, 'no interface %s' % ifname)
    except OSError as x:
        raise TransportError(x.errno, '%s: %s' % (ifname, x.strerror))
    finally:
        if e is not None:
            e.close()
    return [n for n, _ in pairs], [int(v) for _, v in pairs]
