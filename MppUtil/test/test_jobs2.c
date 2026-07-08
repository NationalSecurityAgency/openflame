#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/select.h>
#include <math.h>
#include <time.h>

#include "mpp_utilV4.h"

#define ACTIMER_MODULE_NAME main
#include "actimer.h"

//enum timers_e { global, job_loop };

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

#define NO_EUREKA _maskr(64)

static uint64_t
do_inner(bool *inner_eureka, uint64_t outer_job, uint64_t inner_all, uint64_t eureka_val)
{
  mpp_job_schedule   inner_sch = MPP_JOB_BALANCE_CPUSEC(1.0);  // ~1 sec per chunk
  mpp_job_checkpoint inner_cp  = MPP_JOB_CP_DISABLE();
  static mpp_job_t mpp_inner;

  if (mpp_job_init(&mpp_inner, 0, 1, inner_all, inner_sch, inner_cp) < 0) {
    mprint(0, 0, "ERROR: mpp_job_init failed\n");
    return 0;
  }
  
  uint64_t inner_job;
  uint64_t val = 0;
  uint64_t sum = 0;

  while (MPP_JOB_NONE != (inner_job = mpp_job_next(&mpp_inner, false))) {
    val = outer_job * inner_all + inner_job;

    //    mprint(MY_PROC, 0, "%016lx  o %016lx i %016lx\n", val, outer_job, inner_job);

    sum += val;
    if (val == eureka_val) {
      mprint(MY_PROC, 0, "eureka at job %016lx  o %016lx i %016lx\n", val, outer_job, inner_job);
      mpp_job_post_eureka(&mpp_inner, false);  // don't mpp_exit() right now...
      *inner_eureka = true;  // tell calling code
    }
  }

  mpp_barrier(1);
  
  return sum;
}

static int
do_outer(uint64_t cluster_size, uint64_t outer_all, uint64_t inner_all, uint64_t eureka_val)
{
  mpp_job_schedule   outer_sch = MPP_JOB_BALANCE_CHUNK(1);
  mpp_job_checkpoint outer_cp  = MPP_JOB_CP_DISABLE();
  static mpp_job_t mpp_outer;

  // setup the outer work

  if (mpp_job_init(&mpp_outer, 0, 1, outer_all, outer_sch, outer_cp) < 0) {
    mprint(0, 0, "ERROR: mpp_job_init failed\n");
    return -1;
  }

  // create the clusters
  bool       is_leader    = false;
  uint64_t   outer_job    = 0;
  uint64_t   sum_all      = 0;
  mpp_comm_t my_cluster;
  bool       inner_eureka = false;
  uint64_t   outer_count  = 0;

  if (mpp_comm_split(cluster_size, &my_cluster) < 0) {
    mprint(0, 0, "ERROR: split failed for size %ld\n", cluster_size);
    return -2;
  }

  // switch to clusters
  mpp_comm_push(my_cluster, true);
  if (0 == MY_PROC)  is_leader = true;
  else               is_leader = false;

  while (1) {
    // switch back to global context
    mpp_comm_pop(false);  // don't barrier (==async)

    if (inner_eureka) {
      if (is_leader) {
        mprint(MY_PROC, 0, "posting outer eureka...\n");
        mpp_job_post_eureka(&mpp_outer, false);  // don't mpp_exit() right now...
      }

      break;  // we are in global context as desired when exiting loop
    }

    if (is_leader)  outer_job = mpp_job_next(&mpp_outer, false);   // false -> _not_ thread-safe
    else            outer_job = 0;

    // switch back to cluster
    mpp_comm_push(my_cluster, false);  // don't barrier (==async)
    // distribute job
    outer_job = mpp_accum_long(outer_job);
    if (MPP_JOB_NONE == outer_job) {
      // we must return to global context when exiting loop
      mpp_comm_pop(false);
      break;  // finished
    }

    outer_count++;
    sum_all += do_inner(&inner_eureka, outer_job, inner_all, eureka_val);

    // wait for cluster to complete
    mpp_barrier(1);

    // the cluster is synchronous so must have a consistent view of inner_eureka
    inner_eureka = mpp_or_long(inner_eureka);
  }
  // Note: now back in global context
  mpp_barrier(1);

  sum_all = mpp_accum_long(sum_all);

  if (eureka_val == NO_EUREKA) {
    uint64_t sum2 = ((0 + outer_all*inner_all-1) * outer_all*inner_all) / 2;
    if ((2*sum_all) == (2*sum2)) {
      mprint(0, 0, "sum_all: CHECKS  %lu\n", sum_all);
    }
    else {
      mprint(0, 0, "sum_all: FAILURE  %lu != %lu\n", 2*sum_all, 2*sum2);
      return -3;
    }
  }

  if (is_leader)
    mprint(MY_PROC, 0, "my cluster did %6ld outer iters\n", outer_count);

  mpp_barrier(1);
  mpp_comm_destroy(&my_cluster);

  return 0;
}

int
main (int argc, char *argv[]) 
{
  uint64_t cluster_size = 0;
  uint64_t outer_all    = 0;
  uint64_t inner_all    = 0;
  double   eureka_prob  = 0.0;
  
  argc = mpp_util_init (argc, argv, mpp_init_null(0));
  //  actimer_start(global, 0);
  
  {
    int    opt;
    double bits;
    
    while ((opt = getopt(argc, argv, "c:o:i:p:h")) >= 0) {
      switch (opt) {
        
      case 'c':
        cluster_size = atol(optarg);
        break;
        
      case 'o':
        bits = atof(optarg);
        if (bits < 0. || bits >= 64.) {
          mprint_np(0, 0, "ERROR: #bits (%f) out of range!!\n", bits);
          goto USAGE;
        }
        outer_all = ceil(exp(log(2.0) * bits));
        break;
        
      case 'i':
        bits = atof(optarg);
        if (bits < 0. || bits >= 64.) {
          mprint_np(0, 0, "ERROR: #bits (%f) out of range!!\n", bits);
          goto USAGE;
        }
        inner_all = ceil(exp(log(2.0) * bits));
        break;
        
      case 'p':
        eureka_prob = atof(optarg);
        break;
        
      case 'h':
      default:
      USAGE:
        mprint_np(0, 0, "Usage:\t%s <args>\n", basename(argv[0]));
        mprint_np(0, 0,
                   "\t-c <int>   - cluster size\n"
                   "\t-o <float> - outer bits of work\n"
                   "\t-i <float> - inner bits of work\n"
                   "\t-p <float> - probability of this srun having a eureka\n"
                   "\t-h         - print usage\n"
                   "\t\n"
                  );
        
        // print MPP options and exit<-true
        mpp_usage(true);
        break;
      }
    }
  }

  uint64_t eureka_value = NO_EUREKA;
  uint64_t seed         = 0;
  brand_t  br;

  seed = mpp_accum_long(mpp_get_seed());  // identical seed on all PEs
  brand_init(&br, seed);

  {
    double p = dbrand(&br);

    if (p < eureka_prob)
      // pick a (consistent) eureka value
      eureka_value = floor(dbrand(&br) * outer_all * inner_all);
    mprint_np(0, 1, "p is %f  eureka_prob %f\n", p, eureka_prob);
  }

  mprint_np(0, 0, "cluster size %ld  outer 2^%.2f  inner 2^%2.f  seed %016lx  eureka_value %lx\n",
             cluster_size, log(outer_all) / log(2.0), log(inner_all) / log(2.0),
             seed, eureka_value);
  if (cluster_size <= 0 || outer_all <= 0 || inner_all <= 0 ||
      eureka_prob < 0. || eureka_prob > 1.) {
    mprint_np(0, 0, "ERROR: argument out of range!\n");
    goto USAGE;
  }

  do_outer(cluster_size, outer_all, inner_all, eureka_value);

  mpp_util_end();  // this exits (0 = normal, 99=eureka)
}
