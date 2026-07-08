// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "busy-wait.h"
#include "hardware.h"
#include "private.h"
#include "queue/mpdq.h"


/*** Result Queues ***/

static void*
lcrq_dequeue(resultq_t* self)
{
  lcrq_t* q = (lcrq_t*) self;
  return mpdq_try_dequeue(q->mpdq, q->thread_id);
}

static void
lcrq_enqueue(resultq_t* self, void* item)
{
  lcrq_t* q = (lcrq_t*) self;
  return mpdq_enqueue(q->mpdq, item, q->thread_id);
}

static void
lcrq_free(resultq_t* self)
{
  lcrq_t* q = (lcrq_t*) self;
  mpdq_free(q->mpdq);
  loom_free(q);
}

static const rq_class_t lcrq_methods = {
  .dequeue = &lcrq_dequeue,
  .enqueue = &lcrq_enqueue,
  .free = &lcrq_free,
};

LOOM_HIDE resultq_t*
lcrq_new(int n_threads, int id)
{
  mpdq_t* mpdq = mpdq_new(n_threads);
  lcrq_t* lcrq = loom_malloc(sizeof(*lcrq));
  *lcrq = (lcrq_t) { .rq = { &lcrq_methods }, .mpdq = mpdq, .thread_id = id };
  return &lcrq->rq;
}


/*** Dormitory Functions ***/

// A good pthread implementation (e.g., Linux with futex) should avoid the
// thundering herd problem in pthread_cond_broadcast.  But the awoken threads
// still need to acquire the mutex sequentially to check the wake flag.
// Is there a better way?

struct sleep {
  pthread_mutex_t mutex;
  pthread_cond_t cond;
  bool wake;
  int n_beds;
};

LOOM_HIDE sleep_t*
dorm_new(int n_beds)
{
  if (n_beds == 0)
    return NULL;
  sleep_t* dorm = loom_malloc(sizeof(*dorm));
  loom_pcheck(pthread_mutex_init(&dorm->mutex, NULL), "mutex_init");
  loom_pcheck(pthread_cond_init(&dorm->cond, NULL), "cond_init");
  dorm->wake = false;
  dorm->n_beds = n_beds;
  return dorm;
}

LOOM_HIDE void
dorm_sleep(sleep_t* dorm)
{
  assert(dorm != NULL);
  pthread_mutex_lock(&dorm->mutex);
  while (! dorm->wake)
    pthread_cond_wait(&dorm->cond, &dorm->mutex);
  pthread_mutex_unlock(&dorm->mutex);
}

LOOM_HIDE void
dorm_awaken(sleep_t* dorm)
{
  assert(dorm != NULL);
  pthread_mutex_lock(&dorm->mutex);
  dorm->wake = true;
  pthread_cond_broadcast(&dorm->cond);
  pthread_mutex_unlock(&dorm->mutex);
}

LOOM_HIDE void
dorm_free(sleep_t* dorm)
{
  if (dorm != NULL) {
    loom_pcheck(pthread_cond_destroy(&dorm->cond), "cond_destroy");
    loom_pcheck(pthread_mutex_destroy(&dorm->mutex), "mutex_destroy");
    loom_free(dorm);
  }
}


/*** Team Functions ***/

LOOM_HIDE void
warp_make_teams(warp_t* warp)
{
  if (warp->team_size > 1) {
    int n_teams = warp->size / warp->team_size;
    warp->teams = loom_aligned_alloc(n_teams * sizeof(team_t));
    for (int i = 0; i < n_teams; i++)
      atomic_store_explicit(&warp->teams[i].counter, 0, memory_order_relaxed);
  }
}

LOOM_HIDE void
warp_free_teams(warp_t* warp)
{
  if (warp->teams != NULL) {
    loom_free(warp->teams);
    warp->teams = NULL;
  }
}

// The team communication mechanism relies on team members collectively
// synchronizing between calls to team_launch, lest a lagging team member
// miss a message.  Synchronization is provided either by worker_execute
// or by reorg_await, depending on the message.

LOOM_HIDE void
team_launch(team_t* team, task_t* task, int team_id)
{
  if (team == NULL)
    return;
  team->_ = (struct team_work) { .task = task, .team_id = team_id };
  atomic_fetch_add_explicit(&team->counter, 1, memory_order_release);
}

LOOM_HIDE void
team_await(team_t* team, uint64_t value)
{
  BUSY_WAIT_UNTIL(atomic_load_explicit(&team->counter, memory_order_acquire) == value);
}


/*** Warp Functions ***/

typedef struct shape {
  int n_teams;   // number of teams needed
  int per_team;  // threads/team used for execution (final team may use fewer)
  int depth;     // depth value for subwarp
  int sleep;     // threads/core that must sleep
} shape_t;

static shape_t
warp_task_shape(const warp_t* warp, int n_threads, uint64_t options)
{
  shape_t shape;
  shape.sleep = 0;

  assert(warp != NULL);
  const int depth = warp->depth;
  int team_size = warp->team_size;
  if (team_size == 1) {
    // make the common case fast
    shape.n_teams = n_threads;
    shape.per_team = 1;
    shape.depth = (depth > 1) ? -depth : depth;
    return shape;
  }

  if (depth < 2)
    shape.depth = depth;
  else if (team_size % depth)
    shape.depth = -depth;
  else {
    int task_depth = OPT_TO_DEPTH(options);
    if (task_depth == 0 || task_depth >= depth)
      shape.depth = depth;
    else {
      shape.depth = task_depth;
      shape.sleep = depth - task_depth;
      team_size = (team_size / depth) * task_depth;
    }
  }

  shape.n_teams = 1 + (n_threads - 1) / team_size;
  shape.per_team = 1 + (n_threads - 1) / shape.n_teams;
  if (shape.depth > 1 &&
      (shape.per_team % shape.depth || n_threads % shape.depth))
    shape.depth = -shape.depth;

  return shape;
}

LOOM_HIDE warp_t*
warp_new(warp_t* parent, task_t* task, int warp_id)
{
  warp_t* warp = NULL;
  if (task->warp_type == LOOM_PARALLEL_WARP)
    warp = warp_new_parallel(parent, task->n_threads, task->options);
  else if (task->warp_type == LOOM_SERIAL_WARP)
    warp = warp_new_serial(parent, task->n_threads, task->options);
  else if (task->warp_type == LOOM_TANGLED_WARP)
    warp = warp_new_tangled(parent, task->n_threads, task->options);
  else
    loom_abort("unimplemented warp type (%d)", task->warp_type);

  shape_t shape = warp_task_shape(parent, task->n_threads, task->options);
  if (shape.sleep > 0)
    warp->dorm = dorm_new(shape.n_teams * (parent->team_size / parent->depth)
                          * shape.sleep);
  warp->warp_id = warp_id;
  return warp;
}

static int
task_compute_teams(task_t* task, const warp_t* warp)
{
  const int n_threads = task->n_threads;
  if (n_threads == 1)
    return 1;

  shape_t shape = warp_task_shape(warp, n_threads, task->options);
  int team_size = warp->team_size;
  if (shape.n_teams * team_size > warp->size && shape.sleep > 0) {
    loom_warn(loom_warn_LOWDEPTH);
    task->options &= ~LOOM_CORE_DEPTH(LOOM_MAX_DEPTH_);
    shape = warp_task_shape(warp, n_threads, task->options);
  }
  if (shape.n_teams * team_size > warp->size)
    loom_abort("with %d teams of size %d, subtask of %d threads cannot execute",
               warp->size / team_size, team_size, n_threads);
  return shape.n_teams;
}

LOOM_HIDE pattern_t
warp_initial_pattern(warp_t* parent, int n_threads, uint64_t options)
{
  int depth = OPT_TO_DEPTH(options);
  if (parent != NULL)
    depth = warp_task_shape(parent, n_threads, options).depth;
  else if (depth > 0)
    depth = MIN(depth, n_threads);
  else if (loom_hw_create() == 0) {
    int n_cores = loom_hw_at_level(loom_hw_depth() - 2);
    depth = (n_threads % n_cores == 0) ? n_threads / n_cores : 1;
  }
  else
    depth = 1;

  int team_size = OPT_TO_TEAM(options);
  team_size = MAX(team_size, 1);
  team_size = MIN(team_size, n_threads);

  int width = (depth > 1) ? n_threads / depth : n_threads;
  return (pattern_t) { .team_size = team_size, .depth = depth, .width = width };
}


/*** Task Functions ***/

LOOM_HIDE task_t*
task_new(task_t* data, const warp_t* warp)
{
  int team_size = warp->team_size;
  if (data->n_threads == 1 && team_size == 1)
    return memcpy(loom_malloc(sizeof(task_t)), data, sizeof(task_t));

  int n_teams = task_compute_teams(data, warp);
  size_t n_bytes = offsetof(bigtask_t, iota) + (n_teams - 1) * sizeof(uint16_t);
  size_t n_lines = 1 + (n_bytes - 1) / L1D_LINESIZE;
  bigtask_t* big = loom_aligned_alloc(n_lines * L1D_LINESIZE);
  big->_.task = *data;
  big->_.n_teams = n_teams;
  atomic_store_explicit(&big->_.warp, NULL, memory_order_relaxed);
  // big->complete counts down as threads accept the task, then counts
  // up as threads finish either executing the task or idling
  int n_threads = n_teams * team_size;
  atomic_store_explicit(&big->complete, n_threads, memory_order_relaxed);
  for (int i = 1; i < n_teams; i++)
    big->iota[i - 1] = i;
  return &big->_.task;
}

LOOM_HIDE int
task_get_teams(const task_t* task)
{
  return (task->n_threads == 1) ? 1 : ((bigtask_t*) task)->_.n_teams;
}


/*** Execution Functions ***/

// Return -1 if the thread should sleep, and task->n_threads (or greater)
// if the thread should be idle.  Otherwise return the proper id for this
// thread in the subwarp that executes the task.
static int
subtask_thread_id(warp_t* warp, task_t* task, int team_id, int worker_id)
{
  shape_t shape = warp_task_shape(warp, task->n_threads, task->options);

  // Decide whether the thread must sleep
  if (shape.sleep > 0) {
    assert(warp->depth > 1);
    int awake = warp->depth - shape.sleep;
    int hyper_id = worker_id % warp->depth;
    if (hyper_id >= awake)
      return -1;
    worker_id = (worker_id / warp->depth) * awake + hyper_id;
  }

  // Decide whether the thread is idle
  if (worker_id >= shape.per_team)
    return task->n_threads;
  return team_id * shape.per_team + worker_id;
}

// Begin execution within the given warp using the given thread id and the
// given queue for posting results.  In particular, create and install a new
// context, call warp->enter, and restore the old context.  On return, only
// the thread that receives the value 'true' may destroy the task and warp.
// Threads must pass through a barrier when acquiring the warp (before
// calling Warp_Enter) and also before leaving warp->enter.
//
// If thread_id < 0, then the thread is put to sleep (blocked in the kernel)
// until the task is complete.  The number of such threads that call
// Warp_Enter must be warp->dorm->n_beds.  If thread_id >= warp->size,
// the thread merely registers its presence and returns.  Only after
// 'total_threads' threads have completed their work in Warp_Enter() can one
// of these threads return true.

static bool
Warp_Enter(context_t* current, warp_t* warp, task_t* task,
           resultq_t* parentq, int thread_id, int total_threads)
{
  sleep_t* dorm = warp->dorm;
  const int awake_threads = total_threads - (dorm ? dorm->n_beds : 0);
  const int task_threads = warp->size;
  int count = 0;

  if (thread_id < 0) {
    assert(dorm != NULL);
    dorm_sleep(dorm);
    bigtask_t* big = (bigtask_t*) task;
    count = atomic_fetch_add_explicit(&big->complete, 1, memory_order_acq_rel);
  }
  else {
    if (thread_id < task_threads) {
      context_t* my =
        loom_new_context(thread_id, current->global_id, warp, parentq);
      warp->methods->init(my, warp);
      pthread_setspecific(loom_key, my);
      warp->methods->enter(my, task);
      pthread_setspecific(loom_key, current);
      warp->methods->dispose(my);
    }

    if (total_threads > 1) {
      bigtask_t* big = (bigtask_t*) task;
      count = atomic_fetch_add_explicit(&big->complete, 1, memory_order_acq_rel);
    }
    // careful: don't touch the warp if another thread may be destroying it
    if (count + 1 == awake_threads && dorm != NULL)
      dorm_awaken(dorm);
  }

  return (count + 1 == total_threads);
}

LOOM_HIDE void
worker_execute(context_t* my, resultq_t* rq, int warp_id,
               task_t* task, int team_id, int worker_id)
{
  bigtask_t* big = (bigtask_t*) task;
  warp_t* warp = my->warp;

  // Synchronization on 'complete' followed by 'warp' serves as an entrance
  // barrier for the task.  No thread can proceed until all have arrived.
  int n_threads = warp->team_size * task_get_teams(task);
  int wait = (n_threads == 1) ? 0 :
    atomic_fetch_add_explicit(&big->complete, -1, memory_order_acq_rel) - 1;

  // Construct the subwarp and share it among threads
  warp_t* child;
  if (wait == 0) {
    child = warp_new(warp, task, warp_id);
    if (n_threads > 1)
      atomic_store_explicit(&big->_.warp, child, memory_order_release);
  }
  else
    BUSY_WAIT_UNTIL
      ((child = atomic_load_explicit(&big->_.warp, memory_order_acquire)) != NULL);

  int new_id = subtask_thread_id(warp, task, team_id, worker_id);
  bool final = Warp_Enter(my, child, task, rq, new_id, n_threads);

  if (final) {
    dorm_free(child->dorm);
    assert(child->teams == NULL);
    child->methods->free(child);
    if (task->options & LOOM_FREE)
      free(task->arg);  // use the system allocator here
    loom_free(task);
    if (warp->type == LOOM_SERIAL_WARP)
      atomic_fetch_add_explicit(my->children, -1, memory_order_release);
  }
}

LOOM_HIDE void
team_execute(context_t* my, resultq_t* rq, int warp_id,
             task_t* task, int team_id, team_t* team)
{
  team_launch(team, task, team_id);
  worker_execute(my, rq, warp_id, task, team_id, 0);
}
