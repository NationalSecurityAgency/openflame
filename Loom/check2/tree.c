// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "loom.h"

static long count[8] = { 0 };

long* box(long value)
{ long* p = malloc(sizeof(long)); *p = value; return p; }

long unbox(long* box)
{ assert(box != NULL); long value = *box; free(box); return value; }

void*
traverse(void* arg)
{
  long height = unbox(arg);
  if (height == 0) {
    count[loom_thread_id()] += 1;
    return box(1);
  }
  loom_ravel(&traverse, box(height - 1), 0);
  loom_ravel(&traverse, box(height - 1), 0);
  loom_wait();
  return box(unbox(loom_get_result()) + unbox(loom_get_result()));
}

int
main(void)
{
  loom_create_tangled(8, 0);
  void* result = traverse(box(20L));
  long total = unbox(result);
  printf("total = %ld\n", total);
  loom_destroy(0);

  for (int i = 0; i < 8; i++)
    printf("thread %d did %ld leaves\n", i, count[i]);
  return (total != (1L << 20));
}
