// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include "loom.h"

void
Team_Task(void* arg)
{
  printf("hello from thread %d of %d (warp id %d, global id %d)\n",
         loom_thread_id(), loom_warp_size(), loom_warp_id(), loom_global_id());
}

int
main(int argc, char* argv[])
{
  int n = 8;
  loom_create_spmd(n, argc, argv, LOOM_TEAM_SIZE(3));
  if (loom_thread_id() < 3)
    loom_enqueue_parallel(3, &Team_Task, NULL, 0);
  Loom_Execute();
  Loom_Barrier();  // redundant
  return 0;
}
