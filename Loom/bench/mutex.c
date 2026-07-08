// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#include "loom.h"
#include "bench/timer.h"

pthread_mutex_t _lock;

void
Busy(void* arg)
{
  long iters = *(long*) arg;
  for (long i = 0; i < iters; i++) {
    pthread_mutex_lock(&_lock);
    pthread_mutex_unlock(&_lock);
  }
}

int
main(int argc, char* argv[])
{
  int n = (argc > 1) ? atoi(argv[1]) : 4;
  long iters = (argc > 2) ? atol(argv[2]) : 1000000L;
  if (n < 2 || iters < 1)
    return 1;

  pthread_mutex_init(&_lock, NULL);
  loom_create(n, 0);

  uint64_t start = now_nsec();
  loom_enqueue_parallel(n, &Busy, &iters, 0);
  loom_wait();
  uint64_t stop = now_nsec();

  printf("%.0f nsec per lock/unlock (%d threads)\n",
         (stop - start) * 1.0 / (n * iters), n);
  return 0;
}
