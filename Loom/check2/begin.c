// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include "loom.h"

void
Hello(void* arg)
{
  if (loom_thread_id() == 0)
    printf("%d-thread task with %s parent\n", loom_warp_size(), (char*) arg);
}

int
main(int argc, char* argv[])
{
  const int n = 4;
  loom_create_spmd(n, argc, argv, 0);
  if (Loom_Begin_Serial()) {
    for (int i = 0; i < 10; i++)
      loom_enqueue_parallel((i % n) + 1, &Hello, (void*) "serial", 0);
    loom_end_serial();
  }

  if (loom_thread_id() == 0)
    for (int i = 0; i < 10; i++)
      loom_enqueue_parallel((i % n) + 1, &Hello, (void*) "parallel", 0);
  Loom_Execute();
  return 0;
}
