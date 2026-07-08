#include <assert.h>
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
// get loom-related functions
#include <mpp_utilV4_loom.h>

enum init_e {
  init_normal, init_test
};

enum fin_e {
  fin_normal, fin_destroy, fin_end
};

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

// TODO: consider moving a version of this into mpp_setup_loom
//       but the mprint()s will have to go...

void cpu_test_one_core (int64_t work_count, double total_cal_secs)

{
  brand_t br;
  const int64 chunk=1024;
  int64_t i, work_done;
  uint64_t seed, sum;
  double start;

  seed   = getpid();
  seed <<= 16;
  seed  += time(NULL);
  seed <<= 16;
  seed  += loom_thread_id();
  brand_init(&br, seed);

  sum = 0;
  work_done = 0;
  start = wall();
  while (1) {
    for (i = 0; i < chunk; i++)
      sum ^= brand(&br);
    work_done += chunk;

    // we obey work_count, if given
    if (work_count > 0) {
      if (work_done >= work_count)
        break;
    }
    // otherwise just work for 'total_cal_secs'
    else {
      double now = wall();
      if ((now - start) >= total_cal_secs)
        break;
    }
  }
  if (sum == 0)  printf("intermediate test which depends on sum...");

  loom_post_result((void *) work_done, 0);
}
LOOMIFY_PARALLEL(, cpu_test_one_core, int64_t, work_count, double, total_cal_secs)

void do_cpu_test (double total_cal_secs)

{
  int ws;
  long count;
  int64_t to_do=(1L<<22);
  double one_t, all_t;
  void *r;

  ws = loom_warp_size();
  if (ws <= 1) {
    mprint(0, 0, "nothing to test-- warp size is %d\n", ws);
    return;
  }

  mprint_np(0, 0, "\nCPU-only test for ~%.3f secs -- %d threads\n\n", total_cal_secs, ws);

  // establish time for 1 core
  one_t = wall();
  loom_enqueue_parallel(1, LOOM_TASK(cpu_test_one_core, 0, total_cal_secs/2.0));
  loom_wait();
  one_t = MAX(wall() - one_t, 1.0e-9);

  count = 0;
  while (NULL != (r = loom_get_result())) {
    to_do = (int64_t) r;
    count++;
  }
  if (1 != count) {
    mprint(MY_PROC, 0, "ERROR: count is %ld\n", count);
  }
  mprint(MY_PROC, (0 == MY_PROC) ? 0 : 1, "one_t %f  work_done %ld\n", one_t, to_do);

  // establish time for all cores
  all_t = wall();
  loom_enqueue_parallel(ws, LOOM_TASK(cpu_test_one_core, to_do, 0.));
  loom_wait();
  all_t = MAX(wall() - all_t, 1.0e-9);

  count = 0;
  while (NULL != (r = loom_get_result())) {
    count++;
  }
  if (ws != count) {
    mprint(MY_PROC, 0, "ERROR: count is %ld\n", count);
  }
  mprint(MY_PROC, (0 == MY_PROC) ? 0 : 1, "all_t %f\n", all_t);
  mprint(MY_PROC, (0 == MY_PROC) ? 0 : 1,
          "speedup with %d threads is %.3f\n", ws, one_t / (all_t/ws));
}

// init with random if br!=NULL; else to constant val

void Init_array (uint64_t *data, size_t n_words, brand_t *br, uint64_t val)

{
  int id, ws;
  size_t i, start, stop, q, r;

  id = loom_thread_id();
  ws = loom_warp_size();
  q  = n_words / ws;
  r  = n_words - q*ws;

  // first r do q+1;
  if (id < r) {
    start  = 0;
    start += (q+1) * id;

    stop  = start;
    stop += q+1;
  }
  // remaining (ws-r) do q:
  else {
    start  = (q+1) * r;
    start +=  q    * (id - r);

    stop   = start;
    stop  += q;
  }
  if (0 == id)
    mprint(0, 0, "init... me - [%8ld,%8ld]\n", start, stop);

  if (NULL == br) {
    for (i = start; i < stop; i++)
      data[i] = val;
  }
  else {
    for (i = start; i < stop; i++)
      data[i] = brand(br);
  }
  if (0 == id)
    mprint(0, 0, "calling full barrier (threads & PEs)\n");
  Mpp_Barrier_Loom(1);
  if (0 == id)
    mprint(0, 0, "full barrier complete\n");
}

void Do_atomic_test (uint64_t *data, long len, long count)

{
  long i;
  brand_t br;
  uint64_t seed, idx, rem_pe, x;

  seed   = MY_PROC;
  seed <<= 16;
  seed  += loom_thread_id();
  mprint(MY_PROC, 2, "hello[%s]  seed is %08lx\n", __func__, seed);

  brand_init(&br, seed);

  // init array to 0
  Init_array(data, len, NULL, 0);

  bool use_divbymul = true;
  divbymul_t div_len;
  divbymul_t div_procs;

  if (_divbymul_prep(len,   &div_len  )) {
    mprint(0, 0, "WARNING: _divbymul_prep failed for len %ld\n", len);
    use_divbymul = false;
  }
  if (_divbymul_prep(PROCS, &div_procs)) {
    mprint(0, 0, "WARNING: _divbymul_prep failed for PROCS %ld\n", PROCS);
    use_divbymul = false;
  }

  if (use_divbymul)
  for (i = 0; i < count; i++) {
    x = brand(&br);

    // div by mul code requires <= 2^63
    x &= _maskr(63);

    uint64_t q;

    q = _divbymul63(x, div_len);    // x / len
    idx = x - q*len;                  // x % len
    x   = q;

    q = _divbymul63(x, div_procs);   // x' / procs
    rem_pe = x - q*PROCS;             // x' % procs

    mpp_long_fadd((long *)&data[idx], 1, rem_pe);
  }
  else {
    x = brand(&br);

    // div by mul code requires <= 2^63
    x &= _maskr(63);

    // old code
    idx    = x % len;    x /= len;
    rem_pe = x % PROCS;

    mpp_long_fadd((long *)&data[idx], 1, rem_pe);
  }
}
LOOMIFY_PARALLEL(, Do_atomic_test, uint64_t *, data, long, len, long, count)

#define MAX_XFER_WORDS  (1L<<12)

void Do_stress_test (uint64_t *data, size_t n_words, int64_t count, uint64_t pe_seed)

{
  brand_t br;
  int64 i, index;
  size_t xfer_amt, xfer_tot=0;
  int rem_pe;
  uint64 src[MAX_XFER_WORDS];

  // seed each thread independently
  brand_init(&br, pe_seed + loom_thread_id());

  // init array to random
  Init_array(data, n_words, &br, 0);

  while (count > 0) {
    bool do_get;
    uint64_t x = brand(&br);

    do_get = (x & 0x1) ? true : false;  x >>= 1;

    // pick a random transfer amount (in words)
    xfer_amt = 1L << (3 + (x & 0x7));   x >>= 3;
    xfer_amt = MIN(xfer_amt, MAX_XFER_WORDS);

    // pick a random PE
    rem_pe = x % PROCS;                 x  /= PROCS;

    // pick a random location
    index = x % n_words;

    // stay in-bounds
    xfer_amt = MIN(xfer_amt, n_words - index);

    if (do_get) {
      // to make things simple we get to the same local address
      mpp_get(&data[index], &data[index], xfer_amt, rem_pe);
    }
    else {
      // prepare data
      for (i = 0; i < xfer_amt; i++)
        src[i] = brand(&br);
      // send it
      mpp_put(&data[index], &src[0], xfer_amt, rem_pe);
    }

    xfer_tot += xfer_amt;

    count--;
  }
  // wait for all threads and PEs to finish
  Mpp_Barrier_Loom(1);

  //  total_words = Loom_Reduce_Integer(total_words, LOOM_OP_ADD);
  //if (0 == loom_thread_id())
  //    mprint(MY_PROC, 1, "%zd total words sent from this PE (using all threads)\n", total_words);

  assert(sizeof(void *) >= sizeof(xfer_tot));

  // each guy reports how much they sent
  loom_post_result((void *) xfer_tot, 0);
}
LOOMIFY_PARALLEL(, Do_stress_test, uint64_t *, data, size_t, n_words,
                  int64_t, count, uint64_t, pe_seed)

static
int64_t  get_amount      (const char *str)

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

#define N_STATIC_WORDS 32768L

int main (int argc, char *argv[])

{
  int64_t atomic_count=15000, stress_count=35000;
  size_t n_data=N_STATIC_WORDS;
  static uint64_t scratch[N_STATIC_WORDS];
  uint64_t *data=NULL;
  bool is_static=false;
  int new_argc;
  double t, cal_secs=1.0;
  bool reset_actimer=true;

  enum init_e init_mode = init_normal;
  enum fin_e  fin_mode  = fin_normal;

  assert(sizeof(long) == sizeof(uint64_t));

  loom_create(0, 0);

  if (1) {
    new_argc = mpp_util_init(argc, argv, mpp_init_loom(MPP_THREAD_MULTIPLE, true));
  }
  else {
    new_argc = mpp_util_init(argc, argv, mpp_init_null(0));
  }

  if (loom_warp_size() > 1)
    mprint(0, 0, "number of threads on this PE is %d\n", loom_warp_size());
  mprint(0, 2, "new_argc %d\n", new_argc);
  mprint(MY_PROC, 1, "hello[%s]  %s\n", __func__, mpp_hostname());

  {
    int opt;

    while ((opt = getopt(argc, argv, "n:a:s:c:i:f:r:h")) >= 0) {
      switch (opt) {
      case 'n':  n_data        = get_amount(optarg);
        break;

      case 'a':  atomic_count  = get_amount(optarg);
        break;

      case 's':  stress_count  = get_amount(optarg);
        break;

      case 'c':  cal_secs      = atof(optarg);
        break;

      case 'i':  init_mode     = atoi(optarg);
        break;

      case 'f':  fin_mode      = atoi(optarg);
        break;

      case 'r':  reset_actimer = atoi(optarg);
        break;

      case 'h':
        goto USAGE;
        break;

      default:
      USAGE:
        mprint_np(0, 0, "Usage:\t%s <args>\n", basename(argv[0]));
        mprint_np(0, 0, "\t-n <count>          # of words per PE [S]\n");
        mprint_np(0, 0, "\t-a <count>          # of atomics to perform per thread [S]\n");
        mprint_np(0, 0, "\t-s <count>          # of puts (stress test) to perform per thread [S]\n");
        mprint_np(0, 0, "\t-c <secs>           time (estimated) to allow for loom calibration\n");
        mprint_np(0, 0, "\t-i <init_mode>      %d=normal, %d=primary calls thread_ctl also (test)\n",
                                                init_normal, init_test);
        mprint_np(0, 0, "\t-f <fin_mode>       %d=normal, %d=loom_destroy+mpp_util_end\n",
                                                fin_normal, fin_destroy);
        mprint_np(0, 0, "\t                    %d=just end (test)\n",
                                                fin_end);
        mprint_np(0, 0, "\t-r <reset_actimer>  1=yes(default), 0=no\n");
        mprint_np(0, 0, "\t\n");
        mprint_np(0, 0, "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n");
        mprint_np(0, 0, "\t                               K, M, G, T, P for 1000^x\n");
        mprint_np(0, 0, "\t\n");

        // print MPP options and exit<-true
        mpp_usage(true);
      }
    }
  }

  mprint(0, 1, "init_mode is %d  fin_mode is %d\n", init_mode, fin_mode);
  if (init_mode == init_test) {
    // register primary thread too (proposed shmem extension says it is not required)
    // this is a test to see that there are no ill-effects
    mpp_thread_ctl(MPP_OP_ACTIMER_INITIALIZE | MPP_OP_THREAD_REGISTER | MPP_OP_ACTIMER_START);
    mprint(0, 0, "WARNING: primary called mpp_thread_ctl\n");
  }

#if 1  // BEGIN: CPU TEST

  // establish speedup due to multithreading/multicore
  // this is largely a test of whether we are having affinity/binding issues
  do_cpu_test(cal_secs);

  mpp_util_summarize(reset_actimer);
#endif  // END: CPU TEST

  if (n_data <= N_STATIC_WORDS) {
    mprint(0, 0, "using static space for testing\n");
    data = &scratch[0];
    is_static = true;
  }
  else {
    mprint(0, 0, "using dynamic (mpp_alloc) space for testing\n");
    data = mpp_alloc(n_data * sizeof(*data));
    if (NULL == data) {
      mprint(0, 0, "out of memory!!! - increase symmetric heap size??\n");
      mpp_exit(1);
    }
    is_static = false;
  }

  mprint_np(0, 0, "\nparms:\tatomic_count %6ld  stress_count %6ld  n_data %zd\n\n",
          atomic_count, stress_count, n_data);

  mpp_barrier(1);
  t = wall();
  mprint_np(0, 0, "\n>>> begin atomic test  len %zd  count %ld <<<\n\n", n_data, atomic_count);
  loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(Do_atomic_test, data, n_data, atomic_count));
  loom_wait();  // main thread must participate
  mpp_barrier(1);
  t = MAX(wall() - t, 1.0e-9);

  {
    // now just one thread on every PE counts their local stuff:
    long i, sum=0, expected;

    expected = loom_warp_size() * PROCS * atomic_count;

    // requires coherence with atomics
    for (i = 0; i < n_data; i++)
      sum += data[i];

    mprint(MY_PROC, 1, "my sum is %12ld\n", sum);
    mpp_barrier(1);

    sum = mpp_accum_long(sum);
    mprint(0, 0, "overall sum is %12ld  %s\n", sum, (sum==expected) ? "SUCCESS" : "FAILURE");
    mprint(0, 0, "%f total threads detected by atomic test\n", sum/(double)atomic_count);
    mprint(0, 0, "%.3fM atomics per second  (t %.3f)\n",
            atomic_count*loom_warp_size()*1.0e-6/t*PROCS, t);

    mpp_util_summarize(reset_actimer);
  }

#if 1  // Begin: stress test
  mpp_barrier(1);
  t = wall();
  mprint(0, 0, "\n>>> begin stress test  len %zd  count %ld<<<\n\n", n_data, stress_count);
  int64_t total_words;

  {
    uint64_t seed = mpp_get_seed();  // per PE seed
    loom_enqueue_parallel(loom_warp_size(),
                           LOOM_TASK(Do_stress_test, data, n_data, stress_count, seed));
    loom_wait();  // main thread must participate
    mpp_barrier(1);
    total_words = 0;

    void *r;
    while (NULL != (r = loom_get_result())) {
      total_words += (int64_t) r;
    }
    mprint(MY_PROC, 1, "%ld total words sent from this PE (using all threads)\n", total_words);

    total_words = mpp_accum_long(total_words);
  }
  t = MAX(wall() - t, 1.0e-9);
  mprint(0, 0, "%.3fM xfers/sec  %.3fGB/sec  (t %.3f)\n",
          stress_count*loom_warp_size()*1.0e-6/t*PROCS,
          total_words*8.*1.0e-9/t,
          t);
#endif  // End: stress test

  if (! is_static) {
    mpp_free(data);
    data = NULL;
  }

  if (0) {  // BEGIN: checking compilation of EXAMPLES in documentation
    //
    // thread
    //
    loom_create(0, 0);

    // mpp init for loom with all threads registered for comms:
    argc = mpp_util_init(argc, argv, mpp_init_loom(MPP_THREAD_MULTIPLE, true));

    if (loom_warp_size() > 1)
      mprint(0, 0, "number of threads on this PE is %d\n", loom_warp_size());
    mprint(MY_PROC, 0, "hello[%s]  %s\n", __func__, mpp_hostname());

    // there are actually several valid approaches for this...
    int ret = mpp_util_fin();
    loom_destroy(LOOM_CLEANUP);
    exit(ret);
  } // END: test compilation of EXAMPLES in documentation

  mpp_barrier(1);  // safety

  if (fin_mode == fin_normal) {
    int ret;

    mprint_np(0, 0, "calling mpp_util_fin then loom_destroy\n");
    ret = mpp_util_fin();
    loom_destroy(LOOM_CLEANUP);
    exit(ret);
  }
  else if (fin_mode == fin_destroy) {
    mprint_np(0, 0, "calling loom_destroy then mpp_util_end\n");
    loom_destroy(LOOM_CLEANUP);
    mpp_util_end();
  }
  else if (fin_mode == fin_end) {
    mprint_np(0, 0, "just calling mpp_util_end\n");
    // should also work fine...
    mpp_util_end();
  }

  mprint(0, 0, "ERROR: bad value for fin_mode (%d)\n", fin_mode);
  mpp_exit(1);
}

