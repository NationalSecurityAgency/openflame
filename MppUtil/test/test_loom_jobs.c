#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <time.h>

#include "mpp_utilV4.h"
// get loom-related functions
#include "mpp_utilV4_loom.h"

#define ACTIMER_MODULE_NAME main
#include "actimer.h"

enum timers_e { tm_job };

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

#define NO_RATE -99.0

void worker_fcn (mpp_job_t *mpp_job, uint64_t pe_seed, double min_secs,
                 double max_secs, double growth_per_sec, uint64_t *work_done_arr)

{
  uint64_t td_seed = pe_seed + loom_thread_id() * UINT64_C(0xb870a31aa0b30c83);
  brand_t br;
  brand_init(&br, td_seed);

  uint64_t data_sum = 0;
  uint64_t count    = 0;

  double start_time = wall();

  uint64_t job;
  while (MPP_JOB_NONE != (job = mpp_job_next(mpp_job, true))) {
    double now = wall();
    double done_time;

    {
      double growth_secs = (long) (now - start_time);  // quantized seconds
      double min;
      double max;

      min = min_secs * pow(growth_per_sec, growth_secs);
      max = max_secs * pow(growth_per_sec, growth_secs);
      // how many seconds of work do we want??
      done_time = now + min + dbrand(&br) * (max - min);
    }

    actimer_start(tm_job, 0);

    while (1) {
      const int iters = 10000;  // the basic quantum of brand() work
      int i;

      for (i = 0; i < iters; i++)
        data_sum ^= brand(&br);
      count++;
      now = wall();
      if (now >= done_time)
        break;
    }
    actimer_stop(tm_job, 0, 1);
  }

  if (NULL != work_done_arr)
    // store my count in location determined by my thread id:
    work_done_arr[loom_thread_id()] = count;

  if (MY_PROC < 5 || (MY_PROC+5) >= PROCS)
    // some report at level 0
    mprint(MY_PROC, 0, "count %8ld  sum %016lx\n", count, data_sum);
  else
    // all report at level 2
    mprint(MY_PROC, 2, "count %8ld  sum %016lx\n", count, data_sum);
}
LOOMIFY_PARALLEL(, worker_fcn, mpp_job_t *, mpp_job, uint64_t, pe_seed, double, min_secs,
                 double, max_secs, double, growth_per_sec, uint64_t *, work_done_arr)

int do_loom_jobs (uint64_t seed, uint64_t job_count, double min_secs,
                  double max_secs, double init_rate, double growth_per_sec)

{
  // MUST be static (same address on all PEs; also shared within local threads):
  static mpp_job_t mpp_job;

  if (mpp_job_init(&mpp_job, 0, 1, job_count, MPP_JOB_DEFAULT(), MPP_JOB_CP_DISABLE()) < 0)
    mpp_exit(1);

  if (NO_RATE != init_rate) {
    double   est_secs = 1.0e3;
    uint64_t est_work = init_rate * est_secs + 0.5;

    if (est_work > 0)
      mpp_job_history_set(&mpp_job, est_work, est_secs);
  }

  uint64_t *work_done_arr = malloc(loom_warp_size() * sizeof(*work_done_arr));

  {
    uint64_t error_count = 0;

    if (NULL == work_done_arr)
      error_count++;
    error_count = mpp_accum_long(error_count);
    if (error_count) {
      mprint(MY_PROC, 0, "ERROR: cannot proceed due to %ld errors\n", error_count);
      mpp_exit(1);
    }
  }
  uint64_t pe_seed = seed + MY_PROC * UINT64_C(0x5af582457f471f42);
  loom_enqueue_parallel(loom_warp_size(),
                         LOOM_TASK(worker_fcn, &mpp_job, pe_seed, min_secs, max_secs,
                                    growth_per_sec, work_done_arr)
                        );
  loom_wait();

  {
    int i;
    int n = loom_warp_size();
    long min = work_done_arr[0];
    long max = work_done_arr[0];

    for (i = 1; i < n; i++) {
      min = MIN(min, work_done_arr[i]);
      max = MAX(max, work_done_arr[i]);
    }
    min = mpp_min_long(min);
    max = mpp_max_long(max);

    long tot = mpp_accum_long(n);
    mprint_np(0, 0, "min work %10ld  max work %10ld  total threads %7ld\n", min, max, tot);
    if (min > 0)
      mprint_np(0, 0, "ratio of max:min is %.5f\n", max/(double)min);
    else
      mprint_np(0, 0, "WARNING: bad min\n");
  }

  if (NULL != work_done_arr) {
    free(work_done_arr);
    work_done_arr = NULL;
  }

  return 0;
}

int main (int argc, char *argv[])

{
  int      ret       = 0;
  uint64_t job_count = 0;
  uint64_t seed      = 0;
  bool     have_seed = false;

  double min_secs       = -1.0;
  double max_secs       = -1.0;
  double init_rate      = NO_RATE;
  double growth_per_sec = 1.0;

  loom_create(0, 0);
  
  // mpp init for loom with all threads registered for comms:
  argc = mpp_util_init(argc, argv, mpp_init_loom(MPP_THREAD_MULTIPLE, true));

  {
    int opt;

    while ((opt = getopt(argc, argv, "j:m:M:r:g:s:h")) >= 0) {
      switch (opt) {
      case 'j':
        job_count = pow(2.0, atof(optarg));  // 2^x jobs
        break;
        
      case 'm':
        min_secs = pow(2.0, atof(optarg));  // 2^x secs
        break;
        
      case 'M':
        max_secs = pow(2.0, atof(optarg));  // 2^x secs
        break;

      case 'r':
        init_rate = pow(2.0, atof(optarg));  // 2^x jobs / sec
        break;

      case 'g':
        growth_per_sec = pow(2.0, atof(optarg));
        break;
        
      case 's':
        seed = strtoul(optarg, NULL, 16);
        have_seed = true;
        break;
        
      case 'h':
      default:
      USAGE:
        mprint_np(0, 0, "Usage:\t%s <args>\n", basename(argv[0]));
        mprint_np(0, 0, "\t-j <float>   log_2(number of total jobs)\n");
        mprint_np(0, 0, "\t-m <float>   log_2(min secs per job)\n");
        mprint_np(0, 0, "\t-M <float>   log_2(max secs per job)\n");
        mprint_np(0, 0, "\t-r <float>   optional, init job history with rate of log_2(jobs/sec)\n");
        mprint_np(0, 0, "\t-g <float>   log_2(job growth factor per sec) - EXPERT\n");
        mprint_np(0, 0, "\t               0=flat, >0 = grows, <0 = decreases\n");
        mprint_np(0, 0, "\t-s <hex>     seed\n");
        mprint_np(0, 0, "\t\n");
        mprint_np(0, 0, "\tNote: Time per job will be uniform between min and max\n");
        mprint_np(0, 0, "\t      with growth (or decrease) each second if -g is non-zero.\n");
        mprint_np(0, 0, "\t      If -g >0 then it's possible for work to go to infinity.\n");
        mprint_np(0, 0, "\t\n");

        // print MPP options and exit<-true
        mpp_usage(true);
      }
    }
  }

  if (!have_seed) {
    seed = mpp_get_seed();
    have_seed = true;
  }

  mprint_np(0, 0, "\n");
  mprint_np(0, 0, "job count %ld  seed %016lx\n", job_count, seed);
  mprint_np(0, 0, "min_secs %9.3e  max_secs %9.3e  growth %9.3e\n",
             min_secs, max_secs, growth_per_sec);
  if (NO_RATE != init_rate)
    mprint_np(0, 0, "init job history rate as %9.3e\n", init_rate);
  mprint_np(0, 0, "\n");

  if (min_secs < 0 || max_secs <= 0.) {
    mprint_np(0, 0, "Must specify valid -m and -M options\n");
    goto USAGE;
  }
  if (job_count <= 0) {
    mprint_np(0, 0, "Must specify a positive number of jobs\n");
    goto USAGE;
  }
  if (growth_per_sec == 0.) {
    mprint_np(0, 0, "bogus value for growth\n");
    goto USAGE;
  }

  mpp_barrier(1);
  do_loom_jobs(seed, job_count, min_secs, max_secs, init_rate, growth_per_sec);
  mpp_barrier(1);

  mprint_np(0, 0, "calling mpp_util_fin then loom_destroy\n");
  ret = mpp_util_fin();
  loom_destroy(LOOM_CLEANUP);
  exit(ret);
}
