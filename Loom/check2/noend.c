// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include "loom.h"

void
sub(void* arg)
{
  Loom_Begin_Serial();
}

int
main(int argc, char* argv[])
{
  loom_create_spmd(4, argc, argv, 0);
  if (loom_thread_id() == 0)
    loom_enqueue_parallel(4, &sub, NULL, 0);
  Loom_Execute();
  Loom_Begin_Serial();
  return 0;
}
