// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#include <assert.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parallel.h"
#include "private.h"
#include "queue/fifo.h"


/*** Parallel Warps ***/

static const char*
collective_name(int call)
{
  static const char names[][16] = {
    [0] = "Bogus",
    [loom_BARRIER] = "Barrier",
    [loom_BEGIN_SERIAL] = "Begin_Serial",
    [loom_BROADCAST] = "Broadcast",
    [loom_ENDTASK] = "end-of-task",
    [loom_EXECUTE] = "Execute",
    [loom_JOIN] = "Join",
    [loom_SPLIT] = "Split",
    [loom_REDUCE_INTEGER] = "Reduce_Integer",
    [loom_SCAN_INTEGER] = "Scan_Integer",
    [loom_REDUCE_FLOATING] = "Reduce_Floating",
    [loom_SCAN_FLOATING] = "Scan_Floating",
  };
  if (call < 0 || call >= sizeof(names)/sizeof(names[0]))
    call = 0;
  return names[call];
}

static const char*
operation_name(int op)
{
  static const char names[][8] = {
    // [0] = "BOGUS",
    [LOOM_OP_ADD] = "ADD",
    [LOOM_OP_MIN] = "MIN",
    [LOOM_OP_MAX] = "MAX",
    [LOOM_OP_OR] = "OR",
    [LOOM_OP_AND] = "AND",
    [LOOM_OP_XOR] = "XOR",
  };
  if (op < 0 || op >= sizeof(names)/sizeof(names[0]))
    op = 0;
  return names[op];
}


/*** Helper Functions ***/

context_t*
parallel_context(void)
{
  context_t* self = pthread_getspecific(loom_key);
  if (self->warp->type != LOOM_PARALLEL_WARP)
    loom_abort("collective function called by a non-parallel task");
  return self;
}

void
check_agreement(void* arg)
{
  family_t* family = arg;
  int n = family->warp.size;
  int call = family->scratch[0]._.call;
  int op = family->scratch[0]._.op;

  for (int i = 1; i < n; i++) {
    scratch_t* scratch = &family->scratch[i]._;
    if (scratch->call != call)
      loom_abort("mismatch of collective functions (%s and %s)",
                 collective_name(call), collective_name(scratch->call));
    if (call >= loom_REDUCE_INTEGER && scratch->op != op)
      loom_abort("mismatch of numerical operations (%s and %s)",
                 operation_name(op), operation_name(scratch->op));
  }
}

static void
broadcast(void* arg)
{
  check_agreement(arg);

  family_t* family = arg;
  int n = family->warp.size;
  int root = family->scratch[0]._.op;
  if (root < 0 || root >= n)
    loom_abort("in Loom_Broadcast, source %d is out of range [0,%d)", root, n);
  size_t n_bytes = family->scratch[root]._.integer;
  void* data = family->scratch[root]._.pointer;

  for (int i = 0; i < n; i++) {
    scratch_t* scratch = &family->scratch[i]._;
    if (scratch->op != root)
      loom_abort("in Loom_Broadcast, 'source' values disagree");
    if (scratch->integer != n_bytes)
      loom_abort("in Loom_Broadcast, 'n_bytes' values disagree");
    if (i != root)
      memcpy(scratch->pointer, data, n_bytes);
  }
}

uint64_t
reduce_integer_scan_op(family_t* family, bool scan, int op)
{
  uint64_t reduced = 0;
  if (op == LOOM_OP_MIN || op == LOOM_OP_AND)
    reduced = UINT64_MAX;

  const int n = family->warp.size;
  for (int i = 0; i < n; i++) {
    uint64_t prefix = reduced;
    uint64_t value = family->scratch[i]._.integer;
    switch (op) {
    case LOOM_OP_ADD: reduced += value; break;
    case LOOM_OP_MIN: if (reduced > value) reduced = value; break;
    case LOOM_OP_MAX: if (reduced < value) reduced = value; break;
    case LOOM_OP_OR:  reduced |= value; break;
    case LOOM_OP_AND: reduced &= value; break;
    case LOOM_OP_XOR: reduced ^= value; break;
    }
    if (scan)
      family->scratch[i]._.integer = prefix;
  }

  family->answer->_.integer = reduced;
  return reduced;
}

void
count_subtasks(void* arg)
{
  check_agreement(arg);
  reduce_integer_scan_op((family_t*) arg, false, LOOM_OP_ADD);
}

static void
reduce_integer(void* arg)
{
  check_agreement(arg);
  family_t* family = arg;
  const int op = family->scratch[0]._.op;
  const bool scan = (family->scratch[0]._.call == loom_SCAN_INTEGER);
  reduce_integer_scan_op(family, scan, op);
}

static void
reduce_floating(void* arg)
{
  check_agreement(arg);

  family_t* family = arg;
  const int n = family->warp.size;
  const int op = family->scratch[0]._.op;
  const bool scan = (family->scratch[0]._.call == loom_SCAN_FLOATING);

  double reduced = 0.0;
  if (op == LOOM_OP_MIN)
    reduced = HUGE_VAL;
  else if (op == LOOM_OP_MAX)
    reduced = -HUGE_VAL;

  for (int i = 0; i < n; i++) {
    double prefix = reduced;
    double value = family->scratch[i]._.floating;
    switch (op) {
    case LOOM_OP_ADD: reduced += value; break;
    case LOOM_OP_MIN: if (reduced > value) reduced = value; break;
    case LOOM_OP_MAX: if (reduced < value) reduced = value; break;
    }
    if (scan)
      family->scratch[i]._.floating = prefix;
  }

  family->answer->_.floating = reduced;
}

context_t*
Collective(void (*action)(void*), scratch_t data)
{
  context_t* my = parallel_context();
  family_t* family = (family_t*) my->warp;
  int id = my->thread_id;
  family->scratch[id]._ = data;
  barrier_await(family->barrier, id, action, family);
  return my;
}


/*** Standard Methods ***/

// Local task queues and pool queues are created as needed.  Common result
// queue is created by the first call to Loom_Execute[_Pattern] or Loom_Split.

static void
parallel_init(context_t* my, warp_t* warp)
{
  family_t* family = (family_t*) my->warp;
  my->children = family->children;
}

LOOM_HIDE void
Parallel_Finish(context_t* self)
{
  // Resolve any unjoined splits
  context_t* my = pthread_getspecific(loom_key);
  while (my->restore != NULL) {
    if (my->warp->type != LOOM_PARALLEL_WARP)
      loom_abort("missing call to loom_end_serial");
    Loom_Join();
    my = pthread_getspecific(loom_key);
  }
  assert(my == self);

  // Implicit final barrier and check for unexecuted subtasks
  family_t* family = (family_t*) my->warp;
  size_t n_subtasks = fifo_length(my->taskq) + fifo_length(my->poolq);
  scratch_t args = { .call = loom_ENDTASK, .integer = n_subtasks };
  Collective(&count_subtasks, args);
  if (family->answer->_.integer > 0)
    Loom_Execute();
}

static void
parallel_enter(context_t* self, task_t* task)
{
  task->func.Parallel(task->arg);
  Parallel_Finish(self);
}

static void
parallel_enqueue(context_t* my, task_t* data)
{
  if (my->taskq == NULL)
    my->taskq = fifo_new(my->warp->size);
  task_t* task = task_new(data, my->warp);
  fifo_push(my->taskq, task);
}

static void
parallel_ravel(context_t* my, task_t* data)
{
  if (my->poolq == NULL)
    my->poolq = fifo_new(my->warp->size);
  xtask_t* xtask = xtask_new(data, NULL, NULL);
  fifo_push(my->poolq, xtask);
}

static void
parallel_dispose(context_t* my)
{
  assert(fifo_length(my->poolq) == 0);
  assert(fifo_length(my->taskq) == 0);
  fifo_free(my->poolq);
  fifo_free(my->taskq);
  // everything else belongs to the warp
  loom_free(my);
}

static void
parallel_warp_free(warp_t* warp)
{
  family_t* family = (family_t*) warp;
  resultq_t* rq = family->resultq;
  if (rq != NULL)
    rq->methods->free(rq);
  assert(family->taskq == NULL);
  barrier_free(family->barrier);
  // everything else is part of the same allocation
  loom_free(family);
}

static const warp_class_t parallel_methods = {
  .init = &parallel_init,
  .enter = &parallel_enter,
  .dispose = &parallel_dispose,
  .enqueue = &parallel_enqueue,
  .ravel = &parallel_ravel,
  .free = &parallel_warp_free,
};


/*** Warp Creation ***/

LOOM_HIDE warp_t*
parallel_warp_raw(int n_threads, pattern_t pattern)
{
  size_t n_lines = 1 + (sizeof(family_t) - 1) / L1D_LINESIZE;
  size_t n_bytes = L1D_LINESIZE * (n_lines + 3 + n_threads);
  char* addr = loom_aligned_alloc(n_bytes);
  memset(addr, 0, n_bytes);

  family_t* family = (family_t*) addr;
  family->warp = (warp_t) {
    .methods = &parallel_methods, .type = LOOM_PARALLEL_WARP,
    .size = n_threads, .depth = pattern.depth,
    .width = pattern.width, .team_size = pattern.team_size,
  };

  addr += n_lines * L1D_LINESIZE;
  family->children = (counter_t*) addr;
  addr += L1D_LINESIZE;
  family->jobs = (counter_t*) addr;
  addr += L1D_LINESIZE;
  family->answer = (padded_scratch_t*) addr;
  addr += L1D_LINESIZE;
  family->scratch = (padded_scratch_t*) addr;

  family->barrier = barrier_new(n_threads);
  atomic_store_explicit(family->children, 0, memory_order_relaxed);
  atomic_store_explicit(family->jobs, 0, memory_order_relaxed);
  family->split_dorm = NULL;
  return &family->warp;
}

LOOM_HIDE warp_t*
warp_new_parallel(warp_t* parent, int n_threads, uint64_t options)
{
  pattern_t pattern = warp_initial_pattern(parent, n_threads, options);
  return parallel_warp_raw(n_threads, pattern);
}

static void
make_serial(void* arg)
{
  check_agreement(arg);

  family_t* family = arg;
  int team_size = family->warp.team_size;
  uint64_t options = team_size * LOOM_TEAM_SIZE(1);
  // change team size temporarily so that depth will be preserved
  family->warp.team_size = family->warp.size;
  warp_t* subwarp = warp_new_serial(&family->warp, family->warp.size, options);
  family->warp.team_size = team_size;

  subwarp->warp_id = family->warp.warp_id;
  family->answer->_.pointer = subwarp;
}


/*** Public Functions ***/

void
Loom_Barrier(void)
{
  Collective(&check_agreement, (scratch_t) { .call = loom_BARRIER });
}

void
Loom_Broadcast(int source, size_t n_bytes, void* data)
{
  scratch_t args = { .call = loom_BROADCAST, .op = source,
                     .integer = n_bytes, .pointer = data };
  Collective(&broadcast, args);
}

uint64_t
Loom_Reduce_Integer(uint64_t value, loom_op_t op)
{
  if (op < LOOM_OP_ADD || op > LOOM_OP_MAX)
    loom_abort("invalid op %d in %s", op, __func__);
  scratch_t data = { .call = loom_REDUCE_INTEGER, .op = op, .integer = value };
  context_t* my = Collective(&reduce_integer, data);
  family_t* family = (family_t*) my->warp;
  return family->answer->_.integer;
}

uint64_t
Loom_Scan_Integer(uint64_t value, loom_op_t op)
{
  if (op < LOOM_OP_ADD || op > LOOM_OP_MAX)
    loom_abort("invalid op %d in %s", op, __func__);
  scratch_t data = { .call = loom_SCAN_INTEGER, .op = op, .integer = value };
  context_t* my = Collective(&reduce_integer, data);
  family_t* family = (family_t*) my->warp;
  return family->scratch[my->thread_id]._.integer;
}

double
Loom_Reduce_Floating(double value, loom_op_t op)
{
  if (op != LOOM_OP_ADD && op != LOOM_OP_MIN && op != LOOM_OP_MAX)
    loom_abort("invalid op %d in %s", op, __func__);
  scratch_t data = { .call = loom_REDUCE_FLOATING, .op = op, .floating = value };
  context_t* my = Collective(&reduce_floating, data);
  family_t* family = (family_t*) my->warp;
  return family->answer->_.floating;
}

double
Loom_Scan_Floating(double value, loom_op_t op)
{
  if (op != LOOM_OP_ADD && op != LOOM_OP_MIN && op != LOOM_OP_MAX)
    loom_abort("invalid op %d in %s", op, __func__);
  scratch_t data = { .call = loom_SCAN_FLOATING, .op = op, .floating = value };
  context_t* my = Collective(&reduce_floating, data);
  family_t* family = (family_t*) my->warp;
  return family->scratch[my->thread_id]._.floating;
}

bool
Loom_Begin_Serial(void)
{
  scratch_t data = { .call = loom_BEGIN_SERIAL };
  context_t* my = Collective(&make_serial, data);
  family_t* family = (family_t*) my->warp;
  warp_t* subwarp = family->answer->_.pointer;

  context_t* new_me =
    loom_new_context(my->thread_id, my->global_id, subwarp, my->parentq);
  new_me->restore = my;
  subwarp->methods->init(new_me, subwarp);
  pthread_setspecific(loom_key, new_me);

  if (my->thread_id == 0) {
    serial_organize(subwarp);
    return true;
  }
  else {
    subwarp->methods->work(new_me);
    subwarp->methods->dispose(new_me);
    pthread_setspecific(loom_key, my);
    Loom_Barrier();
    return false;
  }
}

void
loom_end_serial(void)
{
  context_t* my = pthread_getspecific(loom_key);
  warp_t* warp = my->warp;
  if (warp->type != LOOM_SERIAL_WARP)
    loom_abort("loom_end_serial called by a non-serial task");
  if (my->restore == NULL)
    loom_abort("loom_end_serial called without a matching Loom_Begin_Serial");

  warp->methods->close(my);  // may change my->warp
  pthread_setspecific(loom_key, my->restore);
  warp = my->warp;
  warp->methods->dispose(my);
  Loom_Barrier();
  warp->methods->free(warp);
}
