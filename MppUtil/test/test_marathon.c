#include <ctype.h>
#include <errno.h>
#include <libgen.h>
#include <math.h>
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
// get pthread helper functions too...
#include <mpp_utilV4_pthread.h>

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

ulong do_work (ulong my_seed, ulong work)

{
  ulong i, x;
  brand_t br;

  brand_init(&br, my_seed);

  x = brand(&br);
  for (i = 1; i < work; i++)
    x = brand(&br);
  return x;
}

int main (int argc, char *argv[])

{
  ulong seed, start, stop, increment, work;
  bool threaded;
  
#ifdef MPP_UTILV4_PTHREAD_H
  argc = mpp_util_init(argc, argv, mpp_init_pthread(MPP_THREAD_DEFAULT));  // thread-safe version
  threaded = true;

#else
  argc = mpp_util_init(argc, argv, mpp_init_null(0));
  threaded = false;
  
#endif

  // defaults:
  seed      = mpp_accum_long(mpp_get_seed());  // seed is equal on all PEs
  start     = 0;
  stop      = PROCS * 55;
  increment = 1;
  work      = 1000000;

  {
    int opt;

    if (argc < 2)
      goto USAGE;

    while ((opt = getopt(argc, argv, "r:p:i:w:s:h")) >= 0) {
      switch (opt) {
      case 'r':  start = atol(optarg);
        break;

      case 'p':  stop = atol(optarg);
        break;

      case 'i':  increment = atol(optarg);
        break;

      case 'w':  work  = atol(optarg);
                 work *= 1000000L;
        break;

      case 's':  seed  = strtoul(optarg, NULL, 16);  // seed is equal on all PEs
        break;

      case 'h':
      default:
      USAGE:
        mprint_np(0, 0, "Usage:\t%s <args>\n", basename(argv[0]));
        mprint_np(0, 0, "\t-r start      \n");
        mprint_np(0, 0, "\t-p stop       \n");
        mprint_np(0, 0, "\t-i increment  \n");
        mprint_np(0, 0, "\t-w work       work per item (in millions)\n");
        mprint_np(0, 0, "\t-s seed\n");
        mprint_np(0, 0, "\t-h            print usage\n");
        mprint_np(0, 0, "\t\n");

        // print MPP options and exit<-true
        mpp_usage(true);
      }
    }
  }

  {
    static mpp_job_t mpp_job;
    if (mpp_job_init(&mpp_job, start, increment, stop, MPP_JOB_MARATHON(),
                      MPP_JOB_CP_DISABLE())) {
      mprint(0, 0, "mpp_job_init failed\n");
      mpp_exit(1);
    }

    mprint(0, 0, "total job given by [%lu, %lu) : %lu  seed is %016lx\n",
            start, stop, increment, seed);
    
    ulong job, min_job=ULONG_MAX, max_job=0, x, sum;

    sum = 0;
    while ((job = mpp_job_next(&mpp_job, threaded)) != MPP_JOB_NONE) {
      if (job < min_job)  min_job = job;
      if (job > max_job)  max_job = job;

      // work on job
      x = do_work(seed + job, work);
      sum ^= x;
    }

    min_job = mpp_min_long(min_job);
    max_job = mpp_max_long(max_job);
    mprint(0, 0, "overall job min:  %16lu\n", min_job);
    mprint(0, 0, "overall job max:  %16lu\n", max_job);

    mprint(MY_PROC, 2, "my sum %016lx\n", sum);
    sum = mpp_xor_long(sum);
    mprint(0, 0, "final xor %016lx\n", sum);
  }

  // waits for all PEs, then tears down mpp mode and exits
  mpp_util_end();
}
