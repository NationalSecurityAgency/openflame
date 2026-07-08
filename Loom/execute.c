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
#include "parallel.h"
#include "private.h"
#include "queue/fifo.h"
#include "queue/deque.h"


/*** Task and Result Queues ***/

// The combined set of subtasks is stored as an array of counted_tasks.
// That array is read-only when shared so it need not be padded.
struct counted_task {
  uint64_t prior;  // # of teams needed for tasks before this one
  task_t* task;
};

// Subtasks can put their results in thread-local queues (single producer,
// no concurrent consumer), implemented as a self-expanding array.
typedef struct local_queue {
  resultq_t rq;
  fifo_t* fifo;
} local_queue_t;

// Threads in a parallel warp get results from a common queue (no producers,
// multiple consumers), implemented as a flat array with an atomic index.
typedef struct common_queue {
  struct common_stuff {
    resultq_t rq;
    size_t capacity;
    size_t limit;
    void** data;
  } _;
  char pad1[L1D_LINESIZE - sizeof(struct common_stuff)];
  _Atomic size_t next;
  char pad2[L1D_LINESIZE - sizeof(_Atomic size_t)];
} common_queue_t;

static void
localq_enqueue(resultq_t* self, void* item)
{
  local_queue_t* local = (local_queue_t*) self;
  if (local->fifo == NULL)
    local->fifo = fifo_new(8);
  fifo_push(local->fifo, item);
}

static void
localq_free(resultq_t* self)
{
  local_queue_t* local = (local_queue_t*) self;
  fifo_free(local->fifo);
  loom_free(local);
}

static const rq_class_t localq_methods = {
  .enqueue = &localq_enqueue,
  .free = &localq_free,
};

static void*
commonq_dequeue(resultq_t* self)
{
  common_queue_t* common = (common_queue_t*) self;
  size_t next = atomic_fetch_add_explicit(&common->next, 1, memory_order_relaxed);
  return (next < common->_.limit) ? common->_.data[next] : NULL;
}

static void
commonq_free(resultq_t* self)
{
  common_queue_t* common = (common_queue_t*) self;
  loom_free(common->_.data);
  loom_free(common);
}

static const rq_class_t commonq_methods = {
  .dequeue = &commonq_dequeue,
  .free = &commonq_free,
};

static common_queue_t*
commonq_new(void)
{
  common_queue_t* q = loom_aligned_alloc(sizeof *q);
  q->_ = (struct common_stuff) { .rq = { &commonq_methods } };
  atomic_store_explicit(&q->next, 0, memory_order_relaxed);
  return q;
}

static void**
commonq_expand(common_queue_t* q, size_t extra)
{
  size_t next = atomic_load_explicit(&q->next, memory_order_relaxed);
  // careful: pulling from an empty queue causes next to exceed limit
  size_t old = (next <= q->_.limit) ? q->_.limit - next : 0;
  if (old > 0)
    memmove(q->_.data, q->_.data + next, old * sizeof(void*));
  size_t limit = old + extra;
  if (limit > q->_.capacity && limit > 0) {
    q->_.data = loom_realloc(q->_.data, limit * sizeof(void*));
    q->_.capacity = limit;
  }
  q->_.limit = limit;
  void** head = q->_.data + old;
  atomic_store_explicit(&q->next, 0, memory_order_relaxed);
  return head;
}


/*** Collective Actions ***/

static void
organize_split(void* arg)
{
  check_agreement(arg);

  family_t* family = arg;
  const int n = family->warp.size;
  struct { int color; int count; uint64_t options; } multiset[n];
  int n_warps = 0;
  int n_sleep = 0;
  bool do_depth = false;
  bool mismatch = false;

  // Sort by color
  for (int i = 0; i < n; i++) {
    scratch_t* scratch = &family->scratch[i]._;
    uint64_t options = scratch->integer;
    int color = scratch->op;
    do_depth |= (OPT_TO_DEPTH(options) > 0);
    n_sleep += (color < 0);
    if (color < 0)
      continue;

    int j = n_warps - 1;
    int id = 0;
    while (j >= 0 && multiset[j].color != color)
      j--;
    if (j >= 0) {
      id = multiset[j].count++;
      mismatch |= (options != multiset[j].options);
    }
    else {
      j = n_warps++;
      multiset[j].color = color;
      multiset[j].count = 1;
      multiset[j].options = options;
    }
    scratch->op = j;
    scratch->integer = id;
  }

  if (n_warps == 0)
    loom_abort("Loom_Split called with all colors invalid");
  if (mismatch)
    loom_warn(loom_warn_DISAGREE);

  // Check whether depth request is valid
  int depth = 0;
  const int ask_depth = OPT_TO_DEPTH(multiset[0].options);
  const int warp_depth = family->warp.depth;
  if (do_depth && (n_sleep > 0 || n_warps > 1))
    loom_warn(loom_warn_BADSPLIT);
  else if (ask_depth > 0) {
    if (ask_depth == abs(warp_depth))
      depth = 0;
    else if (warp_depth < 0)
      loom_warn(loom_warn_NODEPTH);
    else if (ask_depth > warp_depth)
      loom_warn(loom_warn_BIGDEPTH);
    else
      depth = ask_depth;
  }

  // Build a dormitory if necessary
  if (depth > 0)
    n_sleep = family->warp.size - depth * family->warp.width;
  if (n_sleep > 0)
    family->split_dorm = dorm_new(n_sleep);

  // Mark sets that aren't compatible with cores
  for (int j = 0; j < n_warps; j++)
    multiset[j].options = 0;
  if (warp_depth > 1)
    for (int i = 0; i < n; ) {
      int j = family->scratch[i++]._.op;
      for (int h = 1; h < warp_depth; h++) {
        int k = family->scratch[i++]._.op;
        if (k != j) {
          if (j >= 0)
            multiset[j].options = 1;
          j = -1;
          if (k >= 0)
            multiset[k].options = 1;
        }
      }
    }

  // Tell each thread its new warp size and warp id
  for (int i = 0; i < n; i++) {
    scratch_t* scratch = &family->scratch[i]._;
    int warp_id = scratch->op;
    if (warp_id < 0)
      continue;
    uint64_t warp_size = multiset[warp_id].count;
    uint64_t no_depth = multiset[warp_id].options;
    scratch->integer |= (warp_size << 16) | (no_depth << 32);
  }

  family->answer->_.op = n_warps;
  family->answer->_.call = depth;
}

// Put the total number of tasks in answer->_.integer.  Create the merged
// task queue (family->taskq) only if it's nonempty; otherwise leave it NULL.
static void
merge_task_queues(void* arg)
{
  check_agreement(arg);
  family_t* family = arg;
  size_t n_total = reduce_integer_scan_op(family, false, LOOM_OP_ADD);
  family->answer->_.integer = n_total;
  if (n_total == 0)
    return;

  assert(family->taskq == NULL);
  counted_task_t* array = loom_malloc((n_total + 1) * sizeof(counted_task_t));
  family->taskq = array;

  const int n = family->warp.size;
  size_t j = 0, prior = 0;
  for (int i = 0; i < n; i++) {
    fifo_t* fifo = family->scratch[i]._.pointer;
    task_t* task;
    while ((task = fifo_pop(fifo)) != NULL) {
      family->taskq[j++] = (counted_task_t) { prior, task };
      prior += task_get_teams(task);
    }
  }

  assert(j == n_total);
  family->taskq[j] = (counted_task_t) { prior, NULL };  // sentinel
  atomic_store_explicit(family->children, 0, memory_order_relaxed);
  atomic_store_explicit(family->jobs, 0, memory_order_relaxed);
}

static void
tally_pool_queues(void* arg)
{
  family_t* family = arg;
  size_t n_total = reduce_integer_scan_op(family, false, LOOM_OP_ADD);
  family->answer->_.integer = n_total;

  warp_t* subwarp = NULL;
  if (n_total > 0) {
    subwarp = warp_new_tangled(&family->warp, family->warp.size, 0);
    tangled_inherit(subwarp, n_total);
  }
  family->answer->_.pointer = subwarp;
}

static void
merge_result_queues(void* arg)
{
  family_t* family = arg;
  size_t n_total = reduce_integer_scan_op(family, false, LOOM_OP_ADD);
  if (n_total == 0)
    return;

  // Build a new result queue if necessary
  common_queue_t* common = (common_queue_t*) family->resultq;
  if (common == NULL) {
    common = commonq_new();
    family->resultq = &common->_.rq;
  }

  // Append fifo contents to the common result queue (which may be nonempty)
  void** head = commonq_expand(common, n_total);
  size_t count = 0;
  const int n = family->warp.size;
  for (int i = 0; i < n; i++) {
    fifo_t* fifo = family->scratch[i]._.pointer;
    void* item;
    while ((item = fifo_pop(fifo)) != NULL) {
      *(head++) = item;
      count++;
    }
  }
  assert(count == n_total);
}


/*** Execution Functions ***/

static void
lead_team(context_t* my, resultq_t* rq, team_t* team, int my_team,
          size_t n_tasks, counted_task_t array[n_tasks])
{
  family_t* family = (family_t*) my->warp;
  // Team chiefs pull tasks off the queue
  for (size_t i = 0; i < n_tasks; i++) {
    uint64_t ticket = atomic_fetch_add_explicit(family->jobs, 1, memory_order_relaxed);
    // We could get fancy here with binary search, but we continue to focus on
    // the case of relatively few subtasks.
    while (i < n_tasks && ticket >= array[i + 1].prior)
      i++;
    if (i >= n_tasks)
      break;

    task_t* task = array[i].task;
    int team_id = ticket - array[i].prior;
    team_execute(my, rq, my_team, task, team_id, team);
  }

  team_launch(team, NULL, 0);
}

static void
join_team(context_t* my, resultq_t* rq, team_t* team, role_t role)
{
  int my_team = role.team_id;
  for (uint64_t count = 1; true; count++) {
    team_await(team, count);
    task_t* task = team->_.task;
    if (task == NULL)
      break;
    int team_id = team->_.team_id;
    worker_execute(my, rq, my_team, task, team_id, role.worker_id);
  }
}

static void
execute_tangle(context_t* my, warp_t* subwarp, resultq_t* rq)
{
  context_t* sub = loom_new_context(my->thread_id, my->global_id, subwarp, rq);
  subwarp->methods->init(sub, subwarp);
  pthread_setspecific(loom_key, sub);

  if (fifo_length(my->poolq) > 0) {
    xtask_t* xtask;
    while ((xtask = fifo_pop(my->poolq)) != NULL)
      deque_push(sub->poolq, xtask);
    // Don't contend for the common counter until our own deque is exhausted.
    while ((xtask = deque_pop(sub->poolq)) != NULL)
      entangle_task(sub, xtask);
  }

  KEEP_BUSY_WHILE(atomic_load_explicit(sub->children, memory_order_acquire) > 0,
                  subwarp->methods->assist(sub));

  pthread_setspecific(loom_key, my);
  subwarp->methods->dispose(sub);
}

static void
Loom_Execute_Internal(context_t* my, int call)
{
  family_t* family = (family_t*) my->warp;
  const int team_size = family->warp.team_size;
  const int n_teams = family->warp.size / team_size;
  const int id = my->thread_id;
  if (id == 0)
    warp_make_teams(&family->warp);

  // Step 0: Prepare a temporary result queue to which subtasks will post.
  // Each thread actually has a separate queue; the subtasks don't care.
  local_queue_t _local = { .rq = { &localq_methods }, .fifo = NULL };
  resultq_t* rq = &_local.rq;

  // Step 1: Merge all the local task queues into a common queue.
  // This code is optimized for the case of relatively few subtasks.
  size_t n_subtasks = fifo_length(my->taskq);
  scratch_t data = { .call = call, .integer = n_subtasks, .pointer = my->taskq };
  Collective(&merge_task_queues, data);
  size_t n_tasks = family->answer->_.integer;

  if (n_tasks > 0) {
    // Step 2: Organize threads if necessary, and then execute the tasks.
    // Teams are defined in a straightforward way that promotes affinity
    // between teams and hardware units, especially when the team size
    // divides the warp size.  When it does not, the definition
    // prioritizes affinity with small units like cores.
    counted_task_t* array = family->taskq;
    if (team_size == 1)
      lead_team(my, rq, NULL, id, n_tasks, array);
    else if (id < n_teams * team_size) {
      role_t role = { .team_id = id / team_size, .worker_id = id % team_size };
      team_t* team = &family->warp.teams[role.team_id];
      if (role.worker_id == 0)
        lead_team(my, rq, team, role.team_id, n_tasks, array);
      else
        join_team(my, rq, team, role);
    }
  }

  // Step 3: Handle any tasks enqueued by loom_ravel().
  n_subtasks = fifo_length(my->poolq);
  data = (scratch_t) { .integer = n_subtasks };
  Collective(&tally_pool_queues, data);
  size_t n_xtasks = family->answer->_.integer;
  warp_t* subwarp = family->answer->_.pointer;
  if (n_xtasks > 0)
    execute_tangle(my, subwarp, rq);

  if (n_tasks + n_xtasks > 0) {
    // Step 4: Merge the result queues into a common queue.
    size_t n_results = fifo_length(_local.fifo);
    data = (scratch_t) { .integer = n_results, .pointer = _local.fifo };
    Collective(&merge_result_queues, data);
    my->resultq = family->resultq;
    fifo_free(_local.fifo);
  }

  // Step 5: Clean up, now that all threads have passed through a barrier.
  if (id == 0) {
    if (subwarp != NULL)
      subwarp->methods->free(subwarp);
    loom_free(family->taskq);
    family->taskq = NULL;
    warp_free_teams(&family->warp);
  }
}

static pattern_t
split_pattern(family_t* family, int warp_size, int new_depth,
              bool preserve_depth, int team_size)
{
  if (team_size > warp_size)
    loom_warn(loom_warn_BIGTEAM);
  team_size = MIN(team_size, warp_size);
  team_size = MAX(team_size, 1);
  int depth, width;
  if (new_depth > 0)
    depth = new_depth, width = family->warp.width;
  else if (preserve_depth)
    depth = family->warp.depth, width = warp_size / depth;
  else
    depth = -abs(family->warp.depth), width = warp_size;
  return (pattern_t) { .depth = depth, .width = width, .team_size = team_size };
}

static void
parallel_rejoin(context_t* my, family_t* family, local_queue_t* local)
{
  fifo_t* fifo = (local != NULL) ? local->fifo : NULL;
  family->scratch[my->thread_id]._ =
    (scratch_t) { .integer = fifo_length(fifo), .pointer = fifo };
  barrier_await(family->barrier, my->thread_id, &merge_result_queues, family);
  my->resultq = family->resultq;
  if (local != NULL)
    localq_free(&local->rq);
}


/*** Public Functions ***/

int
Loom_Split(int color, uint64_t options)
{
  // First drain the task queues
  context_t* my = parallel_context();
  Loom_Execute_Internal(my, loom_SPLIT);

  family_t* family = (family_t*) my->warp;
  atomic_store_explicit(&family->scratch[my->thread_id].atom, NULL,
                        memory_order_relaxed);
  scratch_t data = { .call = loom_SPLIT, .op = color, .integer = options };
  Collective(&organize_split, data);
  // now answer->_.op is the number of new warps

  // Handle explicit sleep requests
  if (color < 0) {
    dorm_sleep(family->split_dorm);
    parallel_rejoin(my, family, NULL);
    return -1;
  }

  scratch_t* config = &family->scratch[my->thread_id]._;
  int warp_id = config->op;
  int thread_id = config->integer & 0xFFFF;
  int warp_size = (config->integer >> 16) & 0xFFFF;
  bool no_depth = config->integer >> 32;

  // Handle reduction of depth
  int new_depth = family->answer->_.call;
  if (new_depth > 0) {
    warp_size = family->warp.width * new_depth;
    int depth = family->warp.depth;
    int hyper_id = my->thread_id % depth;
    if (hyper_id < new_depth)
      thread_id = (my->thread_id / depth) * new_depth + hyper_id;
    else {
      dorm_sleep(family->split_dorm);
      parallel_rejoin(my, family, NULL);
      return -1;
    }
  }

  // *meet was initialized to NULL above
  void* _Atomic * meet = &family->scratch[warp_id].atom;
  warp_t* subwarp;
  if (thread_id == 0) {
    bool preserve_depth = (new_depth == 0) && !no_depth;
    pattern_t pattern = split_pattern(family, warp_size, new_depth,
                                      preserve_depth, OPT_TO_TEAM(options));
    subwarp = parallel_warp_raw(warp_size, pattern);
    subwarp->warp_id = warp_id;
    atomic_store_explicit(meet, (void*) subwarp, memory_order_release);
  }
  local_queue_t* local = loom_malloc(sizeof(*local));
  *local = (local_queue_t) { .rq = { &localq_methods }, .fifo = NULL };
  context_t* new_me = loom_new_context(thread_id, my->global_id, NULL, &local->rq);
  if (thread_id != 0)
    BUSY_WAIT_UNTIL((subwarp = atomic_load_explicit(meet, memory_order_acquire)) != NULL);

  new_me->restore = my;
  new_me->warp = subwarp;
  subwarp->methods->init(new_me, subwarp);
  pthread_setspecific(loom_key, new_me);
  return thread_id;
}

void
Loom_Join(void)
{
  context_t* my = parallel_context();
  if (my->restore == NULL)
    loom_abort("Loom_Join called without corresponding Loom_Split");
  family_t* family = (family_t*) my->warp;

  // Wait for siblings to arrive, to check for non-collective usage.
  // Also check whether there are any subtasks to execute.
  scratch_t data = { .call = loom_JOIN, .integer = fifo_length(my->taskq) };
  Collective(&count_subtasks, data);
  if (family->answer->_.integer > 0)
    Loom_Execute_Internal(my, loom_EXECUTE);

  // Everyone needs to wait on the parent barrier; also merge result queues
  const warp_class_t* methods = family->warp.methods;
  context_t* restore = my->restore;
  family_t* rejoin = (family_t*) restore->warp;
  // appoint one non-sleeping thread to manage the dormitory (if any)
  sleep_t* dorm = (family->warp.warp_id == 0 && my->thread_id == 0)
    ? rejoin->split_dorm : NULL;
  if (dorm != NULL)
    dorm_awaken(dorm);
  parallel_rejoin(restore, rejoin, (local_queue_t*) my->parentq);
  if (dorm != NULL) {
    dorm_free(dorm);
    rejoin->split_dorm = NULL;
  }

  // now we can destroy the current warp and context
  if (my->thread_id == 0)
    methods->free(&family->warp);
  methods->dispose(my);

  pthread_setspecific(loom_key, restore);
}

void
Loom_Execute(void)
{
  context_t* my = parallel_context();
  Loom_Execute_Internal(my, loom_EXECUTE);
}
