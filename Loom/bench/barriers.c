// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "loom.h"
#include "private.h"
#include "bench/timer.h"

int
main(int argc, char* argv[])
{
  int n = (argc > 1) ? atoi(argv[1]) : 4;
  long iters = (argc > 2) ? atol(argv[2]) : 1000000L;
  if (iters <= 0)
    return 1;
  loom_create_spmd(n, argc, argv, 0);
  const int id = loom_thread_id();

  uint64_t start = now_nsec();
  for (long loop = 0; loop < iters; loop++)
    Loom_Barrier();
  uint64_t stop = now_nsec();
  if (id == 0)
    printf("%d threads: %.0f nsec per Loom_Barrier\n",
           n, (stop - start) * 1.0 / iters);

  // Try raw barriers (this is a bit faster)
  barrier_t* barrier = (id == 0) ? barrier_new(n) : NULL;
  Loom_Broadcast(0, sizeof barrier, &barrier);
  start = now_nsec();
  for (long loop = 0; loop < iters; loop++)
    barrier_await(barrier, id, NULL, NULL);
  stop = now_nsec();
  if (id == 0)
    printf("%d threads: %.0f nsec per raw barrier\n",
           n, (stop - start) * 1.0 / iters);

  // Try reorg barriers
  reorg_t* reorg = (id == 0) ? reorg_new(n) : NULL;
  Loom_Broadcast(0, sizeof reorg, &reorg);
  start = now_nsec();
  for (long loop = 0; loop < iters; loop++) {
    if (id == 0)
      reorg_begin(reorg);
    reorg_await(reorg, id);
  }
  stop = now_nsec();
  if (id == 0)
    printf("%d threads: %.0f nsec per 'reorg' barrier\n",
           n, (stop - start) * 1.0 / iters);

  return 0;
}
