// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// This code doesn't work reliably (and doesn't build on MacOS), but
// it suggests that semaphores are no faster than condition variables
// on Linux.

#include <assert.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#include "busy-wait.h"
#include "loom.h"
#include "bench/timer.h"

sem_t _sem;
char pad1[64];
atomic_bool done;
char pad2[64];
atomic_int count;
char pad3[64];
atomic_bool meet;

void
Pool(void* arg)
{
  while (1) {
    sem_wait(&_sem);
    if (atomic_load_explicit(&done, memory_order_relaxed))
      break;
    int role = atomic_fetch_add_explicit(&count, -1, memory_order_relaxed) - 1;
    if (role == 0)
      atomic_store_explicit(&meet, true, memory_order_release);
    else
      BUSY_WAIT_UNTIL(atomic_load_explicit(&meet, memory_order_acquire));
  }
}

int
main(int argc, char* argv[])
{
  int n = (argc > 1) ? atoi(argv[1]) : 4;
  long iters = (argc > 2) ? atol(argv[2]) : 100000L;
  if (n < 2 || iters < 1)
    return 1;

  sem_init(&_sem, 0, 0);
  loom_create(n, 0);
  loom_enqueue_parallel(n - 1, &Pool, NULL, 0);

  uint64_t start = now_nsec();
  for (long loop = 0; loop <= iters; loop++) {
    bool final = (loop == iters);
    int size = final ? n - 1 : 1 + loop % (n - 1);
    atomic_store_explicit(&done, final, memory_order_relaxed);
    atomic_store_explicit(&count, size, memory_order_relaxed);
    atomic_store_explicit(&meet, false, memory_order_relaxed);
    for (int i = 0; i < size; i++)
      sem_post(&_sem);
    if (!final)
      BUSY_WAIT_UNTIL(atomic_load_explicit(&meet, memory_order_acquire));
  }
  loom_wait();
  uint64_t stop = now_nsec();

  printf("%.0f nsec per sleep/wake (2-%d threads)\n",
         (stop - start) * 1.0 / iters, n);

  loom_destroy(LOOM_CLEANUP);
  sem_destroy(&_sem);
  return 0;
}
