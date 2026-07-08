// inputs:
//    message size, iter count, % of PEs active, 1- or 2-sided(?), seed
// 
// loop on iters
//   make a random involution (see test_collect)
//   write as disjoint 2-cycles
//   have first <percent active> send and receive
//   report b/w, time, and time in barrier
//

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <libgen.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <bitops.h>
#include <mpp_utilV4.h>
#include <xorspp.h>

#ifndef MAX
#define MAX(A,B)  (((A)>(B))?(A):(B))
#endif
#ifndef MIN
#define MIN(A,B)  (((A)<(B))?(A):(B))
#endif

// sort on barrier times (increasing)
typedef struct {
  long src_pe;
  long dst_pe;
  long nsec;
} info_t;
#define CMP_INFO(A,B)    ((A).nsec < (B).nsec)
#define MS_COMPARE       CMP_INFO
#define MS_SORTTYPE      info_t
#define MS_QUALIFIER     static
#include <multisort.h>

// sort on outlier count (increasing)
typedef struct {
  int32_t pe;
  int32_t count;
} outlier_t;
#define CMP_OUTLIER(A,B)  ((A).count < (B).count)
#define MS_COMPARE       CMP_OUTLIER
#define MS_SORTTYPE      outlier_t
#define MS_QUALIFIER     static
#include <multisort.h>

static int64_t
get_amount (const char *str)
{
  long double val;
  int         pos;
  int64_t     ret;

  if (NULL == str) {
    printf("NULL string!\n");
    return -1;
  }

  if (1 == sscanf(str, "%Lf%n", &val, &pos)) {
    char s = str[pos];

    if (isalpha(s) && strchr("ptgmkb", tolower(s))) {
      const int64_t mul = (isupper(s)) ? 1000 : 1024;

      switch (tolower(s)) {
        case 'p':  val *= mul;  // fallthrough
        case 't':  val *= mul;  // fallthrough
        case 'g':  val *= mul;  // fallthrough
        case 'm':  val *= mul;  // fallthrough
        case 'k':  val *= mul;  // fallthrough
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

static void
make_perm (int32_t n, int32_t *perm, xors_t *rd)
{
  // exchange algorithm
  perm[0] = 0;
  for (int32_t i = 1; i < n; i++) {
    int32_t j = xorspp(rd) % (i+1);
    if (j < i) {
      int32_t k = perm[j];
      perm[j] = i;
      perm[i] = k;
    }
    else {
      perm[i] = i;
    }
  }
}

static int
make_random_involution(int32_t *perm, int64_t len, xors_t *rd)
{
  int ret = 0;

  int32_t *pi     = calloc(len, sizeof(int32_t));
  int32_t *pi_inv = NULL;
  int32_t *swap   = NULL;

  mpp_assert(NULL != pi);

  // make a random perm:
  make_perm(len, pi, rd);

  if (1) {
    // write down the involution
    for (int64_t i = 0; i < len; i+=2) {
      if ((i+1) < len) {
        perm[pi[  i]] = pi[1+i];
        perm[pi[1+i]] = pi[  i];
      }
      else {
        // fixed point:
        perm[pi[i]] = pi[i];
      }
    }
  }
  else {
    // this is overkill for a random involution:
    pi_inv = calloc(len, sizeof(int32_t));
    swap   = calloc(len, sizeof(int32_t));

    mpp_assert(NULL != pi_inv);
    mpp_assert(NULL != swap);

    // write down its inverse
    for (int64_t i = 0; i < len; i++) {
      pi_inv[pi[i]] = i;
    }
    
    // write down structured involution which swaps adjacent guys:
    for (int64_t i = 0; i < len; i+=2) {
      if ((i+1) < len) {
        // swap:
        swap[i  ] = i+1;
        swap[i+1] = i;
      }
      else {
        // identity:
        swap[i] = i;
      }
    }
    
    // our random involution is the structured swap[] guy conjugated by the random pi
    for (int64_t i = 0; i < len; i++) {
      perm[i] = pi[swap[pi_inv[i]]];
    }
  }

  // confirm it's an involution
  for (int64_t i = 0; i < len; i++) {
    //printf(" %3d", perm[i]);
    if (perm[perm[i]] != i) {
      mprint(MY_PROC, 0, "ERROR: involution test failed at position %ld of %ld\n", i, len);
      ret = -1;
      goto DONE;
    }
  }
  
DONE:
  //printf("\n");
  
  free(swap);
  free(pi);
  free(pi_inv);

  return ret;
}

typedef struct {
  int  dst_pe;
  int  words;
  long nsec;
} obs_t;

static obs_t
do_p2p_test(uint64_t dst[restrict], uint64_t src[restrict], int64_t max_words,
            double lg_min_word, double lg_max_word,
            double prob, xors_t *shared_rd, xors_t *private_rd)
{
  // we want a random involution
  int32_t *pi2 = malloc(PROCS * sizeof(int32_t));
  mpp_assert(NULL != pi2);
  
  make_random_involution(pi2, PROCS, shared_rd);

  int  dst_pe = pi2[MY_PROC];
  bool active = false;

  // now we sample randomly (but same on all PEs) for lg(words) in [lg_min_word, lg_max_word]
  int64_t word_count = pow(2.0, lg_min_word + dxorspp(shared_rd) * (lg_max_word - lg_min_word));
  word_count = MAX(word_count, 1);
  word_count = MIN(word_count, max_words);

  for (int64_t i = 0; i < word_count; i++)
    src[i] = xorspp(private_rd);

  if (0) {  // testing only
    int fixed  = 0;
  
    fixed = mpp_accum_long((MY_PROC == dst_pe) ? 1 : 0);
    if (fixed > 1) {
      mprint(0, 0, "ERROR: too many fixed points %d\n", fixed);
      mpp_exit(1);
    }
  }
  
  if (pi2[dst_pe] != MY_PROC) {
    mprint(MY_PROC, 0, "ERROR: not an involution  pi2[%d] == %d != %ld\n",
           dst_pe, pi2[dst_pe], MY_PROC);
    mpp_exit(1);
  }

  if (dst_pe == MY_PROC || dxorspp(private_rd) >= prob) {
    active = false;
  }
  else {
    active = true;
  }

  // long active_count = mpp_accum_long(active);

  mpp_barrier(1);
  if (active) {
    mpp_put(dst, src, word_count, dst_pe);
  }
  double t = wall();
  mpp_barrier(1);
  t = wall() - t;
  obs_t obs = { .dst_pe = -1, .words = 0, .nsec = 0 };
  
  if (active) {
    obs.dst_pe = dst_pe;
    obs.words  = word_count;
    obs.nsec   = t * 1.0e9;
  }

  free(pi2);
  pi2 = NULL;
  
  return obs;
}

// https://wikipedia/en/Outlier#Tukey.27s_test
// if q1, q2, q3 are the quartiles, then we expect outliers to fall outside the interval
//    [ q1 - k * (q3 - q1), q3 + k * (q3 - q1) ]
// for some k.  Article suggest k=1.5 for "outlier" and k=3.0 for "far out".

static void
do_report (info_t *all_info, int64_t iters, int64_t limit, double *k_arr, int64_t k_count)
{
  int64_t i, j, k;
  outlier_t outlier[k_count][PROCS];

  for (k = 0; k < k_count; k++)
    for (j = 0; j < PROCS; j++) {
      outlier[k][j].count = 0;
      outlier[k][j].pe    = j;
    }

  for (i = 0; i < iters; i++) {
    info_t *info  = &all_info[i * PROCS];
    int64_t count = PROCS;
    
    ms_sort_info_t(info, count, 0);
    
    while (count > 0 && info[0].nsec <= 0) {
      count--;
      info++;
    }
    if (count < 4)
      continue;  // useless for small data
    long q1 = info[(long)(0.25 * count)].nsec;
    long q3 = info[(long)(0.75 * count)].nsec;
    if (q1 == q3)
      continue;  // useless for small data
    
    for (j = 0; j < count; j++) {
      // look for unusually small values (stragglers)
      double tukey = (q1 - info[j].nsec) / (double)(q3 - q1);

      for (k = 0; k < k_count; k++)
        if (tukey >= k_arr[k]) {
          outlier[k][info[j].src_pe].count++;
          outlier[k][info[j].dst_pe].count++;
        }
    }
  }

  const double thresh = 3.5;
  mprint_np(0, 0, "\n");
  mprint_np(0, 0, "will report at least 1 results per threshold\n");
  mprint_np(0, 0, "will report up to %ld results which exceed %4.1f\n", limit, thresh);
  mprint_np(0, 0, "\n");

  // now do the Tukey test on each of the different thresholds
  for (k = 0; k < k_count; k++) {
    ms_sort_outlier_t(&outlier[k][0], PROCS, 0);
    int32_t q1 = outlier[k][(long)(0.25 * PROCS)].count;
    int32_t q3 = outlier[k][(long)(0.75 * PROCS)].count;

    int64_t tot = 0;
    for (j = 0; j < PROCS; j++)
      tot += outlier[k][j].count;
    mprint_np(0, 0, "Tukey threshold %6.2f  total events %10ld  q1 %6d  q3 %6d  mean %.1f\n",
              k_arr[k], tot, q1, q3, tot/(double)PROCS);

    // check in decreasing order...
    for (j = PROCS-1; j >= 0; j--) {
      if (q3 > q1) {
        // look for unusually large values
        double tukey = (outlier[k][j].count - q3) / (double)(q3 - q1);
        if (tukey >= thresh || j == (PROCS-1)) {
          char host[100];
          strncpy(host, mpp_hostname(), 100);
          host[99] = '\0';
          mpp_buffered_broadcast_string(host, outlier[k][j].pe);

          if (j >= (PROCS-limit))
            mprint_np(0, 0, "k %7.2f  count %6d  pe %6d  host %s\n",
                      tukey, outlier[k][j].count, outlier[k][j].pe, host);
          else if (j == (PROCS-limit-1))
            mprint_np(0, 0, "...\n");
        }
        else if (tot > 0 && tot == outlier[k][j].count) {
          char host[100];
          strncpy(host, mpp_hostname(), 100);
          host[99] = '\0';
          mpp_buffered_broadcast_string(host, outlier[k][j].pe);
          
          mprint_np(0, 0, "ALL  count %6d  pe %6d  host %s\n",
                    outlier[k][j].count, outlier[k][j].pe, host);
        }
      }
    }
    mprint_np(0, 0, "\n");
  }
    
#if 0
  if (0) {
    if (0 == i)
      mprint_np(0, 0, " -------- iter %8ld --------\n", iter);
    mprint_np(0, 0, "k %7.2f  src %6ld  dst %6ld  q1 %8ld q3 %8ld * %8ld\n",
              k, info[i].src_pe, info[i].dst_pe, q1, q3, info[i].nsec);
    mpp_barrier(1);
    if (0) {
      if (MY_PROC == info[i].src_pe)
        mprint_np(MY_PROC, 1, "  src %6ld  host %s\n", MY_PROC, mpp_hostname());
      if (MY_PROC == info[i].dst_pe)
        mprint_np(MY_PROC, 1, "  dst %6ld  host %s\n", MY_PROC, mpp_hostname());
    }
  }
  mpp_barrier(1);
#endif
  
}

int
main (int argc, char *argv[])
{
  const int max_k = 20;
  
  int64_t  iters        = 0;
  double   lg_min_word  = 0.;    // 8 bytes
  double   lg_max_word  = 18.0;  // 2 MiB
  int64_t  limit        = 20;
  double   prob         = 1.0;
  double   k_arr[max_k];  //;  = {5., 10., 25., 50.};
  int64_t  k_count      = 0;
  uint64_t seed         = 0;
  bool     have_seed    = false;
  
  argc = mpp_util_init(argc, argv, mpp_init_null(0));
  
  {
    int opt;
    
    while ((opt = getopt(argc, argv, "i:m:M:l:p:k:s:h")) >= 0) {
      switch (opt) {
        case 'i':  iters = get_amount(optarg);   break;
        case 'm':  lg_min_word = atof(optarg);   break;
        case 'M':  lg_max_word = atof(optarg);   break;
        case 'l':  limit = atol(optarg);         break;
        case 'p':  prob = atof(optarg);          break;
          
        case 'k':
          if (k_count < max_k) {
            k_arr[k_count] = atof(optarg);
            if (k_arr[k_count] > 0.)
              k_count++;
          }
          break;
          
          
        case 's':
          seed = strtoul(optarg, NULL, 16);
          have_seed = true;
          break;
          
        case 'h':
        default:
        USAGE:
          mprint_np(0, 0,
                    "Usage:\t%s <args>\n"
                    "\t-i <int>      iteration count [S]\n"
                    "\t-m <float>    log2(min_words) (def: %.2f)\n"
                    "\t-M <float>    log2(max_words) (def: %.2f)\n"
                    "\t-l <int>      limit on outliers reported (def: %ld)\n"
                    "\t-p <float>    probability that PE is active (def: %6.4f%%)\n"
                    "\t-k <float>    use multiple times to input several Tukey thresholds\n"
                    "\t-s <hex>      seed\n"
                    "\t\n"
                    "\t-h            print usage\n"
                    "\t\n"
                    "\t[S] means we accept suffixes - k, m, g, t, p for 1024^x\n"
                    "\t                               K, M, G, T, P for 1000^x\n"
                    "\t\n"
                    "\tNotes:\n"
                    "\t\n"
                    "\tSymm. memory usage is the sum of 2*max buffer size (src+dst) and\n"
                    "\t  24 bytes * iters * PEs. The latter is to gather perf. data\n"
                    "\t\n"
                    "\tYou likely want to run just 1 or 2 PEs per node and to\n"
                    "\t  increase symm. heap size so you can run more iterations.\n"
                    "\t\n"
                    "\tHowever, if you run many iterations on a busy machine then\n"
                    "\t  you may well see events due to application interference.\n"
                    "\t\n"
                    "\tMultiple independent short to medium runs which report the\n"
                    "\t  the same outlier nodes is probably the thing to look for...\n"
                    "\t\n"
                    , basename(argv[0]), lg_min_word, lg_max_word, limit, prob);
          
          // print MPP options and exit<-true
          mpp_usage(true);
      }
    }
  }

  limit = MAX(1, limit);

  if (k_count <= 0) {
    k_count = 0;
    k_arr[k_count++] =  5.;
    k_arr[k_count++] = 12.;
    k_arr[k_count++] = 30.;
  }

  // Note: shared seed case
  if (!have_seed) {
    seed = mpp_get_seed();
    seed = mpp_accum_long(seed);  // now all have same random seed
    have_seed = true;
  }

  mprint_np(0, 0, "iters %8ld  log2(min_words)  %.2f  log2(max_words) %.2f\n",
            iters, lg_min_word, lg_max_word);
  mprint_np(0, 0, "limit %4ld  active %6.4f%%  seed %016lx\n",
            limit, 100.*prob, seed);
  mprint_np(0, 0, "  %ld Tukey thresholds: ", k_count);
  for (int i = 0; i < k_count; i++)
    mprint_np(0, 0, " %4.1f", k_arr[i]);
  mprint_np(0, 0, "\n");

  if (iters <= 0 || lg_min_word < 0. || lg_min_word > lg_max_word || prob <= 0.) {
    mprint_np(0, 0, "ERROR: bad parameters\n");
    goto USAGE;
  }

  // two RNGs:
  xors_t shared_rd  = xors_init(seed,           0);
  xors_t private_rd = xors_init(seed, 1 + MY_PROC);
  
  // scratch space
  uint64_t *dst = NULL;
  uint64_t *src = NULL;
  
  int64_t max_words = pow(2.0, lg_max_word + .01);
  max_words = (max_words / sizeof(*dst)) * sizeof(*dst);
  max_words = MAX(max_words, 64);
  
 dst = mpp_alloc(2 * max_words * sizeof(*dst));
  if (NULL == dst) {
    mprint(MY_PROC, 0, "ERROR: mpp_alloc failed (1)\n");
    mpp_exit2(1, 1.0e7);
  }
  src = &dst[max_words];

  size_t items = iters * PROCS;
  mprint_np(0, 0, "trying mpp_calloc of %.4f GiB\n", items * sizeof(info_t) / (double)(1L<<30));
  info_t *info = mpp_calloc(items, sizeof(info_t));
  int words_per_item = sizeof(info_t) / sizeof(long);

  if (NULL == info) {
    mprint_np(0, 0, "ERROR: no memory for <info> array ; reduce your iter count...\n");
    mpp_exit(1);
  }
  if (3 != words_per_item)
    mprint(0, 0, "WARNING: words per item is %d != 3\n", words_per_item);
  if (0 != sizeof(info_t) % sizeof(long)) {
    mprint(0, 0, "ERROR: bad struct size...\n");
    mpp_exit(1);
  }

  int64_t my_outliers = 0;
  double elapsed = wall();
  double w = 0.;
  for (int64_t i = 0; i < iters; i++) {
    w -= wall();
    obs_t obs =
      do_p2p_test(dst, src, max_words, lg_min_word, lg_max_word, prob, &shared_rd, &private_rd);
    w += wall();
    
    if (obs.nsec > 0) {
      info[i * PROCS + MY_PROC].src_pe = MY_PROC;
      info[i * PROCS + MY_PROC].dst_pe = obs.dst_pe;
      info[i * PROCS + MY_PROC].nsec   = obs.nsec;
      mprint(0, 1, "iter %8ld  words %8d\n", i, obs.words);
    }
  }
  // we cheat a bit and use mpp_accumv_long to (effectively) gather and broadcast all results
  mpp_accumv_long((long *)info, (long *)info, iters * PROCS * words_per_item);
  
  double max = mpp_max_double(w);
  double min = mpp_min_double(w);
  mprint_np(0, 0, "average nsec per iteration: %9.1f  [max]\n", 1.0e9*max/iters);
  mprint_np(0, 0, "average nsec per iteration: %9.1f  [min]\n", 1.0e9*min/iters);
  elapsed = wall() - elapsed;
  mprint_np(0, 0, "\ntotal elapsed time is %.1f seconds\n", elapsed);

  mpp_barrier(1);
  mpp_free(dst);
  dst = src = NULL;

  do_report(info, iters, limit, k_arr, k_count);

  if (0) {
    int64_t k    = my_outliers;
    int64_t tot  = mpp_accum_long(k);
    double  mean = tot / (double)PROCS;

    mpp_nanosleep(1.0e7);
    mpp_barrier(1);
    double bits = 0.;
    const double thresh = 25.0; 
    mprint_np(0, 0, "%ld total observations  reporting results scoring >= %.1f bits\n",
              tot, thresh);
    if (my_outliers > 0)
      bits = -(k * log(mean) - mean - lgamma(1+k)) / log(2.0);
    if (bits >= thresh && my_outliers > mean)
      mprint_np(MY_PROC, 0, "PE %6ld  bits %8.3f  mean %8.3f  mine %6ld  %s\n",
                MY_PROC, bits, mean, k, mpp_hostname());
  }

  mpp_barrier(1);
  mpp_free(info);
  info = NULL;

  mprint_set_filter(NULL);  // silence final output
  mpp_util_end();  // this exits
}
