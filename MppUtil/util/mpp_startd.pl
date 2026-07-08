#!/usr/bin/perl -w

use File::Temp qw(tempfile);
use Getopt::Long;
use List::Util 'shuffle';
use Pod::Usage;
use POSIX qw(:sys_wait_h strftime ceil floor);
use Time::HiRes qw(gettimeofday);

use constant IMMEDIATE_SECS => 10.0;

use strict;

# required
my $partition    = undef;
my $base         = undef;
my $njobs        = 0;
# optional / defaulted
my $app          = "mpp4_startup";
my $args         = "4";
my $msec         = 500.;  # msecs
my $npes         = 128;
my $pes_per_node = 0;
my $rand         = 0.02;  # Prob(randomized placement)
my $timeout      = 15.;   # minutes
my $verbose      = 0;
my $help         = 0;

my $result = GetOptions( "partition=s" => \$partition,
                         "dir=s"       => \$base,
                         "jobs=i"      => \$njobs,
                         "app=s"       => \$app,
                         "g=s"         => \$args,
                         "sleep=f"     => \$msec,
                         "npes=i"      => \$npes,
                         "cpus=i"      => \$pes_per_node,
                         "rand=f"      => \$rand,
                         "timeout=f"   => \$timeout,
                         "verbose"     => \$verbose,
                         "help|?"      => \$help );

pod2usage( 1 ) if $help || (! $result);

# basic argument checking
if ((!defined($base)) || ($npes < 1) || ($njobs < 1) || ($timeout <= 0.0) ||
    ($rand < 0.) || ($rand > 1.0)) {
  printf "bad or missing argument\n";
  pod2usage( 1 );
}

$| = 1;
umask 022;

if ($msec <= 0.) {
  $msec = 1.0;
}

unless (defined($partition)) {
  $partition = $ENV{"SLURM_PARTITION"} if defined($ENV{"SLURM_PARTITION"});
}
unless (defined($partition)) {
  $partition = $ENV{"SALLOC_PARTITION"} if defined($ENV{"SALLOC_PARTITION"});
}
unless (defined($partition)) {
  print "partition not specified!\n\n";
  pod2usage( 1 );
}

my @comms = look_for_app( $base, $app );
my $kind  = scalar( @comms );

if ($pes_per_node < 1) {
  $pes_per_node = examine_node( $partition );
}

printf "\n";
printf "will run $njobs concurrent copies of $kind types on partition $partition\n";
printf "\n";
printf "app to run:              %s %s\n", $app, $args;
printf "timeout value:           %.1f minutes\n", $timeout;
printf "sleep interval:          %.1f milliseconds\n", $msec;
printf "pes_per_node:            %d\n", $pes_per_node;
printf "Prob(random placement):  %6.4f\n", $rand;
printf "\n";
foreach (@comms) {
  printf "%2d %-9s  %s\n", $njobs, $_, make_cmd( $_, 0.0, $pes_per_node, $partition, $timeout );
}
printf "\n";

my( $i, $j, @nrun, @tot, @err, %job );

for ($i = 0; $i < $kind; $i++) {
  $nrun[$i] = 0;
  $tot [$i] = 0;
  $err [$i] = 0;
}

$SIG{INT}  = 'killit';
$SIG{QUIT} = 'killit';
$SIG{HUP}  = 'killit';
$SIG{TERM} = 'killit';

while (1) {
  my $started = 0;
  my $slept   = 0;
  my ($pid, $now);

  # try to keep _$njobs_ of each guy going
  do {
    $started = 0;

    for ($i = 0; $i < $kind; $i++) {
      if ($nrun[$i] < $njobs) {
        start_job( $i );
        $started++;
        # sleep
        select( undef, undef, undef, $msec/1000. );
        $slept++;
      }
    }
  } while ($started > 0);

  if (0 == $slept) {
    # sleep
    select( undef, undef, undef, $msec/1000. );
    $slept++;
  }

  # try to reap
  $pid = waitpid( -1, &WNOHANG );
  if ($pid > 0) {
    proc_job( $pid, $? );
  }

  $now = gettimeofday( );
  foreach $pid (keys( %job )) {
    if (($now - $job{$pid}->{start}) > (1.05 * $timeout * 60)) {
      kill TERM => -$pid;  # negative means kill process group
    }
  }
}

# expect to see:
#   /main/i
#   /init/i
#   /secs/i

sub proc_job {
  my( $pid, $p_status ) = @_;

  #printf "child $pid exited\n";

  unless (exists( $job{$pid} )) {
    die "bogus child - $pid";
  }

  my $i     = $job{$pid}->{type};
  my $fname = $job{$pid}->{fname};
  my $elapsed = gettimeofday( ) - $job{$pid}->{start};
  my $status = "????";

  if (0 != $p_status) {
    if (($p_status == 256) && ($elapsed < (5 + IMMEDIATE_SECS))) {
      # guilty knowledge, believed to be signature of --immediate failed
      $status = "SKIP";
    }
    else {
      $status = "KILL";  # just a guess
    }
  }
  else {
    if (open( PROC_FILE, "<$fname" )) {
      my( $line, $cnt );

      $cnt = 0;
      while( defined( $line = <PROC_FILE> ) ) {
        # skip boilerplate output:
        next if ($line =~ /^mpp\_util/);
        next if ($line =~ /^actimer/);

        if ($line =~ /FAIL|ERROR/) {
          $cnt = -9999999;
          last;
        }

        if    ($line =~ /main/i) { $cnt++ }
        elsif ($line =~ /init/i) { $cnt++ }
        elsif ($line =~ /secs/i) { $cnt++ }
        #print $line;
      }
      close( PROC_FILE ) || warn "close of $fname failed: $!\n";

      #    printf "cnt is $cnt\n";
      if    ($cnt <= 0) {
        $status = "FAIL";
      }
      elsif ($cnt >= 3) {
        $status = "GOOD";
      }
      else {
        # TODO: more error reporting??
      }
    }
  }
  unlink $fname || warn "unlink of $fname failed: $!\n";

  if    ($status =~ /GOOD/i) {
    $tot[$i]++;
    printf "INFO: $p_status %s\n", $job{$pid}->{cmd} if $verbose;
  }
  elsif ($status =~ /SKIP/i) {
    # benign, we believe
    printf "INFO: $p_status %s\n", $job{$pid}->{cmd} if $verbose;
  }
  else {
    $err[$i]++;
    printf "INFO: $p_status %s\n", $job{$pid}->{cmd};
  }

  my $now = strftime "%b %e %R", gmtime();
  printf "$now %-8s %-4s %6.1f secs  exit %5d  tot: %7d good  %7d fail\n",
    $comms[$i], $status, $elapsed, $p_status, $tot[$i], $err[$i];

  $nrun[$i]--;
  if ($nrun[$i] < 0) {
    die "nrun went negative ($nrun[$i]) for $i";
  }

  delete $job{$pid};
}

# would like to know:
#   partition to use
#   PEs per node

sub make_cmd {
  my( $comm, $rand, $pes_per_node, $partition, $timeout ) = @_;

  if ($rand <= 0) {
    goto PLAIN_SRUN;  # srun -n ...
  }

  my( $node_count, $nodes );

  if ($pes_per_node < 1) {
    # conservative guess
    $pes_per_node = 12;
  }
  $node_count = ceil( $npes / $pes_per_node );

  $nodes = get_nodelist( $partition, $node_count, $rand );
  unless( defined($nodes) && ($nodes ne "") ) {
    goto PLAIN_SRUN;
  }
  #print "    nodes: $nodes\n";
  return sprintf "srun -n %d --time=%d -p $partition --immediate=%d -w $nodes %s/%s/%s %s",
    $npes, ceil( $timeout ), IMMEDIATE_SECS, $base, $comm, $app, $args;

 PLAIN_SRUN:
  return sprintf "srun -n %d --time=%d -p $partition %s/%s/%s %s",
    $npes, ceil( $timeout ), $base, $comm, $app, $args;
}

sub get_nodelist {
  my( $p, $count, $rand ) = @_;
  my( $line );

  my @nodelist = ();
  my $nodes = "";

  unless (open( SINFO, "sinfo -h --states=idle -p $p -o \"%n\" |" )) {
    warn "sinfo failed: $!\n";
    return $nodes;
  }

  while ($line = <SINFO>) {
    if ($line =~ /(\S+)/) {
      push @nodelist, $1;
    }
  }
  close( SINFO ) || warn "close failed: $!\n";
  #printf "found %d nodes\n", scalar( @nodelist );

  if (@nodelist < $count) {
    printf STDERR "insufficient idle nodes available %d ; requested %d\n",
      scalar( @nodelist ), $count;
    return $nodes;
  }

  if (rand( ) <= $rand) {
    # randomize the order
    @nodelist = shuffle @nodelist;
    #printf "%4d random nodes\n", $count;
  }
  else {
    # pick random but contiguous slice
    my $tot  = @nodelist;
    my $root = floor( rand( 1 + $tot - $count ) );
    #printf "using root %4d  count %4d  #nodes %4d\n",$root, $count, $tot;
    @nodelist = @nodelist[$root .. $tot-1];
  }

  while ($count > 0) {
    $nodes .= "," if (length( $nodes ) > 0);
    $nodes .= shift @nodelist;
    $count--;
  }

  return $nodes;
}

sub start_job {
  my( $i ) = @_;
  my( $cmd );

  #printf "starting job %s\n", $comms[$i];
  $cmd = make_cmd( $comms[$i], $rand, $pes_per_node, $partition, $timeout );
  #print "using command:  $cmd\n";

  my $template = sprintf ("mpp_startd_%d_XXXX", $$);
  my ($fh, $fname) = tempfile($template, DIR => ".", UNLINK => 1);
  unless (defined($fh) && defined($fname)) {
    die "ERROR--tempfile creation failed: $!\n";
  }

  my $pid = fork ();
  unless (defined($pid)) {
    die "ERROR--fork failed: $!\n";
  }

  if ($pid == 0) {
    # child
    #   child cannot use STDIN sensibly, so close it.
    #   make the child process a process group leader
    #   with a process group id equal to the child's pid
    close STDIN;
    setpgrp(0,0) || warn "setpgrp failed in child: $!";

    exec ("$cmd >> $fname") || die "exec of $cmd failed: $!";
    exit 0;  # never happens
  }
  # parent
  #printf "Launched this command (PID = $pid): $cmd\n";

  close( $fh ) || warn "WARNING-- close for $fname: $!";

#  return { pid => $pid, fname => $fname };

  $nrun[$i]++;

  $job{$pid}->{cmd}   = $cmd;
  $job{$pid}->{type}  = $i;
  $job{$pid}->{fname} = $fname;
  $job{$pid}->{start} = gettimeofday( );
}

# look for subdirs in $base containing $app
# return list of subdirs

sub look_for_app {
  my( $base, $app ) = @_;
  my( $f, $path, @subdirs );

  printf "using base dir %s\n", $base;

  opendir( DIR, $base ) || die "opendir of $base failed: $!";

  while (defined( $f = readdir( DIR ))) {
    next if ($f =~ /^\./);  # skip dotfiles

    $path = $base . "/" . $f;
#    print "$path\n";
    next unless (-d $path);
    $path .= "/$app";
    if (-x $path) {
      printf "  found app at %s\n", $path;
      push @subdirs, $f;
    }
  }

  closedir( DIR ) || warn "closedir of $base failed: $!\n";

  return @subdirs;
}

# returns PEs per node

sub examine_node {
  my( $p ) = @_;
  my( $cpus, $line );

  $cpus = 0;

  unless (open( PROC_CPUINFO, "</proc/cpuinfo" )) {
    warn "open failed: $!\n";
    return $cpus;
  }

  while ($line = <PROC_CPUINFO>) {
    $cpus++ if ($line =~ /^processor/);
  }
  close( PROC_CPUINFO ) || warn "close failed: $!\n";

  warn "problem in examine_node" unless ($cpus > 0);
  return $cpus;
}

sub killit {
  print STDERR "in killit\n";
  foreach (keys( %job )) {
    print STDERR "killing $_\n";
    kill TERM => -$_;  # negative means kill process group
    unlink $job{$_}->{fname};
  }
  exit;
}

__END__

=head1 SYNOPSIS

 mpp_startd.pl <parameters>

 required parameters:
   -p <partition name>
   -d <base directory>
   -j <#concurrent jobs>

 optional parameters:
   -a <app_name>
   -g <app cmd-line arguments (use double quotes if needed)>
   -s <sleep in msecs>
   -n <npes per job>
   -c <PEs per node> - if not given, computed from /proc/cpuinfo on front-end
   -r <[0,1], probability of randomized placement>
   -t <timeout in minutes>
   -v       set verbose mode
   -h, -?   get help

 The base_dir should contain subdirs each of which contains the app.
 Any matching subdir will be added to the list of jobs to run.

 To completely minimize fragementation on the machine you can set '-r 0.'
 But you can also choose a small probability (e.g. <= 0.1) to at least get
 some randomized placement.

 Note: with -r 0 the program always does 'srun -n ...'
 With a positive value it either uses either random idle nodes or
 contiguous idle nodes, based on the user-provided probability and PRNG value.
 [Using a small positive value is generally recommended]
