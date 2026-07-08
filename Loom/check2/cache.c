// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include <unistd.h>
#include "loom.h"

int
main(void)
{
  for (int loop = 0; loop < 2; loop++) {
    for (int i = 1; i <= 10; i++) {
      loom_create(i, 0);
      loom_destroy(0);
    }
    printf("sleeping for 2 seconds\n");
    sleep(2);
  }
  loom_destroy(LOOM_CLEANUP);
}
