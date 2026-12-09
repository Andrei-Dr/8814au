#!/usr/bin/perl
# SPDX-License-Identifier: GPL-2.0
#
# Print every call of a formatting function in the given files that passes
# an SSID buffer to a plain "%s": "file:line: argument".
#
# An SSID buffer holds up to 32 bytes and no terminator of its own:
# NDIS_802_11_SSID.Ssid is u8 Ssid[32] with its length in SsidLength (the
# Ssid and mesh_id of a WLAN_BSSID_EX), struct group_id_info.ssid is
# u8 ssid[WLAN_SSID_MAXLEN], struct iw_scan_req.essid is
# __u8 essid[IW_ESSID_MAX_SIZE] with its length in essid_len, and cfg80211
# hands the driver SSIDs and mesh IDs as bytes with a length (struct
# cfg80211_ssid.ssid, cfg80211_ap_settings.ssid, mesh_setup.mesh_id). An SSID
# of 32 bytes fills the buffer, and "%s" reads on into the fields behind it
# (a kernel pointer, for one of them) and prints or returns them. Such a
# buffer is printed by its length, "%.*s" with (int)<length>, <buffer>.
#
# An argument is an SSID buffer when, casts and spaces dropped, it ends in a
# member named Ssid, ssid, essid or mesh_id. A formatting call is a
# call of a function or macro whose name holds "print", "PRINT", "INFO",
# "WARN", "ERR", "DBG" or "dump" or is sprintf, snprintf or scnprintf; its
# format is the first argument that is a string literal or a macro whose name
# ends in FMT, with the literals and macros joined to it. In the format a
# macro whose name ends in FMT stands for the one argument at its place,
# its *_ARG(...) macro; "*" in a width or precision takes an argument.
#
# Comments and "#if 0" regions are dropped. A call the audit cannot pair
# (more conversions than arguments) is printed too, as "cannot pair", so that
# a call it does not understand fails rather than passes.
use strict;
use warnings;

my $bad = 0;

sub split_args {
	my ($s) = @_;
	my @a;
	my ($depth, $cur, $instr, $chr) = (0, '', 0, 0);
	for (my $i = 0; $i < length $s; $i++) {
		my $c = substr $s, $i, 1;
		if ($instr || $chr) {
			$cur .= $c;
			if ($c eq '\\') { $cur .= substr $s, ++$i, 1; next; }
			$instr = 0 if $instr && $c eq '"';
			$chr = 0 if $chr && $c eq "'";
			next;
		}
		if ($c eq '"') { $instr = 1; $cur .= $c; next; }
		if ($c eq "'") { $chr = 1; $cur .= $c; next; }
		if ($c =~ /[\(\[\{]/) { $depth++; }
		if ($c =~ /[\)\]\}]/) { $depth--; }
		if ($c eq ',' && $depth == 0) { push @a, $cur; $cur = ''; next; }
		$cur .= $c;
	}
	push @a, $cur;
	s/^\s+|\s+$//g for @a;
	return @a;
}

# the conversions of a format: a list of 's' (plain %s), 'x' (any other
# conversion, or a *_FMT macro) and '*' (an argument a width or precision takes)
sub conversions {
	my ($fmt) = @_;
	my @c;
	while ($fmt =~ /"((?:[^"\\]|\\.)*)"|\b([A-Za-z_]\w*FMT)\b/g) {
		if (defined $2) { push @c, "m"; next; }
		my $lit = $1;
		while ($lit =~ /%(%|[-+ #0]*(\*|\d+)?(?:\.(\*|\d*))?(?:hh|h|ll|l|L|z|j|t)?([a-zA-Z]))/g) {
			next if $1 eq '%';
			push @c, '*' if defined $2 && $2 eq '*';
			push @c, '*' if defined $3 && $3 eq '*';
			push @c, ($4 eq 's' && !defined $3) ? 's' : 'x';
		}
	}
	return @c;
}

for my $file (@ARGV) {
	open my $fh, '<', $file or die "ssid-print-audit: $file: $!\n";
	my @lines = <$fh>;
	close $fh;
	# drop "#if 0" regions, keeping the line count
	my ($skip, $nest) = (0, 0);
	for (@lines) {
		if ($skip) {
			$nest++ if /^\s*#\s*if/;
			if (/^\s*#\s*endif/) { if ($nest) { $nest--; } else { $skip = 0; } }
			elsif (!$nest && /^\s*#\s*(else|elif)/) { $skip = 0; }
			$_ = "\n";
			next;
		}
		if (/^\s*#\s*if\s+0\b/) { $skip = 1; $nest = 0; $_ = "\n"; }
	}
	my $src = join '', @lines;
	# comments to spaces (newlines kept), string literals left alone
	$src =~ s{("(?:[^"\\\n]|\\.)*")|('(?:[^'\\\n]|\\.)*')|(/\*.*?\*/)|(//[^\n]*)}{
		defined $1 ? $1 : defined $2 ? $2 : defined $3 ? ($3 =~ s/[^\n]/ /gr) : ' ' x length $4
	}gse;
	while ($src =~ /\b(\w*(?:print|PRINT|INFO|WARN|ERR|DBG|dump)\w*|sprintf|snprintf|scnprintf)\s*\(/g) {
		my $name = $1;
		my $open = pos($src) - 1;
		next if $name =~ /^(?:define)$/;
		# find the closing parenthesis
		my ($depth, $i, $instr) = (0, $open, 0);
		for (; $i < length $src; $i++) {
			my $c = substr $src, $i, 1;
			if ($instr) {
				if ($c eq '\\') { $i++; next; }
				$instr = 0 if $c eq '"';
				next;
			}
			if ($c eq '"') { $instr = 1; next; }
			$depth++ if $c eq '(';
			if ($c eq ')') { $depth--; last if $depth == 0; }
		}
		my $body = substr $src, $open + 1, $i - $open - 1;
		my $line = 1 + (substr($src, 0, $open) =~ tr/\n//);
		# a definition of a macro or a function by that name, not a call
		my $pre = substr $src, 0, $open;
		my ($lastline) = $pre =~ /([^\n]*)\z/;
		next if $lastline =~ /#\s*define\s+\w*\s*$/;
		my @a = split_args($body);
		my $f;
		for my $k (0 .. $#a) {
			if ($a[$k] =~ /^(?:"|[A-Za-z_]\w*FMT\b)/ && $a[$k] =~ /"|FMT\b/ &&
			    $a[$k] =~ /^(?:\s*(?:"(?:[^"\\]|\\.)*"|[A-Za-z_]\w*FMT\b))+\s*$/) {
				$f = $k;
				last;
			}
		}
		next unless defined $f;
		my @c = conversions($a[$f]);
		next unless grep { $_ eq 's' } @c;
		my @v = @a[$f + 1 .. $#a];
		my $n = 0;
		for my $k (0 .. $#c) {
			if ($c[$k] eq 'm') {
				$n++ if defined $v[$n] && $v[$n] =~ /^[A-Z_]\w*_ARG\b/;
				next;
			}
			my $arg = $v[$n++];
			if (!defined $arg) {
				print "$file:$line: cannot pair $name: more conversions than ", scalar(@v), " arguments\n";
				$bad = 1;
				last;
			}
			next unless $c[$k] eq 's';
			(my $e = $arg) =~ s/\s+//g;
			1 while $e =~ s/^\((?:const)?(?:unsigned)?(?:char|u8|s8|void)\*\)//;
			$e =~ s/^&//;
			if ($e =~ /(?:\.|->)(?:Ssid|ssid|essid|mesh_id)$/) {
				print "$file:$line: $name: \"%s\" of $arg\n";
				$bad = 1;
			}
		}
	}
}
exit $bad;
