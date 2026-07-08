// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "loom.h"

#define N 60000L

void*
flood(void* arg)
{
  for (long i = 0; i < N; i++) {
    long* item = malloc(sizeof(long));
    *item = i;
    loom_post_result(item, 0);
  }
  return NULL;
}

void*
driver(void* nil)
{
  loom_enqueue_serial(1, &flood, NULL, 0);

  long sum = 0;
  long fails = 0;
  for (long i = 0; i < N; i++) {
    long* result;
    while ((result = loom_get_result()) == NULL)
      fails++;
    sum += *result;
    free(result);
  }
  printf("sum is %ld\n", sum);
  printf("%ld null results\n", fails);
  assert(sum == (N/2) * (N - 1));

  return NULL;
}

int
main(int argc, char* argv[])
{
  loom_create_spmd(8, argc, argv, 0);
  if (loom_thread_id() == 0)
    loom_enqueue_serial(2, &driver, NULL, 0);
  Loom_Execute();
  return 0;
}
