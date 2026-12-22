# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""The match rule of monitor.exchange: which received 802.11 frame counts as an answer.

match() takes the rule as the caller wrote it and the 802.11 bytes of a received frame (no radiotap header,
FCS not counted), and answers True or False; it reads the frame's own bytes and nothing else. The rule's
keys (RULE_KEYS) are all optional and ANDed: addr1, addr2 and addr3 as MAC text in the colon form of the
catalog (case-insensitive), type (0 management, 1 control, 2 data) and subtype as the numbers of the frame
control field, seq as the 12-bit sequence number, dialog_token as the byte behind category and action of an
action frame (the Action and Action-No-Ack subtypes of IEEE Std 802.11; a non-action frame carries no
dialog token and never matches one). An empty rule is what an exchange asks for by default: answers
addressed to us, addr1 equal to the addr2 (the TA) of the request they answer. A frame too short to carry a
field never matches that field and never raises; a rule that is not a rule raises invalid_argument naming
the key before any frame is looked at.

The offsets and bits are IEEE Std 802.11's frame layout, the one linux/include/linux/ieee80211.h writes as
IEEE80211_FCTL_*, IEEE80211_STYPE_* and IEEE80211_SEQ_MASK; each number below carries that name.
"""
from .errors import Rtl8814auError

# linux/include/linux/ieee80211.h: struct ieee80211_hdr, the fields a rule reads by position
FC_OFS, SEQ_OFS = 0, 22                                   # the frame control word, the sequence control word
ADDR_OFS, ADDR_LEN = 4, 6                                 # after fc and duration, addr1, addr2, addr3 in order
FCTL_TODS, FCTL_FROMDS = 0x0001, 0x0002                   # linux/include/linux/ieee80211.h IEEE80211_FCTL_*
TYPE_MASK, SUBTYPE_MASK = 0x000C, 0x00F0                  # linux/include/linux/ieee80211.h IEEE80211_FCTL_*
SEQ_MASK = 0x0FFF0                                        # linux/include/linux/ieee80211.h IEEE80211_SEQ_MASK
TYPE_MGMT, TYPE_CTRL = 0, 1                               # linux/include/linux/ieee80211.h IEEE80211_FTYPE_*
SUBTYPE_ACTION, SUBTYPE_ACTION_NO_ACK = 0x0D, 0x0E        # IEEE Std 802.11-2020 Table 9-1: 1101 Action, 1110 Action No Ack
HDR_LEN_3 = 24                                            # fc, duration, three addresses
HDR_LEN_4 = 30                                            # and a fourth address (both ToDS and FromDS set)
# the body of an action frame (IEEE Std 802.11-2020, the Action field format): category, action, then the dialog token
DIALOG_TOKEN_OFS = 2

RULE_KEYS = ('addr1', 'addr2', 'addr3', 'type', 'subtype', 'seq', 'dialog_token')
ADDR_KEYS = {'addr1': 0, 'addr2': 1, 'addr3': 2}          # the rule key -> which address of the frame it names
# the value bounds of the number keys: the width of the field the standard spells them with
NUMBER_BOUNDS = {'type': (TYPE_MGMT, 2), 'subtype': (0, 15), 'seq': (0, 4095), 'dialog_token': (0, 255)}


def _bad(msg):
    return Rtl8814auError('invalid_argument', msg)


def check_mac(text, key):
    """'02:00:00:00:00:01' (either case) as its six bytes; anything else is invalid_argument naming the key."""
    parts = text.split(':') if isinstance(text, str) else None
    if parts is None or len(parts) != ADDR_LEN or any(
            len(p) != 2 or any(c not in '0123456789abcdefABCDEF' for c in p) for p in parts):
        raise _bad('match.%s %r is not a MAC in the 02:00:00:00:00:01 form' % (key, text))
    return bytes.fromhex(''.join(parts))


def check_rule(rule):
    """The caller's RULE, checked and returned as given: a rule that is not an object, an unknown key, a MAC
    that is not the colon form and a number outside its field's width are invalid_argument naming the key."""
    if not isinstance(rule, dict):
        raise _bad('match %r is not an object of the keys it takes (%s)' % (rule, ', '.join(RULE_KEYS)))
    for key in sorted(set(rule) - set(RULE_KEYS)):
        raise _bad('match.%s is not a rule key (the %d keys it takes: %s)'
                   % (key, len(RULE_KEYS), ', '.join(RULE_KEYS)))
    for key in ADDR_KEYS:
        if key in rule:
            check_mac(rule[key], key)
    for key, (lo, hi) in NUMBER_BOUNDS.items():
        if key not in rule:
            continue
        v = rule[key]
        if isinstance(v, bool) or not isinstance(v, int):
            raise _bad('match.%s %r is not an integer' % (key, v))
        if not lo <= v <= hi:
            raise _bad('match.%s %d: %s is %d to %d' % (key, v, key, lo, hi))
    return rule


def _addr(dot11, n):
    """The n-th address of the frame (0 is addr1) as bytes, or None when the frame does not carry it."""
    at = ADDR_OFS + ADDR_LEN * n
    return dot11[at:at + ADDR_LEN] if len(dot11) >= at + ADDR_LEN else None


def _frame_fields(dot11):
    """(fc, seq, body_at) of the frame, or None when it is too short to hold them: every management and data
    frame carries a sequence control and a body behind the addresses at body_at; a control frame carries
    neither (its seq is None)."""
    if len(dot11) < 2:
        return None
    fc = dot11[FC_OFS] | (dot11[FC_OFS + 1] << 8)
    if (fc & TYPE_MASK) >> 2 == TYPE_CTRL:
        return fc, None, 0
    if len(dot11) < HDR_LEN_3:
        return None                                        # too short to hold what its type carries
    seq = ((dot11[SEQ_OFS] | (dot11[SEQ_OFS + 1] << 8)) & SEQ_MASK) >> 4
    hdr = HDR_LEN_4 if fc & FCTL_TODS and fc & FCTL_FROMDS else HDR_LEN_3
    return fc, seq, hdr


def _dialog_token(dot11, fc, body_at):
    """The dialog token byte of an action frame, or None when the frame is not one or is cut before it."""
    if (fc & TYPE_MASK) >> 2 != TYPE_MGMT:
        return None
    if (fc & SUBTYPE_MASK) >> 4 not in (SUBTYPE_ACTION, SUBTYPE_ACTION_NO_ACK):
        return None
    at = body_at + DIALOG_TOKEN_OFS
    return dot11[at] if len(dot11) > at else None


def request_addr2(request):
    """The addr2 (the TA) of the REQUEST's 802.11 bytes, or None when it carries none: the address the empty
    rule collects answers to."""
    return _addr(request, 1) if isinstance(request, (bytes, bytearray)) else None


def match(rule, dot11, request=None):
    """Whether the received 802.11 frame DOT11 (no radiotap header, no FCS) answers RULE. Every key of the
    rule holds at once or it is False. With no keys at all the rule is addr1 == the request's addr2, and
    with no request to take that from it matches nothing. The rule is checked first: an unknown key or an
    out-of-range value is invalid_argument naming it, whatever the frame is."""
    return matches(check_rule(rule), dot11, request)


def matches(rule, dot11, request=None):
    """match() of a RULE check_rule already passed: a window tells every frame it hears apart by the rule its
    call checked once."""
    if not rule:
        ta = request_addr2(request)
        return ta is not None and _addr(dot11, 0) == ta
    fields = _frame_fields(dot11)
    if fields is None:
        return False
    fc, seq, body_at = fields
    for key, n in ADDR_KEYS.items():
        if key in rule and _addr(dot11, n) != check_mac(rule[key], key):
            return False
    if 'type' in rule and (fc & TYPE_MASK) >> 2 != rule['type']:
        return False
    if 'subtype' in rule and (fc & SUBTYPE_MASK) >> 4 != rule['subtype']:
        return False
    if 'seq' in rule and (seq is None or seq != rule['seq']):
        return False
    if 'dialog_token' in rule and _dialog_token(dot11, fc, body_at) != rule['dialog_token']:
        return False
    return True
