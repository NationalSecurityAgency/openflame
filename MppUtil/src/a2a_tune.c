#include "mpp_utilV4.h"
#include "mpp_utilV4_private.h"

#define TESTRUN_TRIES 2

#define DEBUG  4    // debug verbosity, 0=max
#define INFO   1    // info  verbosity, 0=max

static
int   randomize_input    (void *buf, size_t n_bytes, brand_t *br)
{
  // carefully fill with random data

  if (NULL == br)
    return -1;

  uint64_t addr = (uint64_t) buf;
  while (0 != (addr % sizeof(uint64_t)) && n_bytes > 0) {
    n_bytes--;
    addr++;
  }
  long n_words = n_bytes / sizeof(uint64_t);
  mprint(0, DEBUG, "filling with %ld random words\n", n_words);

  long i;
  uint64_t *arr = (uint64_t *) addr;

  for (i = 0; i < n_words; i++)
    arr[i] = brand(br);

  return 0;
}

// some ideas for computing the bandwidth
//   - max of 2 runs
//   - median of 3
//   - average of 2  (decided to use this for now)
//
// IMPORTANT: for each run we take min across PEs, so they are guaranteed to get the same value
//
// in case of error, they all return < 0.
// 

static MPP4_NOWARN
double alltoall_testrun  (mpp_alltoall_t *a2a, brand_t *br,
                          int allowed_patterns, int allowed_p2p,
                          long chunk_nbytes, long barrier_period, long reserved,
                          void *dst, void *src, size_t bin_capacity, long max_targets)
{
  const long n_tests = TESTRUN_TRIES;

  long i     = 0;
  int  ret   = 0;
  long n_err = 0;
  int verbosity = mpp_alltoall_get_level(a2a);
  
  ret = mpp_alltoall_init(a2a, allowed_patterns, allowed_p2p,
                           chunk_nbytes, barrier_period, reserved);
  n_err = mpp_accum_long((ret) ? 1 : 0);
  if (n_err > 0) {
    mprint(0, verbosity, "WARNING: init failed on %ld PEs - (0: %d)\n", n_err, ret);
    return -1.0;
  }

  long   my_bytes      = 0;
  long   global_bytes  = 0;
  double sum_t         = 0.;
  double report_bw     = -1.0;

  for (i = 0; i < n_tests; i++) {
    double t;
    long n_done = 0;

    randomize_input(src, bin_capacity * PROCS, br);

    mprint(0, DEBUG, "doing testrun %ld\n", i);
    t = wall();
    n_done = mpp_alltoall_expert(a2a, dst, src, NULL, bin_capacity, max_targets);
    t = wall() - t;
    mprint(0, DEBUG, "testrun time %.3f secs for %.2fMiB\n",
            t, (n_done * bin_capacity)/(double)(1L<<20));
    my_bytes += n_done * bin_capacity;
    
    // make sure no one returned < 0:
    n_err = mpp_accum_long((n_done < 0)           ? 1 : 0);
    if (n_err > 0) {
      mprint(0, 0, "ERROR: alltoall failure(1) on %ld PEs - n_done %ld\n", n_err, n_done);
      goto DONE;
    }

    // it's also an error to do fewer targets than requested:
    n_err = mpp_accum_long((n_done < max_targets) ? 1 : 0);
    if (n_err > 0) {
      mprint(0, 0, "ERROR: alltoall failure(2) on %ld PEs - n_done %ld\n", n_err, n_done);
      goto DONE;
    }

    sum_t += t;
  }
  // make sure time is positive
  sum_t = MAX(1.0e-9, sum_t);

  // compute average bw
  global_bytes = mpp_accum_long(my_bytes);
  report_bw    = global_bytes / sum_t;

  // must take min over PEs (to make certain they are equal)
  report_bw = mpp_min_double(report_bw);
  
 DONE:
  if (n_err) {
    mprint(0, 0, "ERROR: testrun failed!\n");
    return -2.0;
  }

  mprint_np(0, verbosity, "per-PE BW %7.4f GB/sec  global BW %9.2f GB/sec  targets %ld  my time %5.2f\n",
             report_bw/PROCS*1.0e-9, report_bw*1.0e-9, max_targets, sum_t);

  return report_bw;
}

#if MPP_USE_SHMEM

static
double get_p2p_rate      (void *dst, void *src, size_t bin_capacity,
                          int allowed_patterns, int allowed_p2p)
{
  size_t max_bytes  = PROCS * bin_capacity;
  int mpp4_patterns = allowed_patterns & ~MPP_A2A_NOPARM;

  long n_bytes, n_err;
  int *perm=NULL;
  double t, rate;

  rate = -1.0;  // default

  // default value
  if (0 == mpp4_patterns) {
    // mpp4 custom all-to-all not allowed
    goto DONE;
  }

  perm  = (int *) calloc(PROCS, sizeof(*perm));
  n_err = mpp_accum_long((NULL == perm) ? 1 : 0);
  if (n_err > 0) {
    mprint(0, 0, "ERROR: calloc failed!\n");
    goto DONE;
  }

  {
    // make same random perm on each PE
    brand_t br;
    brand_init(&br, 0x3488abc6uL);
    mpp_make_perm(PROCS, perm, &br);
  }

  // setup for point-to-point protocol
  void (*p2p_fcn)(void *, const void *, size_t, int);
  if      (allowed_p2p & MPP_A2A_PUTNB)  p2p_fcn = mpp_putmem_nb;
  else if (allowed_p2p & MPP_A2A_GETNB)  p2p_fcn = mpp_getmem_nb;
  else if (allowed_p2p & MPP_A2A_PUT )  p2p_fcn = mpp_putmem;
  else if (allowed_p2p & MPP_A2A_GET )  p2p_fcn = mpp_getmem;
  else {
    mprint(0, 0, "ERROR: bad p2p (0x%x)\n", allowed_p2p);
    goto DONE;
  }

  // each sends 16KB to a random PE (1-to-1)
  n_bytes = MIN(16384L, max_bytes);

  mprint(0, DEBUG, "before %.1f KiB transfer\n", n_bytes/1024.);

  mpp_barrier(1);
  t = wall();
  p2p_fcn(dst, src, n_bytes, perm[MY_PROC]);
  mpp_barrier(1);
  t = wall() - t;
  t = MAX(t, 1.0e-6);
  rate = n_bytes / t;
  mprint(0, DEBUG, "%5f secs  %6.1f MB/sec/PE\n", t, rate*1.0e-6);

  // each sends more to the same random PE (1-to-1)
  n_bytes = MIN((1L<<22), max_bytes);

  mprint(0, DEBUG, "before %.1f MB transfer\n", n_bytes*1.0e-6);

  mpp_barrier(1);
  t = wall();
  p2p_fcn(dst, src, n_bytes, perm[MY_PROC]);
  mpp_barrier(1);
  t = wall() - t;
  t = MAX(t, 1.0e-6); 
  rate = n_bytes / t;
  mprint(0, DEBUG, "%5f secs  %6.1f MB/sec on this PE\n", t, rate*1.0e-6);

  // IMPORTANT: compute global average-- all PEs must get same value
  rate = mpp_accum_double(rate) / PROCS;

  mprint(0, INFO, "rate %6.1f MB/sec per PE  total %.2f GB/sec\n",
          rate*1.0e-6, PROCS*rate*1.0e-9);
  
 DONE:
  free(perm);
  perm = NULL;

  return rate;
}

// modify one or both of bin_capacity and max_targets so that tests
// are likely to be complete within time_allowed

static
int   scale_parms        (size_t *new_bin_capacity, long *new_max_targets,
                          double p2p_rate, size_t bin_capacity, long max_targets,
                          double allowed_time, int estimated_n_tests)
{
  bool scale_nbytes=false, scale_targets=false;

  // make sure all PEs agree
  allowed_time = mpp_min_double(allowed_time);

  // what are we allowed to change?
  scale_nbytes  = (NULL == new_bin_capacity) ? false : true;
  scale_targets = (NULL == new_max_targets)  ? false : true;

  if (p2p_rate <= 0.) {
    mprint(0, 0, "ERROR: invalid p2p_rate (%f)\n", p2p_rate);
    mpp_exit(1);
  }

  if (allowed_time <= 0.) {
    allowed_time = 10.;  // 10 seconds
    mprint(0, 0, "WARNING: insufficient time allowed, increasing to %.1f secs\n",
            allowed_time);
  }

  double scale_factor = 1.0;
  double estimated_time =
    estimated_n_tests * bin_capacity * max_targets / p2p_rate;

  if (estimated_time <= allowed_time) {
    // current values are fine
    scale_factor = 1.0;
  }
  else if (scale_nbytes && scale_targets) {
    // take part from each
    scale_factor = sqrt(estimated_time / allowed_time);
  }
  else if (scale_nbytes || scale_targets) {
    // take all from one
    scale_factor = estimated_time / allowed_time;
  }
  else {
    mprint(0, 0, "ERROR: no scaling allowed\n");
    mpp_exit(1);
  }

  // make sure all PEs agree
  scale_factor = mpp_max_double(scale_factor);

  if (scale_factor < 1.0) {
    mprint(MY_PROC, 0, "ERROR: bad scale_factor (%f)\n", scale_factor);
    mpp_exit(1);
  }

  bool output = false;
  if (scale_nbytes) {
    if (1.0 == scale_factor) {
      *new_bin_capacity = bin_capacity;
    }
    else {
      *new_bin_capacity = bin_capacity / scale_factor;
      *new_bin_capacity = 512 * (*new_bin_capacity / 512);  // multiple of 512 bytes
      if (*new_bin_capacity <= 0)
        *new_bin_capacity = bin_capacity;
      if (bin_capacity != *new_bin_capacity) {
        mprint(0, INFO, "new_bin_capacity %zd (%.2f)  ",
                *new_bin_capacity, bin_capacity / (double)*new_bin_capacity);
        output = true;
      }
    }
  }
  if (scale_targets) {
    if (1.0 == scale_factor) {
      *new_max_targets = max_targets;
    }
    else {
      *new_max_targets = max_targets / scale_factor;
      *new_max_targets = MAX(*new_max_targets, 4);      // at least 4
      *new_max_targets = MIN(*new_max_targets, PROCS);  // <= PROCS
      if (max_targets != *new_max_targets) {
        mprint(0, INFO, "max_targets %ld (%.2f)  ",
                *new_max_targets, max_targets / (double)*new_max_targets);
        output = true;
      }
    }
  }
  if (output)
    mprint(0, INFO, "n_tests %d\n", estimated_n_tests);  // add linefeed

  return 0;
}

// MPP_A2A_XOR and MPP_A2A_MOD are generally not very good
// so we'll typically reject them unless no other patterns are possible...

static
long  try_squash         (int *comm_pattern, long n_patt)
{
  int squash[] = { MPP_A2A_XOR, MPP_A2A_MOD };
  const long n_squash = sizeof(squash)/sizeof(squash[0]);

  long p, s, count;

  // count the number of inferior patterns that appear:
  count = 0;
  for (p = 0; p < n_patt; p++)
    for (s = 0; s < n_squash; s++) {
      if (comm_pattern[p] == squash[s])
        count++;
    }
  if (0 == count)
    // none appear, so nothing to do
    goto DONE;

  if (n_patt <= count)
    // all patterns are inferior, so just use them
    goto DONE;

  // remove inferior patterns
  count = 0;
  for (p = 0; p < n_patt; p++) {
    for (s = 0; s < n_squash; s++) {
      if (comm_pattern[p] == squash[s])
        break;
    }
    if (s == n_squash)
      // keep it
      comm_pattern[count++] = comm_pattern[p];
    // ...else it is squashed
  }
  if (count < n_patt)
    mprint(0, INFO, "squashed %ld inferior patterns\n", n_patt-count);
  n_patt = count;

 DONE:
  return n_patt;
}

// call mpp_alltoall_init repeatedly to figure out how many value choices we have for each
// return 0 if ok, -1 if we have zero of any of these...   

static
int   create_iterators   (mpp_alltoall_t *a2a,   size_t bin_capacity,
                          int allowed_patterns,  int allowed_p2p,
                          int  **comm_pattern,   long *n_patt,
                          int  **p2p,            long *n_p2p,
                          long **barrier_period, long *n_period,
                          long **chunk_nbytes,   long *n_chunk)
{
  long i;
  int to_try;
  int ret;

  // save, then (temporarily) reduce verbosity
  int save_verbosity = mpp_alltoall_get_level(a2a);
  mpp_alltoall_set_level(a2a, DEBUG);  // only prints if mprint_level >= DEBUG...

  // do chunks first...
  //
  {
    to_try   = 7;
    *n_chunk = to_try;
    if (NULL == (*chunk_nbytes = malloc(to_try * sizeof(**chunk_nbytes))))
      goto MALLOC_FAILED;
    
    // (reverse of) 768, 2304, ..., 559872
    for (i = 0; i < to_try; i++)
      (*chunk_nbytes)[i] = 768 * (long) pow(3.0, to_try-1 - i);
  }

  {
    // now do the barrier period...
    to_try    = 5;
    *n_period = to_try;
    if (NULL == (*barrier_period = malloc(to_try * sizeof(**barrier_period))))
      goto MALLOC_FAILED;
    
    // (reverse of) 1 + {64, 1024, 16384, 262144, 4194304}
    for (i = 0; i < to_try; i++)
      (*barrier_period)[i] = 1 + 64 * (1L << (4 * (to_try-1 - i)));
  }

  // now the comm patterns
  *n_patt = 0;
  to_try  = allowed_patterns;
  if (NULL == (*comm_pattern = malloc(_popcnt(to_try) * sizeof(**comm_pattern))))
    goto MALLOC_FAILED;

  while (to_try) {
    ret = mpp_alltoall_init(a2a, to_try, allowed_p2p, 0, 0, 0);
    if (ret) {
      break;  // we're done
    }
    // have a valid pattern:
    (*comm_pattern)[*n_patt] = a2a->comm_pattern;
    (*n_patt)++;
    // try for next pattern
    to_try ^= a2a->comm_pattern;
  }
  // squash some inferior patterns if found and if alternatives exist...
  *n_patt = try_squash(*comm_pattern, *n_patt);

  // now the p2p
  *n_p2p = 0;
  to_try = allowed_p2p;
  if (NULL == (*p2p = malloc(_popcnt(to_try) * sizeof(**p2p))))
    goto MALLOC_FAILED;

  while (to_try) {
    ret = mpp_alltoall_init(a2a, allowed_patterns, to_try, 0, 0, 0);
    if (ret) {
      break;  // we're done
    }
    // have a valid pattern:
    (*p2p)[*n_p2p] = a2a->p2p;
    (*n_p2p)++;
    // try for next pattern
    to_try ^= a2a->p2p;
  }

  // restore verbosity
  mpp_alltoall_set_level(a2a, save_verbosity);

  mprint_np(0, INFO, "\n *** setup for autotuning ***\n\n");
  mprint(0, INFO, "n_chunk %ld  n_period %ld  n_patt %ld  n_p2p %ld\n",
          *n_chunk, *n_period, *n_patt, *n_p2p);
  if (*n_chunk <= 0 || *n_period <= 0 || *n_patt <= 0 || *n_p2p <= 0) {
    mprint(0, 0, "WARNING: autotuning not possible\n");
    return -1;
  }

  return 0;

 MALLOC_FAILED:
  // restore verbosity
  mpp_alltoall_set_level(a2a, save_verbosity);

  mprint(MY_PROC, 0, "ERROR: out-of-memory!\n");
  mpp_exit(1);
}

static
void  destroy_iterators  (int  *comm_pattern,   long n_patt,
                          int  *p2p,            long n_p2p,
                          long *barrier_period, long n_period,
                          long *chunk_nbytes,   long n_chunk)
{
  free(comm_pattern);
  free(p2p);
  free(barrier_period);
  free(chunk_nbytes);
}

struct tune { double bw; mpp_alltoall_t *a2a; };

static
void  update_best        (struct tune *best, struct tune *new)
{
  int ret;

  if (new->bw < 0.) {
    mprint(0, 0, "WARNING: testrun failed!\n");
    return;
  }

  if (new->bw < best->bw) {
    // nothing to do
    return;
  }

  if (new->bw <= 0.) {
    mprint(0, 0, "WARNING: new->bw is %f\n", new->bw);
    // replace with somewhat arbitrary value
    new->bw = 1.0e6;
  }

  mprint(0, INFO, "*** IMPROVED BW ***\n");
  best->bw = new->bw;                             // save better bw
  ret = mpp_alltoall_set(best->a2a, new->a2a);  // save better a2a
  if (ret) {
    mprint(MY_PROC, 0, "ERROR: mpp_alltoall_set returned %d\n", ret);
    sleep(1);
    mpp_exit(1);
  }
}

#endif // End: MPP_USE_SHMEM

// make sure all PEs make same decision...

static MPP4_NOWARN
bool  deadline_expired   (double deadline)
{
  long thresh, count;
  double now = wall();

  thresh = MAX(1, PROCS / 2);

  count = mpp_accum_long((now >= deadline) ? 1 : 0);
  mprint(0, DEBUG, "thresh %ld  count %ld\n", thresh, count);
  if (count >= thresh)
    return true;
  else
    return false;
}

// tune relative to allowed patterns and p2p and subject to timeout (in seconds)
// after this call a2a will contain the best parms we've found
// both src and dst will be scribbled on by this routine

int   mpp_alltoall_tune  (mpp_alltoall_t *a2a, void *dst, void *src, size_t bin_capacity,
                          int allowed_patterns, int allowed_p2p, double timeout)
{
#if MPP_USE_SHMEM
  int ret, verbosity= 1 + mpp_alltoall_get_level(a2a);
  long i;
  long max_targets=PROCS;
  double deadline;
  double p2p_rate = -1.0;
  const double null_bw    = 1.0;      // should never see this
  const double default_bw = 1000.0;   // default, if we can't run anything
  struct tune new, best_vendor, best_mpp4;

  if (0 == mprint_get_level()) {
    mprint_world(0, 0, "\nNote: running in minimal verbosity mode\n\n");
  }

  brand_t br;
  brand_init(&br, MY_PROC ^ 0xe07a8d1a5a504926uL);  // PRNG for filling src buffer

  if (0 == allowed_patterns)
    allowed_patterns = MPP_A2A_GOODPATT;
  if (0 == allowed_p2p)
    allowed_p2p = MPP_A2A_ANYP2P;

  int  *comm_pattern  =NULL;  long n_patt  =0;
  int  *p2p           =NULL;  long n_p2p   =0;
  long *barrier_period=NULL;  long n_period=0;
  long *chunk_nbytes  =NULL;  long n_chunk =0;

  mprint(0, 0, "start of tuning routine...  Note: some runtime errors ok during tuning\n");

  if (timeout <= 0.)  timeout = 60.;
  deadline = wall() + timeout;
  mprint(0, verbosity, "timeout is %.1f secs\n", timeout);

  // cleanup (init):
  memset(dst, MY_PROC&0xff, bin_capacity * PROCS);
  memset(src, MY_PROC&0xff, bin_capacity * PROCS);

  // we need some scratch a2a's (and bad bandwidths)
  new.a2a         = mpp_alltoall_create(verbosity);  new.bw         = null_bw;
  best_vendor.a2a = mpp_alltoall_create(verbosity);  best_vendor.bw = null_bw;
  best_mpp4.a2a   = mpp_alltoall_create(verbosity);  best_mpp4.bw   = null_bw;

  // we need to make sure we have at least one valid strategy, so call init now
  mprint(0, DEBUG, "calling mpp_alltoall_init...\n");
  ret = mpp_alltoall_init(best_mpp4.a2a, allowed_patterns, allowed_p2p, 0, 0, 0);
  if (ret) {
    mprint(MY_PROC, 0, "ERROR: required init failed - %d\n", ret);
    sleep(1);
    mpp_exit(1);
  }
  // give it some (poor) default bw
  best_mpp4.bw = default_bw;
  // should be better than vendor bw (since vendor isn't known to be available yet)
  if (best_mpp4.bw <= best_vendor.bw) {
    mprint(MY_PROC, 0, "ERROR: internal(1)\n");
    sleep(1);
    mpp_exit(1);
  }

#if HAVE_ALARM
  bool alarmed=false;
  if (1) {
    // seeing deadlock on mxshmem...
    unsigned int secs;
    
    secs = MAX(timeout + 120, timeout * 1.2);
    secs = MAX(secs, 180);
    mprint(0, verbosity, "setting alarm for %d seconds\n", secs);
    alarm(secs);
    alarmed = true;
  }
#endif

  // establish a baseline point-to-point rate
  p2p_rate = get_p2p_rate(dst, src, bin_capacity, allowed_patterns, allowed_p2p);

  if (p2p_rate > 0.) {
    // try to scale both bin_capacity and max_targets, if needed...
    max_targets = PROCS;
    scale_parms(&bin_capacity,       // scale bin_capacity
                 &max_targets,        // scale max_targets
                 p2p_rate,            // estimated p2p rate
                 bin_capacity,        // user bin_capacity
                 max_targets,         // max_targets==PROCS for full all-to-all
                 deadline - wall(),  // remaining time
                 50*TESTRUN_TRIES);  // '50' to allow for many tests, some slow
    
    if (!mpp_equal_long(bin_capacity)) {
      mprint(0, 0, "ERROR: mismatch of bin_capacity\n");
      mpp_exit(1);
    }
  }

  // pass 0 - try vendor, if allowed
  // Note: we don't know it is available until we try mpp_alltoall_init
  if (allowed_patterns & MPP_A2A_VENDOR) {
    if (deadline_expired(deadline))  goto AFTER_VENDOR;  // remember to keep checking deadline
    
    // Note: VENDOR doesn't allow for changing max_targets...
    max_targets = PROCS;
    
    mprint_np(0, verbosity,
               "\n *** pass 0 - try vendor - %.0f secs remain ***\n\n", deadline-wall());
    new.bw = alltoall_testrun(new.a2a, &br, MPP_A2A_VENDOR, allowed_p2p, 0, 0, 0,
                               dst, src, bin_capacity, max_targets);
    
    // save a2a state and update best bw
    update_best(&best_vendor, &new);
  }
  
  // Note: we are modifying allowed_patterns to only permit custom/mpp4 alltoall in tuning below
  allowed_patterns &= ~MPP_A2A_NOPARM;
  if (0x0 == allowed_patterns) {
    mprint(0, verbosity, "no valid comm patterns remain\n");
    goto AFTER_TUNING;
  }

  ret = create_iterators(new.a2a, bin_capacity, allowed_patterns, allowed_p2p,
                          &comm_pattern,   &n_patt,
                          &p2p,            &n_p2p,
                          &barrier_period, &n_period,
                          &chunk_nbytes,   &n_chunk);
  if (ret) {
    goto AFTER_TUNING;
  }

 AFTER_VENDOR:
  {
    // passes:   <1>  <  2  >   <                 3, 4                  >  <5>
    int n_tests = 1 + n_chunk + 2 * (n_p2p + n_patt + n_chunk + n_period) + 2;
    
    n_tests *= 1.3;  // pessimize
    n_tests  = MIN(10, n_tests); 

    // bin_capacity is considered fixed due to (possible) vendor test above
    // so just scale max_targets based on that value plus actual #tests and time left
    max_targets = PROCS;
    scale_parms(NULL,                     // no further scaling of bin_capacity
                 &max_targets,             // scale max_targets
                 p2p_rate,                 // estimated p2p rate
                 bin_capacity,             // user bin_capacity
                 PROCS,                    // max_targets==PROCS for full all-to-all
                 deadline - wall(),       // remaining time
                 n_tests*TESTRUN_TRIES);  // total attempts
  }
  if (!mpp_equal_long(max_targets)) {
    mprint(0, 0, "ERROR: mismatch of max_targets\n");
    mpp_exit(1);
  }

  // pass 1 - make a single call to get basic timing result from custom mpp4 routine
  if (deadline_expired(deadline))  goto AFTER_TUNING;  // remember to keep checking deadline
  mprint_np(0, verbosity, "\n *** pass 1  baseline  max_targets %ld  %.0f secs remain ***\n\n",
             max_targets, deadline-wall());
  new.bw = alltoall_testrun(new.a2a, &br, allowed_patterns, allowed_p2p, 0, 0, 0,
                             dst, src, bin_capacity, max_targets);
  // save a2a state and update best bw
  update_best(&best_mpp4, &new);
  
  mprint_np(0, verbosity, "\n *** pass 2  chunk size  max_targets %ld  %0.f secs remain ***\n\n",
             max_targets, deadline-wall());

  // pass 2 - just try optimizing chunk size
  if (n_chunk > 1)
    for (i = 0; i < n_chunk; i++) {
      if (deadline_expired(deadline))  goto AFTER_TUNING;  // remember to keep checking deadline

      if (best_mpp4.a2a->chunk_nbytes == chunk_nbytes[i])
        continue;  // nothing new!

      mprint(0, verbosity, "*** chunk_nbytes %ld ***\n", chunk_nbytes[i]);
      new.bw = alltoall_testrun(new.a2a, 
                                 &br, 
                                 best_mpp4.a2a->comm_pattern,
                                 best_mpp4.a2a->p2p,
                                 chunk_nbytes[i],
                                 best_mpp4.a2a->barrier_period,
                                 best_mpp4.a2a->reserved,
                                 dst, src, bin_capacity, max_targets);
      // if bw is improved, save a2a state and update best bw
      update_best(&best_mpp4, &new);
    }

  // passes 3 and 4
  for (long pass = 3; pass <= 4; pass++) {

    mprint_np(0, verbosity, "\n *** pass %ld  max_targets %ld  %.0f secs remain ***\n\n",
               pass, max_targets, deadline-wall());

    // a - optimize get/put/getnb/putnb
    if (n_p2p > 1)
      for (i = 0; i < n_p2p; i++) {
        if (deadline_expired(deadline))  goto AFTER_TUNING;  // remember to keep checking deadline
        
        if (best_mpp4.a2a->p2p == p2p[i])
          continue;  // nothing new!
        
        mprint(0, verbosity, "*** p2p %04x ***\n", p2p[i]);
        new.bw = alltoall_testrun(new.a2a, 
                                   &br,
                                   best_mpp4.a2a->comm_pattern,
                                   p2p[i],
                                   best_mpp4.a2a->chunk_nbytes,
                                   best_mpp4.a2a->barrier_period,
                                   best_mpp4.a2a->reserved,
                                   dst, src, bin_capacity, max_targets);
        // if bw is improved, save a2a state and update best bw
        update_best(&best_mpp4, &new);
      }
    
    // b - optimize patt
    if (n_patt > 1)
      for (i = 0; i < n_patt; i++) {
        if (deadline_expired(deadline))  goto AFTER_TUNING;  // remember to keep checking deadline
        
        if (best_mpp4.a2a->comm_pattern == comm_pattern[i])
          continue;  // nothing new!
        
        mprint(0, verbosity, "*** patt %04x ***\n", comm_pattern[i]);
        new.bw = alltoall_testrun(new.a2a, 
                                   &br,
                                   comm_pattern[i],
                                   best_mpp4.a2a->p2p,
                                   best_mpp4.a2a->chunk_nbytes,
                                   best_mpp4.a2a->barrier_period,
                                   best_mpp4.a2a->reserved,
                                   dst, src, bin_capacity, max_targets);
        // if bw is improved, save a2a state and update best bw
        update_best(&best_mpp4, &new);
      }
    
    // c - optimize chunk_nbytes
    if (n_chunk > 1)
      for (i = 0; i < n_chunk; i++) {
        if (deadline_expired(deadline))  goto AFTER_TUNING;  // remember to keep checking deadline
        
        if (best_mpp4.a2a->chunk_nbytes == chunk_nbytes[i])
          continue;  // nothing new!
        
        mprint(0, verbosity, "*** chunk_nbytes %ld ***\n", chunk_nbytes[i]);
        new.bw = alltoall_testrun(new.a2a, 
                                   &br,
                                   best_mpp4.a2a->comm_pattern,
                                   best_mpp4.a2a->p2p,
                                   chunk_nbytes[i],
                                   best_mpp4.a2a->barrier_period,
                                   best_mpp4.a2a->reserved,
                                   dst, src, bin_capacity, max_targets);
        // if bw is improved, save a2a state and update best bw
        update_best(&best_mpp4, &new);
      }
    
    // d - optimize barrier_period
    if (n_period > 1)
      for (i = 0; i < n_period; i++) {
        if (deadline_expired(deadline))  goto AFTER_TUNING;  // remember to keep checking deadline
        
        if (best_mpp4.a2a->barrier_period == barrier_period[i])
          continue;  // nothing new!
        
        mprint(0, verbosity, "*** barrier_period %ld ***\n", barrier_period[i]);
        new.bw = alltoall_testrun(new.a2a, 
                                   &br,
                                   best_mpp4.a2a->comm_pattern,
                                   best_mpp4.a2a->p2p,
                                   best_mpp4.a2a->chunk_nbytes,
                                   barrier_period[i],
                                   best_mpp4.a2a->reserved,
                                   dst, src, bin_capacity, max_targets);
        // if bw is improved, save a2a state and update best bw
        update_best(&best_mpp4, &new);
      }
  }  // End: loop on pass

 AFTER_TUNING:
  mprint_np(0, verbosity, "\n *** pass 5  tweak chunk size  max_targets %ld ***\n\n", max_targets);

#if HAVE_ALARM
  if (alarmed) {
    alarm(0);  // disable alarm
    alarmed = false;
  }
#endif
  
  // try small tweaks to chunk_nbytes (ignore deadline!)
  {
    const long save_c = best_mpp4.a2a->chunk_nbytes;
    long test_c = save_c / sqrt(3);
    for (int i = 0; i < 6; ++i) {
      new.bw = alltoall_testrun(new.a2a, 
                                &br,
                                best_mpp4.a2a->comm_pattern,
                                best_mpp4.a2a->p2p,
                                16 * round(test_c / 16.0),
                                best_mpp4.a2a->barrier_period,
                                best_mpp4.a2a->reserved,
                                dst, src, bin_capacity, max_targets);
      // if bw is improved, save a2a state and update best bw
      update_best(&best_mpp4, &new);
      test_c *= pow(3, 1.0/5.0);
    }
  }

  // TODO: consider another try of VENDOR to account for
  // time-based variation (e.g. interference)
  // to do a good job of this we'd need to change all the optimization stuff
  // to work on rates rather than times
  
  {
    double t = wall();
    
    if (t >= deadline)
      mprint(0, verbosity, "deadline exceeded by %.2f sec  timeout was %.2f secs\n", t-deadline, timeout);
    else
      mprint(0, verbosity, "%.2f secs left    timeout was %.2f secs\n", deadline-t, timeout);
  }

  if (best_vendor.bw > MAX(default_bw, null_bw))
    mprint(0, verbosity, "best vendor rate  %9.2f GB/sec\n", best_vendor.bw*1.0e-9);
  if (best_mpp4.bw   > MIN(default_bw, null_bw))
    mprint(0, verbosity, "best mpp4 rate    %9.2f GB/sec\n", best_mpp4.bw*1.0e-9);

  destroy_iterators(comm_pattern,   n_patt,
                     p2p,            n_p2p,
                     barrier_period, n_period,
                     chunk_nbytes,   n_chunk);

  // cleanup (fin):
  memset(dst, 0, bin_capacity * PROCS);
  memset(src, 0, bin_capacity * PROCS);

  {
    bool   vendor = false;
    double rate   = 0.;

    if (best_vendor.bw > best_mpp4.bw) {
      vendor = true;
      rate   = best_vendor.bw;
      ret    = mpp_alltoall_set(a2a, best_vendor.a2a);
    }
    else {
      vendor = false;
      rate   = best_mpp4.bw;
      ret    = mpp_alltoall_set(a2a, best_mpp4.a2a);
    }
    if (ret) {
      mprint(MY_PROC, 0, "ERROR: mpp_alltoall_set returned %d\n", ret);
      sleep(1);
      mpp_exit(1);
    }

    mprint(0, 0, "\n%s wins  estimate %9.2f GB/sec\n",
            (vendor) ? "vendor" : "mpp4", rate*1.0e-9);
    mprint(0, 0, "%s\n\n", mpp_alltoall_info(a2a));
  }
  
  // must destroy our scratch a2a's
  mpp_alltoall_destroy(new.a2a);
  mpp_alltoall_destroy(best_vendor.a2a);
  mpp_alltoall_destroy(best_mpp4.a2a);

  // TODO: is this a good place for this?
  mpp_util_summarize(true);

  // confirm that each PE has the same strategy
  // Note: this depends on internals of a2a structure
#if (ALLTOALL_VERSION != 1)
#error "ALLTOALL_VERSION has changed"
#endif
  {
    bool ok = true;

    if (!mpp_equal_long(a2a->comm_pattern)) {
      mprint(0, 0, "ERROR: mismatch of comm_pattern\n");
      ok = false;
    }
    if (!mpp_equal_long(a2a->p2p)) {
      mprint(0, 0, "ERROR: mismatch of p2p\n");
      ok = false;
    }
    if (!mpp_equal_long(a2a->barrier_period)) {
      mprint(0, 0, "ERROR: mismatch of barrier_period\n");
      ok = false;
    }
    if (!mpp_equal_long(a2a->reserved)) {
      mprint(0, 0, "ERROR: mismatch of reserved\n");
      ok = false;
    }
    if (!mpp_equal_long(a2a->chunk_nbytes)) {
      mprint(0, 0, "ERROR: mismatch of chunk_nbytes\n");
      ok = false;
    }
    if (ok) {
      mprint(0, verbosity, "strategies agree\n");
    }
    else {
      mpp_exit(1);
    }
  }

  return 0;  // ok

#else  // ! MPP_USE_SHMEM :
  return mpp_alltoall_init(a2a, allowed_patterns, allowed_p2p, 0, 0, 0);

#endif  // End: cases of MPP_USE_SHMEM
}
