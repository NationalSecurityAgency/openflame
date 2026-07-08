// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>

#include "loom.h"
#include "bench/timer.h"

static char intermediate[8];

void
Poster(void* arg)
{
  int n = loom_warp_size();
  int id = loom_thread_id();
  long iters = *(long*) arg;
  long my_iters = (iters / n) + (id < iters % n);

  for (long loop = 0; loop < my_iters; loop++)
    loom_post_result(&intermediate[id], 0);
}

int
main(int argc, char* argv[])
{
  int n = (argc > 1) ? atoi(argv[1]) : 4;
  long iters = (argc > 2) ? atol(argv[2]) : 1000000L;
  printf("using %d threads\n", n);

  loom_create(n, 0);
  loom_enqueue_parallel(n - 1, &Poster, &iters, 0);

  uint64_t start = now_nsec();
  long sum = 0, count = 0;
  void* result;
  while (loom_poll_result(&result, LOOM_FOREVER, 0) == LOOM_SUCCESS) {
    count++;
    sum += (char*)result - intermediate;
  }
  uint64_t stop = now_nsec();

  printf("%ld results (sum %ld) in %.0f nsec each\n",
         count, sum, (stop - start) * 1.0 / iters);
  return 0;
}
