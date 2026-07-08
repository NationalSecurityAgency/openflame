// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include "loom.h"
int loom_team_size(void);

void*
check_depth(void* arg)
{
  assert(loom_threads_per_core() == *(int*) arg);
  return NULL;
}

void
ThreeThreads(void* arg)
{
  int d = *(int*) arg;
  assert(loom_threads_per_core() == d);
  int predict = (d == 3) ? 1 : d;
  if (loom_thread_id() == 0)
    loom_enqueue_serial(1, &check_depth, &predict, LOOM_CORE_DEPTH(1));
  Loom_Execute();
}

void
SixThreads(void* arg)
{
  int n = *(int*) arg;
  assert(loom_threads_per_core() == n);
  assert(loom_team_size() == n);
  if (loom_thread_id() < 2)
    loom_enqueue_parallel(3, &ThreeThreads, arg, LOOM_TEAM_SIZE(n));
  Loom_Execute();
}

void
EightThreads(void* arg)
{
  assert(loom_threads_per_core() == 4);
  assert(loom_team_size() == 8);

  if (Loom_Split(0, LOOM_CORE_DEPTH(2)) >= 0) {
    assert(loom_threads_per_core() == 2);
    assert(loom_team_size() == 1);
    Loom_Join();
  }

  int three = 3;
  if (loom_thread_id() == 0)
    loom_enqueue_parallel(6, &SixThreads, &three, LOOM_CORE_DEPTH(3) | LOOM_TEAM_SIZE(3));
  Loom_Execute();
}

int
main(void)
{
  loom_create(8, LOOM_CORE_DEPTH(4) | LOOM_TEAM_SIZE(8));
  loom_enqueue_parallel(8, &EightThreads, NULL, LOOM_TEAM_SIZE(8));
  loom_wait();
  loom_destroy(0);

  loom_create(8, LOOM_CORE_DEPTH(2) | LOOM_TEAM_SIZE(2));
  int two = 2;
  loom_enqueue_parallel(6, &SixThreads, &two, LOOM_TEAM_SIZE(2));
  loom_wait();
  loom_destroy(LOOM_CLEANUP);
}
