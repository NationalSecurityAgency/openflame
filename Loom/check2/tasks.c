// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdio.h>
#include <stdlib.h>
#include "loom.h"

void
Subtask(void* arg)
{
  int sum = Loom_Reduce_Integer(loom_global_id(), LOOM_OP_ADD);
  if (loom_thread_id() == 0)
    printf("global id sum in warp %d is %d\n", loom_warp_id(), sum);
  int* result = malloc(sizeof(int));
  *result = loom_thread_id() + 1;
  loom_post_result(result, 0);
}

int
main(int argc, char* argv[])
{
  loom_create_spmd(8, argc, argv, 0);
  int id = loom_thread_id();
  if (id < 2)
    loom_enqueue_parallel(4, &Subtask, NULL, 0);
  Loom_Execute();

  int count = 0, sum = 0;
  int* result;
  while ((result = loom_get_result()) != NULL) {
    sum += *result;
    count++;
    free(result);
  }
  printf("thread %d grabbed %d results totaling %d\n", id, count, sum);
  sum = Loom_Reduce_Integer(sum, LOOM_OP_ADD);
  if (id == 0)
    printf("total is %d\n", sum);
  return 0;
}
