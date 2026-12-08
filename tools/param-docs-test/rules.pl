#!/usr/bin/perl
# SPDX-License-Identifier: GPL-2.0
#
# The rules of 8814au.conf that need the source, not only its names:
#
#   (live)   A doc line whose text starts with "(live)" (after a "(CONFIG_X)"
#            if there is one) claims that writing the parameter after the
#            module is loaded takes effect. The parameter must then be
#            writable (perm with the owner write bit) and its variable must be
#            read somewhere other than loadparam(), its own definitions, its
#            module_param and MODULE_PARM_DESC lines and extern declarations.
#            Comments do not count.
#
# Usage: rules.pl ROOT CONF. Prints one "param-docs: ..." line per finding;
# exits 1 if there is any.
use strict;
use warnings;
use File::Find;

my ($root, $conf) = @ARGV;
die "usage: rules.pl ROOT CONF\n" unless defined $conf;

# comment-free text, strings and line breaks kept
sub strip {
	my ($t) = @_;
	$t =~ s{("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|/\*.*?\*/|//[^\n]*}{
		defined $1 ? $1 : ($& =~ s/[^\n]/ /gr)
	}gse;
	return $t;
}

my @files;
find({ no_chdir => 1, preprocess => sub { sort @_ }, wanted => sub {
	return if $File::Find::name eq $root;
	my $rel = substr($File::Find::name, length($root) + 1);
	if (-d $_ && $rel =~ m{^(tools|api|python|\.git)$}) {
		$File::Find::prune = 1;
		return;
	}
	push @files, $rel if -f $_ && /\.[ch]$/;
} }, $root);

my (%text, %perm);
for my $f (@files) {
	open(my $fh, '<', "$root/$f") or die "$f: $!\n";
	local $/;
	my $t = strip(<$fh>);
	close $fh;
	$text{$f} = $t;
	while ($t =~ /\bmodule_param(?:_named|_array_named|_array|_string|_cb)?\s*\(\s*([A-Za-z_]\w*)\s*,([^;]*?)\)\s*;/g) {
		my ($n, $rest) = ($1, $2);
		my @a = split /,/, $rest;
		(my $p = $a[-1]) =~ s/\s+//g;
		$perm{$n} = $p;
	}
}

# loadparam(): blank its body out of the text it is in
my $lp = 0;
for my $f (@files) {
	my $t = $text{$f};
	next unless $t =~ /\bloadparam\s*\([^;{]*\)\s*\{/g;
	my $start = pos($t) - 1;
	my $depth = 0;
	my $i;
	for ($i = $start; $i < length $t; $i++) {
		my $c = substr($t, $i, 1);
		$depth++ if $c eq '{';
		if ($c eq '}' && --$depth == 0) {
			last;
		}
	}
	substr($text{$f}, $start, $i - $start + 1) = substr($t, $start, $i - $start + 1) =~ s/[^\n]/ /gr;
	$lp = 1;
}

my (@live, $fail);
open(my $ch, '<', $conf) or die "$conf: $!\n";
while (<$ch>) {
	next unless /^#   ([A-Za-z0-9_]+)=\S+  (?:\(CONFIG_[A-Z0-9_]+\) )?\(live\)/;
	push @live, $1;
}
close $ch;

sub finding {
	print "param-docs: $_[0]\n";
	$fail = 1;
}

if (@live && !$lp) {
	finding("no loadparam() in the source: the (live) rule cannot tell a read after load");
}
for my $n (@live) {
	if (!exists $perm{$n}) {
		next;	# not a parameter: check.sh names it
	}
	if ($perm{$n} !~ /^0[0-7]{3}$/ || !(oct($perm{$n}) & 0200)) {
		finding("(live) but not writable after load: $n (perm $perm{$n})");
	}
	my $read = 0;
	for my $f (@files) {
		for my $line (split /\n/, $text{$f}) {
			next unless $line =~ /\b\Q$n\E\b/;
			next if $line =~ /^\s*(?:module_param\w*|MODULE_PARM_DESC)\s*\(/;
			next if $line =~ /^\s*extern\b/;
			next if $line =~ /^\s*(?:static\s+)?(?:const\s+)?(?:unsigned\s+|signed\s+)?[A-Za-z_]\w*\s*\*?\s*\Q$n\E\s*(?:\[[^\]]*\])?\s*(?:=|;)/;
			$read = 1;
			last;
		}
		last if $read;
	}
	finding("(live) but read only by loadparam(): $n") unless $read;
}
exit($fail ? 1 : 0);
