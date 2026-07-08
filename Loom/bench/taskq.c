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
#include "queue/mpdq.h"

static bool doit;

void
Driver(void* arg)
{
  int n = loom_warp_size();
  int id = loom_thread_id();
  long iters = *(long*) arg;

  uint64_t start = now_nsec();
  for (long loop = 0; loop < iters; loop++) {
    mpdq_t* q = (id == 0 && doit) ? mpdq_new(n) : NULL;
    Loom_Broadcast(0, sizeof q, &q);

    if (q != NULL) {
      if (id == 0)
        for (int i = 1; i < n; i++)
          mpdq_enqueue(q, (void*) 1, 0);
      else
        mpdq_dequeue(q, id);
    }

    Loom_Barrier();
    if (id == 0 && doit)
      mpdq_free(q);
  }
  uint64_t stop = now_nsec();

  if (id == 0)
    printf("%d threads: %.0f nsec per queue\n",
           n, (stop - start) * 1.0 / iters);
}

int
main(int argc, char* argv[])
{
  int n = (argc > 1) ? atoi(argv[1]) : 4;
  long iters = (argc > 2) ? atol(argv[2]) : 1000000L;
  doit = true;
  loom_create(n, 0);

  for (int m = 2; m <= n; m++) {
    loom_enqueue_parallel(m, &Driver, &iters, 0);
    loom_wait();
  }

  loom_destroy(0);
  return 0;
}
