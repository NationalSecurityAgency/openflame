// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include "loom.h"

int
main(int argc, char* argv[])
{
  loom_create_spmd(8, argc, argv, 0);
  for (int i = 0; i < 10000; i++)
    loom_post_result(&i, 0);
  return 0;
}
