// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include "loom.h"

#define CREW(N) (LOOM_CORE_DEPTH(N) | LOOM_TEAM_SIZE(N))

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
  loom_create(8, LOOM_CORE_DEPTH(8));
  for (int n = 8; n >= 1; n--) {
    loom_begin_pattern(CREW(n));
    printf("warp size is now %d\n", loom_warp_size());
    loom_enqueue_parallel(n, &Hello, NULL, 0);
    loom_enqueue_parallel(n, &Hello, NULL, 0);
  }

  for (int n = 2; n <= 8; n++) {
    loom_end_pattern();
    printf("warp size is now %d\n", loom_warp_size());
    loom_enqueue_parallel(n, &Hello, NULL, 0);
  }

  loom_end_pattern();
  loom_destroy(0);
  return 0;
}
