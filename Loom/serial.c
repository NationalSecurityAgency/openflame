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
#include "queue/mpdq.h"

typedef struct serial_warp serial_t;

struct serial_warp {
  warp_t warp;
  mpdq_t* taskq;
  lcrq_t* resultq;
  counter_t* children;
  // have we enqueued a sentinel task?
  bool sentinel;
  reorg_t* reorg;     // synchronization structure for reorganization
  serial_t* prev;     // makes warps into a pattern stack
  serial_t* next;     // helps when pushing onto the stack
};

// Artificial tasks used to signal worker teams and threads
static const task_t dissolve_task = { .arg = "dissolve" };
static const task_t transfer_task = { .arg = "transfer" };
static const task_t organize_task = { .arg = "organize" };
static const task_t sentinel_task = { .arg = "sentinel" };
static const task_t terminal_task = { .arg = "terminal" };


/*** Worker Thread Functions ***/

static task_t*
decode_task(uint16_t* ptr, int* team_id)
{
  int id = *ptr;
  *team_id = id;
  if (id == 0)
    return (task_t*) ptr;
  uint16_t* iota = ptr - (id - 1);
  return (task_t*) ((char*)iota - offsetof(bigtask_t, iota));
}

static serial_t*
Change_Warp(serial_t* serial, int id)
{
  serial_t* next = serial->next;
  reorg_await(serial->reorg, id);
  if (id < next->warp.size) {
    context_t* my = pthread_getspecific(loom_key);
    my->warp = &next->warp;
    my->children = next->children;
  }
  return next;
}

static role_t
serial_role(warp_t* warp, int id)
{
  // Draw teams from the high end of the warp rather than the low end.
  // This scheme maintains proper affinity between teams and hardware
  // units, and it avoids overcommitting the primary thread when the
  // team size does not divide the warp size.
  int team_size = warp->team_size;
  id -= warp->size % team_size;
  if (id < 0)
    return (role_t) { .team_id = -1, .worker_id = -1 };
  return (role_t) { .team_id = id / team_size, .worker_id = id % team_size };
}

static bool
serial_follow(context_t* my, serial_t* serial, resultq_t* rq, role_t role)
{
  int my_team = role.team_id;
  team_t* team = &serial->warp.teams[my_team];
  for (uint64_t count = 1; true; count++) {
    team_await(team, count);
    task_t* task = team->_.task;
    if (task->n_threads > 0)
      worker_execute(my, rq, my_team, task, team->_.team_id, role.worker_id);
    else if (task == &terminal_task)
      return true;
    else {
      assert(task == &dissolve_task || task == &sentinel_task);
      reorg_await(serial->reorg, my->thread_id);
      if (task == &dissolve_task)
        return false;
    }
  }
}

static void
serial_worker_loop(context_t* my)
{
  serial_t* serial = (serial_t*) my->warp;
  // Install our thread id in a local alias of the result queue
  const int id = my->thread_id;
  lcrq_t _resultq = *serial->resultq;
  _resultq.thread_id = id;

  team_t* team = NULL;
  role_t role = { 0, 0 };
  for (bool done = false; !done; ) {
    // printf("thread %d is in warp %p\n", id, serial);
    uint16_t* job = mpdq_dequeue(serial->taskq, id);
    int team_id = 0;
    task_t* task = decode_task(job, &team_id);
    // printf("thread %d got %s\n", my->global_id,
    // (task->n_threads) ? "something" : (const char*) task->arg);

    if (task->n_threads > 0) {
      int warp_id = (team != NULL) ? role.team_id : my->thread_id;
      team_execute(my, &_resultq.rq, warp_id, task, team_id, team);
      continue;
    }

    // Handle artificial tasks
    team_launch(team, task, 0);
    if (task == &terminal_task)
      done = true;
    else if (task == &sentinel_task)
      reorg_await(serial->reorg, id);
    else if (task == &dissolve_task) {
      reorg_await(serial->reorg, id);
      team = NULL;
    }
    else if (task == &transfer_task) {
      serial_t* next = Change_Warp(serial, id);
      if (id >= next->warp.size)
        dorm_sleep(next->warp.dorm);
      else
        serial = next;
    }
    else {
      assert(task == &organize_task);
      assert(team == NULL);
      reorg_await(serial->reorg, id);
      role = serial_role(&serial->warp, id);
      // Three possibilities here: idle, worker, boss.
      if (role.worker_id < 0)
        reorg_await(serial->reorg, id);  // wait for teams to be dissolved
      else if (role.worker_id > 0)
        done = serial_follow(my, serial, &_resultq.rq, role);
      else if (serial->warp.team_size > 1)
        team = &serial->warp.teams[role.team_id];
    }
  }
}


/*** Boss Thread Functions ***/

static void
begin_sync(serial_t* serial)
{
  if (serial->reorg == NULL)
    serial->reorg = reorg_new(serial->warp.size);
  reorg_begin(serial->reorg);
}

static void
distribute_task(serial_t* serial, const task_t* task, int team_size)
{
  // Count the number of worker teams
  int warp_size = serial->warp.size;
  int n_teams = (warp_size - 1) / team_size;
  for (int i = 0; i < n_teams; i++)
    mpdq_enqueue(serial->taskq, (void*) &task->zero, 0);

  // Is there also a primary team?
  if (team_size > 1 && warp_size == (n_teams + 1) * team_size)
    team_launch(serial->warp.teams, (task_t*) task, 0);
}

// Dissolve the teams in the given warp, but don't change warp->team_size.
// Every thread then begins seeking tasks.
static void
serial_dissolve(warp_t* warp)
{
  serial_t* serial = (serial_t*) warp;
  if (serial->warp.team_size == 1)
    return;

  assert(serial->reorg != NULL);
  reorg_begin(serial->reorg);
  distribute_task(serial, &dissolve_task, serial->warp.team_size);
  reorg_await(serial->reorg, 0);

  warp_free_teams(warp);
}

// Using current->reorg, move all threads in the 'current' warp to 'next'.
// If the core depth decreases, unwanted threads go to sleep in next->dorm.
static void
serial_transfer(serial_t* current, serial_t* next)
{
  current->next = next;
  begin_sync(current);
  distribute_task(current, &transfer_task, 1);
  Change_Warp(current, 0);
}

static void
serial_barrier(serial_t* serial)
{
  begin_sync(serial);
  distribute_task(serial, &organize_task, 1);
  reorg_await(serial->reorg, 0);
}

// Introduce teams without changing the warp.
LOOM_HIDE void
serial_organize(warp_t* warp)
{
  serial_t* serial = (serial_t*) warp;
  if (serial->warp.team_size == 1)
    return;
  assert(serial->warp.teams == NULL);
  warp_make_teams(&serial->warp);
  serial_barrier(serial);
}

static void
serial_terminate(context_t* my)
{
  loom_wait();
  serial_t* serial = (serial_t*) my->warp;
  while (serial->prev != NULL) {
    loom_warn(loom_warn_EXTRAPATTERN);
    loom_end_pattern();
    serial = (serial_t*) my->warp;
  }
  serial_dissolve(&serial->warp);
  if (serial->warp.size > 1)
    distribute_task(serial, &terminal_task, 1);
}


/*** Standard Methods ***/

static void
serial_init(context_t* my, warp_t* warp)
{
  serial_t* serial = (serial_t*) warp;
  my->children = serial->children;
  my->taskq = serial->taskq;
  my->resultq = &serial->resultq->rq;
}

static void
serial_enter(context_t* my, task_t* task)
{
  if (my->thread_id == 0) {
    serial_organize(my->warp);
    void* result = task->func.serial(task->arg);
    if (result != NULL)
      my->parentq->methods->enqueue(my->parentq, result);
    serial_terminate(my);
  }
  else
    serial_worker_loop(my);
}

static void
serial_dispose(context_t* my)
{
  // my result queue (lcrq) is just an alias
  loom_free(my);
}

static bool
serial_assist(context_t* my)
{
  serial_t* serial = (serial_t*) my->warp;
  if (serial->warp.size % serial->warp.team_size)
    return false;  // primary thread is not part of a team
  int n_teams = serial->warp.size / serial->warp.team_size;

  if (serial->warp.size > 1 && !serial->sentinel) {
    atomic_fetch_add_explicit(my->children, 1, memory_order_relaxed);
    if (n_teams > 1)
      begin_sync(serial);
    for (int i = 0; i < n_teams; i++)
      mpdq_enqueue(serial->taskq, (void*) &sentinel_task, 0);
    serial->sentinel = true;
  }

  uint16_t* job = mpdq_dequeue(serial->taskq, 0);
  int team_id = 0;
  task_t* task = decode_task(job, &team_id);

  team_t* team = serial->warp.teams;
  if (task == &sentinel_task) {
    if (n_teams > 1) {
      team_launch(team, task, 0);
      reorg_await(serial->reorg, 0);
    }
    atomic_fetch_add_explicit(my->children, -1, memory_order_relaxed);
    serial->sentinel = false;
  }
  else
    team_execute(my, my->resultq, 0, task, team_id, team);
  return true;
}

static void
serial_enqueue(context_t* my, task_t* data)
{
  serial_t* serial = (serial_t*) my->warp;
  if (my->taskq == NULL) {
    assert(serial->warp.size == 1);
    // These queues are non-concurrent and could be optimized
    serial->taskq = mpdq_new(1);
    serial->resultq = (lcrq_t*) lcrq_new(1, 0);
    my->taskq = serial->taskq;
    my->resultq = &serial->resultq->rq;
  }

  // Build the task structure
  task_t* task = task_new(data, &serial->warp);
  int n_teams = task_get_teams(task);

  // Enqueue the task
  atomic_fetch_add_explicit(my->children, 1, memory_order_relaxed);
  mpdq_enqueue(my->taskq, &task->zero, my->thread_id);
  for (int i = 1; i < n_teams; i++) {
    bigtask_t* big = (bigtask_t*) task;
    mpdq_enqueue(my->taskq, &big->iota[i - 1], my->thread_id);
  }
}

static void
serial_ravel(context_t* my, task_t* task)
{
  loom_abort("loom_ravel called from a serial task");
}


/*** Warp Creation and Destruction ***/

static void
serial_warp_free(warp_t* warp)
{
  serial_t* serial = (serial_t*) warp;
  assert(serial->prev == NULL);
  reorg_free(serial->reorg);
  resultq_t* rq = &serial->resultq->rq;
  if (rq != NULL)
    rq->methods->free(rq);
  if (serial->taskq != NULL)
    mpdq_free(serial->taskq);
  loom_free(serial);
}

static const warp_class_t serial_methods = {
  .init = &serial_init,
  .enter = &serial_enter,
  .dispose = &serial_dispose,
  .enqueue = &serial_enqueue,
  .ravel = &serial_ravel,
  .assist = &serial_assist,
  .close = &serial_terminate,
  .work = &serial_worker_loop,
  .free = &serial_warp_free,
};

static serial_t*
serial_warp_raw(int n_threads, pattern_t pattern)
{
  size_t n_lines = 1 + (sizeof(serial_t) - 1) / L1D_LINESIZE;
  char* addr = loom_aligned_alloc((n_lines + 1) * L1D_LINESIZE);

  serial_t* serial = (serial_t*) addr;
  *serial = (serial_t) {
    .warp = { .methods = &serial_methods, .type = LOOM_SERIAL_WARP,
              .size = n_threads, .team_size = pattern.team_size,
              .depth = pattern.depth, .width = pattern.width },
  };

  addr += n_lines * L1D_LINESIZE;
  serial->children = (counter_t*) addr;
  atomic_store_explicit(serial->children, 0, memory_order_relaxed);
  return serial;
}

LOOM_HIDE warp_t*
warp_new_serial(warp_t* parent, int n_threads, uint64_t options)
{
  pattern_t pattern = warp_initial_pattern(parent, n_threads, options);
  serial_t* serial = serial_warp_raw(n_threads, pattern);
  // If there are multiple threads, assume they will be used
  if (n_threads > 1) {
    serial->taskq = mpdq_new(n_threads);
    serial->resultq = (lcrq_t*) lcrq_new(n_threads, 0);
  }
  return &serial->warp;
}

static void
serial_stack_push(serial_t* serial, pattern_t pattern)
{
  int n_threads = MAX(pattern.depth, 1) * serial->warp.width;
  serial_t* overlay = serial_warp_raw(n_threads, pattern);
  overlay->taskq = serial->taskq;
  overlay->resultq = serial->resultq;
  overlay->prev = serial;

  int n_beds = 0;
  if (serial->warp.depth > 1 && pattern.depth > 0)
    n_beds = serial->warp.width * (serial->warp.depth - pattern.depth);
  overlay->warp.dorm = dorm_new(n_beds);

  serial_dissolve(&serial->warp);
  serial_transfer(serial, overlay);
  serial_organize(&overlay->warp);
}

static void
serial_stack_pop(serial_t* serial)
{
  serial_t* underlay = serial->prev;
  underlay->taskq = serial->taskq;
  underlay->resultq = serial->resultq;

  serial_dissolve(&serial->warp);
  serial_transfer(serial, underlay);
  // After transfer is complete, we can awaken threads.
  // Remember that they all watch the same task queue!
  sleep_t* dorm = serial->warp.dorm;
  if (dorm != NULL)
    dorm_awaken(dorm);
  serial_organize(&underlay->warp);
  // Insist on a barrier here so the dorm can be destroyed.
  if (underlay->warp.team_size == 1)
    serial_barrier(underlay);

  // All threads have now abandoned serial (my->warp is serial->prev).
  // Destroy the parts of serial that aren't shared.
  reorg_free(serial->reorg);
  dorm_free(dorm);
  warp_free_teams(&serial->warp);
  loom_free(serial);
}


/*** Public Functions ***/

void
loom_begin_pattern(uint64_t options)
{
  context_t* my = pthread_getspecific(loom_key);
  if (my->warp->type != LOOM_SERIAL_WARP)
    loom_abort("loom_begin_pattern called by a non-serial task");
  loom_wait();

  serial_t* serial = (serial_t*) my->warp;
  pattern_t pattern = { .team_size = 1, .depth = serial->warp.depth,
                        .width = serial->warp.width };
  int depth = OPT_TO_DEPTH(options);
  if (depth > 0 && depth != abs(serial->warp.depth)) {
    // Current teams will be broken up, so current team size doesn't matter
    if (serial->warp.depth < 0)
      loom_warn(loom_warn_NODEPTH);
    else if (depth > serial->warp.depth)
      loom_warn(loom_warn_BIGDEPTH);
    else
      pattern.depth = depth;
  }
  int team_size = OPT_TO_TEAM(options);
  int max_size = MAX(pattern.depth, 1) * pattern.width;
  if (team_size > max_size) {
    loom_warn(loom_warn_BIGTEAM);
    team_size = max_size;
  }
  if (team_size > 1)
    pattern.team_size = team_size;

  // Create a new warp to overlay the old one
  serial_stack_push(serial, pattern);
}

void
loom_end_pattern(void)
{
  context_t* my = pthread_getspecific(loom_key);
  if (my->warp->type != LOOM_SERIAL_WARP)
    loom_abort("loom_end_pattern called by a non-serial task");
  loom_wait();

  serial_t* serial = (serial_t*) my->warp;
  if (serial->prev == NULL)
    loom_warn(loom_warn_NOPATTERN);
  else
    serial_stack_pop(serial);
}
