// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>

#include "loom.h"
#include "bench/timer.h"

int
main(int argc, char* argv[])
{
  int n = (argc > 1) ? atoi(argv[1]) : 4;
  long iters = (argc > 2) ? atol(argv[2]) : 10000L;
  if (n < 2 || iters < 1)
    return 1;

  uint64_t start = now_nsec();
  for (long loop = 0; loop < iters; loop++)
    for (int i = 2; i <= n; i++) {
      loom_create(i, 0);
      loom_destroy(LOOM_CLEANUP);
    }
  uint64_t stop = now_nsec();
  printf("%.0f nsec per full create/destroy (2-%d threads)\n",
         (stop - start) / ((n - 1.0) * iters), n);

  loom_create(n, 0);
  loom_destroy(0);

  start = now_nsec();
  for (long loop = 0; loop < iters; loop++)
    for (int i = 2; i <= n; i++) {
      loom_create(i, 0);
      loom_destroy(0);
    }
  stop = now_nsec();
  printf("%.0f nsec per cached create/destroy (2-%d threads)\n",
         (stop - start) / ((n - 1.0) * iters), n);

  loom_destroy(LOOM_CLEANUP);
  return 0;
}
