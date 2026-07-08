// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include "loom.h"

void hello_split(void *args)
{
  int id = loom_thread_id();

  printf("global %2d of %2d : local %2d of %2d\n", loom_global_id(), loom_global_size(),
         loom_thread_id(), loom_warp_size());

  int color = id % 2;
  Loom_Split(color, 0);

  printf("global %2d of %2d : local %2d of %2d\n", loom_global_id(), loom_global_size(),
         loom_thread_id(), loom_warp_size());

  Loom_Join();

  printf("global %2d of %2d : local %2d of %2d\n", loom_global_id(), loom_global_size(),
         loom_thread_id(), loom_warp_size());
}

int main(void)
{
  int num_threads = 8;
  loom_create(num_threads, LOOM_TEAM_SIZE(num_threads));
  loom_enqueue_parallel(num_threads, hello_split, NULL, 0);
  loom_destroy(0);
  return 0;
}
