#!/usr/bin/env perl

use Getopt::Long;
use Pod::Usage;

use strict;
use warnings;

if (@ARGV < 1) {
  pod2usage(1);
}

my $path       = undef;
my $from_stdin = 0;
my $help       = 0;
my $result = GetOptions( "d"   => \$from_stdin,
                         "f=s" => \$path,
                         "help|?" => \$help );
my %hash = ();
my $file = *STDIN;
if (defined($path) && length($path) > 0) {
  open($file, "<$path") || die "failed to open $path - $!";
}

my $i = 0;
while (my $line = <$file>) {
  my @nodes = expand_list($line);
  printf "list %3d  %d nodes in list\n", $i, scalar(@nodes);
  foreach my $nd (@nodes) {
    ++$hash{$nd};
  }
  ++$i;
}

my @sorted = sort {$hash{$b} <=> $hash{$a}} keys(%hash);
die "no nodes found" unless (@sorted > 0);

my $max = $hash{$sorted[0]};
printf "max is %d\n", $max;
for (my $count = $max; $count >= 2 && @sorted > 0; --$count) {
  my @this_count = ();
  while (@sorted > 0) {
    my $nd = shift @sorted;
    if ($hash{$nd} == $count) {
      #printf " %s", $nd;
      push @this_count, $nd;
    }
    else {
      unshift @sorted, $nd;
      #printf "\n";
      last;
    }
  }
  if (@this_count > 0) {
    printf "nodes appearing %d times:\n", $count;
    printf "%s\n\n", make_compact(@this_count);
  }
}

exit 0;

# take a list of nodes and report them compactly, as in SLURM output
sub make_compact {
  my(@nodes) = @_;

  return "<none" if (0 == @nodes);

  my @sorted = sort @nodes;
  my $base = "";
  if ($sorted[0] =~ /^(\D+)\d+$/) {
    $base = $1;
  }
  else {
    die "couldn't find a basename for the cluster!";
  }

  my $result = $base . "[";

  my $start_name = undef;
  my $last_name  = undef;
  my $next_val   = undef;
  foreach (@sorted) {
    my $name = $_;
    $name =~ s/^$base//;
    unless (defined($start_name)) { # get started
      $start_name = $name;
      $last_name  = $name;
      $next_val   = 1 + int($name);
    }
    elsif ($next_val == int($name)) { # continue a run
      ++$next_val;
      $last_name = $name;
    }
    else { # terminate a run and start a new one
      if ($start_name eq $last_name) {
        $result .= sprintf "%s,", $start_name;
      }
      else {
        $result .= sprintf "%s-%s,", $start_name, $last_name;
      }
      $start_name = $name;
      $last_name  = $name;
      $next_val   = 1 + int($name);
    }
  }
  # handle final run
  if ($start_name eq $last_name) {
    $result .= sprintf "%s]", $start_name;
  }
  else {
    $result .= sprintf "%s-%s]", $start_name, $last_name;
  }

  return $result;
}

# make a list of nodes indexed by PE number

sub expand_list {
  my($list) = @_;
  my @node_list = ();

  die "bad list" unless length($list) > 0;

  unless ($list =~ /(\S*)\[(\S+)\]$/) {
    # one node case
    print "WARNING: found no square brackets, assuming 1 node case\n";
    chomp($list);
    push @node_list, $list;
    return @node_list;
  }
  
  my $base = $1;
  my $pe_list = $2;
  while (length($pe_list) > 0) {
    my $len   = undef;
    my $start = undef;
    my $stop  = undef;
    
    if ($pe_list =~ /^,?(0*)(\d+)-(0*)(\d+)/) {
      #print "1\n";
      $len = length($1) + length($2);
      $start = sprintf "%d", $2;
      $stop  = sprintf "%d", $4;
      $pe_list = $';
    }
    elsif ($pe_list =~ /^,?(0*)(\d+)/) {
      #print "2\n";
      $len = length($1) + length($2);
      $start = sprintf "%d", $2;
      $stop  = sprintf "%d", $2;
      $pe_list = $';
    }

    unless (defined($len)) {
      die "failed parsing at $pe_list";
    }
    
    for (my $i = $start; $i <= $stop; ++$i) {
      my $nd_string = "$i";
      while (length($nd_string) < $len) {
        $nd_string = "0" . $nd_string;
      }
      push @node_list, $base . $nd_string;
    }
  }

  return @node_list;
}

__END__

=head1 SYNOPSIS

 node-rank -d - reads from stdin
 node-rank -f <path> - reads from a file
   -h for help

 This utility helps one to find nodes that appear many times in a set
 of multiple SLURM host lists. This can be helpful in looking for
 problem nodes, for instance.

 reads one SLURM host list per line
 requires at least two such lists
 prints a sorted list of how frequently nodes occur in multiple lists, from
   most often to least often

