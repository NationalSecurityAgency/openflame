#include <ctype.h>
#include <errno.h>
#include <libgen.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <micro64.h>
#include <bitops.h>

#include <mpp_utilV4.h>

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

#define DEBUG 1

void fatal (int sig)

{
  int my_proc = MY_PROC;
  fprintf(stdout, "dying due to sig %d on PE %d\n", sig, my_proc);
  fprintf(stderr, "dying due to sig %d on PE %d\n", sig, my_proc);
  fflush(stdout);
  mpp_exit(1);
}

int do_barriers (int64_t barrier_count, int64_t alarm_secs)

{
  if (alarm_secs > 0) {
    static bool init = false;  // N.B. NOT THREAD SAFE!!!

    if (!init) {
      struct sigaction act;
      struct sigaction oact;
      
      act.sa_handler = fatal;
      sigemptyset(&act.sa_mask);
      act.sa_flags = 0;
      
      // SIGALRM
      if (sigaction(SIGALRM, &act, &oact) < 0) {
        mprint(0, 0, "ERROR: sigaction failed\n");
        mpp_exit(1);
      }
      init = true;
      mprint_np(0, 0, "signal handler installed\n");
    }

    alarm(alarm_secs);
    mprint(PROCS-1, DEBUG, "alarm(%ld) set\n", alarm_secs);
  }

  mprint(PROCS-1, DEBUG, "performing %ld barriers\n", barrier_count);
  while (barrier_count-- > 0) {
    mpp_barrier(1);
  }

  if (alarm_secs > 0) {
    alarm(0);
    mprint(PROCS-1, DEBUG, "alarm(0) unset\n");
  }

  return 0;
}

int do_work (double base_work_secs, double addl_work_secs, brand_t *br)

{
  double stop_time = wall() + base_work_secs + addl_work_secs * dbrand(br);
  uint64_t x = UINT64_C(0x37a000f5d790c8ee);
  uint64_t sum = 0;
  int64_t  spin_count = 0;

  mprint(PROCS-1, DEBUG, "starting my work\n");
  while (wall() < stop_time) {
    int64_t countdown  = 100000;

    // spin a bit
    while (countdown-- > 0)
      sum += brand(br);
    spin_count++;
  }
  mprint(PROCS-1, DEBUG, "my work complete  spin_count was %ld\n", spin_count);

  if (sum == x)
    // not going to happen, but trick the compiler...
    mprint(MY_PROC, 0, "INFO: you won the lottery!!!!\n");

  return 0;
}


int main (int argc, char *argv[])

{
  int64_t  iter_count     = -1;
  int64_t  barrier_count  = -1;
  int64_t  alarm_secs     = 120;
  double   base_work_secs = 3.0;
  double   addl_work_secs = 10.0;

  uint64_t seed;

  argc = mpp_util_init(argc, argv, mpp_init_null(0));

  seed = mpp_get_seed();         // per-PE seed
  seed = mpp_accum_long(seed);  // now all have same random seed

  {
    int opt;

    while ((opt = getopt(argc, argv, "i:b:a:s:t:h")) >= 0) {
      switch (opt) {
      case 'i':  iter_count = atol(optarg);
        break;

      case 'b':  barrier_count = atol(optarg);
        break;

      case 'a':  alarm_secs = atol(optarg);
        break;

      case 's':  base_work_secs = atof(optarg);
        break;

      case 't':  addl_work_secs = atof(optarg);
        break;

      case 'h':
      default:
      USAGE:
        mprint_np(0, 0, "Usage:\t%s <args>\n", basename(argv[0]));
        mprint_np(0, 0, "\t-i <long>    number of iterations (REQUIRED)\n");
        mprint_np(0, 0, "\t-b <long>    barriers per iteration (REQUIRED)\n");
        mprint_np(0, 0, "\t-a <long>    alarm time in seconds\n");
        mprint_np(0, 0, "\t-s <double>  base work time in seconds\n");
        mprint_np(0, 0, "\t-t <double>  additional work time in seconds\n"
                         "\t               will be multiplied by random in [0,1)\n");
        mprint_np(0, 0, "\t-h           print usage\n");
        mprint_np(0, 0, "\t\n");

        // print MPP options and exit<-true
        mpp_usage(true);
      }
    }
  }
  mprint_np(0, 0, "iter %ld  barrier count %ld  alarm secs %ld  base work %.1f  addl work %.1f\n",
             iter_count, barrier_count, alarm_secs, base_work_secs, addl_work_secs);

  if (alarm_secs <= (base_work_secs + addl_work_secs)) {
    mprint_np(0, 0, "WARNING: alarm (%ld) <= base + addl (%.1f)\n",
               alarm_secs, base_work_secs + addl_work_secs);
  }

  if (iter_count <= 0 || barrier_count <= 0) {
    mprint_np(0, 0, "ERROR: bad args!\n");
    goto USAGE;
  }

  brand_t br;
  // per-PE PRNG stream
  brand_init(&br, seed + MY_PROC);

  while (iter_count-- > 0) {
    do_barriers(barrier_count, alarm_secs);

    do_work(base_work_secs, addl_work_secs, &br);
  }

  mpp_util_end();  // this exits
}

