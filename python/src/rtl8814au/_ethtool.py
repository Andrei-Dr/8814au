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


ETHTOOL_GDRVINFO = 0x00000003
# struct ethtool_drvinfo (linux/ethtool.h): cmd, then the texts, each NUL-padded, then five counts
DRVINFO_TEXTS = (('driver', 32), ('version', 32), ('fw_version', 32), ('bus_info', 32), ('erom_version', 32),
                 ('reserved2', 12))
DRVINFO_SIZE = 4 + sum(n for _, n in DRVINFO_TEXTS) + 5 * 4
DRVINFO_KEYS = ('driver', 'version', 'fw_version', 'bus_info')


def parse_drvinfo(raw):
    """{'driver', 'version', 'fw_version', 'bus_info'} of the bytes of a struct ethtool_drvinfo: each text up to its
    first NUL, '' for a field the driver left empty."""
    out, at = {}, 4
    for name, size in DRVINFO_TEXTS:
        if name in DRVINFO_KEYS:
            out[name] = bytes(raw[at:at + size]).split(b'\0', 1)[0].decode('utf-8', 'replace')
        at += size
    return out


def drvinfo(ifname):
    """IFNAME's ethtool driver information (ETHTOOL_GDRVINFO, what ethtool -i shows) as parse_drvinfo gives it;
    EOPNOTSUPP when the interface has none, ENODEV when it is gone."""
    import array
    import struct

    from pyroute2.ethtool.ioctl import IoctlEthtool, NoSuchDevice, NotSupportedError
    # the request, in memory that stays where it is: the kernel writes its answer over it
    buf = array.array('B', struct.pack('=I', ETHTOOL_GDRVINFO) + b'\0' * (DRVINFO_SIZE - 4))
    e = None
    try:
        e = IoctlEthtool(ifname)
        e.ifreq.gstats = buf.buffer_info()[0]  # the request's data pointer, whatever its type
        e.ioctl()
    except NotSupportedError:
        raise TransportError(errno.EOPNOTSUPP, '%s has no ethtool driver information' % ifname)
    except NoSuchDevice:
        raise TransportError(errno.ENODEV, 'no interface %s' % ifname)
    except OSError as x:
        raise TransportError(x.errno, '%s: %s' % (ifname, x.strerror))
    finally:
        if e is not None:
            e.close()
    return parse_drvinfo(buf.tobytes())
