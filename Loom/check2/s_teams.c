// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include <unistd.h>
#include "loom.h"

void
Hello(void* arg)
{
  uint64_t mask = Loom_Reduce_Integer(1 << loom_global_id(), LOOM_OP_XOR);
  if (loom_thread_id() == 0) {
    char string[9] = "........";
    for (int i = 0; i < 8; i++)
      if (mask & (1 << i))
        string[i] = '0' + i;
    printf("hello from threads %s (warp id %d)\n", string, loom_warp_id());
  }
}

int
main(int argc, char* argv[])
{
  int n = 8;
  loom_create(n, 0);

  loom_begin_pattern(LOOM_TEAM_SIZE(3));
  for (int i = 0; i < 3; i++)
    loom_enqueue_parallel(3, &Hello, NULL, 0);
  loom_enqueue_parallel(5, &Hello, NULL, 0);
  loom_end_pattern();

  loom_begin_pattern(LOOM_TEAM_SIZE(4));
  for (int i = 0; i < 3; i++)
    loom_enqueue_parallel(4, &Hello, NULL, 0);
  loom_enqueue_parallel(6, &Hello, NULL, 0);
  loom_end_pattern();

  loom_destroy(0);
  return 0;
}
