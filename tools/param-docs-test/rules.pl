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
#   default  Where the variable has exactly one definition and its initializer
#            is a literal, the conf's default equals it: numbers by value
#            (0x21 = 33), arrays item by item, a scalar without initializer is
#            0; a charp is "unset" for no initializer, 0 or NULL, "empty" for
#            "", else the string itself. Guarded alternatives (two or more
#            definitions) and macros are not literals and are left alone.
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

# defaults: the conf's value against the C initializer, where there is exactly one
# definition of the variable and its initializer is a literal
my %type;
for my $f (@files) {
	while ($text{$f} =~ /\bmodule_param(?:_array)?\s*\(\s*([A-Za-z_]\w*)\s*,\s*(\w+)/g) {
		$type{$1} = $2;
	}
}
my %doc;
open($ch, '<', $conf) or die "$conf: $!\n";
while (<$ch>) {
	$doc{$1} = $2 if /^#   ([A-Za-z0-9_]+)=(\S+)  \S/;
}
close $ch;

sub num {
	my ($s) = @_;
	$s =~ s/\s+//g;
	my $neg = $s =~ s/^-//;
	return undef unless $s =~ /^(0[xX][0-9a-fA-F]+|\d+)[uUlL]*$/;
	my $lit = $1;
	my $v = $lit =~ /^0[xX]/ ? hex($lit) : $lit + 0;
	return $neg ? -$v : $v;
}

# the conf form of a C initializer, or undef when it is not a literal
sub conf_form {
	my ($typ, $ptr, $arr, $init) = @_;
	if ($typ eq 'charp') {
		return 'unset' if !defined $init || $init =~ /^\s*(0|NULL)\s*$/;
		return 'empty' if $init =~ /^\s*""\s*$/;
		return $1 if $init =~ /^\s*"([^"\s]+)"\s*$/;
		return undef;
	}
	if ($arr) {
		return undef unless defined $init && $init =~ /^\s*\{(.*)\}\s*$/;
		my @v = map { num($_) } grep { /\S/ } split /,/, $1;
		return undef if !@v || grep { !defined } @v;
		return join(',', @v);
	}
	return 0 unless defined $init;
	return num($init);
}

my $ndefaults = 0;
my %defs;	# name -> [[ptr, array, initializer], ...] of every definition line
for my $f (@files) {
	next unless $text{$f} =~ /\bmodule_param/;
	while ($text{$f} =~ /^[ \t]*(?:static\s+)?(?:unsigned\s+|signed\s+)?[a-z_0-9]+\s*(\*?)\s*([A-Za-z_]\w*)\s*(\[[^\]]*\])?\s*(?:=\s*([^;]*))?;/mg) {
		push @{$defs{$2}}, [$1, $3, $4] if exists $type{$2};
	}
}

for my $n (sort keys %doc) {
	next unless exists $type{$n} && exists $defs{$n};
	my @defs = @{$defs{$n}};
	next unless @defs == 1;
	my ($ptr, $arr, $init) = @{$defs[0]};
	my $code = conf_form($type{$n}, $ptr, $arr, $init);
	next unless defined $code;
	my $have = $doc{$n};
	my $same;
	if ($type{$n} eq 'charp') {
		$same = $have eq $code;
	} elsif ($arr) {
		my @h = map { num($_) } split /,/, $have;
		$same = !grep({ !defined } @h) && join(',', @h) eq $code;
	} else {
		my $h = num($have);
		$same = defined $h && $h == $code;
	}
	$ndefaults++;
	finding("default $have in 8814au.conf, the code says $code: $n") unless $same;
}
print "rules: " . scalar(@live) . " (live) parameters checked, $ndefaults literal defaults checked\n" unless $fail;
exit($fail ? 1 : 0);
