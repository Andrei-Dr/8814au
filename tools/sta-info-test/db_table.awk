# SPDX-License-Identifier: GPL-2.0
#
# phydm's db_invert_table holds 10^(dB/10) in 1 dB steps: 96 entries, the
# first three rows (24 entries) with three fraction bits. Every entry must be
# one step above the one before it; the vendor table had 1000000 where
# 10000000 belongs, which weighted an RSSI of exactly 70 on one chain 10 dB
# low and broke the order the dB conversion searches by.
#
# usage: awk -f db_table.awk hal/phydm/phydm_math_lib.c
/const u32 db_invert_table\[12\]\[8\] = \{/ { on = 1; next }
on {
	line = $0
	gsub(/\/\*[^*]*\*\//, "", line)
	while (match(line, /[0-9]+/)) {
		v[n++] = substr(line, RSTART, RLENGTH) + 0
		line = substr(line, RSTART + RLENGTH)
	}
	if ($0 ~ /\};/)
		on = 0
}
END {
	if (n != 96) {
		printf "db_invert_table: %d entries found, 96 expected\n", n
		exit 1
	}
	for (i = 0; i < n; i++)
		r[i] = i < 24 ? v[i] / 8 : v[i]
	for (i = 1; i < n; i++) {
		q = r[i] / r[i - 1]
		# 10^(1/10) is 1.2589; the entries with fraction bits are rounded to eighths
		lo = i < 24 ? 1.15 : 1.25
		hi = i < 24 ? 1.40 : 1.27
		if (q < lo || q > hi) {
			printf "db_invert_table: entry %d (%d) is not 1 dB above entry %d (%d)\n", i, v[i], i - 1, v[i - 1]
			bad = 1
		}
	}
	exit bad
}
