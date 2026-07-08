#!/usr/bin/env perl

use Getopt::Long;
use Pod::Usage;

use strict;
use warnings;

if (@ARGV < 3) {
  pod2usage(1);
}

my @is_node = ();
my $help = 0;
my $result = GetOptions( "i=s"    => \@is_node,
                         "help|?" => \$help );
my $pes_per_nd = int(shift @ARGV);
my @nodes = expand_list(shift @ARGV);

print "\npe2node info:\n\n";

printf "%d nodes in list\n", scalar(@nodes);
if (0 == @nodes) {
  print "ERROR: bad node list $ARGV[0]\n";
  pod2usage(1);
}

die "bad pes_per_nd" unless ($pes_per_nd >= 1);

foreach my $pe (@ARGV) {
  my $idx = int($pe / $pes_per_nd);
  #print "pe $pe  idx $idx\n";
  
  if (0 <= $idx && $idx < @nodes) {
    printf "pe %6d -> node %s\n",
      $pe, $nodes[$idx];
  }
  else {
    die "pe $pe is out of range";
  }
  #print "$pe @nodes\n";
}

if (@is_node <= 0) {
  exit 0;
}

print "\nnodelist query info:\n\n";

#printf "is_node size is %d\n", scalar(@is_node);

foreach my $n (@nodes) {
  for (my $j = 0; $j < @is_node; ++$j) {
    my $i = $is_node[$j];
    next unless defined($i);
#    printf "j $j  i $i\n";
    if ($n eq $i) {
      printf "node $i is in the nodelist\n";
      $is_node[$j] = undef;
    }
  }
}

foreach my $i (@is_node) {
  next unless defined($i);
  printf "node $i not found in the nodelist\n";
}


exit 0;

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

 pe2node.pl <PEs per node> <node_list> <pe> [<pe> ...]

 PEs per node should be an int >= 1

 node list should be of the form:

   host[a,b-c,d,e,f-g,...]

 where the values within brackets are comma-separated ints or int ranges

 In addition, you can ask if one (or more) nodes is in the node list by
   using the option "-i name".  Use -i multiple times to inquire about
   multiple nodes.
