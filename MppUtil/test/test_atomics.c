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

#include <bitops.h>
#include <mpp_utilV4.h>
#include <xorspp.h>

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

int64_t do_timing (long *Val, double secs, xors_t *rd)
{
  int64_t next, tot, i, rem_pe;
  double start, now, duration, rate;

  mpp_long_set(Val, 0, MY_PROC);
  mpp_barrier(1);
  start = wall();

  tot  = 0;                        // total atomics done (per PE)
  next = MAX(2, 100000/PROCS);   // atomics to do (per PE) in next test

  while (1) {
    for (i = 0; i < next; i++) {
      rem_pe = xorspp(rd) % PROCS;
      mpp_long_fadd(Val, 1, rem_pe);
    }
    tot += next;

    now = wall();
    duration = MAX(now - start, 1.0e-6);
    if (duration > (0.95 * secs))
      break;
   
    // compute my rate
    rate = tot / duration ;
    mprint(MY_PROC, 2, "MY    rate %9.1f /sec/PE  tot %9ld  duration %5.3f\n",
            rate, tot, duration);

    // scale based on time left
    next = MAX(2, rate * (secs - duration));
    mprint(0, 1, "ITER  rate %9.1f /sec/PE  tot %9ld  duration %5.3f  next %9ld\n",
            rate, tot, duration, next);
  }

  // all PEs sync and get minimum rate
  rate = mpp_min_double(tot / duration);
  mprint(0, 0, "FINAL rate %9.1f /sec/PE  tot %9ld  duration %5.3f\n",
          rate, tot, duration);
  mpp_barrier(1);

  // check correctness
  {
    int64_t n_err=0;
    long sum, expect;

    expect = mpp_accum_long(tot);
    sum = mpp_accum_long(mpp_long_fetch(Val, MY_PROC));
    if (sum != expect)  n_err++;
    n_err = mpp_accum_long(n_err);
    mprint(0, 0, "%s - n_err %ld\n", (0 == n_err) ? "SUCCESS" : "FAILURE", n_err);
  }

  return MAX(rate * secs, 1);
}

double do_uncontended (long *Val, int64_t work, xors_t *rd)
{
  int64_t i, rem_pe;
  double t;

  mpp_long_set(Val, 0, MY_PROC);
  mpp_barrier(1);
  t = wall();

  for (i = 0; i < work; i++) {
    rem_pe = xorspp(rd) % PROCS;
    mpp_long_fadd(Val, 1, rem_pe);
  }
  t = wall() - t;
  mpp_barrier(1);
  t = mpp_max_double(t);
  mprint(0, 0, "%.3f seconds for %ld atomics per PE\n", t, work);
  mprint(0, 0, "%.1f total atomics per sec\n", work*PROCS/MAX(t, 1.0e-9));

  // check correctness
  {
    int64_t n_err = 0;
    long sum, expect;

    expect = PROCS*work;
    sum = mpp_accum_long(mpp_long_fetch(Val, MY_PROC));
    if (sum != expect)  n_err++;
    n_err = mpp_accum_long(n_err);
    mprint(0, 0, "%s - n_err %ld\n", (0 == n_err) ? "SUCCESS" : "FAILURE", n_err);
  }
  mprint_np(0, 0, "\n");

  return t;
}

double do_contended (long *Val, int64_t work, xors_t *rd, int64_t main_pe)
{
  int64_t i;
  double t;

  if (main_pe < 0 || main_pe >= PROCS) {
    int64_t x = mpp_accum_long(xorspp(rd));
    x &= _maskr(63);
    main_pe = x % PROCS;
    mprint(0, 3, "x %016lx  main_pe %ld\n", x, main_pe);
  }
  //mprint(MY_PROC, 0, "main_pe is %ld\n", main_pe);

  mpp_long_set(Val, 0, MY_PROC);
  mpp_barrier(1);
  t = wall();

  for (i = 0; i < work; i++) {
    mpp_long_fadd(Val, 1, main_pe);
  }
  t = wall() - t;
  mpp_barrier(1);
  t = mpp_max_double(t);
  mprint(0, 0, "%.3f seconds for %ld atomics per PE  (main_pe %ld)\n", t, work, main_pe);
  mprint(0, 0, "%.1f total atomics per sec\n", work*PROCS/MAX(t, 1.0e-9));

  // check correctness
  {
    int64_t n_err=0;
    long sum, expect;

    expect = PROCS*work;
    sum = mpp_accum_long(mpp_long_fetch(Val, MY_PROC));
    if (sum != expect)  n_err++;
    n_err = mpp_accum_long(n_err);
    mprint(0, 0, "%s - n_err %ld\n", (0 == n_err) ? "SUCCESS" : "FAILURE", n_err);
  }
  mprint_np(0, 0, "\n");

  return t;
}

double do_asymmetric (long *Val, int64_t work, xors_t *rd, int64_t main_pe,
                      double main_pe_busy_time)
{
  int64_t i;
  int64_t work_done = 0;
  double start_time;
  double elapsed_time;

  double main_pe_deadline = wall() +       main_pe_busy_time;
  double other_deadline  = wall() + 0.8 * main_pe_busy_time;

  if (main_pe < 0 || main_pe >= PROCS) {
    int64_t x = mpp_accum_long(xorspp(rd));
    x &= _maskr(63);
    main_pe = x % PROCS;
    mprint(0, 3, "x %016lx  main_pe %ld\n", x, main_pe);
  }
  //mprint(MY_PROC, 0, "main_pe is %ld\n", main_pe);

  mpp_long_set(Val, 0, MY_PROC);
  mpp_barrier(1);
  start_time = wall();

  if (MY_PROC == main_pe) {  // main_pe
    uint64_t unused_value;

    unused_value = 0;
    mprint(MY_PROC, 0, "main_pe will be busy for %.3f seconds\n", main_pe_busy_time);
    while (wall() < main_pe_deadline) {
      for (i = 0; i < 10000; i++)
        unused_value += xorspp(rd);
    }
    mprint(MY_PROC, 0, "main_pe finished in %.3f seconds   unused_value %016lx\n",
            wall() - start_time, unused_value);
    // reset start time for main_pe
    start_time = wall();
  }
  else {  // non-main_pes
    mpp_nanosleep(1.0e5);  // allow main_pe to start their work...
    for (i = 0; i < work; i++)
      if (wall() < other_deadline) {
        mpp_long_fadd(Val, 1, main_pe);
      }
      else {
        break;
      }
    work_done = i;
  }

  elapsed_time = wall() - start_time;
  mpp_barrier(1);
  work_done = mpp_accum_long(work_done);
  elapsed_time = mpp_max_double(elapsed_time);  // pessimize
  mprint(0, 0, "%.3f seconds for a total of %ld atomics\n", elapsed_time, work_done);
  mprint(0, 0, "%.1f total atomics per sec\n", work_done/MAX(elapsed_time, 1.0e-9));

#if 0
  if      (t > (1.5 * non_asymm_time))
    mprint(0, 0, "slowdown %6.3fX -- %s\n", t / non_asymm_time, "VERY SLOW");
  else if (t > (1.1 * non_asymm_time))
    mprint(0, 0, "slowdown %6.3fX -- %s\n", t / non_asymm_time, "SLOW");
  else if (t < (.9 * non_asymm_time))
    mprint(0, 0, "slowdown %6.3fX -- %s\n", t / non_asymm_time, "FAST(?)");
  else
    mprint(0, 0, "slowdown %6.3fX -- %s\n", t / non_asymm_time, "OK");
#endif

  // check correctness
  {
    int64_t n_err=0;
    long sum, expect;

    expect = work_done;
    sum = mpp_accum_long(mpp_long_fetch(Val, MY_PROC));
    if (sum != expect)  n_err++;
    n_err = mpp_accum_long(n_err);
    mprint(0, 0, "%s - n_err %ld\n", (0 == n_err) ? "SUCCESS" : "FAILURE", n_err);
  }
  mprint_np(0, 0, "\n");

  return elapsed_time;
}

int  do_notify_test (void)
{
  long count;
  static volatile long x=0;
  bool active=false;
  const unsigned int secs=6;

  if (PROCS < 2)
    return 0;

  mprint(0, 0, "doing basic fadd notification test...\n");

  alarm(secs);
  mprint(0, 0, "set alarm for %u seconds\n", secs);
    
  if      (0 == MY_PROC) {
    active = true;
    while (0 == x) {
      count = 0;
      while (0 == x) {
        // spin
        count++;
        if (count >= (1L<<29))
          break;
      }
      mprint(MY_PROC, 0, "x = %ld  count = %ld\n", x, count);
    }
  }
  else if (1 == MY_PROC) {
    active = true;
    mprint(MY_PROC, 0, "before fadd\n");
    mpp_long_fadd((long *) &x, 1, 0);
    mprint(MY_PROC, 0, "after fadd\n");
  }
  
  if (active) {
    mprint(MY_PROC, 0, "this PE done with test\n");
  }

  mpp_barrier(1);
  alarm(0);  // disable
  mprint(0, 0, "\nSUCCESS\n\n");

  return 0;
}

static int64_t get_amount (const char *str)
{
  long double  val;
  int          pos;
  int64_t      ret;

  if (NULL == str) {
    printf("NULL string!\n");
    return -1;
  }

  if (1 == sscanf(str, "%Lf%n", &val, &pos)) {
    char s = str[pos];

    if (isalpha(s) && strchr("ptgmkb", tolower(s))) {
      int64_t mul;

      if (isupper(s))  mul = 1000;
      else             mul = 1024;

      switch (tolower(s)) {
        case 'p':  val *= mul;
        case 't':  val *= mul;
        case 'g':  val *= mul;
        case 'm':  val *= mul;
        case 'k':  val *= mul;
        case 'b':  val *= 1;
          break;
      }
    }
    ret = (int64_t) val;
    // make sure we didn't change sign!  (can happen if input is ~2^63 - epsilon)
    if ((ret * val) < 0) {
      printf("ERROR: changed sign in conversion %Le -> %ld\n", val, ret);
      return -2;
    }
  }
  else {
    printf("no match for <%s>\n", str);
    return -3;
  }

  return ret;
}

int main (int argc, char *argv[])
{
  uint64_t seed;
  bool     have_seed = false;
  
  int64_t  n_iter     = -1;
  int64_t  work       = 0;
  int64_t  alloc_wrds = 0;
  double   secs       = 2.0;
  int      main_pe     = -1;

  argc = mpp_util_init(argc, argv, mpp_init_null(0));
  {
    int opt;

    while ((opt = getopt(argc, argv, "m:i:t:w:s:a:h")) >= 0) {
      switch (opt) {
        case 'm': main_pe    = atoi(optarg);        break;
        case 'i': n_iter     = atol(optarg);        break;
        case 't': secs       = atof(optarg);        break;
        case 'w': work       = atol(optarg);        break;
        case 'a': alloc_wrds = get_amount(optarg);  break;
          
        case 's':
          seed      = strtoul(optarg, NULL, 16);
          have_seed = true;
          break;

        case 'h':
        default:
        USAGE:
          mprint_np(0, 0,
                    "Usage:\t%s <args>\n"
                    "\t-m main_pe   main_pe-- for contended test only\n"
                    "\t-i n_iter    repeat this many times\n"
                    "\t-t secs      requested time per test\n"
                    "\t-w work      force a specific no. of atomics per PE\n"
                    "\t-a alloc     if <= 0 use a static location; else do dynamic allocation of this\n"
                    "\t               no. of words and use the last one as the atomic destination [S]\n"
                    "\t-s seed      PRNG seed in hex\n"
                    "\t-h           print usage\n"
                    "\t\n"
                    "\t\n"
                    "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n"
                    "\t                               K, M, G, T, P for 1000^x\n"
                    "\t\n"
                    "\tNote: recommend some testing with large heap amount (>3GB) due to\n"
                    "\t      Shmem bugs seen in past!\n"
                    "\t\n"
                    , basename(argv[0]));
          // print MPP options and exit<-true
          mpp_usage(true);
      }
    }
  }

  if (!have_seed) {
    seed = mpp_get_seed();        // per-PE seed
    seed = mpp_accum_long(seed);  // now all have same random seed
  }

  mprint_np(0, 0, "\nmain_pe %6d  n_iter %4ld  secs %5.2f  seed %016lx\n\n",
          main_pe, n_iter, secs, seed);
  if (n_iter <= 0) {
    mprint(0, 0, "ERROR: bad value for n_iter (%ld)\n", n_iter);
    goto USAGE;
  }

  // per-PE PRNG stream
  xors_t rd = xors_init(seed, MY_PROC);

  int64_t   work_computed;
  double    time_computed;
  long     *Scratch = NULL;  // a pointer to our symmetric location
  long     *Val     = NULL;  // the single symm. location to be updated
  const int n_tests = 3;  // uncontended, contended, asymmetric

  {
    static long val = 0;

    if (alloc_wrds > 0) {
      // use last location in large symmetric array
      Scratch = mpp_calloc(alloc_wrds, sizeof(long));
      mpp_assert(NULL != Scratch);
      int64_t idx = alloc_wrds - 1;
      Val = &Scratch[idx];
      mprint_np(0, 0, "using last elt (idx %ld) of symm. array for atomics\n\n", idx);
    }
    else {
      Val = &val;
      mprint_np(0, 0, "using single static location for atomics\n\n");
    }
  }

  work_computed = do_timing(Val, secs, &rd);
  if (work <= 0) {
    // scale to a per-test amount of work (rough estimate)
    work = MAX(1, work_computed / n_tests);
  }
  mprint_np(0, 0, "\nmain_pe %6d  n_iter %4ld  work %9ld  (work/time scaled by %d)\n",
             main_pe, n_iter, work, n_tests);

  while (n_iter-- > 0) {
    do_uncontended(Val, work, &rd);
    time_computed = do_contended(Val, work, &rd, main_pe);
    do_asymmetric(Val, work, &rd, main_pe, MAX(secs / n_tests, time_computed));
    mprint_np(0, 0, "\n");
  }

  // we do this last since really poor implementations could hang...
  do_notify_test();

  mpp_barrier(1);
  mpp_free(Scratch);

  mpp_util_end();  // this exits
}
