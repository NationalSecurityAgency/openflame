// to build test driver:
// clang -pthread -DFLETCHER_MAIN=1 -march=native -O2 -Wall -g -std=gnu11 fletcher64.c -o fletcher64 -lloom
// gcc -pthread -DFLETCHER_MAIN=1 -march=native -O2 -Wall -g -std=gnu11 fletcher64.c -o fletcher64 -lloom

#define _XOPEN_SOURCE 600  // posix_memalign()
#include "fletcher64.h"

#include <string.h>

#include <bitops.h>

// we decided we always want robust MIN,MAX
#undef MIN
#undef MAX

// MAX, MIN without multiple evaluations of arguments:
#if defined(__GNUC__) || defined(__clang__)
#  define MIN(a,b)                              \
  ({ typeof (a) _a = (a); typeof (b) _b = (b);  \
    (_a < _b) ? _a : _b; })
#  define MAX(a,b)                              \
  ({ typeof (a) _a = (a); typeof (b) _b = (b);  \
    (_a > _b) ? _a : _b; })
#endif

// WORDS -> the size of the vector operations performed in 64-bit words.
// You likely want this to be the hardware vector length in words,
// or possibly twice that.

// user can #define WORDS to override these defaults:

#ifndef WORDS
#if defined __AVX512F__
#define WORDS 8L  // 512 bits
#elif defined __AVX2__
#define WORDS 4L  // 256 bits
#elif defined __AVX__
#define WORDS 2L  // 128 bits
#else
#define WORDS 4L  // default to 256 bits
#endif
#endif

#define BYTES (WORDS * sizeof(uint64_t))

typedef uint64_t vec __attribute__((vector_size(BYTES)));

size_t
fletcher64_align_bytes(void)
{
  return (size_t)BYTES;
}

// s mod (2**n-k)
static uint32_t
mod2n_k(uint64_t s, int k)
{
  const int n   = 32;
  uint64_t  num = (1L << n) - k;

  // int i=0, j=0;
  while (s > _maskr(32)) {
    s = k * (s >> n) + (s & _maskr(32));
    //++i;
  }
  while (s >= num) {
    s -= num;
    //++j;
  }
  // printf("%d %d\n", i, j);
  return (uint32_t)s;
}

static uf_check_t
fletcher64_partial(const uint64_t *ptr, int64_t word_count, uf_check_t partial)
{
  vec *data = (vec *)&ptr[0];

  // initializing the index register to compute sum1
  vec idx_lo, idx_hi;
  for (int i = 0; i < WORDS; ++i) {
    idx_hi[i] = 2 * (word_count - i) - 1;
    idx_lo[i] = 2 * (word_count - i);
  }

  vec lo, hi;
  vec sum0 = { 0 };
  vec sum1 = { 0 };
  // computing sum0 and sum1 for WORD multiples using vectorization
  for (int64_t i = 0; (i + WORDS) <= word_count; i += WORDS) {
    lo = *data & _maskr(32);          // LO 32 bits
    hi = (*data >> 32) & _maskr(32);  // HO 32 bits
    sum0 += lo + hi;                  // one half of fletcher64

    lo *= idx_lo;
    hi *= idx_hi;
    sum1 += lo + hi;  // other half (scaled)
    // update scaling factors:
    idx_lo -= 2 * WORDS;
    idx_hi -= 2 * WORDS;
    ++data;
  }
  for (int j = 1; j < WORDS; j++) {
    sum0[0] += sum0[j];
    sum1[0] += sum1[j];
  }
  uf_check_t ck = { .sum0 = mod2n_k(sum0[0], 5),
                    .sum1 = mod2n_k(sum1[0], 5) };

  // computing sum0 and sum1 for leftovers of WORD multiples
  if (word_count % WORDS) {
    ptr = (uint64_t *)&data[0];
    for (int j = 0; j < (word_count % WORDS); ++j) {
      lo[j]   = *ptr & _maskr(32);
      hi[j]   = (*ptr >> 32) & _maskr(32);
      sum0[j] = lo[j] + hi[j];

      lo[j] *= idx_lo[j];
      hi[j] *= idx_hi[j];
      sum1[j] = lo[j] + hi[j];
      ++ptr;
    }
    for (int j = 1; j < (word_count % WORDS); ++j) {
      sum0[0] += sum0[j];
      sum1[0] += sum1[j];
    }

    ck.sum0 = mod2n_k(sum0[0] + (uint64_t)ck.sum0, 5);
    ck.sum1 = mod2n_k(sum1[0] + (uint64_t)ck.sum1, 5);
  }

  // combine with partial cksum that was passed in:
  ck.sum1 =
    mod2n_k((uint64_t)ck.sum1 + (uint64_t)partial.sum1 + word_count*2*(uint64_t)partial.sum0, 5);
  ck.sum0 =
    mod2n_k((uint64_t)ck.sum0 + (uint64_t)partial.sum0, 5);

  return ck;
}

// Note: we need *ptr to be vector-aligned!!
uf_check_t
fletcher64(const uint64_t *ptr, int64_t word_count, uf_check_t partial)
{
  // To ensure there is no 64-bit arithmetic overflow:
  // sum_{i=1}^{2**n} (i)(2**32) = (2**n)(2**n+1)(2**31) < 2**64
  //                              2**2n < 2**32
  //                                  n < 16
  // word_count*2 < 2**16 bits = 2**10 (64-bit) words
  // word_count < 2**9 (64-bit) words
  // using bound: 2**8 (per lane)
  int64_t bound = (1uL << 8) * WORDS;  // TODO: check me

  // do bound multiples
  int64_t i = 0;
  while ((i + bound) <= word_count) {
    partial = fletcher64_partial(&ptr[i], bound, partial);
    i += bound;
  }

  // do leftovers of multiples of bound
  if (i < word_count) { partial = fletcher64_partial(&ptr[i], word_count - i, partial); }

  // printf("s0: %08x s1: %08x\n", partial.sum0, partial.sum1);

  return partial;
}

// Much more expensive but handles alignment issues, endianness, and partial words
// TODO: test me...

uf_check_t
fletcher64mem(const void *ptr, int64_t byte_count, uf_check_t partial)
{
  // 'bound' ensures there is no 64-bit arithmetic overflow:
  // see details in fletcher64() above
  int64_t bound = (1uL << 8) * WORDS;

  // an aligned work area:
  uint64_t work[bound] __attribute__((aligned(BYTES)));

  while (byte_count > 0) {
    int64_t max_bytes  = bound * sizeof(uint64_t);
    int64_t iter_bytes = MIN(byte_count, max_bytes);
    // Note: last word could be partial:
    int64_t words = (iter_bytes + sizeof(uint64_t) - 1) / sizeof(uint64_t);

    // zeroize last word (could be partial):
    work[words - 1] = 0;
    // copy data into aligned space of words:
    memcpy(work, ptr, iter_bytes);
#if M64_BIG_ENDIAN
    // assume little-endian is our standard, else swap 32-bit pieces
    for (int64_t j = 0; j < words; ++j) {
      work[j] = _byteswap32(work[j]);
    }
#endif
    partial = fletcher64_partial(&work[0], words, partial);

    ptr += iter_bytes;
    byte_count -= iter_bytes;
  }

  return partial;
}

//#define FLETCHER_MAIN 1  // make company.el happy
#if FLETCHER_MAIN

#include <errno.h>
#include <fcntl.h>
#include <libgen.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <loom.h>
#include <xorspp.h>

#define WIGGLE 32  // TODO: do 2^w words +/- rand[0,1)*WIGGLE (Note: not fully implemented here...)

static int verbosity = 0;

static uf_check_t
fletcher64_simple(const uint64_t *data, int64_t word_count)
{
  uint64_t       sum0 = 0;
  uint64_t       sum1 = 0;
  const uint64_t mod  = (1uL << 32) - 5;

#define INNER 256 // a very safe bound before mod required
  for (int64_t i = 0; i < word_count; i+=INNER) {
    const int64_t stop = MIN(INNER, word_count - i);
    for (int64_t j = 0; j < stop; ++j) {
      uint64_t lo =  data[i+j] & _maskr(32);
      uint64_t hi = (data[i+j] >> 32) & _maskr(32);

      // sum0 grows by < 2^33 each iteration
      sum0 += lo;
      sum1 += sum0;
      sum0 += hi;
      sum1 += sum0;
    }
    //printf("sum0 hi %08lx  sum1 hi %08lx\n", sum0>>32, sum1>>32);
    sum0 %= mod;
    sum1 %= mod;
  }

  return (uf_check_t){ .sum0 = sum0, .sum1 = sum1 };
}

// we interpret a string of the form 0,2-5,9,12-20,30-90:10,...
// return number of ints found
static int
parse_int_string(int arr[], int max, const char *string)
{
  int count = 0;

  const char delim[] = " ,\t\n";

  // dupe our string, since it gets modified
  char *dup_string = strdup(string);

  char *ptr = strtok(dup_string, delim);
  while (NULL != ptr) {
    int fr, to, inc = 1, n = 0;

    if (1 == sscanf(ptr, "%d%n", &fr, &n)) {
      fr = MAX(0, fr);
      to = fr;
      ptr += n;
      if (2 == sscanf(ptr, "-%d:%d", &to, &inc)) {
        inc = MAX(inc, 1);  // must be non-negative
      }
      else if (1 == sscanf(ptr, "-%d", &to)) {
        ;
      }
      for (int i = fr; i <= to; i += inc) {
        if (count >= max) {
          printf("ERROR: too many ints specified (max %d)\n", max);
          exit(1);
        }
        if (i < 0) {
          printf("ERROR: value %d < 0\n", i);
          exit(1);
        }
        arr[count++] = i;
      }
    }

    // get next
    ptr = strtok(NULL, delim);
  }
  // cleanup
  free(dup_string);

  return count;
}

static void
Test_Mod2n_k(uint64_t base_seed)
{
  int64_t errors = 0;
  xors_t  rd     = xors_init(base_seed, loom_thread_id());  // per-thread PRNG

  for (int bits = 64; bits >= 32; --bits) {
    for (int i = 0; i < 400; ++i) {
      uint64_t x = xorspp2(&rd);
      if (i >= 100) x |= xorspp2(&rd);  // we want some high density tests
      if (i >= 200) x |= xorspp2(&rd);  //
      if (i >= 300) x |= xorspp2(&rd);  //
      x &= _maskr(bits);
      uint64_t a    = mod2n_k(x, 5);
      uint64_t b    = x % ((1uL << 32) - 5);
      int      fail = a != b;
      if (verbosity >= 1) {
        printf("%2d  %5d  %3d  %016lx  a: %08lx  b: %08lx  diff %ld - %s\n",
               bits, i, loom_thread_id(), x, a, b, a-b, (fail) ? "FAIL" : "GOOD");
      }
      errors += fail;
    }
  }

  if (errors > 0) {
    printf("ERROR: %ld errors in %s\n", errors, __func__);
    exit(1);
  }
}
LOOMIFY_PARALLEL(static, Test_Mod2n_k, uint64_t, base_seed)

static int64_t
test_fletcher64(uint64_t *data, int max_lgsz, xors_t *rd)
{
  int64_t succ = 0;
  int64_t fail = 0;

  printf("begin fletcher64 correctness checks\n");
  fflush(stdout);
  for (int lgsz = 6; lgsz <= MIN(24, max_lgsz); ++lgsz) {
    const int trial_count = MIN(64, 1 << (25 - lgsz));
    //printf("lgsz %2d  max %2d  trials %2d\n", lgsz, max_lgsz, trial_count);

    for (int trials = 0; trials < trial_count; ++trials) {
      int64_t words = 1L << lgsz;
      words += (dxorspp(rd) - 0.5) * 64;  // vary #words
      words = MAX(words, 1);
      words = MIN(words, 1L << max_lgsz);
      // printf("%10ld\n", words);
      for (int64_t i = 0; i < words; ++i) {
        data[i] = xorspp(rd);
        // do some high density
        if (trials >=  8) data[i] |= xorspp(rd);
        if (trials >= 16) data[i] |= xorspp(rd);
        if (trials >= 24) data[i] |= xorspp(rd);
        if (trials >= 32) {
          data[i] |= xorspp(rd);
          data[i] |= xorspp(rd);
          data[i] |= xorspp(rd);
          data[i] |= xorspp(rd);
          data[i] |= xorspp(rd);
          data[i] |= xorspp(rd);
          data[i] |= xorspp(rd);
        }
      }

      uf_check_t v_ck = { 0 };
      v_ck            = fletcher64(&data[0], words, v_ck);
      uf_check_t s_ck = fletcher64_simple(&data[0], words);
      uf_check_t m_ck = { 0 };
      // not checking partial word, but at least some basic check of fletcher64mem:
      m_ck        = fletcher64mem(&data[0], words * sizeof(uint64_t), m_ck);
      uint32_t d0 = v_ck.sum0 ^ s_ck.sum0;
      uint32_t d1 = v_ck.sum1 ^ s_ck.sum1;
      uint32_t d2 = v_ck.sum0 ^ m_ck.sum0;
      uint32_t d3 = v_ck.sum1 ^ m_ck.sum1;
      if (d0 || d1 || d2 || d3) {
        printf("ERROR: lgsz %2d  words %8ld  diff %08x %08x %08x %08x\n",
               lgsz, words, d0, d1, d2, d3);
        printf("ERROR: v %08x %08x  m %08x %08x  s %08x %08x\n",
               v_ck.sum0, v_ck.sum1, m_ck.sum0, m_ck.sum1, s_ck.sum0, s_ck.sum1);
        ++fail;
      }
      else {
        ++succ;
      }
    }
  }
  printf("%s  good %ld  bad %ld\n", __func__, succ, fail);
  fflush(stdout);

  return (fail > 0) ? -1 : 0;
}

typedef struct {
  int64_t start;
  int64_t stop;
} range_t;

static range_t
get_td_range(int lgsz, int max_lgsz, int64_t extra_words)
{
  range_t td       = { 0 };
  int64_t td_count = loom_warp_size();
  int64_t td_id    = loom_thread_id();

  // first we quantize everything by vectors:
  int64_t max_vecs = (1L << max_lgsz) / WORDS;
  int64_t vecs     = (1L << lgsz) / WORDS;

  td.start = (max_vecs * td_id) / td_count;
  td.stop  = td.start;
  td.stop += ((1 + td_id) * vecs) / td_count - (td_id * vecs) / td_count;
  int64_t next_td_start = (max_vecs * (1 + td_id)) / td_count;
  // now switch to words:
  td.start *= WORDS;
  td.stop *= WORDS;
  next_td_start *= WORDS;

  if (td_id < (td_count - 1)) {
    // most threads
    td.stop = MIN(td.stop + extra_words, next_td_start);
  }
  else {
    // last thread (no next thread to collide with)
    td.stop = td.stop + extra_words;
  }

  if (0) {
    printf("id %2ld  start %12ld  stop %12ld  count %2ld  mv %ld  v %ld\n",
           td_id, td.start, td.stop, td_count, max_vecs, vecs);
    fflush(stdout);
  }
  return td;
}

// we want the proper affinity
static void
Init_Data(uint64_t *data, int max_lgsz, int64_t wiggle_words, uint64_t base_seed)
{
  xors_t rd = xors_init(base_seed, loom_thread_id());  // per-thread PRNG

  range_t td = get_td_range(max_lgsz, max_lgsz, wiggle_words);
  // printf("XX %2d  %12ld  %12ld  %12ld\n", loom_thread_id(), td.start, td.stop, td.stop-td.start);
  int64_t total = Loom_Reduce_Integer(td.stop - td.start, LOOM_OP_ADD);
  if (0 == loom_thread_id()) {
    printf("Init coverage:  %.8f\n", total / (double)(wiggle_words + (1L << max_lgsz)));
    fflush(stdout);
  }

  for (int64_t i = td.start; i < td.stop; ++i) {
    data[i] = xorspp(&rd);
  }
  // printf("XX %2d  %016lx\n", loom_thread_id(), data[td.start]);
}
LOOMIFY_PARALLEL(static, Init_Data, uint64_t *, data, int, max_lgsz, int64_t, wiggle_words,
                 uint64_t, base_seed)

static void
Do_Fletcher(uint64_t *data, int64_t repeat, int lgsz, int max_lgsz,
            int64_t wiggle_words, uint64_t base_seed)
{
  xors_t rd = xors_init(base_seed, loom_thread_id());  // per-thread PRNG

  range_t td = get_td_range(lgsz, max_lgsz, wiggle_words);

  while (repeat-- > 0) {
    uf_check_t ck = { 0 };
    ck            = fletcher64(&data[td.start], td.stop - td.start, ck);
    // add some dependencies:
    data[td.start] ^= ((uint64_t)ck.sum0) << 32;
    data[td.start] ^= ck.sum1;
    data[td.stop - 1] += xorspp(&rd);
    // printf("%08x %08x\n", ck.sum0, ck.sum1);
  }
}
LOOMIFY_PARALLEL(static, Do_Fletcher, uint64_t *, data, int64_t, repeat, int, lgsz,
                 int, max_lgsz, int64_t, wiggle_words, uint64_t, base_seed)

typedef struct {
  uint64_t bytes;
  double   secs;
  int      lgsz;
} obs_t;

static void
fletcher_files(char *files[], int count)
{
  const size_t buf_size = 4 << 20;
  uint64_t    *buf      = NULL;

  size_t fl_align = fletcher64_align_bytes();
  size_t align    = MAX(4096, fl_align);
  // printf("allocating %zd bytes with alignment %zd\n", buf_size, align);
  int ret = posix_memalign((void **)&buf, align, buf_size);
  if (ret || NULL == buf) {
    printf("ERROR: posix_memalign failed - %s\n", strerror(ret));
    exit(1);
  }

  for (int i = 0; i < count; ++i) {
    bool error = false;
    int  fd    = open(files[i], O_RDONLY);
    if (fd < 0) {
      error = true;
      goto CLEANUP;
    }

    uf_check_t ck = { 0 };
    while (1) {
      ssize_t rd = read(fd, &buf[0], buf_size);
      if (rd < 0) {
        error = true;
        goto CLEANUP;
      }
      if (0 == rd) {
        break;  // we're done
      }

      if (0 == (rd % fl_align)) {
        // fastest version
        ck = fletcher64(&buf[0], rd / sizeof(uint64_t), ck);
      }
      else {
        // most general version
        ck = fletcher64mem(&buf[0], rd, ck);
      }
    }

    printf("%08x%08x:  %s\n", ck.sum0, ck.sum1, files[i]);

  CLEANUP:
    if (error) {
      printf("%s: %s\n", files[i], strerror(errno));
    }

    if (fd >= 0 && close(fd) < 0) {
      printf("WARNING: close on %s gave %s\n", files[i], strerror(errno));
    }
  }

  free(buf);
}

int
main(int argc, char *argv[])
{
  int       lgsz_count     = 0;
  int       lg_size[40]    = { 0 };
  const int max_lgsz_count = sizeof(lg_size) / sizeof(int);

  int64_t  wiggle_words = 32;
  int64_t  iters        = 0;
  int      td_count     = loom_default_threads();
  int      min_lg_words = 26;
  uint64_t seed[2]      = { 0 };
  int      seed_count   = 0;
  bool     file_mode    = false;

  int opt;
  while ((opt = getopt(argc, argv, "z:m:w:s:i:t:v:d:fh")) >= 0) {
    switch (opt) {
      case 'z': lgsz_count = parse_int_string(&lg_size[0], max_lgsz_count, optarg); break;
      case 'm': min_lg_words = atoi(optarg);
      case 'w': wiggle_words = strtol(optarg, NULL, 0); break;
      case 'i': iters = strtol(optarg, NULL, 0); break;
      case 't': td_count = atoi(optarg); break;
      case 'v': verbosity = atoi(optarg); break;
      case 'd':
        if (seed_count < 2) {
          seed[seed_count++] = strtoul(optarg, NULL, 16);
        }
        break;
      case 'f': file_mode = true; break;

      case 'h':
      default:
      USAGE:
        fprintf(stderr,
                "Usage:\t%s <args>\n"
                "\t-z <list>    comma-separated list of memory size to test\n"
                "\t               expressed as log_2(words)\n"
                "\t-m <int>     repeat each test until (at least) this many words (log_2) consumed\n"
                "\t-w <int>     wiggle amount (+/- max words) by which to vary memory size\n"
                "\t-i <int>     rounds of testing to perform\n"
                "\t-d <hex>     hex seed\n"
                "\t-v <int>     verbosity level\n"
                "\t\n"
                "\tOR\n"
                "\t\n"
                "\t-f file0 [file1 ..] - just report checksums for one or more files\n"
                "\t\n"
                , basename(argv[0]));
        exit(1);
    }
  }
  if (file_mode) {
    // completely different mode:
    if (optind >= argc) {
      printf("ERROR: must specify one or more files in -f mode\n");
      goto USAGE;
    }
    int   n = argc - optind;
    char *files[n];
    for (int i = 0; i < n; ++i) {
      files[i] = argv[optind + i];
      // printf("  %s\n", files[i]);
    }
    fletcher_files(&files[0], n);
    exit(0);  // done with this mode
  }

  if (lgsz_count < 1) {
    printf("ERROR: -z argument is required\n");
    goto USAGE;
  }
  if (wiggle_words < 0) {
    printf("ERROR: wiggle amount must be non-negative\n");
    goto USAGE;
  }
  if (iters <= 0) {
    printf("ERROR: iters must be positive\n");
    goto USAGE;
  }
  if (seed_count < 2) {
    if (rand_get_system(&seed[seed_count], 2 - seed_count, rand_default)) {
      printf("ERROR: rand_get_system failed\n");
      exit(1);
    }
    seed_count = 2;
  }

  btimer_t bt_all   = btimer_init();
  int      max_lgsz = 0;
  for (int i = 0; i < lgsz_count; ++i) {
    max_lgsz = MAX(max_lgsz, lg_size[i]);
  }
  printf("WORDS %3ld  BYTES %3ld  seeds: %016lx %016lx\n", WORDS, BYTES, seed[0], seed[1]);
  printf("count %d  max_lgsz %d  min_lg_words %d  ww %ld  iters %ld  tds %d  verbosity %d\n",
         lgsz_count, max_lgsz, min_lg_words, wiggle_words, iters, td_count, verbosity);

  uint64_t *data        = NULL;
  int64_t   total_words = (1L << max_lgsz) + wiggle_words;
  size_t    align       = fletcher64_align_bytes();
  printf("allocating %.5f GiB  required alignment is %zd bytes\n",
         total_words * sizeof(uint64_t) / (double)(1L << 30), align);
  int pm_ret = posix_memalign((void **)&data, align, total_words * sizeof(uint64_t));
  if (NULL == data || pm_ret) {
    printf("error: posix_memalign failed in %s - %s\n", __func__, strerror(pm_ret));
    exit(1);
  }

  if (loom_create(td_count, 0)) {
    printf("ERROR: loom_create(%d) failed\n", td_count);
    exit(1);
  }
  xors_t rd = xors_init(seed[0], seed[1]);

  // test our mod2n_k function:
  loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(Test_Mod2n_k, xorspp(&rd)));
  loom_wait();

  {
    btimer_t bt = btimer_init();
    // init our array with the correct affinity:
    loom_enqueue_parallel(loom_warp_size(),
                          LOOM_TASK(Init_Data, &data[0], max_lgsz, wiggle_words, xorspp(&rd)));
    loom_wait();
    double t = btimer_elapsed(&bt);
    t        = MAX(t, 1.0e-9);
    printf("Init complete in %.2f secs  %6.2f GiB/sec\n", t,
           ((1L << max_lgsz) + wiggle_words) * sizeof(uint64_t) / t / (double)(1L << 30));
    fflush(stdout);
  }

  // test vector vs. simple fletcher (just one core)
  if (test_fletcher64(&data[0], max_lgsz, &rd)) {
    printf("ERROR: failed test\n");
    exit(1);
  }

  obs_t obs[lgsz_count];
  memset(obs, 0, lgsz_count * sizeof(obs_t));

  for (int64_t i = 0; i < iters; ++i) {
    for (int64_t j = 0; j < lgsz_count; ++j) {
      btimer_t bt = btimer_init();

      // now all do independent ckecksums:
      // Note: Do_Fletcher modifies inputs slightly each time to introduce a dependence
      int64_t repeat = 1;
      if (lg_size[j] < min_lg_words) {
        repeat = 1L << (min_lg_words - lg_size[j]);
      }
      loom_enqueue_parallel(
        loom_warp_size(),
        LOOM_TASK(Do_Fletcher, &data[0], repeat,
                  lg_size[j], max_lgsz, wiggle_words, xorspp(&rd)));
      loom_wait();
      double t = btimer_elapsed(&bt);
      // printf("t %f  lgs %d  rpt %ld\n", t, lg_size[j], repeat);
      obs[j].bytes += (repeat << lg_size[j]) * sizeof(uint64_t);  // estimate
      obs[j].secs += t;
      obs[j].lgsz = lg_size[j];
    }
  }
  printf("%016lx\n", data[0]);  // report something about the data

  for (int64_t j = 0; j < lgsz_count; ++j) {
    printf("2^%2d words  %7.3f GiB/sec\n", obs[j].lgsz,
           obs[j].bytes / MAX(obs[j].secs, 1.0e-9) / (double)(1L << 30));
  }

  // cleanup:
  loom_wait();
  printf("total elapsed time %.2f secs\n", btimer_elapsed(&bt_all));
  loom_destroy(LOOM_CLEANUP);
  free(data);

  return 0;
}

#endif
