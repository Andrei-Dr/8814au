# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The MAC's own receive counts over a capture's window, and the capture's completeness.

While rtw_mac_rx_counters=1 the driver's watchdog folds the MAC's receive counters into ethtool -S totals once a
period: mac_rx_ok_* (frames the MAC received with a good FCS, per PHY type), mac_rx_fifo_drop (frames it dropped
with its receive FIFO full) and mac_rx_reads (the reads so far). A capture reads them at its open and at its close;
the difference is what the MAC received in between, to one watchdog period at each end. completeness is the
frames the capture stored over those: kernel_stored / mac_received, as measured, never clamped and never guessed:
when it cannot be had, the report says why (completeness_unavailable).
"""
import collections

__all__ = ['OK_ROWS', 'FIFO_ROW', 'READS_ROW', 'CODES', 'FIELDS', 'Totals', 'totals', 'unavailable', 'window',
           'fields']

OK_ROWS = ('mac_rx_ok_cck', 'mac_rx_ok_ofdm', 'mac_rx_ok_ht', 'mac_rx_ok_vht')
FIFO_ROW = 'mac_rx_fifo_drop'
READS_ROW = 'mac_rx_reads'

# why there is no figure: the code an agent branches on, and the sentence a person reads
_REASONS = collections.OrderedDict((
    ('no_ethtool', 'no interface of this adapter answers ethtool -S'),
    ('no_rows', 'the module has no mac_rx_* rows in ethtool -S: it is older than the MAC receive counters'),
    ('not_read', 'the driver did not read the MAC receive counters while the capture ran: rtw_mac_rx_counters is 0, '
                 'or the capture ended within one watchdog period'),
    ('went_back', 'the MAC receive totals went back while the capture ran: the adapter was probed again (the module '
                  'was reloaded or the adapter plugged in again)'),
    ('filtered', 'a capture filter kept only part of the frames the MAC counted'),
    ('none_received', 'the MAC counted no frame received intact while the capture ran'),
    ('open', 'the capture has not been counted yet: the MAC counts are read at its close'),
))
CODES = tuple(_REASONS)
FIELDS = ('mac_received', 'mac_fifo_dropped', 'mac_reads', 'completeness', 'completeness_unavailable')

Totals = collections.namedtuple('Totals', 'received fifo_dropped reads')


def totals(names, values):
    """The Totals of an ethtool -S answer (its names and values, in order), or None when one of the rows is not
    there."""
    by = dict(zip(names, values))
    if any(name not in by for name in OK_ROWS + (FIFO_ROW, READS_ROW)):
        return None
    return Totals(sum(by[name] for name in OK_ROWS), by[FIFO_ROW], by[READS_ROW])


# The most of a detail a reason carries (the errors of every interface asked, say): longer is cut, marked cut.
DETAIL_MOST = 200


def cut(text, most=DETAIL_MOST):
    """TEXT cut to MOST characters, marked when cut. Cutting twice gives what cutting once gives."""
    return text if len(text) <= most else text[:most] + '... (cut)'


def unavailable(code, detail=None):
    """{code, reason} for CODE (one of CODES; another is a KeyError), the reason followed by DETAIL when given,
    cut at DETAIL_MOST."""
    reason = _REASONS[code]
    return {'code': code, 'reason': reason if detail is None else '%s (%s)' % (reason, cut(detail))}


def window(before, after):
    """The counts between two reads, each (Totals, None) or (None, {code, reason}): ({received, fifo_dropped,
    reads}, None), or (None, {code, reason}) when there are none: the first read's reason, else the second's, else
    no watchdog read in between (not_read) or a total that went back (went_back)."""
    for read in (before, after):
        if read[0] is None:
            return read
    a, b = before[0], after[0]
    if b.received < a.received or b.fifo_dropped < a.fifo_dropped or b.reads < a.reads:
        return None, unavailable('went_back')
    if b.reads == a.reads:
        return None, unavailable('not_read')
    return {'received': b.received - a.received, 'fifo_dropped': b.fifo_dropped - a.fifo_dropped,
            'reads': b.reads - a.reads}, None


def fields(win, kernel_stored, filter):
    """The report's FIELDS of a window (as window() gives it, or None before the close) for a capture that stored
    KERNEL_STORED frames through FILTER (None: every frame)."""
    counts, why = win if win is not None else (None, unavailable('open'))
    if counts is None:
        return {'mac_received': None, 'mac_fifo_dropped': None, 'mac_reads': None, 'completeness': None,
                'completeness_unavailable': why}
    out = {'mac_received': counts['received'], 'mac_fifo_dropped': counts['fifo_dropped'],
           'mac_reads': counts['reads'], 'completeness': None, 'completeness_unavailable': None}
    if filter is not None:
        out['completeness_unavailable'] = unavailable('filtered')
    elif not counts['received']:
        out['completeness_unavailable'] = unavailable('none_received')
    else:
        out['completeness'] = kernel_stored / counts['received']
    return out
