/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors */
/*
 * The C core of the capture helper as a plain program, for a run under the address and undefined-behavior
 * sanitizers (test_cfast_host.py builds and runs it). It reads inputs from the file named on its command
 * line, one per line as rtl8814au._capture._equiv.line_of() writes them (`base block_bytes start limit rows
 * kind most room ring-as-hex`), runs each through the walk the way the helper's harvest(), frames() and
 * write_records() do, and prints what came out, so the test can hold it against the Python implementation:
 *
 *   H <frames or -1> <reason> <crc32 of the table> | <sentence>
 *   W <frames or -1> <reason> <crc32 over every frame's values and stored bytes> | <sentence>
 *   R <frames> <bytes> <cut> <malformed> <no signal> <no signal, A-MPDU> <crc32 of the records>     or  R -1 <reason> | <sentence>
 *                                                                   or  R ! kind   or   R ! limit
 *
 * A line `A table-as-hex offset avail buffer-as-hex` is a radiotap header instead: its values are read where
 * the layout table says, as the helper's apply() does, and printed in slot order (- for a slot without a
 * value), or `A ! table`, `A ! buffer`, `A ! beyond`.
 *
 * The ring and the table are allocated at exactly their sizes: a read or a write one byte outside either
 * stops the run. The records are laid out in small shares (two frames' worth of pieces and scratch) and
 * "written" to a sink that takes a few bytes at a time, as a write call may: the pieces must come out whole
 * and in order whatever the sink takes.
 */
#define _POSIX_C_SOURCE 200809L
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core.h"

static uint32_t crc32_more(uint32_t crc, const uint8_t *p, size_t n)
{
	size_t i;
	int bit;

	crc = ~crc;
	for (i = 0; i < n; i++) {
		crc ^= p[i];
		for (bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
	}
	return ~crc;
}

static int nibble(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return -1;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

static void one(int64_t base, int64_t block_bytes, int64_t rows, const uint8_t *ring, size_t ring_len)
{
	struct cap_error e;
	struct cap_walk w;
	struct cap_frame f;
	char text[160];
	uint8_t *table, packed[24];
	size_t table_bytes = (size_t)rows * 4 * CAP_WORDS;
	int64_t got;
	uint32_t crc = 0, count;
	int more;

	/* harvest(): the table as the caller hands it over, every byte 0xee */
	table = malloc(table_bytes ? table_bytes : 1);
	if (!table)
		exit(3);
	memset(table, 0xee, table_bytes);
	memset(&e, 0, sizeof(e));
	got = cap_harvest(ring, ring_len, base, block_bytes, table, (uint64_t)rows * CAP_WORDS, 4, &e);
	printf("H %" PRId64 " %s %08" PRIx32 " | %s\n", got, got < 0 ? cap_reason_name(e.reason) : "-",
	       crc32_more(0, table, table_bytes), got < 0 ? cap_describe(&e, text, sizeof(text)) : "");
	free(table);

	/* frames(): the two checks before the walk, then every frame, its stored bytes read */
	memset(&e, 0, sizeof(e));
	if (cap_peek(ring, ring_len, base, block_bytes, &count, &e) < 0 ||
	    cap_open(&w, ring, ring_len, base, block_bytes, &e) < 0) {
		printf("W -1 %s 00000000 | %s\n", cap_reason_name(e.reason), cap_describe(&e, text, sizeof(text)));
		return;
	}
	while ((more = cap_next(&w, &f, &e)) > 0) {
		put32(packed, (uint32_t)f.data);
		put32(packed + 4, (uint32_t)(f.data >> 32));
		put32(packed + 8, f.cap);
		put32(packed + 12, f.wire);
		put32(packed + 16, f.sec);
		put32(packed + 20, f.nsec);
		crc = crc32_more(crc, packed, sizeof(packed));
		crc = crc32_more(crc, ring + f.data, f.cap);
	}
	if (more < 0)
		printf("W -1 %s 00000000 | %s\n", cap_reason_name(e.reason), cap_describe(&e, text, sizeof(text)));
	else
		printf("W %" PRIu32 " - %08" PRIx32 " | \n", w.count, crc);
}

/* what write_records() does, with a sink in the place of writev() that takes 1 to 40 bytes per call */
static void records(int64_t base, int64_t block_bytes, int64_t kind, int64_t most, int64_t room,
		    const uint8_t *ring, size_t ring_len)
{
	struct cap_error e;
	struct cap_walk w;
	struct cap_frame f;
	struct cap_records r;
	struct cap_piece pieces[2 * CAP_PIECES_PER_FRAME + 1];
	uint8_t scratch[2 * CAP_SCRATCH_PER_FRAME + 5];
	char text[160];
	uint64_t bytes, laid = 0;
	uint32_t crc = 0, count, take = 12345;
	int more, n, first;

	if (kind != CAP_PCAP && kind != CAP_PCAPNG) {
		printf("R ! kind\n");
		return;
	}
	if (most < 0) {
		printf("R ! limit\n");
		return;
	}
	memset(&e, 0, sizeof(e));
	if (cap_peek(ring, ring_len, base, block_bytes, &count, &e) < 0 ||
	    cap_open(&w, ring, ring_len, base, block_bytes, &e) < 0)
		more = -1;
	else
		while ((more = cap_next(&w, &f, &e)) > 0)
			;
	if (more < 0) {
		printf("R -1 %s | %s\n", cap_reason_name(e.reason), cap_describe(&e, text, sizeof(text)));
		return;
	}
	cap_open(&w, ring, ring_len, base, block_bytes, &e);
	cap_records_begin(&r, (int)kind, most, room);
	while ((n = cap_records_next(&w, &r, pieces, (int)(sizeof(pieces) / sizeof(pieces[0])), scratch,
				     sizeof(scratch), &bytes, &e)) > 0) {
		laid += bytes;
		for (first = 0; first < n;) {
			size_t left, sent = 0;
			int i = first;

			take = take * 1103515245u + 12345u;
			left = 1 + (take >> 16) % 40;
			while (i < n && left) {         /* the sink reads what it takes, piece by piece */
				size_t part = pieces[i].len;

				if (part > left)
					part = left;
				crc = crc32_more(crc, pieces[i].base, part);
				sent += part;
				left -= part;
				if (part < pieces[i].len)
					break;
				i++;
			}
			first = cap_pieces_sent(pieces, first, n, sent);
		}
	}
	if (n < 0) {
		printf("R -1 %s | %s\n", cap_reason_name(e.reason), cap_describe(&e, text, sizeof(text)));
		return;
	}
	if (laid != r.bytes)
		printf("R the shares add up to %" PRIu64 ", the count says %" PRIu64 "\n", laid, r.bytes);
	else
		printf("R %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %08" PRIx32 "\n",
		       r.frames, r.bytes, r.cut, r.malformed, r.no_signal, r.no_signal_ampdu, crc);
}

static uint8_t *unhex(const char *hex, size_t *n)
{
	size_t i, len = strspn(hex, "0123456789abcdef") / 2;
	uint8_t *out = malloc(len ? len : 1);

	if (!out)
		exit(3);
	for (i = 0; i < len; i++)
		out[i] = (uint8_t)(nibble(hex[2 * i]) << 4 | nibble(hex[2 * i + 1]));
	*n = len;
	return out;
}

/* what apply() does: `A table offset avail buffer` */
static void apply(char *line)
{
	char *table_hex = strtok(line + 2, " \r\n"), *off_text = strtok(NULL, " \r\n");
	char *avail_text = strtok(NULL, " \r\n"), *buf_hex = strtok(NULL, " \r\n");
	size_t table_len, buf_len;
	uint8_t *table, *buf;
	long long off, avail;
	int64_t value, *record = NULL;
	char *seen = NULL;
	int slots = 0, values = 0, i, slot, got = 0;

	if (!table_hex || !off_text || !avail_text) {
		fprintf(stderr, "not a header line\n");
		exit(2);
	}
	if (table_hex[0] == '-')                /* an empty table is written as - */
		table_hex = "";
	table = unhex(table_hex, &table_len);
	buf = unhex(buf_hex ? buf_hex : "", &buf_len);
	off = strtoll(off_text, NULL, 10);
	avail = strtoll(avail_text, NULL, 10);
	if (cap_layout(table, table_len, &slots, &values) < 0) {
		printf("A ! table\n");
	} else if (off < 0 || avail < 0 || (unsigned long long)off > buf_len ||
		   (unsigned long long)avail > buf_len - (size_t)off) {
		printf("A ! buffer\n");
	} else {
		record = malloc(slots ? (size_t)slots * sizeof(*record) : 1);
		seen = calloc(slots ? (size_t)slots : 1, 1);
		if (!record || !seen)
			exit(3);
		for (i = 0; i < values && got == 0; i++) {
			got = cap_value(table, i, slots, buf + off, (uint64_t)avail, &slot, &value);
			if (got == 0) {
				record[slot] = value;
				seen[slot] = 1;
			}
		}
		if (got < 0) {
			printf("A ! %s\n", got == -1 ? "table" : "beyond");
		} else {
			printf("A");
			for (i = 0; i < slots; i++) {
				if (seen[i])
					printf(" %" PRId64, record[i]);
				else
					printf(" -");
			}
			printf("\n");
		}
	}
	free(record);
	free(seen);
	free(table);
	free(buf);
}

int main(int argc, char **argv)
{
	FILE *in;
	char *line = NULL, *hex;
	size_t space = 0, i, n;
	long long base, block_bytes, start, limit, rows, kind, most, room;
	int used;
	uint8_t *ring;

	if (argc != 2 || !(in = fopen(argv[1], "r"))) {
		fprintf(stderr, "usage: cfast_host INPUTS\n");
		return 2;
	}
	while (getline(&line, &space, in) > 0) {
		if (line[0] == '#' || line[0] == '\n')
			continue;
		if (line[0] == 'A') {
			apply(line);
			continue;
		}
		if (sscanf(line, "%lld %lld %lld %lld %lld %lld %lld %lld %n", &base, &block_bytes, &start, &limit, &rows,
			   &kind, &most, &room, &used) != 8 || rows < 0) {
			fprintf(stderr, "not an input line: %.60s\n", line);
			return 2;
		}
		hex = line + used;
		n = strcspn(hex, "\r\n") / 2;
		ring = malloc(n ? n : 1);
		if (!ring)
			return 3;
		for (i = 0; i < n; i++) {
			int hi = nibble(hex[2 * i]), lo = nibble(hex[2 * i + 1]);

			if (hi < 0 || lo < 0) {
				fprintf(stderr, "not hex: %.60s\n", line);
				return 2;
			}
			ring[i] = (uint8_t)(hi << 4 | lo);
		}
		one(base, block_bytes, rows, ring, n);
		records(base, block_bytes, kind, most, room, ring, n);
		free(ring);
	}
	free(line);
	fclose(in);
	return 0;
}
