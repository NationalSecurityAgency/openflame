// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "loom.h"

void
Hello(void* arg)
{
  int task_id = *(int*)arg;
  uint64_t mask = Loom_Reduce_Integer(1 << loom_global_id(), LOOM_OP_XOR);
  if (loom_thread_id() == 0) {
    char string[9] = "........";
    for (int i = 0; i < 8; i++)
      if (mask & (1 << i))
        string[i] = '0' + i;
    printf("hello from threads %s doing task %d\n", string, task_id);
    loom_post_result(arg, 0);
  }
}

void*
driver(void* nil)
{
  printf("driver has global id %d\n", loom_global_id());
  for (int i = 0; i < 20; i++) {
    int* arg = malloc(sizeof(int));
    *arg = i;
    loom_enqueue_parallel((i % 8) + 1, &Hello, arg, 0);
  }

  int sum = 0;
  int* result;
  while ((result = loom_get_result()) != NULL) {
    sum += *result;
    free(result);
  }
  loom_wait();
  while ((result = loom_get_result()) != NULL) {
    sum += *result;
    free(result);
  }

  printf("driver is done, sum = %d\n", sum);
  return NULL;
}

int
main(int argc, char* argv[])
{
  int err = loom_create(8, 0);
  assert(err == 0);
  driver(NULL);
  err = loom_destroy(0);
  assert(err == 0);
  return 0;
}
