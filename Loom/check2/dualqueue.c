// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

// usage: test_dualqueue #threads #producers #items

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "loom.h"
#include "queue/mpdq.h"

static atomic_int done = 0;

int
main(int argc, char* argv[])
{
  const int n = (argc > 1) ? atoi(argv[1]) : 8;    // total number of threads
  const int p = (argc > 2) ? atoi(argv[2]) : n/2;  // number of producer threads
  const long limit = (argc > 3) ? atol(argv[3]) : 1000000;  // one million items

  loom_create_spmd(n, argc, argv, 0);
  int id = loom_thread_id();
  // printf("hello from thread %d\n", id);
  mpdq_t* q = (id == 0) ? mpdq_new(n) : NULL;
  Loom_Broadcast(0, sizeof(q), &q);

  long sum = 0;

  if (id < p) {
    for (long i = id; i < limit; i += p) {
      long* item = malloc(sizeof(long));
      *item = i;
      mpdq_enqueue(q, item, id);
    }
    // enqueue sentinels after all other pushes are done
    if (atomic_fetch_add(&done, 1) == p - 1)
      for (int i = 0; i < n - p; i++) {
        long* item = malloc(sizeof(long));
        *item = -1;
        mpdq_enqueue(q, item, id);
      }
  }
  else
    while (true) {
      long* item = mpdq_dequeue(q, id);
      if (*item < 0)
        break;
      sum += *item;
      free(item);
    }

  sum = Loom_Reduce_Integer(sum, LOOM_OP_ADD);
  long target = limit * (limit - 1) / 2;
  if (id == 0)
    printf("received: %ld (should be %ld)\n", sum, target);
  return (sum != target);
}
