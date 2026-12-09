/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Andrei (https://github.com/Andrei-Dr) and contributors */
/*
 * The C core of the capture helper as a plain program, for a run under the address and undefined-behavior
 * sanitizers (test_cfast_host.py builds and runs it). It reads inputs from the file named on its command
 * line, one per line as rtl8814au._capture._equiv.line_of() writes them (`base block_bytes start limit rows
 * ring-as-hex`), runs each through the walk the way the helper's harvest() and frames() do, and prints what
 * came out, so the test can hold it against the Python implementation:
 *
 *   H <frames or -1> <reason> <crc32 of the table> | <sentence>
 *   W <frames or -1> <reason> <crc32 over every frame's values and stored bytes> | <sentence>
 *
 * The ring and the table are allocated at exactly their sizes: a read or a write one byte outside either
 * stops the run.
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

int main(int argc, char **argv)
{
	FILE *in;
	char *line = NULL, *hex;
	size_t room = 0, i, n;
	long long base, block_bytes, start, limit, rows;
	int used;
	uint8_t *ring;

	if (argc != 2 || !(in = fopen(argv[1], "r"))) {
		fprintf(stderr, "usage: cfast_host INPUTS\n");
		return 2;
	}
	while (getline(&line, &room, in) > 0) {
		if (line[0] == '#' || line[0] == '\n')
			continue;
		if (sscanf(line, "%lld %lld %lld %lld %lld %n", &base, &block_bytes, &start, &limit, &rows, &used) != 5 ||
		    rows < 0) {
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
		free(ring);
	}
	free(line);
	fclose(in);
	return 0;
}
