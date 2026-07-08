// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include "loom.h"

#define CREW(n) (LOOM_CORE_DEPTH(n) | LOOM_TEAM_SIZE(n))

void
Recurse(void* arg)
{
  int d = loom_warp_size() / 2;
  printf("depth %d: hello from thread %d of %d (warp id %d, global id %d)\n", d,
         loom_thread_id(), loom_warp_size(), loom_warp_id(), loom_global_id());
  struct timespec delay = { .tv_nsec = 100000000 };
  nanosleep(&delay, NULL);
  if (d > 1 && loom_thread_id() < 2)
    loom_enqueue_parallel(d, &Recurse, NULL, CREW(d/2));
  Loom_Execute();
}

int
main(int argc, char* argv[])
{
  int n = 8;
  loom_create_spmd(n, argc, argv, CREW(4));
  Recurse(NULL);
  return 0;
}
