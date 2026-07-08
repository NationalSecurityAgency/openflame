// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Does some basic benchmarking of usortx, using multiple
// threads to perform concurrent independent sorts.

#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <sys/resource.h>

// Try to get nanosleep
// #define _POSIX_C_SOURCE 199309
// #include <time.h>

#include "bitops.h"
#include "usort.h"

#define ACTIMER_MODULE_NAME ptimer
#define ACTIMER_MAIN 1
#define ACTIMER_PTHREADS 1
#include "actimer.h"
enum main_activities {
  a_init, a_rand, a_sort, a_test,
};

#ifndef _rtc
#define _rtc actimer_rtc
#endif

#ifdef LONGIS32
#define STRTOUINT64 strtoull
#define P64 "ll"
#else
#define STRTOUINT64 strtoul
#define P64 "l"
#endif

// sort up to 2^M words
#define M 25

static void
randinit(brand_t* state) {
  pthread_t self = pthread_self();
  struct timeval bigtime;
  gettimeofday(&bigtime, NULL);
  printf("self = %lx\n", *((uint64*)(&self)));
  brand_init(state, *((uint64*)(&bigtime)) ^ *((uint64*)(&self)));
}

static void
testsort(int n, uint64* p, uint64 m, int w) {
  int i, fail = 0;
  if (w == 0) {
    uint32* pp = (uint32*)p;
    for (i = 1; i < 2*n && !fail; i++)
      fail |= (pp[i-1] & m) > (pp[i] & m);
  } else {
    for (i = w; i < n * w && !fail; i += w) {
      fail |= (p[i-w] & m) > (p[i] & m);
    }
  }
  if (fail) {
    printf("Sort FAILED at i=%d\n", i-w);
    exit(1);
  }
}

static double
seconds(void) {
  //  struct rusage ru;
  //  getrusage(RUSAGE_SELF,&ru);
  //  return (ru.ru_utime.tv_sec  + ru.ru_stime.tv_sec) +
  //         (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) * 1.0e-6;
  struct timeval bigtime;
  gettimeofday(&bigtime, NULL);
  return (bigtime.tv_sec + 1.0e-6 * bigtime.tv_usec);
}

static void
usage(void) {
  fprintf(stderr, "usage: timer nthreads [-k] factor [#words/item [scratch-space [mask]]]\n"
          "1<=factor<2; scratch space is megabytes; mask should be in hex\n");
  exit(1);
}

int
oldmain(int argc, char **argv) {
  brand_t br;
  uint64 *p, *q, mask;
  int i, k, n, bign, s, t, w;
  size_t scratch;
  uint64 time, total, kept;
  double factor, cpu, mb;
  bool kill = false;

  actimer_limit_all_detail(1);
  actimer_initialize(0,NULL);
  randinit(&br);
  // Grab command-line arguments
  if (argc < 2)
    usage();
  if (0 == strcmp(argv[1], "-k")) {
    kill = true;
    argc--, argv++;
  }
  factor = atof(argv[1]);
  if (factor < 1.0 || factor >= 2.0) {
    printf("%s: bad size factor: %g\n", argv[0], factor);
    usage();
  }
  w = (argc >= 3) ? atoi(argv[2]) : 1;
  if (w < 1 || w > (1<<12)) {
    printf("%s: bad item size\n", argv[0]);
    usage();
  }
  mb = (argc >= 4) ? atof(argv[3]) : 1;
  if (mb < 0.0) mb = 0.0;
  mask = (argc >= 5) ? STRTOUINT64(argv[4], NULL, 16) : ~UI64(0);
  if (mask == 0) {
    printf("%s: mask must be nonzero\n", argv[0]);
    usage();
  }
  printf("Sorting %d-word items under mask %" P64
         "x with %g MB scratch space\n", w, mask, mb);
  scratch = mb * 1024.0 * 1024.0;

  // Allocate memory
  bign = (1<<M)*factor;
  actimer_start(a_init, 0);
  actimer_switch(a_init, 0, bign);
  p = malloc(sizeof(uint64) * (bign + (1<<12)));
  q = malloc(2 * sizeof(uint64) * bign);
  if (p == NULL || q == NULL) {
    printf("out of memory\n");
    return 1;
  }
  for (i = 0; i < bign; i++)
    q[i] = i;

  for (k = 20; k <= M; k++) {
    // Compute the number of words per array
    n = (1<<k) * factor;
    kept = 0;

    // Fill memory with random junk
    actimer_switch(a_rand, 0, bign);
    for (i = 0; i < bign + (1<<12); i++)
      p[i] = brand(&br);

    // Do the sort, and time it
    actimer_switch(a_sort, 0, bign);
    t = total = 0;
    cpu = seconds();
    s = n / w;
    for (i = 0; i < (1<<M-k); i++) {
      time = _rtc();
      kept += usortx(p + i*n, s, w * sizeof(uint64), mask, q, scratch,
                     USORT_UNIFORM | USORT_UNSTABLE | (kill ? USORT_KILLUNIQUES : 0));
      //qksort(p+i*n, s, 0L, 63L);
      time = _rtc() - time;
      total += time;
      t += s;
    }
    cpu = seconds() - cpu;

    // Check the results
    if (!kill) {
      actimer_switch(a_test, 0, bign);
      for (i = 0; i < 1/*(1<<M-k)*/; i++)
        testsort(s, p+(i<<k), mask, w);
    }
    printf("%.3f * 2^%d words: %.2f ticks (%.2f nsec) each", factor, k,
           (double)total / (t * w), cpu * 1.0e9 / (t * w));
    if (kill)
      printf(" (kept %.4f)", kept / (double)t);
    printf("\n");
    fflush(stdout);
  }

  return 0;
}


typedef struct {
  int    argc;
  char** argv;
} args_t;

static void*
call_oldmain(void* arg) {
  args_t* args = (args_t*) arg;
  oldmain(args->argc, args->argv);
  return NULL;
}

int
main(int argc, char* argv[]) {
  pthread_t* clones;
  args_t args;
  int i, n;

  if (argc < 2)
    usage();
  n = atoi(argv[1]);
  if (n < 1) n = 1;
  for (i = 2; i < argc; i++)
    argv[i-1] = argv[i];
  args.argc = argc-1;
  args.argv = argv;

  clones = calloc(n, sizeof(pthread_t*));
  for (i = 0; i < n-1; i++) {
    int err = pthread_create(&clones[i], NULL, &call_oldmain, &args);
    if (err) {
      fprintf(stderr, "failed to create thread: %s\n", strerror(err));
      exit(1);
    }
  }
  call_oldmain(&args);
  for (i = 0; i < n-1; i++)
    pthread_join(clones[i], NULL);

  actimer_summarize(stdout);
  pthread_exit(0);
}
