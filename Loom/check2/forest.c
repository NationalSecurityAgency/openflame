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
main(int argc, char* argv[])
{
  loom_create_spmd(8, argc, argv, 0);
  const int id = loom_thread_id();

  if (id < 4)
    loom_ravel(&traverse, box(20L), 0);
  Loom_Execute();

  long total = 0;
  if (id == 0) {
    void* result;
    while ((result = loom_get_result()) != NULL)
      total += unbox(result);
    printf("total = %ld\n", total);
  }

  printf("thread %d did %ld leaves\n", id, count[id]);
  return (id == 0) && (total != (4L << 20));
}
