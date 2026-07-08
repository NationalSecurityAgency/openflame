// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include <stdlib.h>
#include "loom.h"

int
main(int argc, char* argv[])
{
  loom_create_spmd(8, argc, argv, 0);
  int id = loom_thread_id();
  if (id & 1)
    Loom_Barrier();
  else
    Loom_Reduce_Integer(1, LOOM_OP_XOR);
  return 0;
}
