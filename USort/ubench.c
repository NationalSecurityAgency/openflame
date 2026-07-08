// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Does some basic benchmarking of usort_sort().
// This program requires loom but not actimer.


#include <inttypes.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

#include "private.h"

// Deal with the presence or absence of actimer
#if ENABLE_PROFILING
# define ACTIMER_MODULE_NAME ubench
# include "actimer.h"
enum main_activities {
  a_init, a_rand, a_wait, a_sort, a_test, a_talk, a_stop,
};
#else
# define actimer_limit_all_detail(S)
# define actimer_initialize(N,P)
# define actimer_start(T,S)
# define actimer_switch(T,S,W)
# define actimer_release()
# define actimer_accumulate_all_modules()
# define actimer_summarize(F)
# define actimer_measure_tick(C) (0.0)
# define actimer_cleanup()
# define actimer_rtc() (0)
#endif


// Options and arguments
static double factor = 1.0;
static uint64_t* mask = NULL;
static double mb     = 1.0;
static int repeat    = 1;
static uint64_t seed = 0;
static int n_threads = 1;
static bool bias     = false;
static bool fastcount = false;
static bool kill     = false;
static bool profile  = false;
static bool uniform  = false;
static bool verbose  = false;
static int w         = 1;
static size_t z      = 0;
static int dlow, dhigh, dmax;

// Shared barrier object
static pthread_barrier_t barrier;

static void
Begin_Timing(void* context) {
  actimer_initialize(0, NULL);
}

static void
End_Timing(void* context) {
  actimer_accumulate_all_modules();
}

static double
seconds(void) {
  struct timeval bigtime;
  gettimeofday(&bigtime, NULL);
  return (bigtime.tv_sec + 1.0e-6 * bigtime.tv_usec);
}

static void*
worker(void* arg)
{
  bool talker = ((intptr_t)arg == 0);
  usort_t* sorter;
  uint64_t options;
  uint64_t* p = NULL;
  uint64_t* q = NULL;
  int64_t i;
  int64_t rv;

  // Allocate memory
  int64_t bign = (INT64_C(1) << dmax) * factor;
  size_t s_data = sizeof(uint64_t) * (bign + (1<<12));
  size_t s_scratch = (size_t)(1024.0 * 1024.0 * mb);
  actimer_start(a_init, 0);
  actimer_switch(a_init, 0, bign);
  {
    size_t align = z & ~(z-1);
    align = MAX3(align, sizeof(void*), sizeof(uint64_t));
    void* temp = NULL;
    p = (0 == posix_memalign(&temp, align, s_data)) ? temp : NULL;
    q = (0 == posix_memalign(&temp, align, s_scratch)) ? temp : NULL;
    if (p == NULL || q == NULL) {
      fprintf(stderr, "ubench: out of memory!\n");
      exit(EXIT_FAILURE);
    }
    memset(p, 0xFF, s_data);
    memset(q, 0xFF, s_scratch);
  }

  for (int64_t k = dlow; k <= dhigh; k++) {
    int64_t t_items = 0;
    int64_t kept = 0;
    uint64_t ticks = 0;
    double allcpu = 0;

    // Compute the number of items per array
    size_t n_words = (INT64_C(1) << k) * factor;
    size_t n_items = (n_words * 8) / z;
    n_words = (z * n_items) >> 3;

    // Create a sorter
    options = uniform * USORT_UNIFORM | kill * USORT_KILLUNIQUES
      | profile * USORT_PROFILE | fastcount * USORT_FASTCOUNT
      | USORT_THREADS(n_threads);
    rv = usort_create(n_items, z, mask, s_scratch, options, &sorter);
    if (rv < 0) {
      fprintf(stderr, "usort_create error: %s\n", usort_error_string(rv));
      exit(EXIT_FAILURE);
    }
    sorter->options |= verbose * USORT_VERBOSE;

    for (int outer = 0; outer < repeat; outer++) {
      // Fill memory with random junk
      actimer_switch(a_rand, 0, bign);
      usort_scribble(s_data, p, NULL, bias);

      // Wait for everyone to be ready
      actimer_switch(a_wait, 0, 1);
      pthread_barrier_wait(&barrier);

      // Do the sort, and time it
      actimer_switch(a_sort, 0, bign);
      double cpu = seconds();
      int64_t limit = INT64_C(1) << dmax-k;
      for (i = 0; i < limit; i++) {
        uint64_t time = actimer_rtc();
        rv = usort_sort(sorter, n_items, p + i*n_words, q);
        if (rv < 0) {
          fprintf(stderr, "usort_sort error: %s\n", usort_error_string(rv));
          exit(EXIT_FAILURE);
        } else
          kept += rv;
        ticks += actimer_rtc() - time;
        t_items += n_items;
      }
      allcpu += seconds() - cpu;

      // Check the final results (assumes no compression, etc.)
      actimer_switch(a_test, 0, bign);
      i = usort_unsorted(z, rv, p + (limit-1)*n_words, mask, false);
      if (i > 0) {
        printf("Sort FAILED at location %" PRId64 "\n", i);
        exit(EXIT_FAILURE);
      }
    }

    actimer_switch(a_talk, 0, 1);
    if (talker && profile)
      usort_print_plan(stdout, sorter->plan, verbose);

    // Instead of destroying the sorter, which might destroy strings
    // that actimer is using, queue it for later destruction.
    loom_post_result(sorter, 0);

    if (talker) {
      printf("%.3f * 2^%" PRId64 " words: %.2f ticks (%.2f nsec/item)",
             factor, k, ticks * 1.0 / t_items, allcpu * 1.0e9 / t_items);
      if (kill)
        printf(" (kept %.4f)", kept * 1.0 / t_items);
      printf("\n");
      fflush(stdout);
    }
  }

  // Deallocate everything we allocated
  actimer_switch(a_stop, 0, 1);
  free(q);
  free(p);
  return NULL;
}


static void
usage(const char* progname) {
  fprintf(stderr,
          "usage: %s [options] min_log2_words[:max_log2_words] mask[0] mask[1]...\n"
          "options (number after colon is default value):\n"
          "  -f<x:1> = multiply array sizes by x, where 1<=x<2\n"
          "  -k      = kill uniques\n"
          "  -m<n:1> = use n megabytes of scratch space\n"
          "  -p      = switch on profiling, if possible\n"
          "  -r<n:1> = repeat n times and aggregate (1 pass = 256 MiB)\n"
          "  -t<n:1> = sort with n threads\n"
          "  -u      = optimize for uniform data\n"
          "  -w<n:1> = use n words per item\n"
          "  -z<n:8> = use z-byte items\n"
          "  -B      = use biased data\n"
          "  -F      = set the fastcount flag\n"
          "  -M      = use full mask (sort on all the bits)\n"
          "  -S<n:?> = use pseudorandom seed n (default is time-dependent)\n"
          "  -V      = print verbose plans and timings\n",
          progname);
  exit(EXIT_FAILURE);
}

int
main(int argc, char **argv)
{
  bool fullmask = false;

  int i;
  while ((i = getopt(argc, argv, "f:km:pr:t:uw:z:BFMS:V")) != -1)
    switch (i) {
    case 'f': factor = atof(optarg);
      if (factor < 1.0 || factor >= 2.0) {
        fprintf(stderr, "ubench: size factor must be in [1,2)\n");
        exit(EXIT_FAILURE);
      }
      break;
    case 'k': kill = true; break;
    case 'm': mb = atof(optarg);
      if (mb < 0.0) mb = 0.0;
      break;
    case 'p': profile = true; break;
    case 'r': repeat = atoi(optarg);
      repeat = MAX(repeat, 1);
      break;
    case 't': n_threads = atoi(optarg);
      if (n_threads < 1 || n_threads > 256) {
        fprintf(stderr, "ubench: number of threads must be in [1,256]\n");
        exit(EXIT_FAILURE);
      }
      break;
    case 'u': uniform = true; break;
    case 'w': w = atoi(optarg);
      if (w < 1 || w > (1<<12)) {
        fprintf(stderr, "ubench: words/item must be in [1,4096]\n");
        exit(EXIT_FAILURE);
      }
      break;
    case 'z': z = atoi(optarg);
      if (z < 1 || z > (1<<15)) {
        fprintf(stderr, "ubench: bytes/item must be in [1,32768]\n");
        exit(EXIT_FAILURE);
      }
      break;
    case 'B': bias = true; break;
    case 'F': fastcount = true; break;
    case 'M': fullmask = true; break;
    case 'S': seed = strtoull(optarg, NULL, 10); break;
    case 'V': verbose = true; break;
    default: usage(argv[0]);
    }
  if (!(optind+0 < argc))
    usage(argv[0]);

  // Figure out the item size
  if (z != 0)
    w = (z + 7) >> 3;
  else
    z = w << 3;

  char* middle;
  dlow = strtol(argv[optind++], &middle, 10);
  if (*middle != 0 && *middle != ':')
    usage(argv[0]);
  dhigh = (*middle) ? atoi(middle+1) : dlow;
  if (dlow < 1 || dlow > dhigh || dhigh > 32) {
    fprintf(stderr, "ubench: arguments must satify 1 <= min <= max <= 32\n");
    usage(argv[0]);
  }
  dmax = MAX(25, dhigh);

  // Get the mask: it defaults to the entire first word
  int n = argc - optind;
  if (n > w) {
    fprintf(stderr, "ubench: too many mask words provided\n");
    usage(argv[0]);
  }
  mask = calloc(w, sizeof(uint64_t));
  if (n == 0)
    mask[0] = ~UINT64_C(0);
  else
    for (i = 0; i < n; i++)
      mask[i] = strtoull(argv[optind+i], NULL, 16);
  if (fullmask)
    for (i = n; i < w; i++)
      mask[i] = ~UINT64_C(0);

  // Start some threads, and start actimer
  actimer_limit_all_detail(dlow == dhigh);  // don't profile multiple plans
  int all_threads = loom_default_threads();
  all_threads = MAX(all_threads, n_threads);
  int err = loom_create(all_threads, 0);
  if (err != 0 || all_threads != loom_warp_size()) {
    fprintf(stderr, "unable to create %d threads\n", all_threads);
    exit(EXIT_FAILURE);
  }
  printf("Created %d threads; using %d threads per sort\n", all_threads, n_threads);
  loom_enqueue_parallel(all_threads, &Begin_Timing, NULL, 0);
  loom_wait();

  // Report some options
  printf("Sorting %zu-%s items under mask", (z & 7 ? z : w), (z & 7 ? "byte" : "word"));
  for (i = 0; i < w; i++)
    printf(" %" PRIx64, mask[i]);
  printf(" with %g MiB scratch space\n", mb);

  int n_tasks = all_threads / n_threads;
  pthread_barrier_init(&barrier, NULL, n_tasks);
  for (i = 0; i < n_tasks; i++)
    loom_enqueue_serial(n_threads, &worker, (void*)(intptr_t)i, 0);
  loom_wait();

  // Aggregate and summarize the timings
#if ENABLE_PROFILING
  double tick = actimer_measure_tick(0);
  loom_enqueue_parallel(all_threads, &End_Timing, NULL, 0);
  loom_wait();
  if (verbose)
    actimer_summarize(stdout);
  else {
    int64_t ticks[64];
    int64_t work[64];
    const char* names[64];
    uint64_t used = usort_get_profile(ticks, work, names);
    double total = 0.0;
    for (i = 0; i < 64; i++)
      if ((used >> i) & 1)
        total += tick * ticks[i];
    if (used)
      printf("ns/item   %%cost  tactic\n");
    for (i = 0; i < 64; i++)
      if ((used >> i) & 1)
        printf("%7.2f  %5.1f%%  %s\n",
               (work[i] > 0) ? ticks[i] * tick * 1.0e9 / work[i] : 0.0,
               ticks[i] * tick * 100.0 / total, names[i]);
  }
#endif

  // Clean everything up
  usort_t* sorter;
  while ((sorter = loom_get_result()) != NULL)
    usort_destroy(sorter);
  pthread_barrier_destroy(&barrier);
  loom_destroy(LOOM_CLEANUP);
  usort_cleanup();
  actimer_release();
  actimer_cleanup();
  return 0;
}
