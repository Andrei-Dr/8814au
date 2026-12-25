# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""ethtool -S over the ethtool ioctl (pyroute2's IoctlEthtool): the statistics names and values, in order."""
import array
import errno
import struct

from .transport import TransportError

ETHTOOL_GSTRINGS = 0x0000001b
ETHTOOL_GSTATS = 0x0000001d
ETHTOOL_GSSET_INFO = 0x00000037
ETH_SS_STATS = 1
ETH_GSTRING_LEN = 32


def stats(ifname):
    """(names, values) of IFNAME's ethtool statistics; EOPNOTSUPP when it has none, ENODEV when it is gone.

    The three requests (the set's length, its names, its values) go through plain buffers, as drvinfo's does.
    pyroute2's own readers build a ctypes class per call, garbage that only the collector frees, and the capture
    engine reads the statistics at every open and close."""
    from pyroute2.ethtool.ioctl import IoctlEthtool, NoSuchDevice, NotSupportedError
    e = None
    try:
        e = IoctlEthtool(ifname)
        count = parse_sset_info(_request(e, struct.pack('=IIQI', ETHTOOL_GSSET_INFO, 0, 1 << ETH_SS_STATS, 0)))
        if count is None:
            raise NotSupportedError(ifname)
        names = parse_gstrings(_request(e, struct.pack('=III', ETHTOOL_GSTRINGS, ETH_SS_STATS, count)
                                        + bytes(count * ETH_GSTRING_LEN)), count)
        values = parse_gstats(_request(e, struct.pack('=II', ETHTOOL_GSTATS, count) + bytes(count * 8)), count)
    except NotSupportedError:
        raise TransportError(errno.EOPNOTSUPP, '%s has no ethtool statistics' % ifname)
    except NoSuchDevice:
        raise TransportError(errno.ENODEV, 'no interface %s' % ifname)
    except OSError as x:
        raise TransportError(x.errno, '%s: %s' % (ifname, x.strerror))
    finally:
        if e is not None:
            e.close()
    return names, values


def _request(e, request):
    """One SIOCETHTOOL request on E's socket and interface; the kernel writes its answer over REQUEST's bytes, in
    memory that stays where it is while it does."""
    buf = array.array('B', request)
    e.ifreq.gstats = buf.buffer_info()[0]  # the request's data pointer, whatever its type
    e.ioctl()
    return buf.tobytes()


def _same_count(asked, answered):
    # the kernel answers with the length it used, not the one asked for: a set that changed between the requests
    if answered != asked:
        raise TransportError(errno.EIO, 'the ethtool statistics changed length between requests (%d, then %d)'
                             % (asked, answered))


def parse_sset_info(raw):
    """The length of the statistics set from an ETHTOOL_GSSET_INFO answer (struct ethtool_sset_info: cmd, reserved,
    sset_mask, then one length per set the mask kept), or None when the kernel cleared the set's bit: no
    statistics."""
    mask, length = struct.unpack_from('=QI', raw, 8)
    return length if mask & (1 << ETH_SS_STATS) else None


def parse_gstrings(raw, count):
    """The COUNT names of an ETHTOOL_GSTRINGS answer (struct ethtool_gstrings: cmd, string_set, len, then the names
    of ETH_GSTRING_LEN bytes, each NUL-padded or full), one character per byte as pyroute2 reads them."""
    _same_count(count, struct.unpack_from('=I', raw, 8)[0])
    return [raw[at:at + ETH_GSTRING_LEN].split(b'\0', 1)[0].decode('latin-1')
            for at in range(12, 12 + count * ETH_GSTRING_LEN, ETH_GSTRING_LEN)]


def parse_gstats(raw, count):
    """The COUNT values of an ETHTOOL_GSTATS answer (struct ethtool_stats: cmd, n_stats, then the 64-bit values)."""
    _same_count(count, struct.unpack_from('=I', raw, 4)[0])
    return list(struct.unpack_from('=%dQ' % count, raw, 8))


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
