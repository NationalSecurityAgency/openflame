// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "loom.h"
#include "queue/deque.h"

static atomic_bool done = false;

int
main(int argc, char* argv[])
{
  const long height = 24;
  loom_create_spmd(8, argc, argv, 0);
  int id = loom_thread_id();
  deque_t* q = (id == 0) ? deque_new() : NULL;
  Loom_Broadcast(0, sizeof q, &q);

  long count = 0;
  if (id == 0) {
    long* node = malloc(sizeof(long));
    *node = height;
    deque_push(q, node);
    while ((node = deque_pop(q)) != NULL) {
      long height = *node;
      if (height == 0) {
        count++;
        free(node);
      }
      else {
        long* sibling = malloc(sizeof(long));
        *node = *sibling = height - 1;
        deque_push(q, sibling);
        deque_push(q, node);
      }
    }
    atomic_store(&done, true);
  }
  else
    while (! atomic_load(&done)) {
      struct timespec nap = { .tv_nsec = 100000 };
      nanosleep(&nap, NULL);
      long* node = deque_steal(q);
      if (node != NULL)
        count += 1L << *node;
      free(node);
    }

  printf("thread %d got %ld\n", id, count);
  count = Loom_Reduce_Integer(count, LOOM_OP_ADD);
  if (id == 0) {
    printf("total is %ld\n", count);
    deque_free(q);
  }
  return (count != (1L << height));
}
