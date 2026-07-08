// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include "loom.h"
int loom_team_size(void);

void
Hello(void* arg)
{
  const char* prefix = arg;
  uint64_t mask = Loom_Reduce_Integer(1 << loom_global_id(), LOOM_OP_XOR);
  if (loom_thread_id() == 0) {
    char string[9] = "........";
    for (int i = 0; i < 8; i++)
      if (mask & (1 << i))
        string[i] = '0' + i;
    printf("%s %s\n", prefix, string);
  }
}

void
hello(const char* message)
{
  loom_begin_pattern(LOOM_TEAM_SIZE(1));
  loom_enqueue_parallel(loom_warp_size(), &Hello, (void*) message, 0);
  loom_end_pattern();
}

void*
bug(void* arg)
{
  hello("entering");
  loom_begin_pattern(LOOM_TEAM_SIZE(4) | LOOM_CORE_DEPTH(2));
  // team size is now 2
  hello("leaving ");
  loom_end_pattern();
  printf("foo\n");
  return NULL;
}

int
main(void)
{
  loom_create(6, LOOM_TEAM_SIZE(6) | LOOM_CORE_DEPTH(6));
  uint64_t opt = LOOM_TEAM_SIZE(1) | LOOM_CORE_DEPTH(6);
  loom_enqueue_serial(6, &bug, NULL, opt);
  loom_wait();
  loom_destroy(0);
}
