// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdlib.h>

#include "busy-wait.h"
#include "private.h"


/*** Simple sense-reversing barrier ***/

typedef struct padded_flag {
  bool flag;
  char pad[L1D_LINESIZE - sizeof(bool)];
} padded_flag_t;

struct barrier {
  int n_threads;
  char pad1[L1D_LINESIZE - sizeof(int)];

  atomic_int count;
  char pad2[L1D_LINESIZE - sizeof(atomic_int)];

  atomic_bool sense;
  char pad3[L1D_LINESIZE - sizeof(atomic_bool)];

  padded_flag_t local_sense[];
};

LOOM_HIDE barrier_t*
barrier_new(int n_threads)
{
  assert(n_threads > 0);
  size_t bytes = sizeof(barrier_t) + n_threads * sizeof(padded_flag_t);
  barrier_t* barrier = loom_aligned_alloc(bytes);

  barrier->n_threads = n_threads;
  atomic_store_explicit(&barrier->count, 0, memory_order_relaxed);
  atomic_store_explicit(&barrier->sense, false, memory_order_relaxed);
  for (int i = 0; i < n_threads; i++)
    barrier->local_sense[i].flag = false;
  return barrier;
}

LOOM_HIDE void
barrier_await(barrier_t* barrier, int id, void (*critical)(void*), void* arg)
{
  bool goal = (barrier->local_sense[id].flag ^= 1);
  int count = atomic_fetch_add_explicit(&barrier->count, 1, memory_order_acq_rel);
  if (count == barrier->n_threads - 1) {
    if (critical != NULL)
      (*critical)(arg);
    atomic_store_explicit(&barrier->count, 0, memory_order_relaxed);
    atomic_store_explicit(&barrier->sense, goal, memory_order_release);
    atomic_thread_fence(memory_order_acquire);
  }
  else
    BUSY_WAIT_UNTIL(atomic_load_explicit(&barrier->sense, memory_order_acquire) == goal);
}

LOOM_HIDE void
barrier_free(barrier_t* barrier)
{
  loom_free(barrier);
}


/*** A type of barrier that can be safely destroyed by any exiting thread ***/

struct reorg {
  struct counts {
    atomic_int count;
    int n_threads;
  } _;
  char pad[L1D_LINESIZE - sizeof(struct counts)];

  struct padptr {
    atomic_bool* ptr;
    char pad[L1D_LINESIZE - sizeof(atomic_bool*)];
  } flags[];
};

LOOM_HIDE reorg_t*
reorg_new(int n_threads)
{
  size_t bytes = sizeof(reorg_t) + n_threads * sizeof(struct padptr);
  reorg_t* reorg = loom_aligned_alloc(bytes);
  reorg->_.n_threads = n_threads;
  atomic_store_explicit(&reorg->_.count, 0, memory_order_relaxed);
  return reorg;
}

LOOM_HIDE void
reorg_begin(reorg_t* reorg)
{
  atomic_fetch_add(&reorg->_.count, reorg->_.n_threads);
}

LOOM_HIDE void
reorg_await(reorg_t* reorg, int id)
{
  atomic_bool flag = false;
  reorg->flags[id].ptr = &flag;
  int count = atomic_fetch_add_explicit(&reorg->_.count, -1, memory_order_acq_rel) - 1;
  if (count == 0) {
    int n = reorg->_.n_threads;
    atomic_bool* flags[n];
    for (int i = 0; i < n; i++)
      flags[i] = reorg->flags[i].ptr;
    for (int i = 0; i < n; i++)
      atomic_store_explicit(flags[i], true, memory_order_release);
  }
  else
    BUSY_WAIT_UNTIL(atomic_load_explicit(&flag, memory_order_acquire));
}

LOOM_HIDE void
reorg_free(reorg_t* reorg)
{
  loom_free(reorg);
}
