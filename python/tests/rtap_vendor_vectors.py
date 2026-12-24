# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors
"""Radiotap headers with a vendor namespace, written out byte by byte, for the tests only.

OURS and OURS_WITH_CHAINS are what the driver's builder writes where the user asked for the quality values:
the bytes were taken from include/rtw_rx_radiotap.h run on the build host (inputs: OFDM 54 Mbit/s, FCS
included, 5220 MHz, signal -55 dBm, and the quality values below), then spelled out here with one comment per
field, so that these vectors share no code with the reader. The stranger's blocks are made up.
"""
import struct

B = bytes.fromhex
EXT, NS, VENDOR = 1 << 31, 1 << 29, 1 << 30


def hdr(words, body=b''):
    """A header from its presence words and the bytes after them; it_len is whatever that comes to."""
    prefix = b''.join(struct.pack('<I', w) for w in words)
    return bytes([0, 0]) + struct.pack('<H', 4 + len(prefix) + len(body)) + prefix + body


# the block the driver writes, behind its six-byte namespace header
OUR_HEADER = (B('00e04c')           # OUI of the chip's maker
              + B('14')             # sub-namespace 20
              + B('1000'))          # 16 bytes follow
OUR_BLOCK = (B('331f')              # valid 0x1f33: SNR of paths A and B, EVM of streams 1 and 2, the signal
                                    # field's EVM, both offsets of both estimates
             + B('3c fc 00 00')     # snr: path A 60 (30.0 dB), path B -4 (-2.0 dB), C and D not measured
             + B('ba c0 00 00')     # evm: stream 1 -70 (-35.0 dB), stream 2 -64 (-32.0 dB), 3 and 4 not measured
             + B('ce')              # sig_evm -50 (-25.0 dB)
             + B('fd 05')           # cfo_short: path A -3, path B 5 (steps of 312.5 kHz / 128)
             + B('7f 80')           # cfo_tail: path A 127, path B -128
             + B('00'))             # spare

OURS = (B('00002c00')               # version 0, pad, it_len 44
        + B('2e4800c0')             # presence 0: flags, rate, channel, signal, antenna, RX flags; vendor, more
        + B('01000000')             # presence 1, the vendor's: its field 0
        + B('10')                   # flags: FCS included
        + B('6c')                   # rate 54 Mbit/s
        + B('6414 4001')            # channel 5220 MHz, OFDM and 5 GHz
        + B('c9')                   # signal -55 dBm
        + B('00')                   # antenna 0
        + B('0000')                 # RX flags
        + OUR_HEADER                # at 22 (already even)
        + OUR_BLOCK)                # at 28

OURS_WITH_CHAINS = (B('00003800')   # it_len 56
                    + B('2e4000a0')     # presence 0: flags, rate, channel, signal, RX flags; radiotap namespace next
                    + B('200800a0')     # presence 1: chain 0 signal and antenna; radiotap namespace next
                    + B('200800c0')     # presence 2: chain 1 signal and antenna; a vendor namespace next
                    + B('01000000')     # presence 3, the vendor's: its field 0
                    + B('10')           # flags
                    + B('6c')           # rate
                    + B('6414 4001')    # channel
                    + B('c9')           # signal -55
                    + B('00')           # pad, the next field is aligned to 2 (no antenna: the chains carry them)
                    + B('0000')         # RX flags (at 28)
                    + B('ce 00')        # chain 0: -50 dBm, antenna 0
                    + B('cc 01')        # chain 1: -52 dBm, antenna 1
                    + OUR_HEADER        # at 34
                    + OUR_BLOCK)        # at 40

QUALITY = {'valid': 0x1f33,
           'snr_db': [30.0, -2.0, None, None],
           'evm_db': [-35.0, -32.0, None, None],
           'sig_evm_db': -25.0,
           'cfo_short_khz': [-7.32421875, 12.20703125],
           'cfo_tail_khz': [310.05859375, -312.5]}

OURS_FIELDS = dict(flags=0x10, fcs_included=True, fcs_ok=True, wep=False, frag=False, freq=5220, band='5ghz',
                   modulation='ofdm', rate_kbps=54000, signal_dbm=-55, antenna=0, rx_flags=0)

# a stranger's block: OUI 11:22:33, sub-namespace 7
STRANGER_HEADER = B('112233 07')
STRANGER = hdr([(1 << 1) | VENDOR | EXT, 1],
               B('10')                          # flags at 12
               + B('00')                        # pad to the namespace header
               + STRANGER_HEADER + B('0400')    # at 14: 4 bytes follow
               + B('aabbccdd'))                 # at 20
STRANGER_BLOCK = {'oui': '11:22:33', 'sub_namespace': 7, 'length': 4, 'raw': 'aabbccdd', 'truncated': False}

# the same stranger behind the fields every header of the driver has (flags, channel, RX flags), for a reader
# that insists on them
STRANGER_WITH_FIELDS = hdr([(1 << 1) | (1 << 3) | (1 << 14) | VENDOR | EXT, 1],
                           B('10')                          # flags at 12
                           + B('00')                        # pad
                           + B('6414 4001')                 # channel at 14: 5220 MHz, OFDM and 5 GHz
                           + B('0000')                      # RX flags at 18
                           + STRANGER_HEADER + B('0400')    # at 20: 4 bytes follow
                           + B('aabbccdd'))                 # at 26

# a vendor bit with no presence word of the vendor's behind it: the namespace header and its bytes are there all
# the same (tshark and the kernel's iterator read this the same way)
STRANGER_WITHOUT_WORD = hdr([(1 << 1) | (1 << 3) | (1 << 14) | VENDOR],
                            B('10 00 6414 4001 0000')       # flags, pad, channel, RX flags
                            + STRANGER_HEADER + B('0400')   # at 16: 4 bytes follow
                            + B('aabbccdd'))
