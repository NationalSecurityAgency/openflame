// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdatomic.h>
#include <stdio.h>

#include "loom.h"
#include "bench/timer.h"

struct {
  int data;
  atomic_int count;
  char padding[56];
} message[2];

int
main(int argc, char* argv[])
{
  int iters = 1000000;
  loom_create_spmd(2, argc, argv, 0);
  const int id = loom_thread_id();

  uint64_t start = now_nsec();
  int ping = 0;
  for (int loop = 1; loop <= iters; loop++) {
    if ((loop + id) & 1) {
      message[id].data = ping;
      atomic_store_explicit(&message[id].count, loop, memory_order_release);
    }
    else {
      while (atomic_load_explicit(&message[id ^ 1].count, memory_order_acquire) != loop)
        ;
      ping = message[id ^ 1].data + 1;
    }
  }
  uint64_t stop = now_nsec();

  if (id == 0)
    printf("%d transfers in %.0f nsec each\n", ping,
           (stop - start) * 1.0 / iters);
  return 0;
}
