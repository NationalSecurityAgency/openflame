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
  int id = loom_thread_id();
  int scan = Loom_Scan_Integer(id, LOOM_OP_ADD);
  printf("sum of first %d integers is %d\n", id, scan);
  return 0;
}

