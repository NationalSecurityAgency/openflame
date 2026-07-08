// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "loom.h"
#include "bench/timer.h"

// Profile this to try to understand why serial warps are slow.

void* noop(void* arg)
{
  return NULL;
}

int
main(int argc, char* argv[])
{
  int n = (argc > 1) ? atoi(argv[1]) : 4;
  long iters = (argc > 2) ? atol(argv[2]) : 1000000L;
  loom_create(n, 0);

  uint64_t start = now_nsec();
  for (long loop = 0; loop < iters; loop++)
    loom_enqueue_serial(n, &noop, NULL, 0);
  loom_wait();
  uint64_t stop = now_nsec();
  printf("%.0f nsec per %d-thread serial task\n",
         (stop - start) * 1.0 / iters, n);

  loom_destroy(0);
  return 0;
}
