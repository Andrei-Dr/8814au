/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors */
/*
 * The per-frame jobs of the capture engine in C99, without Python: the walk over one closed block of a
 * TPACKET_V3 ring. It is the twin of rtl8814au/_capture/_py.py and must refuse what that refuses, with the
 * same reason and the same sentence; the package's equivalence check compares the two.
 *
 * Written from the layouts of the kernel's linux/if_packet.h (struct tpacket_block_desc, struct
 * tpacket3_hdr). It includes no kernel header and reads every field with memcpy, so it also builds as a plain
 * host program on any system for the sanitizer run. Nothing here knows about radiotap beyond the three loads
 * of the shape check.
 */
#ifndef RTL8814AU_CAPTURE_CORE_H
#define RTL8814AU_CAPTURE_CORE_H

#include <stddef.h>
#include <stdint.h>

#define CAP_ABI 1               /* the layouts shared with the Python side: _impl.ABI */
#define CAP_VERSION "1.0"
#define CAP_WORDS 8             /* words of one harvest table row: _py.WORDS */
#define CAP_BLOCK_HDR 48
#define CAP_FRAME_HDR 48

/* why a block is refused: RingCorrupt's reasons, then the two refusals that are about the caller's table */
enum cap_reason {
	CAP_OK = 0,
	CAP_BLOCK_LEN,
	CAP_FIRST_OFFSET,
	CAP_CHAIN,
	CAP_FRAME_HEADER,
	CAP_FRAME_DATA,
	CAP_FRAME_LENGTHS,
	CAP_TABLE,              /* the table is too small or not of 32-bit words: a ValueError */
	CAP_RANGE               /* a frame lies beyond what a 32-bit table word can say: an OverflowError */
};

/* which sentence of the Python twin describes the refusal; n[] holds its numbers in the sentence's order */
enum cap_sentence {
	CAP_S_NONE = 0,
	CAP_S_BLOCK_IN_RING,    /* a block of %d bytes at %d in a ring of %d */
	CAP_S_BLK_LEN,          /* blk_len %d in a block of %d bytes */
	CAP_S_FIRST,            /* first frame at %d, block header %d, blk_len %d */
	CAP_S_COUNT,            /* %d frames in %d bytes */
	CAP_S_FRAME_HEADER,     /* frame %d of %d at %d, blk_len %d */
	CAP_S_FRAME_DATA,       /* frame %d: %d bytes at %d + %d, blk_len %d */
	CAP_S_FRAME_LENGTHS,    /* frame %d: %d bytes stored of %d */
	CAP_S_NEXT,             /* frame %d of %d: next offset %d, the frame takes %d */
	CAP_S_COUNT_IN_BLOCK,   /* %d frames in a block of %d bytes */
	CAP_S_TABLE,            /* the table holds %d words, %d frames need %d */
	CAP_S_RANGE             /* frame %d lies %d bytes into the ring, beyond a 32-bit table word */
};

struct cap_error {
	int reason;             /* enum cap_reason */
	int sentence;           /* enum cap_sentence */
	int frame_ok;           /* cap_next() only: the frame itself was good and *frame is filled; what failed
	                         * is the link to the frame after it */
	int64_t n[5];
};

/* one frame of a block */
struct cap_frame {
	uint64_t data;          /* offset of its stored bytes from the start of the ring */
	uint64_t hdr;           /* offset of its tpacket3_hdr from the start of the ring */
	uint32_t cap;           /* bytes stored */
	uint32_t wire;          /* bytes on the interface */
	uint32_t sec, nsec, status;
	uint32_t shape;         /* it_len when the stored bytes begin with a radiotap header of that length, else 0 */
};

struct cap_walk {
	const uint8_t *ring;
	uint64_t base;          /* where the block starts in the ring */
	uint64_t off;           /* the next frame's header, from the block's start */
	uint32_t used;          /* blk_len */
	uint32_t count;         /* num_pkts */
	uint32_t i;             /* frames handed out so far */
};

/* RingCorrupt's word for a reason ("block_len", ...); "" for a reason that is not one of its */
const char *cap_reason_name(int reason);

/* The sentence of an error, as the Python twin words it. Returns buf. */
char *cap_describe(const struct cap_error *e, char *buf, size_t size);

/*
 * What frames() and write_records() of the Python twin check before they size anything by the block's frame
 * count: the whole block lies inside the ring (harvest()'s first check), and the count is one a block of
 * block_bytes could hold.
 * Returns 0 and the count, or -1 with *e set.
 */
int cap_peek(const uint8_t *ring, uint64_t ring_len, int64_t base, int64_t block_bytes, uint32_t *count,
	     struct cap_error *e);

/* Begin the walk of the block at ring[base:]: harvest()'s checks of the block header. 0, or -1 with *e set. */
int cap_open(struct cap_walk *w, const uint8_t *ring, uint64_t ring_len, int64_t base, int64_t block_bytes,
	     struct cap_error *e);

/*
 * The next frame of the walk: 1 with *f filled, 0 when the block's frames are through, -1 with *e set. Every
 * offset and length is checked against the block before it is used, and the frame count bounds the walk.
 */
int cap_next(struct cap_walk *w, struct cap_frame *f, struct cap_error *e);

/*
 * Fill table (CAP_WORDS words of 32 bits per frame, written with memcpy: it need not be aligned) for the
 * block at ring[base:]. items and itemsize describe the caller's table as Python sees it. Returns the number
 * of frames, or -1 with *e set; like the Python twin, the rows of the frames that were good are written
 * before a later frame is refused.
 */
int64_t cap_harvest(const uint8_t *ring, uint64_t ring_len, int64_t base, int64_t block_bytes, uint8_t *table,
		    uint64_t items, uint64_t itemsize, struct cap_error *e);

/*
 * A block's frames as file records, the twin of _py.write_records(): pcap records (16 bytes of seconds,
 * nanoseconds, bytes stored, bytes of the frame, then the stored bytes) or pcapng enhanced packet blocks of
 * interface 0, in the machine's byte order. The frame bytes are never copied: a record is described by pieces
 * (struct cap_piece, laid out like the struct iovec writev() takes) that point into the ring, and for what a
 * record needs besides (a pcapng block's head, its padding and closing length) into a scratch area of the
 * caller. A pcap record's 16 bytes are the ring's own: bytes 4 to 20 of the frame's tpacket3_hdr.
 */
#define CAP_PCAP 0              /* _py.PCAP */
#define CAP_PCAPNG 1            /* _py.PCAPNG */
#define CAP_PIECES_PER_FRAME 3
#define CAP_SCRATCH_PER_FRAME 36        /* a pcapng head (28), up to 3 bytes of padding, the closing length (4) */

struct cap_piece {
	const void *base;
	size_t len;
};

struct cap_records {
	int kind;               /* CAP_PCAP or CAP_PCAPNG */
	int64_t limit;          /* frames that may still be written */
	int64_t room;           /* bytes that may still be written */
	int over;               /* the limit, the room or the block's end was reached: nothing follows */
	uint64_t frames;        /* laid out so far, and what they are in bytes, cut and malformed frames */
	uint64_t bytes;
	uint64_t cut;
	uint64_t malformed;
	uint64_t no_signal;     /* frames whose radiotap header names no signal field (cap_no_signal()) */
	uint64_t no_signal_ampdu;       /* of them, those that carry an A-MPDU status */
};

/*
 * How a frame stands on signal, read from the presence words of its radiotap header alone (no field is
 * decoded): CAP_NO_SIGNAL_AMPDU when no word of the radiotap namespace names a dBm antenna signal and the first
 * names an A-MPDU status, CAP_NO_SIGNAL_UNKNOWN when neither, CAP_NO_SIGNAL_NONE when one names a signal or the
 * header cannot be judged (not all of it stored, not a radiotap header, a presence chain that leaves the header
 * or runs past 16 words). The twin of _py.no_signal(), which says how the namespaces are followed.
 */
#define CAP_NO_SIGNAL_NONE	0
#define CAP_NO_SIGNAL_AMPDU	1
#define CAP_NO_SIGNAL_UNKNOWN	2
int cap_no_signal(const uint8_t *data, uint32_t cap, uint32_t wire);

/* Begin: at most limit frames and at most room bytes, stopping before the record that would cross it. */
void cap_records_begin(struct cap_records *r, int kind, int64_t limit, int64_t room);

/*
 * Lay out the next records of the walk into pieces[0..max_pieces) and scratch[0..scratch_size): as many whole
 * records as fit in both. Returns the number of pieces (0: nothing is left to write), with their total in
 * *bytes, or -1 with *e set when the walk refuses a frame. The pieces stay valid while the ring and the
 * scratch area do; write them before the next call, which uses the scratch area again.
 */
int cap_records_next(struct cap_walk *w, struct cap_records *r, struct cap_piece *pieces, int max_pieces,
		     uint8_t *scratch, size_t scratch_size, uint64_t *bytes, struct cap_error *e);

/*
 * After a write that took only `sent` bytes of pieces[first..n): step over what was written. Returns the
 * index of the first piece that still has bytes to write (n when all are written); that piece is shortened
 * to its unwritten rest.
 */
int cap_pieces_sent(struct cap_piece *pieces, int first, int n, size_t sent);

/*
 * Radiotap values read where a layout says, and nothing more: the twin of the raw record radiotap.py unpacks.
 * There is no field table and no presence walk here. Which fields a header has and where they lie is worked
 * out by the one rule in radiotap.py, once per header shape, and handed over packed:
 *
 *   2 bytes  slots of the record (little-endian), 2 bytes zero
 *   then per value 4 bytes: its slot, its kind (CAP_U8 ...), its offset from the header's start (16 bits,
 *   little-endian)
 *
 * Values are little-endian, as radiotap is on every machine.
 */
#define CAP_U8 0
#define CAP_S8 1
#define CAP_U16 2
#define CAP_U32 3

/* The slots and the number of values of a packed layout: 0, or -1 for bytes that are not one. */
int cap_layout(const uint8_t *table, uint64_t len, int *slots, int *values);

/*
 * Value i of a layout cap_layout() accepted, read from a header of which avail bytes are there: 0 with *slot
 * and *value, -1 when the entry names no slot or kind (the layout lies), -2 when the value lies beyond avail.
 */
int cap_value(const uint8_t *table, int i, int slots, const uint8_t *header, uint64_t avail, int *slot,
	      int64_t *value);

#endif
