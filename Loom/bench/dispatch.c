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

static atomic_long count = 0;

void Noop(void* arg)
{
  if (loom_thread_id() == 0)
    atomic_fetch_add_explicit(&count, 1, memory_order_relaxed);
}
void* noop(void* arg)
{
  atomic_fetch_add_explicit(&count, 1, memory_order_relaxed);
  return NULL;
}

void
Driver(void* arg)
{
  int n = loom_warp_size();
  long iters = *(long*) arg;
  long my_iters = 1 + (iters - 1) / n;

  for (int m = 1; m <= n; m++) {
    uint64_t start = now_nsec();
    for (long loop = 0; loop < my_iters; loop++)
      loom_enqueue_parallel(m, &Noop, NULL, 0);
    Loom_Execute();
    uint64_t stop = now_nsec();
    if (loom_thread_id() == 0)
      printf("from parallel: %.0f nsec per %d-thread task\n",
             (stop - start) * 1.0 / iters, m);
  }    
}

int
main(int argc, char* argv[])
{
  int n = (argc > 1) ? atoi(argv[1]) : 4;
  long iters = (argc > 2) ? atol(argv[2]) : 100000L;
  loom_create(n, 0);
  printf("using %d threads\n", n);

  for (int m = 1; m <= n; m++) {
    uint64_t start = now_nsec();
    for (long loop = 0; loop < iters; loop++)
      loom_enqueue_serial(m, &noop, NULL, 0);
    loom_wait();
    uint64_t stop = now_nsec();
    printf("%.0f nsec per %d-thread serial task\n",
           (stop - start) * 1.0 / iters, m);

    start = now_nsec();
    for (long loop = 0; loop < iters; loop++)
      loom_enqueue_parallel(m, &Noop, NULL, 0);
    loom_wait();
    stop = now_nsec();
    printf("%.0f nsec per %d-thread parallel task\n",
           (stop - start) * 1.0 / iters, m);
  }

  loom_enqueue_parallel(n, &Driver, &iters, 0);
  loom_wait();
  printf("final count: %ld\n", atomic_load(&count));

  loom_destroy(0);
  return 0;
}
