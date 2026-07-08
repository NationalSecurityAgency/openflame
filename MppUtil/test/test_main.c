#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <micro64.h>
#include <bitops.h>

#include <mpp_utilV4.h>
// get pthread helper functions too...
#include <mpp_utilV4_pthread.h>
// only needed for checking compilation of examples
#include <mpp_utilV4_loom.h>

#include <mpp_utilV4_profile.h>

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

//#include "mpp_utilV4_private.h"  // HACK: only for testing private functions, else disable

// floor(log_2(x))
// Note: returns -1 if x==0
static inline long
my_floor_log2 (ulong x) {
  return 63 - _leadz(x);  // uses knowledge of leadz being 64-bit
}

// ceil(log_2(x))
// Note: returns 64 if x==0 (but x==0 is not a valid input!)
//       returns 0  if x==1 (correct, but depends on x==0 case of floor_lg)

static inline long
my_ceil_log2 (ulong x) {
  return 1 + my_floor_log2(x-1);
}

int
do_cluster_jobs_test(char *name, mpp_comm_t my_cluster, ulong start, ulong incr, ulong stop)
{
#if 1
  static mpp_job_t mpp_job;
  ulong job;
  bool is_leader=false;

  mprint(0, 0, "%s: called with start %10ld  incr %10ld  stop %10ld\n", name,
          start, incr, stop);

  // we assume world context initially
  if (! mpp_comm_is_world(MPP_COMM_CURR)) {
    mprint(0, 0, "FAILED: must be called in world context\n");
    return -1;
  }

  // setup the work (world context)
  if (mpp_job_init(&mpp_job, start, incr, stop, MPP_JOB_DEFAULT(), MPP_JOB_CP_DISABLE())) {
    mprint(0, 0, "mpp_job_init failed\n");
    return -1;
  }

  // Note: to asynchronously distribute work across cluster leaders,
  // it's safe to disable the barriers in push/pop

  // switch to cluster
  mpp_comm_push(my_cluster, true);
  // figure out the leaders
  if (0 == MY_PROC)  is_leader = true;
  else               is_leader = false;

  while (1) {
    // switch back to global context (async with respect to other clusters)
    mpp_comm_pop(false);
    if (is_leader) {
      // get global work
      job = mpp_job_next(&mpp_job, false);
    }
    else {
      job = 0;
    }
    
    // switch to cluster (async) and distribute to workers
    mpp_comm_push(my_cluster, false);
    job = mpp_accum_long(job);
    if (job != MPP_JOB_NONE) {
      mprint(MY_PROC, 0, "working on %10ld %s\n", job, (is_leader) ? "LEADER" : "");
    }
    else {
      break;  // work is done
    }

    // wait for cluster to complete
    mpp_barrier(1);
  }

  // all return to world
  mpp_comm_pop(true);
#endif

  return 0;
}

static int
do_jobs_test (char *name, ulong start, ulong incr, ulong stop)
{
#if 1
  long i;
  ulong job, sum, cnt, cnt2, sum2;
  static mpp_job_t mpp_job;
#if MPP_USE_SHMEM
#define SCH_NUM 5
  mpp_job_schedule sch[SCH_NUM] = {
    // Note: on Cray case 3 was a chunk size of 10k
    //       increased to 10m for (slow) mellanox shmem
    MPP_JOB_CYCLIC(), MPP_JOB_BLOCKED(), MPP_JOB_BALANCE_CPUSEC(0.0),
    MPP_JOB_BALANCE_CHUNK(10000000), MPP_JOB_MARATHON()
  };

#elif 1
#define SCH_NUM 3
  mpp_job_schedule sch[SCH_NUM] = {
    MPP_JOB_CYCLIC(), MPP_JOB_BLOCKED(), MPP_JOB_MARATHON()
  };
#else
#define SCH_NUM 4
  mpp_job_schedule sch[SCH_NUM] = {
    MPP_JOB_CYCLIC(), MPP_JOB_BLOCKED(), MPP_JOB_MARATHON(), MPP_JOB_BALANCE_CPUSEC(0.0)
  };

#endif

  for (i = 0; i < SCH_NUM; ++i) {
    //if (i != 2)  continue;  // HACK

    char *sch_name=NULL;
    switch (sch[i].mode) {
      case MPP_JOB_DEFAULT_MODE:   sch_name = "default";    break;
      case MPP_JOB_CYCLIC_MODE:    sch_name = "cyclic";     break;
      case MPP_JOB_BLOCKED_MODE:   sch_name = "blocked";    break;
      case MPP_JOB_BALANCE_MODE:   sch_name = "balance";    break;

      case MPP_JOB_MARATHON_MODE:  sch_name = "marathon";
        // some env. vars. must be set...
        if (NULL == getenv("MARATHON_UNIT_ID"))
          continue;
        break;
        
      default:                     sch_name = "???????";    break;
    }

    mpp_job_checkpoint check;
    char path[100];
    
    // filename depends on name, mode plus id (lead PE + internal communicator id)
    snprintf(path, sizeof(path), "checkpoint.%s.%ld.%ld",
             name, i, mpp_comm_id(MPP_COMM_CURR));
    
    // only checkpoint balance mode
    if (sch[i].mode == MPP_JOB_BALANCE_MODE) {
      double minutes = 0.5;

      mprint(0, 0, "checkpoint every %.2f minutes to %s\n", minutes, path);
      //stop *= 10;  // HACK
      check = MPP_JOB_CP_ENABLE(path, minutes);
    }
    else {
      check = MPP_JOB_CP_DISABLE();
    }
      
    mprint(0, 0, "%s: running case %ld schedule %-8s  checkpoint %-3s\n",
            name, i, sch_name, (check.mins==0.) ? "off" : "on");

    if (mpp_job_init(&mpp_job, start, incr, stop, sch[i], check)) {
      mprint(0, 0, "mpp_job_init failed for i %ld\n", i);
      return -1;
    }

    sum = 0;
    cnt = 0;
    //while ((job = mpp_job_next(&mpp_job, true)) != MPP_JOB_NONE) {
    while ((job = mpp_job_next(&mpp_job, false)) != MPP_JOB_NONE) {
      cnt += 1;
      sum += job;

      if (0 && 5555555==job) {
        mpp_job_post_eureka(&mpp_job, false);
        //mpp_job_set_eureka(&mpp_job, true);
        mprint(MY_PROC, 0, "eureka (%lu)\n", job);
        break;
      }
    }
    if (1) {
      // collective: force final disposition on job (dynamic modes only)
      mpp_job_fin(&mpp_job);
    }

    cnt = mpp_accum_long(cnt);
    sum = mpp_accum_long(sum);

    //#if MPP_MIMD
#if 1
    if (start < stop) {
      cnt2 = 1 + (stop-1 - start) / incr;
      if (MPP_JOB_MARATHON_MODE == sch[i].mode) {
        if      (cnt < cnt2)
          mprint(0, 0,       "%-6s: CHECKS (partial)\n", name);
        else if (cnt == cnt2)
          mprint(MY_PROC, 0, "%-6s: FAILURE (or not run under marathon) - cnt %lu == cnt2 %lu\n",
                  name, cnt, cnt2);
        else {
          mprint(MY_PROC, 0, "%-6s: FAILURE - cnt %lu > cnt2 %lu\n", name, cnt, cnt2);
        }
      }
      else {
        if (cnt != cnt2)
          mprint(MY_PROC, 0, "%-6s: FAILURE - cnt %lu != cnt2 %lu\n", name, cnt, cnt2);
        sum2 = (cnt * (start + start + (cnt-1) * incr)) / 2;
        if      (sum == sum2)
          mprint(0, 0,       "%-6s: CHECKS    %lu %lu\n", name, sum, sum2);
        else if ((2*sum) == (2*sum2))
          mprint(0, 0,       "%-6s: CHECKS(2) %lu %lu\n", name, sum, sum2);
        else
          mprint(MY_PROC, 0, "%-6s: FAILURE - sum %lu  sum2 %lu\n", name, sum, sum2);
      }
    }
#endif

    mpp_barrier(1);
  }
#endif
  return 0;
}

static int
do_jobs_chunk_test (char *name, ulong start, ulong incr, ulong stop)
{
  ulong job, sum, cnt, cnt2, sum2;
  static mpp_job_t mpp_job;
  mpp_job_chunk_t ch;

  if (mpp_job_init(&mpp_job, start, incr, stop, MPP_JOB_DEFAULT(), MPP_JOB_CP_DISABLE()) < 0) {
    mprint(0, 0, "mpp_job_init failed\n");
    return -1;
  }

  sum = 0;
  cnt = 0;
  while (1) {
    //ch = mpp_job_next_chunk(&mpp_job, false, 1.0e3, 1.0e9);
    ch = mpp_job_next_chunk(&mpp_job, false, 0, 0);
    if (ch.start >= ch.stop) {
      mprint(0, 1, "done\n");
      break;
    }
    // work on the chunk/interval
    for (job = ch.start; job < ch.stop; job+=ch.increment) {
      cnt += 1;
      sum += job;
      //mprint(MY_PROC, 2, "ZZZ %8ld\n", job);
      if (0 && 5555555==job) {
        mpp_job_post_eureka(&mpp_job, false);
        //mpp_job_set_eureka(&mpp_job, true);
        mprint(MY_PROC, 0, "eureka (%lu)\n", job);
        break;
      }
    }
  }

  cnt = mpp_accum_long(cnt);
  sum = mpp_accum_long(sum);

#if 1
  if (start < stop) {
    cnt2 = 1 + (stop-1 - start) / incr;
    if (cnt != cnt2)
      mprint(MY_PROC, 0, "%-6s: FAILURE - cnt %lu != cnt2 %lu\n", name, cnt, cnt2);
    sum2 = (cnt * (start + start + (cnt-1) * incr)) / 2;
    if      (sum == sum2)
      mprint(0, 0,       "%-6s: CHECKS    %lu %lu\n", name, sum, sum2);
    else if ((2*sum) == (2*sum2))
      mprint(0, 0,       "%-6s: CHECKS(2) %lu %lu\n", name, sum, sum2);
    else
      mprint(MY_PROC, 0, "%-6s: FAILURE - sum %lu  sum2 %lu\n", name, sum, sum2);
  }
#endif
  
  mpp_barrier(1);
  
  return 0;
}

// all PEs have distinct seeds

static int
do_event_test (char *name, long seed)
{
  int pe;
  brand_t br;
  static long event=-1;

  mpp_barrier(1);
  mpp_clear_event(&event);
  mpp_barrier(1);

  // get a shared seed
  seed = mpp_accum_long(seed);
  brand_init(&br, seed);

  // flip a coin
  if (0 || dbrand(&br) > .5)  pe = brand(&br) % PROCS;  // guy who will set event
  else                        pe = -1;                  // no event

  if (pe == MY_PROC)
    mpp_set_event(&event);

  mpp_barrier(1);
  int ret = mpp_test_event(&event);
  if ((pe >= 0 && ret) || (pe < 0 && !ret))
    mprint(0, 0, "%-6s: SUCCESS(%d)\n", name, ret);
  else
    mprint(SELF, 0, "%-6s: FAILURE(%d)\n", name, ret);

  mpp_barrier(1);

  return 0;
}

// all PEs have distinct seeds

static int
do_accumv_test (const char *name, long seed)
{
  long nerr = 0;
  brand_t br;
#define ACCUMV_LEN  (1<<17)
  static long arr[ACCUMV_LEN];

  if (NULL == name)  name = "unknown";
  mprint(0, 1, "%s: entering routine\n", name);

  if (0 == mpp_mimd() && PROCS > 1) {
    mprint(0, 0, "skipping...\n");
    return -1;
  }

  // test mprint_all on emtpy string...
  mprint_all(0, "");
  mprint_all(0, "\n");

  if (PROCS > ACCUMV_LEN) {
    mprint(0, 0, "ran out of space in test setup (%ld > %d)\n", PROCS, ACCUMV_LEN);
    return -2;
  }

  // get a shared seed and initialize
  seed = mpp_accum_long(seed);
  mprint_all(1, "shared seed is %016lx\n", seed);
  brand_init(&br, seed);
  
  {
    double da = mpp_accum_double(1.0 + MY_PROC);
    double dx = mpp_max_double(  1.0 + MY_PROC);
    double dn = mpp_min_double(  1.0 + MY_PROC);
    mprint_world(0, 1,
                 "%6ld PROCS:  dreduce(1.+MY_PROC)  %10.1f [+]  %10.1f [>]  %10.1f [<]\n",
                 PROCS, da, dx, dn);
    long pe_sum = ((1 + PROCS) * PROCS) / 2;
    if (da != pe_sum)  ++nerr;
    if (dx != PROCS)   ++nerr;
    if (dn != 1.0)     ++nerr;
  }
#if (0 == MPP_USE_MPI || defined(OMPI_MAJOR_VERSION) || defined(MVAPICH2_VERSION))
  // Note: on mpich in 2023, reduction of long doubles were not supported
  //       (but confusingly mvapich2 also defines MPICH_VERSION)
  {
    long double lda = mpp_accum_longdouble(1.0 + MY_PROC);
    long double ldx = mpp_max_longdouble(  1.0 + MY_PROC);
    long double ldn = mpp_min_longdouble(  1.0 + MY_PROC);
    mprint_world(0, 1,
                 "%6ld PROCS: ldreduce(1.+MY_PROC)  %10.1Lf [+]  %10.1Lf [>]  %10.1Lf [<]\n",
                 PROCS, lda, ldx, ldn);
    long pe_sum = ((1 + PROCS) * PROCS) / 2;
    if (lda != pe_sum)  ++nerr;
    if (ldx != PROCS)   ++nerr;
    if (ldn != 1.0)     ++nerr;
  }
#endif
  
#if 0
  // each PE writes the same sequence, but at an offset
  long sum = 0;
  for (long i = 0; i < ACCUMV_LEN; ++i) {
    if (i < PROCS) {
      long x = brand(&br);
      arr[(i+MY_PROC) % PROCS] = x;
      sum += x;
    }
    else {
      arr[i] = arr[i - PROCS];
    }
  }
  //mprint(MY_PROC, 0, "%-6s: %016lx\n", name, sum);

  mpp_accumv_long(arr, arr, ACCUMV_LEN);

  for (long i = 0; i < ACCUMV_LEN; ++i) 
    nerr += (sum == arr[i]) ? 0 : 1;
  if (0 && 0==MY_PROC && nerr > 0) {
    for (i = 0; i < 100; ++i)
      printf("arr[%2ld] = %016lx  sum %016lx  diff %016lx\n", i, arr[i], sum, arr[i]^sum);
  }
#else
  // each PE writes nearly the same sequence
  for (long i = 0; i < ACCUMV_LEN; ++i)
    arr[i] = brand(&br) + MY_PROC;
  
  mpp_accumv_long(arr, arr, ACCUMV_LEN);

  // reset brand
  brand_init(&br, seed);
  // compute sum of PE numbers
  long pe_sum = ((0 + PROCS-1) * PROCS) / 2;
  for (long i = 0; i < ACCUMV_LEN; ++i) {
    long x = PROCS * brand(&br) + pe_sum;
    nerr += (arr[i] == x) ? 0 : 1;
    if (0 && (arr[i] != x)) {
      mprint(MY_PROC, 0, "%6ld  expected %ld got %ld  diff %ld\n", i, x, arr[i], x-arr[i]);
    }
  }
#endif
  if (nerr > 0)
    mprint(MY_PROC, 0, "ERROR: %ld mismatches for %s\n", nerr, name);

  nerr = mpp_accum_long(nerr);
  mprint(0, 0, "%-6s: %s\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");

  return 0;
}

static void 
make_perm (long n, int32_t *perm, brand_t *br)
{
  // exchange algorithm
  long i, j, k;

  perm[0] = 0;
  for (i = 1; i < n; ++i) {
    j = brand(br) % (i+1);
    if (j < i) {
      k = perm[j];
      perm[j] = i;
      perm[i] = k;
    }
    else {
      perm[i] = i;
    }
  }
}

// all PEs have distinct seeds

static int
do_equalv_test (const char *name, long seed)
{
//  return 0;
  
  long nerr = 0;
  brand_t our_br;
  brand_t my_br;
#define EQUALV_LEN  (1<<10)
  static long arr[EQUALV_LEN];
  bool out_arr[EQUALV_LEN];

  if (NULL == name)  name = "unknown";
  mprint(0, 1, "%s: entering routine\n", name);

  if (0 == mpp_mimd() && PROCS > 1) {
    mprint(0, 0, "skipping...\n");
    return -1;
  }

  brand_init(&my_br, seed);
  brand_init(&our_br, mpp_accum_long(seed));

  int test_count = 200;
  while (test_count-- > 0) {
    size_t len = 1 + (brand(&our_br) % (EQUALV_LEN - 1));   // random positive length
    bool all_equal = dbrand(&our_br) <= 0.2;                // 20% all equal
    bool *out = (dbrand(&our_br) <= 0.8) ? out_arr : NULL;  // 80% with vector of outputs

    long i;
    long equal_count = 0;

    if (1 == PROCS)
      all_equal = true; // only possible case...

    if (all_equal) {
      for (i = 0; i < len; ++i)
        arr[i] = brand(&our_br);
      equal_count = len;
    }
    else {
      for (i = 0; i < len; ++i) {
        if (dbrand(&our_br) <= 0.5) {
          arr[i] = brand(&our_br);  // ~50% equal
          equal_count++;
        }
        else {
          arr[i] = brand(&my_br);  // ~50% (probably) not equal
        }
        //mprint(MY_PROC, 0, "xxx arr[%4ld] = %016lx\n", i, arr[i]);
      }
    }

    //mprint_all(1, "equalv with %d %s %zd\n", all_equal, (NULL == out) ? "NULL" : "    ", len);

    bool ret = mpp_equalv_long(out, arr, len);

    long j = 0;
    if (out) {
      for (i = 0; i < len; ++i)
        j += (out[i] == true);
    }
    else if (ret == true) {
      j = len;
    }
    else {
      j = -1;  // don't know
    }

    if (all_equal) {
      if (j != equal_count) {
        mprint(MY_PROC, 1, "ERROR: test %d - all_equal but j %ld  count  %ld  len %ld\n",
               test_count, j, equal_count, len);
        nerr++;
      }
      if (!ret) {
        mprint(MY_PROC, 1, "ERROR: test %d - all_equal but ret %d  len %ld\n",
               test_count, ret, len);
        nerr++;
      }
    }
    else if (j >= 0) {
      if (j < equal_count) {
        mprint(MY_PROC, 1, "ERROR: test %d - j %ld < count %ld  len %ld\n",
               test_count, j, equal_count, len);
        nerr++;
      }
      else if (j != equal_count)
        mprint(MY_PROC, 0, "WARNING: test %d - expected %ld equal, got %ld\n",
               test_count, equal_count, j);
    }
    if (ret == true && equal_count != len) {
      mprint(MY_PROC, 0, "ERROR: test %d - ret %d  count %ld  len %ld\n",
             test_count, ret, equal_count, len);
      nerr++;
    }
    if (ret == false && equal_count == len) {
      mprint(MY_PROC, 0, "ERROR: test %d - ret %d  count %ld  len %ld\n",
             test_count, ret, equal_count, len);
      nerr++;
    }
  }

  if (nerr > 0)
    mprint(MY_PROC, 0, "ERROR: %ld errors\n", nerr);

  nerr = mpp_accum_long(nerr);
  mprint(0, 0, "%-6s: %s\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");

  return 0;
}

static int
do_scan_test (const char *name, long seed)
{
  if (NULL == name)  name = "unknown";
  mprint(0, 1, "%s: entering routine\n", name);

  if (0 == mpp_mimd() && PROCS > 1) {
    mprint(0, 0, "skipping...\n");
    return -1;
  }

  // get a shared seed and initialize
  seed = mpp_accum_long(seed);
  mprint_all(2, "shared seed is %016lx\n", seed);
  brand_t br;
  brand_init(&br, seed);

  // for now, let's just scan 0 to n-1 by sum
  ulong x;
  long bias;
  long in;
  long li_ans;
  long lx_ans;
  long di_ans;
  long expect;
  long nerr;
  const double scale = 16384.;
  
  x      = brand(&br);
  bias   = (x & _maskl(1)) ? -(x & _maskr(16)) : (x & _maskr(16));
  in     = (0 == MY_PROC) ? bias : MY_PROC;
  li_ans = mpp_scan_sum_long(in, mpp_inclusive);
  di_ans = mpp_scan_sum_double(in * scale, mpp_inclusive);
  //di_ans = mpp_scan_sum_double(nan(""), mpp_inclusive);  // for testing NaN detection
  expect = bias + ((long)MY_PROC * (long)(1+MY_PROC)) / 2;
  lx_ans = mpp_scan_sum_long(in, mpp_exclusive);
  
  nerr = 0;
  if (expect != li_ans) {
    mprint(MY_PROC, 1, "ERROR: expected %ld got %ld (rPe %ld)\n", expect, li_ans, MY_PROC);
    nerr++;
  }
  nerr = mpp_accum_long(nerr);
  if (nerr > 0)
    mprint(0, 0, "ERROR: scan (sum_long) reports %ld bad results of %ld\n", nerr, (long)PROCS);
  mprint(0, 0, "%-6s: %s (sum_long)\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");

  nerr = 0;
  if (expect*scale != di_ans) {
    mprint(MY_PROC, 1, "ERROR: expected %.1f got %ld (rPe %ld)\n", expect*scale, di_ans, MY_PROC);
    nerr++;
  }
  nerr = mpp_accum_long(nerr);
  if (nerr > 0)
    mprint(0, 0, "ERROR: scan (sum_double) reports %ld bad results of %ld\n", nerr, (long)PROCS);
  mprint(0, 0, "%-6s: %s (sum_double)\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");

  nerr = 0;
  if ((lx_ans + in) != li_ans) {
    mprint(MY_PROC, 1, "ERROR: %ld + %ld != %ld\n", lx_ans, in, li_ans);
    nerr++;
  }
  nerr = mpp_accum_long(nerr);
  if (nerr > 0)
    mprint(0, 0, "ERROR: exclusive scan disagrees - %ld of %ld\n", nerr, (long)PROCS);
  mprint(0, 0, "%-6s: %s (sum_long exclusve)\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");

  // all PEs make an identical perm
  int32_t perm[PROCS];
  make_perm(PROCS, perm, &br);
  bias = -PROCS/2;

  // max
  li_ans = mpp_scan_max_long(perm[MY_PROC] + bias, mpp_inclusive);
  expect = perm[0] + bias;
  for (int i = 1; i <= MY_PROC; ++i)
    expect = MAX(expect, perm[i] + bias);
  nerr = 0;
  if (expect != li_ans) {
    mprint(MY_PROC, 1, "ERROR: expected %ld got %ld (rPe %ld)\n", expect, li_ans, MY_PROC);
    nerr++;
  }
  nerr = mpp_accum_long(nerr);
  if (nerr > 0)
    mprint(0, 0, "ERROR: scan (max_long) reports %ld bad results of %ld\n", nerr, (long)PROCS);
  mprint(0, 0, "%-6s: %s (max_long)\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");
  mprint_all(0, "scan max long is %ld\n", li_ans);

  // all PEs make an identical perm
  make_perm(PROCS, perm, &br);
  bias = -PROCS/2;

  // min
  li_ans = mpp_scan_min_long(perm[MY_PROC] + bias, mpp_inclusive);
  expect = perm[0] + bias;
  for (int i = 1; i <= MY_PROC; ++i)
    expect = MIN(expect, perm[i] + bias);
  nerr = 0;
  if (expect != li_ans) {
    mprint(MY_PROC, 1, "ERROR: expected %ld got %ld (rPe %ld)\n", expect, li_ans, MY_PROC);
    nerr++;
  }
  nerr = mpp_accum_long(nerr);
  if (nerr > 0)
    mprint(0, 0, "ERROR: scan (min_long) reports %ld bad results of %ld\n", nerr, (long)PROCS);
  mprint(0, 0, "%-6s: %s (max_long)\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");
  mprint_all(0, "scan min long is %ld\n", li_ans);

  // xor
  x      = brand(&br);
  bias   = x;
  in     = (0 == MY_PROC) ? bias : MY_PROC;
  li_ans = mpp_scan_xor_long(in, mpp_inclusive);
  lx_ans = mpp_scan_xor_long(in, mpp_exclusive);

  // compute expected case for inclusive scan
  expect = bias;
  for (int i = 1; i <= MY_PROC; ++i)
    expect ^= i;

  nerr = 0;
  if (expect != li_ans) {
    mprint(MY_PROC, 1, "ERROR: expected %016lx got %016lx diff %lx (rPe %ld)\n",
           expect, li_ans, expect^li_ans, MY_PROC);
    nerr++;
  }
  nerr = mpp_accum_long(nerr);
  if (nerr > 0)
    mprint(0, 0, "ERROR: scan (xor_long) reports %ld bad results of %ld\n", nerr, (long)PROCS);
  mprint(0, 0, "%-6s: %s (xor_long)\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");

  nerr = 0;
  if ((lx_ans ^ in) != li_ans) {
    mprint(MY_PROC, 1, "ERROR: %ld ^ %ld != %ld\n", lx_ans, in, li_ans);
    nerr++;
  }
  nerr = mpp_accum_long(nerr);
  if (nerr > 0)
    mprint(0, 0, "ERROR: exclusive scan disagrees - %ld of %ld\n", nerr, (long)PROCS);
  mprint(0, 0, "%-6s: %s (xor_long exclusve)\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");
  
  return 0;
}

// all PEs have distinct seeds

static int
do_bcast_test (char *name, const long seed)
{
  ulong root;
  long i, nerr=0;
  brand_t br;
#define BCAST_LEN  1024
  static ulong arr[BCAST_LEN];

  if (NULL == name)  name = "unknown";
  mprint(0, 1, "%s: entering routine\n", name);

  if (0 == mpp_mimd() && PROCS > 1) {
    mprint(0, 0, "skipping...\n");
    return -1;
  }

  // get a shared seed
  const ulong shared_seed = mpp_accum_long(seed);
  // initialize with shared_seed + MY_PROC
  brand_init(&br, shared_seed + MY_PROC);
  // pick a random root pe (same choice on all PEs)
  root  = brand(&br) & _maskr(63);
  root  = mpp_accum_long(root);
  root %= PROCS;

  // each PE makes its own random stream
  for (i = 0; i < BCAST_LEN; ++i) 
    arr[i] = brand(&br);

  mprint(root, 0, "\n");
  mprint(root, 0, "%-6s: root pe reports size is %d\n", name, BCAST_LEN);
  
#if 1
  mpp_broadcast64(&arr[0],   BCAST_LEN, root);
#else
  mpp_broadcast32(&arr[0], 2*BCAST_LEN, root);
#endif
  mprint(MY_PROC, 1, "%s: after bcast\n", name);

  // now check
  brand_init(&br, shared_seed + root);
  brand(&br);  // eat one word (corr. to picking root above)

  nerr = 0;
  for (i = 0; i < BCAST_LEN; ++i) 
    nerr += (brand(&br) == arr[i]) ? 0 : 1;
  if (nerr > 0)
    mprint(MY_PROC, 0, "ERROR: %ld mismatches\n", nerr);

  nerr = mpp_accum_long(nerr);
  mprint(0, 0, "%-6s[aligned  ]: %s\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");

  // do unaligned test
  nerr = 0;
  {
    long align, nbytes;

    for (align = 0; align < 4; align++)
      for (nbytes = 0; nbytes < 128; nbytes++) {
        uchar *dst, bval, ival;
        ulong tot = sizeof(arr);

        dst  = (uchar *)arr;
        dst += align;

        bval = brand(&br) & 0xff;  // broadcast value
        ival = bval ^ 0xff;         // idle value
        //mprint(0, 0,"bcast value %02x  idle value %02x\n", (int)bval, (int)ival);

        if (root == MY_PROC)  memset(arr, bval, tot);
        else                  memset(arr, ival, tot);

        mpp_broadcastmem(dst, nbytes, root);

        // now check
        dst = (uchar *)arr;
        if (root == MY_PROC) {
          for (i = 0; i < tot;          ++i)  if (dst[i] != bval)  nerr++;
        }
        else {
          for (i = 0; i < align;        ++i)  if (dst[i] != ival)  nerr++;
          for (     ; i < align+nbytes; ++i)  if (dst[i] != bval)  nerr++;
          for (     ; i < tot;          ++i)  if (dst[i] != ival)  nerr++;
        }
      }
    if (nerr > 0)
      mprint(MY_PROC, 0, "ERROR(1): %ld mismatches\n", nerr);
  }

#if MPP_USE_MPI
  // test that arrays do not need to be symmetric for MPI
  {
    long align  = MY_PROC % 4;
    long nbytes = 128;
    
    uchar *dst, bval, ival;
    ulong tot = sizeof(arr);
    
    dst  = (uchar *)arr;
    dst += align;
    
    bval = brand(&br) & 0xff;  // broadcast value
    ival = bval ^ 0xff;         // idle value
    //mprint(0, 0,"bcast value %02x  idle value %02x\n", (int)bval, (int)ival);
    
    if (root == MY_PROC)  memset(arr, bval, tot);
    else                  memset(arr, ival, tot);
    
    mpp_broadcastmem(dst, nbytes, root);
    
    // now check
    dst = (uchar *)arr;
    if (root == MY_PROC) {
      for (i = 0; i < tot;          ++i)  if (dst[i] != bval)  nerr++;
    }
    else {
      for (i = 0; i < align;        ++i)  if (dst[i] != ival)  nerr++;
      for (     ; i < align+nbytes; ++i)  if (dst[i] != bval)  nerr++;
      for (     ; i < tot;          ++i)  if (dst[i] != ival)  nerr++;
    }
    if (nerr > 0)
      mprint(MY_PROC, 0, "ERROR(2): %ld mismatches\n", nerr);
  }
#endif

  nerr = mpp_accum_long(nerr);
  mprint(0, 0, "%-6s[unaligned]: %s\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");

  // do string test
  {
    char orig[] = "broadcast_test";
    char bstr[] = "XXXXXXXXXXXXXXXXXXXXXXXXX";
    size_t b_ret;
    
    if (root == MY_PROC)
      strncpy(bstr, orig, sizeof(bstr));
    b_ret = mpp_buffered_broadcast_string(bstr, root);

    nerr = 0;
    if (b_ret != strlen(bstr))  nerr++;
    if (b_ret != strlen(orig))  nerr++;
    if (0 != strncmp(bstr, orig, sizeof(orig)))  nerr++;
    nerr = mpp_accum_long(nerr);
    mprint(0, 0, "%-6s[string   ]: %s\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");
  }

  {
    // test of buffered broadcastmem
    //
    // initialize with shared_seed + MY_PROC
    brand_init(&br, shared_seed + MY_PROC);
    // pick a random root pe (same choice on all PEs)
    root  = brand(&br) & _maskr(63);
    root  = mpp_accum_long(root);
    root %= PROCS;
    
    // let's have ~2/3rds of the guys with output buffers
    const size_t len = 4.603e6;  // 4.603 MB
    uint64_t *dst = NULL;
    double rand = dbrand(&br);
    if (rand < 0.666667 || MY_PROC == root)
      dst = malloc(len * sizeof(*dst));
    
    if (dst) {
      // each PE makes its own random stream
      for (i = 0; i < len; ++i) 
        dst[i] = brand(&br);
    }

    mpp_buffered_broadcastmem(&dst[0], len*sizeof(*dst), root);

    // now check
    brand_init(&br, shared_seed + root);
    brand(&br);  // used to compute root above
    brand(&br);  // used to decide choice of dst allocation above

    nerr = 0;
    if (dst) {
      for (i = 0; i < len; ++i)
        nerr += (brand(&br) == dst[i]) ? 0 : 1;
      if (nerr > 0)
        mprint(MY_PROC, 0, "ERROR: %ld mismatches\n", nerr);
    }
    nerr = mpp_accum_long(nerr);
    mprint(0, 0, "%-6s[buffered ]: %s\n", name, (0 == nerr) ? "SUCCESS" : "FAILURE");
    
    // cleanup
    if (dst)
      free(dst);
  }

  return 0;
}

// all PEs have distinct seeds

static int
do_file_test        (char *name, long seed)
{
  int ret;
  struct stat sbuf;

  if (NULL == name)  name = "unknown";
  mprint(0, 1, "%s: entering routine\n", name);

  // stat some random non-existent file
  ret = mpp_stat("/asfadfasdfafadf/asdf", &sbuf);
  if (ret == 0)  mprint(MY_PROC, 0, "FAILED(1): %d\n", ret);
  else           mprint(0,       0, "SUCCESS\n");
 
  return 0;
}

void test_vmfprint (FILE *fp, const char *format, ...)
#ifdef __GNUC__
  __attribute__ ((format (printf, 2, 3)))
#endif
  ;

void
test_vmfprint (FILE *fp, const char *format, ...)
{
  va_list vargs;

  va_start(vargs, format);
  vmfprint(fp, 0, 0, format, vargs);
  va_end(vargs);
}

static void *
pthread_test (void *args)
{
  mprint(0, 0, "mpp_tid() returns %ld\n", mpp_tid());
  return NULL;
}

#include <pthread.h>

static int
do_pthread_test (int nthreads)
{
  int i;
  pthread_t thread_arr[nthreads-1];

  // spawn n-1
  for (i = 0; i < nthreads-1; ++i)
    pthread_create(&thread_arr[i], NULL, pthread_test, NULL);

  pthread_test(NULL);  // main thread

  // join n-1
  for (i = 0; i < nthreads-1; ++i)
    pthread_join(thread_arr[i], NULL);

  return 0;
}

// all PEs have distinct seeds

static void
do_3D_test (long seed)
{
  mpp_comm_t commX = MPP_COMM_NULL;
  mpp_comm_t commY = MPP_COMM_NULL;
  mpp_comm_t commZ = MPP_COMM_NULL;

  // how many powers-of-2 can we pick off?
  int  tz = _trailz(1L << my_ceil_log2(PROCS));
  long x  = 1L << (tz/2);
  long y  = 1L << (tz - tz/2);
  long z  = PROCS / x / y;

  // try to balance things out...
  while (z < x && z < y && (x > 2 || y > 2)) {
    if (x > y) {
      x /= 2;
    }
    else {
      y /= 2;
    }
    z  = PROCS / x / y;
  }

  mprint_np(0, 0, "split3D on %ld x %ld x %ld   PROCS %ld\n", x, y, z, PROCS);
  if (mpp_comm_split3D(x, y, &commX, &commY, &commZ)) {
    mprint(0, 0, "ERROR: 3D split failed!\n");
    mpp_nanosleep(1.0e8);
    mpp_exit(1);
  }
  mprint_np(0, 0, "split3D: SUCCESS\n");

  mpp_comm_push(commX, true);
  mprint_all(0, "hello from commX\n");
  do_bcast_test( "X", seed);
  do_accumv_test("X", seed);
  do_equalv_test("X", seed);
  do_scan_test(  "X", seed);
  do_event_test( "X", seed);
  mpp_comm_pop(true);
  
  mpp_comm_push(commY, true);
  mprint_all(0, "hello from commY\n");
  do_bcast_test( "Y", seed);
  do_accumv_test("Y", seed);
  do_equalv_test("Y", seed);
  do_scan_test(  "Y", seed);
  do_event_test( "Y", seed);
  mpp_comm_pop(true);
  
  mpp_comm_push(commZ, true);
  mprint_all(0, "hello from commZ\n");
  do_bcast_test( "Z", seed);
  do_accumv_test("Z", seed);
  do_equalv_test("Z", seed);
  do_scan_test(  "Z", seed);
  do_event_test( "Z", seed);
  mpp_comm_pop(true);

  mpp_comm_destroy(&commX);
  mpp_comm_destroy(&commY);
  mpp_comm_destroy(&commZ);
}

// Note: Cray Shmem 7.5.1-4 seemed to have issues with this, after some number of alloc/free calls
static void
do_align_test (void)
{
#if defined(CRAY_SHMEM_NUMVERSION) && CRAY_SHMEM_NUMVERSION >= 70500000 && CRAY_SHMEM_NUMVERSION < 70600000
  mprint_np(0, 0, "WARNING: skipping alloc_align tests due to Cray Shmem bug in %d\n",
            CRAY_SHMEM_NUMVERSION);
  return;
#endif
  
  size_t amount = 4L<<20;
  // we'll keep the last two allocations around...
  void *prior = NULL;
  void *new   = NULL;

  uint64_t x = 0;
  for (size_t align = 16; align <= (2*amount); align *= 2) {
    if (prior) {
      mpp_free(prior);
      prior = NULL;
    }
    prior = new;
    new = mpp_alloc_align(amount, 0, align);
    mprint_all(0, "align(%7zd) -> %s %s\n", align,
                (new==NULL) ? "FAILURE" : "SUCCESS",
                (new!=NULL && 0!=(((uint64_t)new) % align)) ? "FAILURE" : "");
    // make sure we can actually write to it...
    if (new) {
      memset(new, 0x55 ^ x, amount);
      x++;
    }
  }
  if (prior) {
    mpp_free(prior);
    prior = NULL;
  }
  if (new) {
    mpp_free(new);
    new = NULL;
  };
}

static void
sig_handler_report(int sig_num)
{
  printf("  signal %s (%d) caught! - mpp_nanosleep should continue unless retries disabled\n",
         (SIGALRM == sig_num) ? "SIGALRM" : "??", sig_num);
}

int
main (int argc, char *argv[])
{
  if (mpp_util_exists()) {
    printf("WARNING: mpp_util_exists returned true!!!\n");
    fflush(stdout);
  }

  {
    // test that filter functions can be called prior to init...
    //
    mprint_filter_fcn default_fcn = mprint_set_filter(NULL);  // set to nothing
    mprint_set_filter(default_fcn);  // set back to default (fprintf)
  }

  // enable to test catching some non-initialized conditions:
  if (0) mprint(0, 0, "this shouldn't work (init not yet called)\n");
  if (0) mprint_all(0, "hi from all\n");
  if (0) mprint_set_format("%8T%12D ");
  if (0) mpp_alloc(64);
  if (0) mpp_exit(0);

#if 1 && defined(MPP_UTILV4_PTHREAD_H)
  const int new_argc = mpp_util_init(argc, argv, mpp_init_pthread(MPP_THREAD_DEFAULT));
  mprint_np(0, 0, "pthread / MPP_THREAD_DEFAULT\n");
#else
  const int new_argc = mpp_util_init(argc, argv, mpp_init_null(0));
  mprint_np(0, 0, "mpp_init_null()\n");

#endif

  mprint(0, 0, "active MPP macros:\n");
#if MPP_SHMEM_LOCK
  mprint(0, 0, "\tMPP_SHMEM_LOCK\n");
#endif
#if MPP_SHMEM_NB
  mprint(0, 0, "\tMPP_SHMEM_NB\n");
#endif

  if (new_argc != argc) {
    mprint(0, 0, "new_argc %d  argc %d\n", new_argc, argc);

    for (int i = 0; i < argc; ++i)
      mprint(0, 0, "argv[%d]\t%s\n", i, argv[i]);

    argc = new_argc;
  }

  if (mpp_util_exists()) {
    mprint(0, 0, "mpp_util_exists returned true\n");
  }
  else {
    mprint(MY_PROC, 0, "ERROR: mpp_util_exists returned false!!!\n");
    mpp_exit(1);
  }

  long split = 0;
  if (argc >= 2)
    split = atol(argv[1]);

  uint64_t seed = mpp_get_seed();

  mprint_all(0, "__STDC_VERSION__ is %ld\n", __STDC_VERSION__);
#if _POSIX_C_SOURCE > 0
  mprint(0, 0, "_POSIX_C_SOURCE has value %ld\n", _POSIX_C_SOURCE);
#endif

  double w = 0.;
  {
    long   count;
    double dum = 0.;
    double c   = 0.;

    count = 5.0e6;  // we believe this call is pretty cheap
    c = cpus();
    w = wall();
    for (int i = 0; i < count-2; ++i)
      dum += wall();
    w = wall() - w;
    c = cpus() - c;
    mprint(0, 0, "wall: nsec per wall() call is %.1f   (dum %e)\n", w/count*1.0e9, dum);
    mprint(0, 0, "cpus: nsec per wall() call is %.1f   (dum %e)\n", c/count*1.0e9, dum);

    count = 1.0e5;  // this call is likely expensive (kernel call)
    dum = 0.;
    w = wall();
    c = cpus();
    for (int i = 0; i < count-2; ++i)
      dum += cpus();
    c = cpus() - c;
    w = wall() - w;
    mprint(0, 0, "wall: nsec per cpus() call is %.1f   (dum %e)\n", w/count*1.0e9, dum);
    mprint(0, 0, "cpus: nsec per cpus() call is %.1f   (dum %e)\n", c/count*1.0e9, dum);

    mpp_barrier(1);
    mpp_barrier(1);
    mpp_barrier(1);
    double now = wall();
    //mprint(MY_PROC, 0, "wall returns %.1f\n", now);
    double diff = mpp_max_double(now) - mpp_min_double(now);
    if (diff > 1.0e-6)
      mprint(0, 0, "drift is %.6f seconds\n", diff);

    if (1) {
      count = 1.0e6;
      w = wall();
      {
        int mpp_debug_ctl(int new_level);  // Note: use of private/hidden prototype...
        for (int i = 0; i < count; ++i)
          dum += mpp_debug_ctl(-1);
      }
      w = wall() - w;
      mprint(0, 0, "mpp_debug_get: nsec per call is %.1f   (dum %e)\n", w/count*1.0e9, dum);
    }
  }

  // test of asymmetric barriers
  if (MY_PROC % 2) {
    mpp_barrier(0);  // use '1' if you want a false positive w/debugging barriers
  }
  else {
    mpp_barrier(0);  // use '1' if you want a false positive w/debugging barriers
  }
  
  if (0) {  // test of invalid mpp alloc...
    void *p = mpp_alloc(1+MY_PROC);
    mpp_free(p);
  }

  // basic test
  mprint_all(0, "hello all, using mfprint_all\n");
  // evens vs. odds
  if (0x1 & MY_PROC)
    mprint_all(0, "hello from all odd PEs\n");
  else
    mprint_all(0, "hello from all even PEs\n");
  // test verbosity
  mprint_all(1, "mfprint_all at verbosity 1\n");
  // test fp option
  mfprint_all(stderr, 0, "all printing to stderr at level 0...\n");
  // 
  mprint_all(0, ((MY_PROC % 100) == 0) ? "mod 100: zero\n" : "mod 100: non-zero\n");

  // mprint_all_np
  if (0x1 & MY_PROC)
    mprint_all_np(0, "hello from all odd PEs w/mprint_all_np\n");
  else
    mprint_all_np(0, "hello from all even PEs w/mprint_all_np\n");
  
  mpp_barrier(1);
  if (MY_PROC < 128 || (MY_PROC % 128) == 0 || MY_PROC >= (PROCS-128))
    mprint(SELF, 0, "hello world!\n");
  mprint(0, 1, "verbose >= 1\n");
  mprint(0, 2, "verbose >= 2\n");
  mprint(0, 3, "verbose >= 3\n");
  mprint(0, 4, "verbose >= 4\n");
  mprint(0, 5, "verbose >= 5\n");

  long x = mpp_accum_long(3);
  mprint(0, 0, "mpp_accum_long(3) returns %ld\n", x);

  x = mpp_max_long(PROCS - MY_PROC);
  mprint(0, 0, "mpp_max_long(PROCS - MY_PROC) returns %ld\n", x);

#if 0 && defined(MPP_USE_SHMEM)  // disabled, this is intended to be stressful
  for (long i = 0; i < PROCS; ++i) {
    static int shared_int=0;
    int private_int=MY_PROC;

    if (MY_PROC==(PROCS-1)) {
      mprint(MY_PROC, 0, "testing mpp_put to %ld PEs\n", PROCS);
      for (long i = 0; i < PROCS; ++i)
        mpp_put(&shared_int, &private_int, 1, i);
    }
  }
#endif

  {
    // test mpp_alloc()
    const int n_amt = 3;
    long amt[3] = { 1uL<<20, 64uL << 20, 512uL << 20 };
    void *new;

    for (long i = 0; i < n_amt; ++i) {
      new = mpp_alloc(amt[i]);
      if (NULL == new) {
        mprint(0, 0, "mpp_alloc: FAILED for %ld MB\n", amt[i] >> 20);
      }
      else {
        mprint(0, 0, "mpp_alloc: SUCCESS for %ld MB\n", amt[i] >> 20);
        mpp_free(new);
        new = NULL;
      }
    }
  }

  // test of the node query function
  {
    mpp_barrier(1);
    btimer_t bt = btimer_init();
    mpp_node_t nd = mpp_node_query(0);
    mpp_barrier(1);
    mprint(0, 0, "mpp_node_query took %6.3f seconds\n", btimer_elapsed(&bt));

    if (MY_PROC < 64 || MY_PROC >= (PROCS-64)) 
      mprint(MY_PROC, 0, "pe_count %3d  pe_idx %3d  nodes %4d  contig %d  homog %d\n",
             nd.pe_count, nd.pe_index, nd.node_count, nd.contiguous, nd.homogeneous);

    // basic test with list
    nd = mpp_node_query(MPP_NODE_CREATE_LIST);
    if (MY_PROC == PROCS-1) {
      printf("PEs on node with %ld are: ", MY_PROC);
      for (int p = 0; p < nd.pe_count; p++)
        printf(" %d", nd.list[p]);
      printf("\n");
      fflush(stdout);
    }
    free(nd.list);
  }

  // quick accumv test
  do_accumv_test("first world", seed);
  if (1) {
    mpp_comm_t new_world = MPP_COMM_NULL;
    mpp_comm_split(PROCS, &new_world);
    mpp_comm_push(new_world, true);
    do_accumv_test("new world", seed);
    mpp_comm_pop(true);
    mpp_comm_destroy(&new_world);
  }

  mpp_comm_t row_comm = MPP_COMM_NULL;
  mpp_comm_t col_comm = MPP_COMM_NULL;
  mprint(0, 0, "mpp_comm_is_null(world) returns %d\n", mpp_comm_is_null(MPP_COMM_WORLD));
  mprint(0, 0, "mpp_comm_is_null(row)   returns %d\n", mpp_comm_is_null(row_comm));
  mprint(0, 0, "mpp_comm_is_null(col)   returns %d\n", mpp_comm_is_null(col_comm));
  mprint(0, 0, "[1] number of available comms:\t%d  depth:\t%d\n",
          mpp_comm_num_free(), mpp_comm_stack_depth());

  if (split <= 0) {
    split = sqrt(PROCS) + 1;
    for (; split >= 1; split--) {
      if (split > PROCS)
        continue;
#if MPP_USE_SHMEM
      if (PROCS != split && _popcnt(split) != 1)
        continue;  // TODO: current OpenShmem limitation
#endif
      break;  // ok
    }
  }
  else {
    mprint(0, 0, "forcing group size of %ld\n", split);
  }
  mprint(0, 0, "splitting %ld procs into %ld groups of size %ld [rem %ld]\n",
          PROCS, PROCS/split, split, PROCS%split);
  mpp_comm_split2D (split, &row_comm, &col_comm);
  mprint(0, 0, "[2] number of available comms:\t%d  depth:\t%d\n",
          mpp_comm_num_free(), mpp_comm_stack_depth());

#if 0
  do_cluster_jobs_test("row", row_comm,   99, 2,  503);
  do_cluster_jobs_test("col", col_comm, 3333, 7, 4333);
#endif

  // push row comm
  mpp_comm_push(row_comm, true);  mprint(0, 0, "push(row)  depth:\t%d\n", mpp_comm_stack_depth());
  mprint_all(0, "hello from rows\n");
  if (1) {
    mprint(0, 0, "mpp_accum_long(1) on rows (%4ld PEs, id %ld)\n", PROCS, mpp_comm_id(MPP_COMM_CURR));
    x = mpp_accum_long(1);
    mprint(0, 0, "mpp_accum_long(1) on rows returns %6ld\n", x);
    
    do_bcast_test(     "row", seed);
    do_accumv_test(    "row", seed);
    do_equalv_test(    "row", seed);
    do_scan_test(      "row", seed);
    do_event_test(     "row", seed);
    do_jobs_test(      "row", 5, 3, 10000019);  // a prime
    do_jobs_chunk_test("row", 5, 3, 10000019);  // a prime

    fflush(stdout);
    //mpp_exit(1);
  }

  // switch to col comm
  mpp_comm_switch(col_comm, true);  mprint(0, 0, "switch(col)  depth:\t%d\n", mpp_comm_stack_depth());
  mprint_all(0, "hello from cols\n");
  if (1) {
    mprint(0, 0, "mpp_accum_long(1) on cols (%4ld PEs, id %ld)\n", PROCS, mpp_comm_id(MPP_COMM_CURR));
    x = mpp_accum_long(1);
    mprint(0, 0, "mpp_accum_long(1) on cols returns %6ld\n", x);
    
    //  if (MY_PROC != 0)  mpp_barrier(1);
    
    do_bcast_test(     "col", seed);
    do_accumv_test(    "col", seed);
    do_equalv_test(    "col", seed);
    do_scan_test(      "col", seed);
    do_event_test(     "col", seed);
    do_jobs_test(      "col", 13, 4, 1000005000);
    do_jobs_chunk_test("col", 13, 4, 1000005000);
    fflush(stdout);
  }

  // return to WORLD
  mpp_comm_pop(true);  mprint(0, 0, "pop()  depth:\t%d\n", mpp_comm_stack_depth());
  mprint_all(0, "hello from world\n");
  
  do_bcast_test(     "world", seed);
  do_accumv_test(    "world", seed);
  do_equalv_test(    "world", seed);
  do_scan_test(      "world", seed);
  do_event_test(     "world", seed);
  do_jobs_test(      "world", 1, 1, 10005003);
  do_jobs_chunk_test("world", 1, 1, 10005003);

  do_file_test(    "world", seed);

  mpp_barrier(1);

  // test some stack operations
  {
    mprint_all(0, "comm stack depth %d [0]\n", mpp_comm_stack_depth());
    mpp_comm_swap(row_comm, true);
    mprint_all(0, "comm stack depth %d [1]\n", mpp_comm_stack_depth());
    mpp_comm_switch(col_comm, true);
    mprint_all(0, "comm stack depth %d [2]\n", mpp_comm_stack_depth());
    mpp_comm_pop(true);  // empty stack is deprecated, will mpp_exit in the future
    // Note: most mpp calls now unsafe (empty stack)
    int new_depth = mpp_comm_stack_depth();
    mpp_comm_push(MPP_COMM_WORLD, true);
    mprint_all(0, "comm stack depth was %d, now %d [3]\n",
               new_depth, mpp_comm_stack_depth());

    // push until fail
    int k = 0;
    for (int i = 0; i < 9999; ++i) {
      if (0 == mpp_comm_push(MPP_COMM_WORLD, true)) {
        ++k;
      }
      else {
        mprint(0, 0, "hit max stack capacity after %d pushes\n", k);
        break;
      }
    }
    // restore to prior state
    while (k > 0) {
      mpp_comm_pop(true);
      --k;
    }
    mprint_all(0, "comm stack depth %d [4]\n", mpp_comm_stack_depth());
  }

  long ret = 0;
  ret = mpp_comm_destroy(&row_comm);
  ret = mpp_comm_destroy(&col_comm);
  mprint(0, 0, "[3] number of available comms:\t%d  depth:\t%d (ret %ld)\n",
         mpp_comm_num_free(), mpp_comm_stack_depth(), ret);
  mpp_barrier(1);

  {
    const long muls[7] = {1, 2, 4, 8, 4, 2, 1};
    for (int mi = 0; mi < 7; ++mi) {
      // test new type of split operations
      long start  = MAX(0, PROCS/3);
      long stride = muls[mi] * MAX(1, sqrt(PROCS));
      if (1 != _popcnt(stride)) {  // force power-of-2 for now, until full 1.5 support
        long i = 1;
        while ((2*i) <= stride) {
          i *= 2;
        }
        stride = i;
      }
      long size = MAX(1, (PROCS-start) / stride - 2);
      mprint(0, 0, "calling mpp_comm_split_strided with:  %ld %ld %ld\n", start, stride, size);
      mpp_comm_t new_comm = MPP_COMM_NULL;
      mpp_assert(0 == mpp_comm_split_strided(start, stride, size, &new_comm));
      if (!mpp_comm_is_null(new_comm)) {
        // guys in new team
        mpp_comm_push(new_comm, false);  // can't do 'with_barriers' since some PEs inactive
        mprint_all(0, "members of new strided comm\n");
        long a = mpp_accum_long(1);
        long b = mpp_accum_long(MY_PROC);
        mprint(0, 0, "accum(1) = %8ld  accum(MY_PROC) = %8ld\n", a, b);
        mpp_barrier(1);
        mpp_comm_pop(false);    // can't do 'with_barriers' since some PEs inactive 
                                               mpp_comm_destroy(&new_comm);
      }
      mpp_barrier(1);
    }
  }

  {
    // or and and test:
    const uint64_t value = UI64(0x34a9b37bfbad1dc4);

    // Note: These tests are slightly unsafe in the sense that
    //       they assume args are evaluated even if mprint is suppressed.
    //       It works in the current implementation, but that could change in the future.
    mprint(0, 0, "and_long(MY_PROC<<32 + %016lx) = %016lx\n", value,
            mpp_and_long((MY_PROC<<32) + value));
    mprint(0, 0, "or_long(MY_PROC<<32 + %016lx) = %016lx\n", value,
            mpp_or_long( (MY_PROC<<32) + value));
  }

  mpp_barrier(1);

  // test double-destroy of communicators (user error that we protect against)
  ret = mpp_comm_destroy(&row_comm);
  ret = mpp_comm_destroy(&col_comm);
  mprint(0, 0, "[4] number of available comms:\t%d  depth:\t%d (ret %ld)\n",
         mpp_comm_num_free(), mpp_comm_stack_depth(), ret);

  do_3D_test(seed);

  // do some atomics
  {
#if MPP_USE_SHMEM
    long i, j, tot, q, r, num;

    // 0.4M to every PE
    tot = 4.0e5;
    q = tot/PROCS;
    r = tot%PROCS;
    if (MY_PROC < r)  num = q+1;
    else              num = q;

    static long val;

    // TODO: make the total number done depend on some initial rate measurement

    mprint(0, 0, "starting distributed atomic (long_fadd) test...\n");

    i = mpp_accum_long(num);
    mprint(0, 1, "sum[1] is %ld\n", i);

    val = 0;
    mpp_barrier(1);
    w = wall();

    for (long i = 0; i < num; ++i)
      for (j = 0; j < PROCS; ++j) {
        mpp_long_fadd(&val, 1, (j + MY_PROC) % PROCS);
      }
    mpp_barrier(1);
    w = wall() - w;
    if (w == 0.)
      w = 1.0e-9;
    mprint(0, 0, "mpp_long_fadd: %ld\n", val);
    mprint(0, 0, "%.3f Mfadd/sec  %.3f Mfadd/sec/pe\n", tot*PROCS*1.0e-6/w, tot*1.0e-6/w);

    if (val != tot)
      mprint(MY_PROC, 0, "ERROR: %ld != %ld\n", val, tot);

    // 10M to one PE
    tot = 1.0e7;
    q = tot/PROCS;
    r = tot%PROCS;
    if (MY_PROC < r)  num = q+1;
    else              num = q;

    i = mpp_accum_long(num);
    mprint(0, 1, "sum[2] is %ld\n", i);

    int main_pe = PROCS/2;
    mprint(0, 0, "starting contended atomic (long_fadd) test to PE %d...\n", main_pe);

    val = 0;
    mpp_barrier(1);
    w = wall();

    for (long i = 0; i < num; ++i) {
      mpp_long_fadd(&val, 1, main_pe);
    }
    mpp_barrier(1);
    w = wall() - w;
    if (w == 0.)
      w = 1.0e-9;
    if (val > 0) {
      mprint(MY_PROC, 0, "mpp_long_fadd: %ld\n", val);
      if (MY_PROC != main_pe)
        mprint(MY_PROC, 0, "ERROR\n");
    }
    mprint(0, 0, "%.3f Mfadd/sec  %.3f Mfadd/sec/pe\n", tot*1.0e-6/w, tot*1.0e-6/w/PROCS);

    if (MY_PROC == main_pe && val != tot)
      mprint(MY_PROC, 0, "ERROR: %ld != %ld\n", val, tot);    

#endif  // End: MPP_USE_SHMEM
  }

  // try a few sleep cases:
  {
    int ret = 0;
    ulong amt;

    mprint(0, 0, "starting mpp_nanosleep() tests...\n");
    mpp_barrier(1);
    w = wall();

    amt = MY_PROC;
    ret = mpp_nanosleep(amt);
    if (ret)
      mprint(MY_PROC, 0, "WARNING: mpp_nanosleep(%ld) returned %d\n", amt, ret);

    amt = 1000 * (PROCS-MY_PROC);
    ret = mpp_nanosleep(amt);
    if (ret)
      mprint(MY_PROC, 0, "WARNING: mpp_nanosleep(%ld) returned %d\n", amt, ret);

    // let's sleep 0, 1, or 2 seconds:
    amt = (MY_PROC % 3) * 1.0e9;
    ret = mpp_nanosleep(amt);
    if (ret)
      mprint(MY_PROC, 0, "WARNING: mpp_nanosleep(%ld) returned %d\n", amt, ret);

    mpp_barrier(1);
    w = wall() - w;
    mprint(0, 0, "%.3f seconds in mpp_nanosleep() tests\n", w);
  }

  // more nanosleep testing
  if (1) {
    // a bit of a hack
    const int pe = 8234 % PROCS;
    signal(SIGALRM, &sig_handler_report);

    double d_nsec = 5.0;
    do {
      if (MY_PROC == pe) {
        alarm(1);
        mprint_np(pe, 0, "  set alarm(1)\n");
      }

      const ulong u_nsec = d_nsec + 0.5;
      btimer_t bt = btimer_init();
      mpp_nanosleep(u_nsec);
      const double elapsed = btimer_elapsed(&bt);
      alarm(0);
      
      mprint(pe, 0, "mpp_nanosleep(%10ld) took <= %e seconds  %12.1f nsec\n",
             u_nsec, elapsed, 1.0e9 * elapsed);
      
      d_nsec *= sqrt(10.0);
    } while (d_nsec <= 3000000000 && d_nsec >= 1.0);

    signal(SIGALRM, SIG_DFL);
  }    

  // nanosleep2 testing
  if (1) {
    // a bit of a hack
    const int pe = 8234 % PROCS;
    signal(SIGALRM, &sig_handler_report);

    double d_nsec = 5.0;
    do {
      if (MY_PROC == pe) {
        alarm(1);
        mprint_np(pe, 0, "  set alarm(1)\n");
      }

      const ulong u_nsec = d_nsec + 0.5;
      btimer_t bt = btimer_init();
      mpp_nanosleep2(u_nsec, (mpp_ns_opts_t){.spin_thresh_nsec=0, .max_eintr_retries=0});
      //mpp_nanosleep2(u_nsec, (mpp_ns_opts_t){.spin_thresh_nsec=MPP_NS_SPIN_THRESH, .no_pause=true});
      const double elapsed = btimer_elapsed(&bt);
      alarm(0);
      
      mprint(pe, 0, "mpp_nanosleep2(%10ld) took <= %e seconds  %12.1f nsec\n",
             u_nsec, elapsed, 1.0e9 * elapsed);
      
      d_nsec *= sqrt(10.0);
    } while (d_nsec <= 3000000000 && d_nsec >= 1.0);

    signal(SIGALRM, SIG_DFL);
  }    
  
  // try a user-defined trace event
  mpp_profile_t sample1 = mpp_profile_new();

  {
    long n_tests = 5000000;

    mpp_barrier(1);
    w = wall();
    for (long i = 0; i < n_tests; ++i)
      _rtc();
    w = wall() - w;
    mpp_barrier(1);
    mprint(0, 0, "%ld _rtc()s in %7.5f secs  %.1f nsec each\n", n_tests, w, w/n_tests*1.0e9);

    mpp_barrier(1);
    w = wall();
    for (long i = 0; i < n_tests; ++i)
      wall();
    w = wall() - w;
    mpp_barrier(1);
    mprint(0, 0, "%ld gettimeofday()s in %7.5f secs  %.1f nsec each\n", n_tests, w, w/n_tests*1.0e9);

    mpp_barrier(1);
    w = wall();
    enum {  user_prof_test };
    for (long i = 0; i < n_tests; ++i) {
      mpp_profile_t sample2 = mpp_profile_new();
      mpp_profile_stop_user (&sample2, user_prof_test, -1, 0x55555555aaaaaaaauL);
    }
    w = wall() - w;
    mpp_barrier(1);
    mprint(0, 0, "%ld mpp_profile_start/stops()s in %7.5f secs  %.1f nsec each\n",
           n_tests, w, w/n_tests*1.0e9);

    n_tests = 100;
    mpp_barrier(1);
    w = wall();
    uint64_t x = 0;
    for (long i = 0; i < n_tests; ++i) {
      x ^= mpp_get_seed();
    }
    w = wall() - w;
    mpp_barrier(1);
    mprint(0, 0, "%e secs for %ld mpp_get_seed()s  %.1f nsec each (dum %016lx)\n",
           w, n_tests, w/n_tests*1.0e9, x);
    mprint(MY_PROC, (MY_PROC < 16) ? 0 : 1, "seed: %016lx %20lu\n", x, x);
  }

  mprint(0, 0, "crazy print test:\n");
  for (long i = 0; i < 500; ++i)
    mprint(0, 0, "X");
  mprint(0, 0, "\n\n");

  mprint_np ((MY_PROC < 4) ? MY_PROC : -1, 0, "testing mprint_np (no prefix) on <= 4 PEs\n");

  // end of user-defined trace event
  mpp_profile_stop(&sample1, PROF_OP_USER(1), -1, 0x0123456789abcdefuL);

  // cost of mprint overhead (level-supressed)
  w = wall();
  for (long i = 0; i < 1000000; ++i)
    mprint(MY_PROC, 20, "only printed at crazy verbosity level...\n");
  w = wall() - w;
  mprint_np(0, 0, "%.1f nsec per level-suppressed mprint call\n", w*1.0e3);

  // cost of mprint overhead (PE-supressed)
  w = wall();
  for (long i = 0; i < 1000000; ++i)
    mprint(PROCS, 0, "no PEs have MY_PROC == PROCS...\n");
  w = wall() - w;
  mprint_np(0, 0, "%.1f nsec per PE-suppressed mprint call\n", w*1.0e3);

  {
    // test filtering of mprints
    mprint_filter_fcn default_fcn = mprint_set_filter(NULL);  // set to nothing

    mprint(MY_PROC, 0, "ERROR IF SEEN (should be defeated by the mprint filter\n");

    mprint_set_filter(default_fcn);  // set back to default (fprintf)
  }

  // test vmfprintf
  test_vmfprint(stdout, "vmfprint test: %ld %s 0x%02x %d\n", 99L, "<test string>", 0x55, 137);

  // test for aligned memory allocation
  do_align_test();

  // test for free of NULL (oshmem was buggy)
  mprint(0, 0, "trying mpp_free(NULL)...\n");
  mpp_free(NULL);
  mprint(0, 0, "...SUCCESS\n");

#if 0
  // test of new ceil/floor log_2 functions:
  {
    long j;
    uint64_t val;
    int64_t ans1, ans2;
    long error_count = 0;

    for (long i = 0; i < 64; ++i)
      for (j = -1; j <= 1; ++j) {
        val = (0x1uL << i) + j;

        ans1 = mpp_floor_log2(val);
        {
          int e; (void)frexpl(val, &e); ans2 = e-1;
        }
        
        if (0 != val && ans1 != ans2) {
          mprint(0, 0, "%016lx -> %3ld %3ld [floor]\n", val, ans1, ans2);
          error_count++;
        }

        ans1 = mpp_ceil_log2(val);
        {
          int e; (void)frexpl(val-1, &e); ans2 = e;
        }
        if (0 != val && ans1 != ans2) {
          mprint(0, 0, "%016lx -> %3ld %3ld [ceil]\n", val, ans1, ans2);
          error_count++;
        }
      }
    mprint_np(0, 0, "error_count is %ld\n", error_count);
    mprint_np(0, 0, "\nmpp_<floor|ceil>_log2: %s\n\n", (0==error_count) ? "SUCCESS" : "FAILURE");
  }
#endif

  if (0) {  // leak of communicators test...
    for (int z = 0; z < 999; ++z) {
      mpp_comm_t c = MPP_COMM_NULL;
      if (mpp_comm_split(1, &c)) {
        mprint_np(0, 0, "split %3d - FAILURE\n", z);
        mpp_exit(1);
      }
      mprint_np(0, 0, "split %3d - SUCCESS\n", z);
    }
  }

  {
    // simple test of mpp_ptr()
    static int x = 0;
    mprint_all(0, "mpp_ptr(me)   %p\n", mpp_ptr(&x, MY_PROC));
    mprint_all(0, "mpp_ptr(me+1) %p\n", mpp_ptr(&x, (MY_PROC+1)%PROCS));
  }

  mprint_set_format("%T%H %6A %1R %2C %P %D: %F %s %L> ");
  mprint((0 == (MY_PROC % 7777)) ? MY_PROC : 0, 0, "hi with mega mprint format\n");

  do_pthread_test(5);
  
  if (0) {  // BEGIN: checking compilation of EXAMPLES in documentation
    //
    // scan:
    //
    long ans = mpp_scan_sum_long(MY_PROC, mpp_inclusive);
    mprint(MY_PROC, 0, "sum of 0..%ld is %ld\n", MY_PROC, ans);
    
    //
    // events:
    //
    static long eureka;
    int interesting_result;
    
    mpp_clear_event(&eureka);
    mpp_barrier(1);
    while (1) {
      // do work
      // ...
      if (interesting_result) {
        mprint(MY_PROC, 0, "<interesting result>\n");
        mpp_set_event(&eureka);
      }
      if (mpp_test_event(&eureka))
        break;
    }
    mpp_barrier(1);
    if (mpp_test_event(&eureka))
      mprint(0, 0, "eureka found in run\n");
      
    long ret = 0 /* &&call_user_fcn() */;  // returns 0 on success, 1 on failure
    ret = mpp_accum_long(ret);
    if (ret) {
      mprint(0, 0, "fcn failed on %ld PEs\n", ret);
      sleep(1);
      mpp_exit(1);
    }
    //
    // files:
    //
    {
      MPP_FILE *fp = mpp_open("test_file", O_RDONLY);
      if (NULL == fp) {
        mprint(MY_PROC, 0, "ERROR in mpp_open (%s)\n", strerror(errno));
        sleep(1);
        mpp_exit(1);
      }

      int64_t file_size = mpp_file_size(fp);
      // symmetry _not_ required
      uint64_t *work = malloc(file_size);
      if (NULL == work) {
        mprint(MY_PROC, 0, "ERROR in malloc\n");
        sleep(1);
        mpp_exit(1);
      }

      int64_t ret = mpp_pread_all(fp, work, file_size, 0);
      mprint(0, 0, "all PEs read %ld bytes\n", ret);

      mpp_close(fp);
    }

    //
    // get/put
    //
    static long e;  long *event=&e;

    static long notify=1;
    
    for (long i = 0; i < PROCS; ++i) {
      mpp_put(event, &notify, 1, (MY_PROC + i) % PROCS);
    }

    // more simple checks of macros
    mpp_put_nb(event, &notify, 1, 0);
    mpp_get(   event, &notify, 1, 0);
    mpp_get_nb(event, &notify, 1, 0);

    //
    // init
    //
    bool something_terrible=true;

    mpp_util_init(argc, argv, mpp_init_pthread(MPP_THREAD_DEFAULT));  // thread-safe version
    //                         ^^^ use mpp_init_null(0) if you don't need thread-safety
    //  ...
    if (something_terrible) {
      mprint(MY_PROC, 0, "fatal ERROR\n");
      mpp_exit(1);
    }
    
    mprint(MY_PROC, 0, "hello from PE %ld\n", MY_PROC);
    
    // waits for all PEs, then tears down mpp mode and exits
    mpp_util_end();
    //
    // job
    //
    bool my_test=false;
    static mpp_job_t mpp_job;
    ulong job;

    if (mpp_job_init(&mpp_job, 0, 1, 1L<<40, 
                      MPP_JOB_DEFAULT(), MPP_JOB_CP_DISABLE())) {
      mprint(0, 0, "mpp_job_init failed\n");
      return -1;
    }
    while ((job = mpp_job_next(&mpp_job, false)) != MPP_JOB_NONE) {
      // work on job
      if (my_test) {
        mprint(MY_PROC, 0, "interesting result...\n");
        mpp_job_post_eureka(&mpp_job, false);
      }
    }

    {
      int64_t n_todo=50;
      int64_t words_div_procs=5000000;
      uint64_t *dst, *src;
      mpp_alltoall_t *a2a=NULL;
      int ret;
      
      dst = mpp_alloc(PROCS * words_div_procs * sizeof(*dst));
      src = mpp_alloc(PROCS * words_div_procs * sizeof(*src));
      if (NULL == dst || NULL == src) {
        mprint(0, 0, "ERROR: out-of-memory!\n");
        mpp_exit(1);
      }
      
      // a collective
      a2a = mpp_alltoall_create(0);  // verbosity 0
      if (NULL == a2a) {
        mprint(0, 0, "ERROR: create failed!\n");
        mpp_exit(1);
      }

      // simplest possible init (use all defaults)
      ret = mpp_alltoall_init(a2a, 0, 0, 0, 0, 0);

      // OR:
      
      // do runtime auto-tuning with 60 second timeout
      // Note: for large PE counts larger timeouts may be required
      ret = mpp_alltoall_tune(a2a, dst, src, words_div_procs * sizeof(*dst),
                               MPP_A2A_GOODPATT, MPP_A2A_ANYP2P, 60.);
      if (ret) {
        mprint(0, 0, "ERROR: tune failed! (%d)\n", ret);
        mpp_exit(1);
      }
      
      for (long i = 0; i < n_todo; ++i) {
        // init src:
        // ...
        
        ret = mpp_alltoall(a2a, dst, src, words_div_procs * sizeof(*dst));
        if (ret) {
          mprint(0, 0, "ERROR: alltoall failed! (%d)\n", ret);
          mpp_exit(1);
        }

        // process dst:
        // ...
      }
      mpp_alltoall_destroy(a2a);
      
      mpp_free(dst);
      mpp_free(src);
    }
    //
    // thread
    //
   argc = mpp_util_init(argc, argv, mpp_init_pthread(MPP_THREAD_DEFAULT));
   // spawn threads
   // register ones which will communicate
   // etc.

   mpp_util_end();

   argc = mpp_util_init(argc, argv, mpp_init_null(0));
   // ...

   mpp_util_end();

   // sorting examples:
   
   // init loom
   loom_create(0, 0);

   int64_t max_items  = 1L << 28;
   int64_t item_words = 2;  // 16 byte items

   // init mpp4
   // do just one of these, depending on the machine used:
   argc = mpp_util_init(argc, argv, mpp_init_loom(MPP_THREAD_MULTIPLE, true));  // multithreaded Shmem
   argc = mpp_util_init(argc, argv, mpp_init_loom(MPP_THREAD_SINGLE, false));   // single-threaded Shmem

   uint64_t *Data = mpp_alloc(max_items * item_words * sizeof(uint64_t));
   mpp_assert(NULL != Data);

   sortnp_t *sorter = NULL;
   int64_t s = mpp_sortnp_create(max_items, item_words*sizeof(uint64_t), 0,
                                 PROCS, loom_warp_size(), &sorter);
   mpp_assert(s >= 0);

   // do 100 sorts:
   for (int64_t iter = 0; iter < 100; iter++) {
     // now create your data, should be less than max_items to avoid drops
     // ...
     // assume my_items is a count of the input items I have for the sort
     // Note: different PEs can have different values for my_items
     int64_t my_items = 0.99 * max_items;  // just an example

     int64_t my_new_items = mpp_sortnp(Data, my_items, sorter, NULL, NULL);
     // now process the sorted results
     (void)my_new_items;
   }
   mpp_barrier(1);
   mpp_sortnp_destroy(sorter);
   mpp_util_end();  // this exits

   // more sorting:
   int64_t start_bit, max_hole_items;
   ssize_t usort_scratch_sz, max_msg_sz;
   int comms_td_count;
   
   ret = mpp_sortnp_create_expert( (sortnp_opt_t)
                                   {   .max_items        = max_items,
                                       .item_sz          = item_words*sizeof(uint64_t),
                                       .start_bit        = start_bit,
                                       .usort_scratch_sz = usort_scratch_sz,
                                       .max_msg_sz       = max_msg_sz,
                                       .max_hole_items   = max_hole_items,
                                       .comms_td_count   = comms_td_count, },
                                   &sorter);
   mpp_assert(ret >= 0);
   
  } // END: test compilation of EXAMPLES in documentation

  // END:
  mpp_util_fin();
  if (1) {
    int actimer_cleanup();
    actimer_cleanup();  // just to cleanup for valgrind --mpp_util_end has a call to cleanup while
                        // fin does not
  }
  return 0;
}
