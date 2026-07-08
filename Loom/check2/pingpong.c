// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// This test is intended to help investigate the difference between
// a release fence and a release store, both in the C11 memory model
// and TSan's understanding of it.
//
// Conclusion: TSan does not understand atomic_thread_fence!  This is a
// known and intentional limitation.  See for instance
// https://software.intel.com/en-us/forums/intel-threading-building-blocks/topic/746318


#include <stdatomic.h>
#include <stdio.h>
#include "loom.h"

#define FENCE 1

struct {
  int data;
  atomic_int count;
  char padding[56];
} message[2];

int
main(int argc, char* argv[])
{
  loom_create_spmd(2, argc, argv, 0);
  const int id = loom_thread_id();
  
  int ping = 0;
  for (int loop = 1; loop <= 100; loop++) {
    if ((loop + id) & 1) {
      message[id].data = ping;
#if FENCE
      atomic_thread_fence(memory_order_release);
      atomic_store_explicit(&message[id].count, loop, memory_order_relaxed);
#else
      atomic_store_explicit(&message[id].count, loop, memory_order_release);
#endif
    }
    else {
#if FENCE
      while (atomic_load_explicit(&message[id ^ 1].count, memory_order_relaxed) != loop)
        ;
      atomic_thread_fence(memory_order_acquire);
#else
      while (atomic_load_explicit(&message[id ^ 1].count, memory_order_acquire) != loop)
        ;
#endif
      ping = message[id ^ 1].data + 1;
    }
  }

  if (id == 0)
    printf("final value is %d\n", ping);
  return 0;
}
