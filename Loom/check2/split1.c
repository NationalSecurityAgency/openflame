// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include <stdlib.h>
#include "loom.h"

void
Hello(void)
{
  uint64_t mask = Loom_Reduce_Integer(1 << loom_global_id(), LOOM_OP_XOR);
  if (loom_thread_id() == 0) {
    char string[9] = "........";
    for (int i = 0; i < 8; i++)
      if (mask & (1 << i))
        string[i] = '0' + i;
    printf("hello from threads %s in subwarp %d\n", string, loom_warp_id());
  }
}

int
main(int argc, char* argv[])
{
  loom_create_spmd(8, argc, argv, LOOM_CORE_DEPTH(2));
  int id = loom_thread_id();
  Loom_Split(id / 4, 0);
  int sum = Loom_Reduce_Integer(loom_global_id(), LOOM_OP_ADD);
  if (loom_thread_id() == 0)
    printf("global id sum in warp %d is %d\n", loom_warp_id(), sum);
  int* result = malloc(sizeof(int));
  *result = loom_thread_id() + 1;
  loom_post_result(result, 0);
  Loom_Join();

  int count = 0;
  sum = 0;
  while ((result = loom_get_result()) != NULL) {
    sum += *result;
    count++;
    free(result);
  }
  printf("thread %d grabbed %d results totaling %d\n", id, count, sum);
  Loom_Barrier();

  // Test fancier uses of Loom_Split
  for (int i = 0; i < 2; i++) {
    if (Loom_Split(0, LOOM_CORE_DEPTH(1)) >= 0) {
      Hello();
      Loom_Join();
    }
    if (Loom_Split((id < 2) ? -1 : (id % 2), 0) >= 0) {
      Hello();
      Loom_Join();
    }
  }

  return 0;
}
