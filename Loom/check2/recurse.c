// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


#include <stdatomic.h>
#include <stdio.h>
#include "loom.h"

// f(n) = 2n f(n/2) if n>1, and f(1) = 1
// f(8) = 16 * 8 * 4 = 512
// f(10) = 20 * 10 * 4 = 800
// f(12) = 24 * 12 * 6 = 1728
// f(2^k) = 2^{k+1} f(2^(k-1)) = 2^{(k+1)(k+2)/2 - 1}

void
Recurse(void* arg)
{
  int n = loom_warp_size();
  if (n == 1) {
    loom_post_result((void*) 1L, 0);
    return;
  }

  int id = loom_thread_id();
  long sum = 0;
  for (int loop = 0; loop < 2; loop++) {
    loom_enqueue_parallel(n / 2, &Recurse, NULL, 0);
    Loom_Execute();
    if (id == 0) {
      void* result;
      while ((result = loom_get_result()))
        sum += (long) result;
    }
  }

  if (id == 0)
    loom_post_result((void*) sum, 0);
}

int
main(int argc, char* argv[])
{
  int n = 8;
  loom_create_spmd(n, argc, argv, 0);
  loom_enqueue_parallel(n, &Recurse, NULL, 0);
  Loom_Execute();
  if (loom_thread_id() == 0) {
    long count = (long) loom_get_result();
    printf("final count = %ld\n", count);
    if (count != 512)
      return 1;
  }
  return 0;
}
