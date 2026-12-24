# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""api/radiotap.json: the radiotap fields this driver writes on receive and reads on injection.

RX, from rtw_rx_rtap_build() in include/rtw_rx_radiotap.h: each presence bit
the builder sets, in the common presence word or in the per-chain words (the
loop over chains), with the condition it is set under ("always" when none),
and the RTW_RTAP_* bit numbers and limits of that header. A field the builder
never sets (TSFT, for one) is absent from the list: a reader of this file
knows it is never delivered. From fill_radiotap_hdr() in core/rtw_recv.c:
the radiotap flags bits it sets and the condition of each. Where the header
has the vendor namespace bit, "vendor": the namespace the builder writes
behind the radiotap fields (OUI, sub-namespace, the bit of its one field, the
length of that field and of the longest header with it), and from
include/rtw_rx_quality.h the bits of the field's valid mask. null when the
builder writes no vendor namespace.

TX, from rtw_inject_parse_radiotap() in core/rtw_xmit.c: the radiotap fields
it has a case for, and every IEEE80211_RADIOTAP_* flag or known bit the file
tests. A field or bit not listed is skipped by the driver. From every source
file: the calls of skb_complete_wifi_ack(), the per-frame TX status of an
injected frame ([] = the driver reports none).

Fails closed on a presence token that is not an RTW_RTAP_* bit of the header.
"""
import re

import ctext


class FactsError(Exception):
    pass


HDR = 'include/rtw_rx_radiotap.h'
QUAL = 'include/rtw_rx_quality.h'
RECV = 'core/rtw_recv.c'
XMIT = 'core/rtw_xmit.c'


def _when(text, off):
    for ctrl in ctext.enclosing(text, off):
        if ctrl.startswith(('if', 'else if')):
            return ctext.condition(ctrl)
        if ctrl == 'else':
            return 'else'
    return 'always'


def _vendor(root, text, bits):
    """The vendor namespace of the quality values, None when the header has no vendor namespace bit. Fails closed
    on a header that has the bit and not every constant of the namespace."""
    if 'VENDOR_NAMESPACE' not in bits:
        return None
    val = {}
    for name in ('RTW_RX_RTAP_OUI_0', 'RTW_RX_RTAP_OUI_1', 'RTW_RX_RTAP_OUI_2', 'RTW_RX_RTAP_QUAL_SUBNS',
                 'RTW_RX_RTAP_QUAL_FIELD', 'RTW_RX_RTAP_QUAL_LEN', 'RTW_RX_RTAP_QUAL_MAX_LEN'):
        m = re.search(r'^#define\s+%s\s+(0x[0-9a-fA-F]+|\d+)\s*$' % name, text, re.M)
        if not m:
            raise FactsError('%s: a vendor namespace bit and no %s' % (HDR, name))
        val[name] = int(m.group(1), 0)
    qtext = ctext.strip_comments(ctext.read(root, QUAL))
    valid = {}
    for m in re.finditer(r'^#define\s+RTW_RX_QUAL_V_([A-Z_]+)\s+(\d+)\s*$', qtext, re.M):
        valid[m.group(1).lower()] = int(m.group(2))
    if not valid:
        raise FactsError('%s: no RTW_RX_QUAL_V_* bit of the valid mask' % QUAL)
    return {'oui': '%02x:%02x:%02x' % (val['RTW_RX_RTAP_OUI_0'], val['RTW_RX_RTAP_OUI_1'], val['RTW_RX_RTAP_OUI_2']),
            'sub_namespace': val['RTW_RX_RTAP_QUAL_SUBNS'], 'field': val['RTW_RX_RTAP_QUAL_FIELD'],
            'len': val['RTW_RX_RTAP_QUAL_LEN'], 'max_len': val['RTW_RX_RTAP_QUAL_MAX_LEN'],
            'valid_bits': dict(sorted(valid.items(), key=lambda kv: kv[1]))}


def _rx(root):
    text = ctext.strip_comments(ctext.read(root, HDR))
    bits = {}
    for m in re.finditer(r'^#define\s+RTW_RTAP_([A-Z_]+)\s+(\d+)\s*$', text, re.M):
        bits[m.group(1)] = int(m.group(2))
    lim = {}
    for name in ('RTW_RX_RTAP_CHAINS', 'RTW_RX_RTAP_MAX_LEN'):
        m = re.search(r'^#define\s+%s\s+(\d+)\s*$' % name, text, re.M)
        if not m:
            raise FactsError('%s: no %s' % (HDR, name))
        lim[name] = int(m.group(1))
    a, b = ctext.function_span(text, 'rtw_rx_rtap_build')
    body = text[a:b]
    fields = []
    seen = set()
    for m in re.finditer(r'\b(?:u32\s+)?present\s*(\|?=)\s*([^;]*);', body):
        off = a + m.start()
        chain = ctext.enclosing(text, off)
        word = 'per_chain' if any(c.startswith('for') for c in chain) else 'common'
        when = 'always' if m.group(0).startswith('u32') else _when(text, off)
        for t in re.finditer(r'\b\w+\b', m.group(2)):
            tok = t.group(0)
            if tok in ('1u', '1U', '1'):
                continue
            if not tok.startswith('RTW_RTAP_') or tok[len('RTW_RTAP_'):] not in bits:
                raise FactsError('%s: %r in a presence word is not an RTW_RTAP_* bit of the header' % (HDR, tok))
            name = tok[len('RTW_RTAP_'):]
            key = (name, word, when)
            if key in seen:
                continue
            seen.add(key)
            fields.append({'field': name.lower(), 'bit': bits[name], 'word': word, 'when': when})
    rtext = ctext.strip_comments(ctext.read(root, RECV))
    flags = []
    for m in re.finditer(r'\brtap\.flags\s*\|=\s*IEEE80211_RADIOTAP_F_(\w+)\s*;', rtext):
        flags.append({'flag': m.group(1), 'when': _when(rtext, m.start())})
    return {'max_len': lim['RTW_RX_RTAP_MAX_LEN'], 'chains': lim['RTW_RX_RTAP_CHAINS'],
            'bits': {k.lower(): v for k, v in sorted(bits.items(), key=lambda kv: kv[1])},
            'fields': fields, 'flags': flags, 'vendor': _vendor(root, text, bits)}


def _tx(root):
    text = ctext.strip_comments(ctext.read(root, XMIT))
    a, b = ctext.function_span(text, 'rtw_inject_parse_radiotap')
    fields = [m.group(1).lower() for m in re.finditer(r'\bcase\s+IEEE80211_RADIOTAP_(\w+)\s*:', text[a:b])]
    if not fields:
        raise FactsError('%s: rtw_inject_parse_radiotap() has no field case' % XMIT)
    case_names = set(f.upper() for f in fields)
    bits = set()
    for m in re.finditer(r'\bIEEE80211_RADIOTAP_(\w+)', text):
        if m.group(1) not in case_names:
            bits.add(m.group(1))
    return {'fields': fields, 'bits': sorted(bits), 'status_reports': _status_reports(root)}


def _status_reports(root):
    """Every call of skb_complete_wifi_ack() in the source, the kernel's per-frame TX status for a socket that
    asked for one (SO_WIFI_STATUS): file and #if guard of each. [] = this source reports no frame's TX status."""
    out = []
    for rel in ctext.source_files(root):
        raw = ctext.read(root, rel)
        if 'skb_complete_wifi_ack' not in raw:
            continue
        text = ctext.strip_comments(raw)
        guards = None
        for m in re.finditer(r'\bskb_complete_wifi_ack\s*\(', text):
            if guards is None:
                guards = ctext.line_guards(text)
            site = {'file': rel, 'guard': guards[ctext.line_of(text, m.start())]}
            if site not in out:
                out.append(site)
    return out


def generate(root):
    return {'rx': _rx(root), 'tx': _tx(root)}


def structural(facts):
    """All of radiotap.json is structure."""
    return facts
