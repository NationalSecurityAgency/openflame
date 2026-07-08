// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include "loom.h"

int
main(int argc, char* argv[])
{
  loom_create_spmd(8, argc, argv, 0);
  printf("hello from thread %d of %d\n", loom_thread_id(), loom_warp_size());
  Loom_Barrier();
  return 0;
}
