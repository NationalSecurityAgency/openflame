#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <sys/select.h>
#include <math.h>
#include <time.h>

#include "mpp_utilV4.h"

#define ACTIMER_MODULE_NAME main
#include "actimer.h"

enum timers_e { global, job_loop };

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

#define SEC_PER_JOB 0.08  // 80 msec

uint64_t fake_work (uint64_t seed, double secs)

{
  double start = wall();
  double now=0.;
  brand_t br;

  brand_init(&br, seed);

  while (1) {
    now = wall();
    if ((now - start) >= secs)
      break;

#if   0  // select(1ms)
    select(0, NULL, NULL, NULL, &(struct timeval){ .tv_sec = 0, .tv_usec = 1000});
#elif 1  // work...
    long i;
    for (i = 0; i < 10000; i++)
      brand(&br);
#else    // just spin

#endif

  }

  return brand(&br);
}

int main(int argc, char *argv[])

{
  argc = mpp_util_init (argc, argv, mpp_init_null(0));
  actimer_start(global, 0);

  if ((argc < 2) || (argc > 3)) {
    mprint_np(0, 0, "%s total_work(PE secs) [eureka_time(wall secs)]\n", argv[0]);
    mprint_np(0, 0, "\t\n");
    mprint_np(0, 0, "\ttotal_work is distributed over all PEs\n");
    mprint_np(0, 0, "\teureka_time is elapsed time since program start\n");
    mprint_np(0, 0, "\t\n");
    // print MPP options and exit<-true
    mpp_usage(true);
  }

  static mpp_job_t        job;
  uint64_t                start       = 0;
  uint64_t                increment   = 1;
  uint64_t                stop        = atof(argv[1]) / SEC_PER_JOB;
  mpp_job_schedule        sch         = MPP_JOB_MARATHON();
  //mpp_job_schedule        sch         = MPP_JOB_BALANCE_CPUSEC(0.05);
  mpp_job_checkpoint      check       = MPP_JOB_CP_DISABLE();
  bool                    thread_safe = false;
  uint64_t                next;
  uint64_t                seed;
  int                     eureka_pe   = -1;
  double                  eureka_time = -1.0;
  brand_t                 br;

  mpp_job_init(&job, start, increment, stop, sch, check);

  seed = mpp_get_seed();         // per-PE seed
  seed = mpp_accum_long(seed);  // now all have same random seed
  brand_init(&br, seed);

  mprint(0, 0, "aggregate work is %lu PE seconds\n", stop);

  if (argc >= 3) {
    eureka_time  = wall();
    eureka_time += atof(argv[2]);
    eureka_pe    = brand(&br) % PROCS;

    mprint(eureka_pe, 0, "I will assert a eureka in ~ %.1f seconds\n", eureka_time-wall());
  }

  uint64_t count = 0;
  uint64_t intermediate = 0;
  actimer_start(job_loop, 0);
  while (MPP_JOB_NONE != (next = mpp_job_next (&job, thread_safe)))
  {
    if (MY_PROC == eureka_pe && wall() >= eureka_time) {
      mprint(MY_PROC, 0, "asserting euereka...\n");
      mpp_job_post_eureka(&job, false);
    }

    intermediate += fake_work(next, SEC_PER_JOB);
    count += 1;
  }

  actimer_stop(job_loop, 0, count);
  actimer_stop(global, 0, 1);

  double s_per_tick;
  double tick_per_job;

  s_per_tick   = actimer_measure_tick(0);
  if (actimer_get_work(job_loop) > 0)
    tick_per_job = actimer_get_time(job_loop) / actimer_get_work(job_loop);
  else
    tick_per_job = 0.;
  mprint(MY_PROC, 2, "s/tick = %8.3g  tick/job = %8.3g  s/job = %5.2f  on %lu steps\n",
          s_per_tick, tick_per_job, s_per_tick * tick_per_job, count);

  mpp_barrier(1);
  mprint(0, 0, "\nintermediate %016lx\n\n", intermediate);

  mpp_util_end();  // this exits (0 = normal, 99=eureka)
}

