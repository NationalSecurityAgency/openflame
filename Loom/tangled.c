// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

#include "busy-wait.h"
#include "private.h"
#include "queue/deque.h"

typedef struct tangled_warp {
  warp_t warp;
  counter_t* children;
  atomic_bool done;
  deque_t* deques[];
} tangle_t;

// Extended task
typedef struct xtask {
  task_t task;
  counter_t _children;
  lcrq_t* parentq;
  counter_t* complete;
} xtask_t;

typedef struct padded_ctr {
  counter_t count;
  char pad[L1D_LINESIZE - sizeof(counter_t)];
} padded_ctr_t;

typedef struct padded_prng {
  uint64_t state;
  char pad[L1D_LINESIZE - sizeof(uint64_t)];
} prng_t;


/*** Internal Methods ***/

LOOM_HIDE xtask_t*
xtask_new(task_t* task, lcrq_t* parentq, counter_t* complete)
{
  xtask_t* xtask = loom_malloc(sizeof(xtask_t));
  xtask->task = *task;
  atomic_store_explicit(&xtask->_children, 0, memory_order_relaxed);
  xtask->parentq = parentq;
  xtask->complete = complete;
  return xtask;
}

LOOM_HIDE void
entangle_task(context_t* my, xtask_t* xtask)
{
  // Save and update context
  resultq_t* save_resultq = my->resultq;
  resultq_t* save_parentq = my->parentq;
  counter_t* save_children = my->children;

  // If the xtask comes from a parallel loom_ravel(), then xtask->parentq
  // and xtask->complete are NULL.  Then we use my->parentq and my->children.
  my->resultq = NULL;
  lcrq_t _parentq;
  if (xtask->parentq != NULL) {
    _parentq = *(xtask->parentq);
    _parentq.thread_id = my->thread_id;
    my->parentq = &_parentq.rq;
  }
  my->children = &xtask->_children;

  // Execute the task and its subtasks
  void* result = xtask->task.func.tangled(xtask->task.arg);
  if (result != NULL)
    my->parentq->methods->enqueue(my->parentq, result);
  KEEP_BUSY_WHILE(atomic_load_explicit(my->children, memory_order_acquire) > 0,
                  my->warp->methods->assist(my));
  if (my->resultq != NULL)
    my->resultq->methods->free(my->resultq);
  counter_t* complete = (xtask->complete) ? xtask->complete : save_children;
  atomic_fetch_add_explicit(complete, -1, memory_order_release);

  // Restore previous context
  my->resultq = save_resultq;
  my->parentq = save_parentq;
  my->children = save_children;

  // Destroy the completed task
  if (xtask->task.options & LOOM_FREE)
    free(xtask->task.arg);  // use the system allocator here
  loom_free(xtask);
}

static xtask_t*
tangled_steal(context_t* my)
{
  prng_t* prng = my->taskq;  // overloaded!
  uint64_t state = UINT64_C(6364136223846793005) * prng->state + 1;
  prng->state = state;

  tangle_t* tangle = (tangle_t*) my->warp;
  double uniform = (state >> 12) * 0x1.0p-52;
  int victim = (int) ((tangle->warp.size - 1) * uniform);
  victim += (victim >= my->thread_id);
  return deque_steal(tangle->deques[victim]);
}

static bool
tangled_work(context_t* my)
{
  xtask_t* xtask = tangled_steal(my);
  if (xtask == NULL)
    return false;
  entangle_task(my, xtask);
  return true;
}

static void
tangled_worker_loop(context_t* my)
{
  tangle_t* tangle = (tangle_t*) my->warp;
  KEEP_BUSY_WHILE(! atomic_load_explicit(&tangle->done, memory_order_acquire),
                  tangled_work(my));
  // Reuse tangle->children as an exit barrier
  atomic_fetch_add_explicit(tangle->children, 1, memory_order_acq_rel);
}


/*** Standard Methods ***/

static void
tangled_init(context_t* my, warp_t* warp)
{
  tangle_t* tangle = (tangle_t*) warp;
  int id = my->thread_id;
  my->children = tangle->children;
  my->poolq = tangle->deques[id];
  // overload taskq to serve as prng :(
  prng_t* prng = loom_malloc(sizeof(prng_t));
  prng->state = my->global_id;
  my->taskq = prng;
}

static void
tangled_terminate(context_t* my)
{
  tangle_t* tangle = (tangle_t*) my->warp;
  loom_wait();
  int n = tangle->warp.size - 1;
  if (n == 0)
    return;
  atomic_store_explicit(&tangle->done, true, memory_order_release);
  BUSY_WAIT_UNTIL(atomic_load_explicit(tangle->children, memory_order_acquire) == n);
}

// Execute a task enqueued by loom_enqueue_tangled().  This is an ordinary
// task, not an extended task.
static void
tangled_enter(context_t* my, task_t* task)
{
  if (my->thread_id == 0) {
    void* result = task->func.tangled(task->arg);
    if (result != NULL)
      my->parentq->methods->enqueue(my->parentq, result);
    tangled_terminate(my);
  }
  else
    tangled_worker_loop(my);
}

static bool
tangled_assist(context_t* my)
{
  xtask_t* subtask = deque_pop(my->poolq);
  if (subtask == NULL)
    subtask = tangled_steal(my);
  if (subtask == NULL)
    return false;
  entangle_task(my, subtask);
  return true;
}

static void
tangled_dispose(context_t* my)
{
  if (my->resultq != NULL)
    my->resultq->methods->free(my->resultq);
  loom_free(my->taskq);
  loom_free(my);
}

static void
tangled_enqueue(context_t* my, task_t* task)
{
  loom_abort("loom_enqueue_* called from a tangled task");
}

static void
tangled_ravel(context_t* my, task_t* task)
{
  uint64_t limit = (task->options / LOOM_QUEUE_LIMIT(1)) & LOOM_MAX_LIMIT_;
  if (limit > 0)
    while (deque_size(my->poolq) > limit) {
      xtask_t* xtask = deque_pop(my->poolq);
      if (xtask == NULL)
        break;
      entangle_task(my, xtask);
    }

  if (my->resultq == NULL)
    my->resultq = lcrq_new(my->warp->size, my->thread_id);

  xtask_t* xtask = xtask_new(task, (lcrq_t*) my->resultq, my->children);
  atomic_fetch_add_explicit(my->children, 1, memory_order_relaxed);
  deque_push(my->poolq, xtask);
}


/*** Warp Creation and Destruction ***/

static void
tangled_warp_free(warp_t* warp)
{
  tangle_t* tangle = (tangle_t*) warp;
  for (int i = tangle->warp.size - 1; i >= 0; i--)
    deque_free(tangle->deques[i]);
  loom_free(tangle->children);
  loom_free(tangle);
}

static const warp_class_t tangled_methods = {
  .init = &tangled_init,
  .enter = &tangled_enter,
  .dispose = &tangled_dispose,
  .enqueue = &tangled_enqueue,
  .ravel = &tangled_ravel,
  .assist = &tangled_assist,
  .close = &tangled_terminate,
  .work = &tangled_worker_loop,
  .free = &tangled_warp_free,
};

LOOM_HIDE warp_t*
warp_new_tangled(warp_t* parent, int n_threads, uint64_t options)
{
  pattern_t pattern = warp_initial_pattern(parent, n_threads, options);
  int depth = (pattern.depth > 1) ? -pattern.depth : pattern.depth;
  tangle_t* tangle = loom_malloc(sizeof(tangle_t) + n_threads * sizeof(deque_t*));
  tangle->warp = (warp_t) {
    .methods = &tangled_methods, .type = LOOM_TANGLED_WARP,
    .size = n_threads, .team_size = 1, .depth = depth, .width = n_threads,
  };
  atomic_store_explicit(&tangle->done, false, memory_order_relaxed);
  tangle->children = loom_aligned_alloc(sizeof(padded_ctr_t));
  atomic_store_explicit(tangle->children, 0, memory_order_relaxed);
  for (int i = 0; i < n_threads; i++)
    tangle->deques[i] = deque_new();
  return &tangle->warp;
}

LOOM_HIDE void
tangled_inherit(warp_t* warp, size_t n_tasks)
{
  tangle_t* tangle = (tangle_t*) warp;
  atomic_store_explicit(tangle->children, n_tasks, memory_order_relaxed);
}
