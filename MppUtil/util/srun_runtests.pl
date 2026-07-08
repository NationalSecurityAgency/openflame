#!/usr/bin/perl -w

use strict;

use constant SRUN_TIME_LIMIT => "7:00";  # 7 minutes

use File::Basename;
use File::Temp qw(tempfile);
use Getopt::Long qw(:config no_ignore_case);  # case-sensitive Getoptions
use List::Util qw(shuffle);
use Pod::Usage;
use POSIX qw(floor strftime :sys_wait_h);
use Cwd qw(abs_path cwd);
use Sys::Hostname;
#use Time::HiRes qw(gettimeofday);

my $app_path   = undef;
my $min_pes    = 1;
my $max_pes    = 256;
my $pe_incr    = 1;
my $pe_limit   = 4096;  # max concurrent pes
my $runs_total = 0;     # actual runs to do
my $runs_limit = 16;    # max concurrent runs
my $shuffle    = 1;     # shuffle runs (boolean)
my $seed;
my $help;

my $result = GetOptions("a=s"    => \$app_path,
                        "m=i"    => \$min_pes,
                        "M=i"    => \$max_pes,
                        "i=i"    => \$pe_incr,
                        "p=i"    => \$pe_limit,
                        "t=i"    => \$runs_total,
                        "r=i"    => \$runs_limit,
                        "f=i"    => \$shuffle,
                        "s=i"    => \$seed,
                        "help|?" => \$help);
if ($help || !$result) {
  pod2usage(1);
}

$| = 1;

unless (defined($app_path)) {
  print "ERROR: must specify valid app\n";
  pod2usage(1);
}
$app_path = abs_path($app_path);
unless (-x $app_path) {
  print "ERROR: $app_path not found or not executable\n";
  pod2usage(1);
}
if ($min_pes < 1 || $max_pes < $min_pes || $pe_incr < 1) {
  print "ERROR: must specify valid PE range\n";
  pod2usage(1);
}
if ($runs_total < 1) {
  print "ERROR: number of runs to do not specified\n";
  pod2usage(1);
}
if ($runs_limit > $runs_total) {
  $runs_limit = $runs_total;
}
if ($max_pes > $pe_limit) {
  print "ERROR: max_pes must be <= pe_limit\n";
  pod2usage(1);
}

unless (defined($seed)) {
  $seed = (time() << 16) + $$;
}  
srand($seed);

log_event("running with min_pes $min_pes max_pes $max_pes incr $pe_incr limit $pe_limit");
log_event("             total runs $runs_total  runs limit $runs_limit  seed $seed");

my @running     = ();   # jobs currently running
my $next_run    = 0;    # 0-up run counter
my $curr_pes    = 0;    # current PEs active
my @slot        = ();   # working directory slots
my $error_count = 0;    # count of runs which failed

# do some prep on the "slots", which get re-used
for (my $i = 0; $i < $runs_limit; $i++) {
  # create directory and clean files that match checkpoint.* and out.*
  $slot[$i] = prepare_slot($i, $app_path, "^checkpoint\.|^out\.");  # cleanup 
}

# make a list of jobs up-front, and sort from big to small
my @runs_list = make_runs($app_path, $min_pes, $max_pes, $pe_incr, $runs_total);
if ($shuffle) {
  @runs_list = shuffle(@runs_list);
}
if (0) {
  foreach (@runs_list) {
    printf "%5d  %s\n", $_->{pes}, $_->{cmd};
  }
  die;
}

while (@running || $next_run < $runs_total) {
  my $new_action = 0;
  
  while ($next_run < $runs_total && @running < $runs_limit &&
         ($curr_pes + $runs_list[$next_run]->{pes}) <= $pe_limit) {
    
    # find an empty slot
    my $i;
    for ($i = 0; $i < $runs_limit; $i++) {
      last if (0 == $slot[$i]->{in_use});
    }
    if ($i < $runs_limit) {
      # cleanup checkpoint files
      prepare_slot($i, $app_path, "^checkpoint\.");
      my $new_job = run_job($runs_list[$next_run], $next_run, $slot[$i]);
      if (defined($new_job)) {
        push @running, $new_job;
        $curr_pes += $new_job->{pes};  # update concurrent PE usage
        #log_event("curr_pes is $curr_pes  new job has size $new_job->{pes}");
        $next_run++;                   # progress on total jobs
      }
      else {
        log_event("ERROR: job launch failure");
        sleep(5);  # hope for improvement...
      }
    }
    else {
      die "failed to find available slot";
    }

    $new_action++;
    next;  # try again
  }

  my $done_jobs;
  ($done_jobs, @running) = check_done(@running);
  if (@{$done_jobs}) {
    foreach my $job (@{$done_jobs}) {
      $curr_pes -= $job->{pes};
      #log_event("curr_pes is $curr_pes after job of size $job->{pes} completed");
      if ($curr_pes < 0) {
        log_event("WARNING: curr_pes ($curr_pes) went negative... setting to 0");
        $curr_pes = 0;
      }
      if ($job->{error_count} > 0 || 0 != $job->{retval}) {
        my $msg = "<unknown>";
        if ($job->{error_count} > 0) {
          $msg = sprintf "%d errors on job %s w/output %s",
            $job->{error_count}, $job->{cmd}, $job->{output};
        }
        elsif (0 != $job->{retval}) {
          $msg = sprintf "bad return value 0x%04x on job %s w/output %s",
            $job->{retval}, $job->{cmd}, $job->{output};
        }
        log_event("ERROR: $msg");
        $error_count++;
      }
    }
    $new_action++;
    next;  # try again without sleep
  }

  if (0 == $new_action) {
    # nothing to done this iteration, so sleep
    # print "no action, sleeping...\n";
    sleep(1);
  }
}
if ($error_count > 0) {
  log_event("FAILURE: $error_count errors on $runs_total jobs");
  log_event("  for more details try:\n");
  log_event("  egrep -i \'error|warn|fail\' " . basename($app_path) . "_dir.*/out.*");
}
else {
  log_event("SUCCESS: $runs_total jobs");
}

# actually launch the job
sub run_job {
  my($job, $run_idx, $slot) = @_;  # idx is the slot index

  my $cwd = cwd();
  my $cmd = sprintf("srun -n %5d --time=%s --chdir=%s/%s %s",
                    $job->{pes}, SRUN_TIME_LIMIT, $cwd, $slot->{dir}, $job->{cmd});
  #my $cmd = $job->{cmd};  # for desktop testing
  #log_event("job -> $cmd");

  my $output = sprintf "%s/out.%d", $slot->{dir}, $run_idx;

  my $pid = fork ();
  unless (defined($pid)) {
    log_event("ERROR: fork failed - $!");
    #return undef;  # TODO: fix me
    die "fork failed";
  }
  if (0 == $pid) {
    # child
    #   child cannot use STDIN sensibly, so close it.
    #   make the child process a process group leader
    #   with a process group id equal to the child's pid
    close STDIN;
    setpgrp(0,0) || warn "setpgrp failed in child: $!";

    exec("$cmd > $output") || die "exec of $cmd failed: $!";
  }
  # parent
  log_event("Launched this command (PID = $pid): $cmd\n");
  $slot->{in_use} = 1;

  return { pid => $pid, output => $output, cmd => $cmd,
           pes => $job->{pes}, slot => $slot, start_time => time() };
}

sub make_runs {
  my($app_path, $min_pes, $max_pes, $pe_incr, $runs_total) = @_;
  my @runs = ();

  my $cnt = floor(($max_pes - $min_pes + $pe_incr) / $pe_incr);
  die if ($cnt < 1);

  for (my $i = 0; $i < $runs_total; $i++) {
    my $pes = $min_pes + $pe_incr * floor($cnt * rand());
    if ($pes < $min_pes || $pes > $max_pes) {
      die "bad job: pes $pes not in range of [$min_pes, $max_pes]";
    }
    my $job;
    $job->{pes} = $pes;
    $job->{cmd} = $app_path;
    push @runs, $job;
  }

  # sort from big to small:
  return sort {$b->{pes} <=> $a->{pes}} @runs;
}

sub check_done {
  my @running = @_;
  my @still_running = ();
  my @done_jobs = ();

  for my $job (@running) {
    my $ret = waitpid($job->{pid}, &WNOHANG);
    # 0 means still running
    if (0 == $ret) {
      push @still_running, $job;
      #log_event("pid $job->{pid} is still running...");
      next;
    }
    #log_event("pid $ret is complete...");

    # slot is available again...
    $job->{slot}{in_use} = 0;   # slot is no longer in-use

    # add some new stuff:
    $job->{retval}       = int($?);
    $job->{stop_time}    = time();
    $job->{stop_date}    = strftime("%b %e %T", gmtime());
    $job->{error_output} = "";
    $job->{error_count}  = 0;
    # look for errors:
    if (open(my $fh, "<", $job->{output})) {
      while (my $line = <$fh>) {
        if ($line =~ /ERROR|WARN|FAIL/i) {
          $job->{errors} .= $line;
          $job->{error_count}++;
        }
      }
      close($fh);
    }
    else {
      $job->{errors} .= "ERROR: missing output ($job->{output})\n";
      $job->{error_count}++;
    }
    #make a start time...
    my $msg = sprintf "Job completed in %d seconds with ret 0x%04x",
      $job->{stop_time} - $job->{start_time}, $job->{retval};;
    log_event("$msg : $job->{cmd}");
    
    push @done_jobs, $job;

    if ($ret != $job->{pid}) {
      log_event ("waitpid($job->{pid}) returned unexpected value $ret");
    }
  }

  return (\@done_jobs, @still_running);
}

sub prepare_slot {
  my ($idx, $app_path, $unlink_regexp) = @_;

  my $dir = sprintf "%s_dir.%d", basename($app_path), $idx;
  log_event("prepping $dir");
  unless (-d $dir) {
    mkdir($dir, 0777) || die "mkdir of $dir failed - $!";
  }

  if (defined($unlink_regexp)) {
    # cleanup certain things that may be in there...
    opendir(my $dh, $dir) || die "opendir failed - $!";
    my @junk = grep { /$unlink_regexp/ } readdir($dh);
    if (@junk > 0) {
      foreach (@junk) {
        #        print "unlink $_\n";
        unlink "$dir/$_" || warn "unlink of $dir/$_ failed - $!\n";
      }
    }
    closedir($dh);
  }

  return { dir => $dir, in_use => 0 };
}

sub log_event {
  my ($msg) = @_;
  my ($now);

  return unless defined($msg);
  chomp ($msg);
  return if ($msg eq "");

  $now = strftime "%b %e %T", gmtime();

  $msg = "$now $msg";
  # multiline msgs each get a timestamp
  $msg =~ s/\n/\n$now /g;
  $msg .= "\n";

  print $msg;
}

__END__

=head1 SYNOPSIS

 srun_runtests.pl -a <path to app> -t <total runs> 
   [-m <min pes>] [-M <max pes>] [-i <pe increment>]
   [-p <max concurrent pes>] [-r <max concurrent sruns>]
   [-f <shuffle>] [-s <seed>]
  
   each srun will be on npes = min + i*pe_incr ; min <= npes <= max

   total runs specifies the total number of sruns and is required

   max concurrent pes is a limit on concurrent pe usage

   max concurrent sruns is a limit on concurrent sruns

   shuffle is a boolean which specifies if randomized srun order should be used ;
     if not set, then the runs go from largest to smallest

   seed is an (optional) integer seed for srand

