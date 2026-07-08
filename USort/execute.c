// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Includes functions for execution of plans, both for single
// sorts and for collections of subsorts.


#include <assert.h>
#include <string.h>
#include "private.h"

enum { replan_timer = 0, reexecute_timer, n_fixed_timers };


#if ENABLE_PROFILING

# define ACTIMER_MODULE_NAME usort_execute
# include "actimer.h"

static void
Start_Timers(int number, const char* name)
{
  actimer_start_named(number, 1, name);
}
LOOMIFY_PARALLEL(static, Start_Timers,
                 int, number, const char*, name)

static void
start_timers(usort_plan_t* plan, int number, const char* name)
{
  if (plan->name == NULL)
    return;
  else if (plan->task->n_threads == 1)
    actimer_start_named(number, 1, name);
  else {
    loom_enqueue_parallel(loom_warp_size(), LOOM_TASK(Start_Timers, number, name));
    loom_wait();
  }
}

static void
Stop_Timers(int number, int64_t n_items)
{
  actimer_stop(number, 1, n_items);
}
LOOMIFY_PARALLEL(static, Stop_Timers,
                 int, number, int64_t, n_items)

static void
stop_timers(usort_plan_t* plan, int number, int64_t n_items)
{
  if (plan->name == NULL)
    return;
  else if (plan->task->n_threads == 1)
    actimer_stop(number, 1, n_items);
  else {
    loom_enqueue_parallel(loom_warp_size(),
                          LOOM_TASK(Stop_Timers, number, n_items));
    loom_wait();
  }
}

static inline void
start_plan_timers(usort_plan_t* plan)
{
  start_timers(plan, plan->number + n_fixed_timers, plan->name);
}

static inline void
stop_plan_timers(usort_plan_t* plan, int64_t n_items)
{
  stop_timers(plan, plan->number + n_fixed_timers, n_items);
}

#else

static void start_timers(usort_plan_t* plan, int number, const char* name) { }
static void stop_timers(usort_plan_t* plan, int number, int64_t n_items) { }
static void start_plan_timers(usort_plan_t* plan) { }
static void stop_plan_timers(usort_plan_t* plan, int64_t n_items) { }

#endif


typedef struct usort_args {
  usort_plan_t* plan;
  int64_t n;
  void* source;
  void* target;
  void* work;
  const uint64_t* counts;
  uint64_t* thumb;
  int64_t* result;   // place to put the result
} usort_args_t;

static void*
execute_blob_ownscratch(void* blob)
{
  usort_args_t* args = blob;
  // Set up the local scratch space.  The caller can arrange any desired
  // alignment by aligning work and rounding up plan->task->s_scratch.
  size_t s_work = scratch_size_max(args->plan->task);
  void* work = (char*)args->work + loom_warp_id() * s_work;
  *(args->result) = usort_execute(args->plan, args->n, args->source, args->target, work,
                                  args->counts, args->thumb);
  return NULL;
}

static void*
execute_blob(void* blob)
{
  usort_args_t* args = blob;
  *(args->result) = usort_execute(args->plan, args->n, args->source, args->target, args->work,
                                  args->counts, args->thumb);
  return NULL;
}

static void
usort_enqueue(usort_plan_t* plan, bool by_thread,
              int64_t n, void* source, void* target, void* work,
              const uint64_t* counts, uint64_t* thumb, int64_t* p_result)
{
  assert(plan->task->n_threads == 1);
  usort_args_t* args = malloc(sizeof(usort_args_t));
  *args = (usort_args_t) { plan, n, source, target, work, counts, thumb, p_result };
  loom_enqueue_serial(1, (by_thread ? &execute_blob_ownscratch : &execute_blob),
                      args, LOOM_FREE);
}

PRIVATE int64_t
usort_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
              const uint64_t* counts, uint64_t* thumb)
{
  // Dispose of the easy case (no plan required)
  if (n == 0) {
    int n_thumb = plan->task->n_thumb;
    if (n_thumb > 0 && thumb != NULL)
      for (int64_t i = 1; i < INT64_C(1) << n_thumb; i++)
        thumb[i] = thumb[0];
    return 0;
  }

  // Execute the plan if possible
  int n_threads = plan->task->n_threads;
  int n_warp = (n_threads == 1) ? 1 : loom_warp_size();
  uint64_t flags = plan->task->flags;
  int64_t rv = 0;

  if (n <= plan->task->n_items && n_threads <= n_warp) {
    bool tracing = plan->depth < plan->sorter->trace;
    if (tracing) {
      if (plan->depth > 0)
        printf("%*s", plan->depth, " ");
      printf("sorting %" PRId64 " items from %p to %p (with %p) using %s\n",
             n, source, target, work, plan->tactic->name);
    }

    start_plan_timers(plan);
    if (n_threads == 1 || n_warp == n_threads)
      rv = (*plan->tactic->execute)(plan, n, source, target, work, counts, thumb);
    else {
      // Having too many threads could cause a problem with contention
      // for scratch space.  To solve it, we must pass to a subwarp.
      usort_args_t args = { plan, n, source, target, work, counts, thumb, &rv };
      loom_enqueue_serial(n_threads, &execute_blob, &args, 0);
      loom_wait();
    }
    stop_plan_timers(plan, n / n_threads);
    if (tracing && rv >= 0 && rv < n) {
      if (plan->depth > 0)
        printf("%*s", plan->depth, " ");
      printf("got back %" PRId64 " items\n", rv);
    }

    if (rv != RETRY_NONUNIFORM)
      return rv;
    flags &= ~USORT_UNIFORM;
  }

  // Replan and reexecute
  start_timers(plan, replan_timer, "replanning");
  if (plan->sorter->options & USORT_VERBOSE)
    printf("Replanning: n=%ld (%ld,%ld); threads=%d (%d); rv=%ld\n",
           n, plan->task->x_items, plan->task->n_items, n_threads, n_warp, rv);
  usort_task_t* task = task_copy(plan->task);
  task->flags = flags | USORT_FASTADVICE;
  task->n_items = n;
  task->x_items = n;
  task->n_threads = n_warp;
  usort_plan_t* newplan;
  rv = plan_create_standard(plan->sorter, task, &newplan, plan->depth, 0);
  stop_timers(plan, replan_timer, 1);
  if (rv < 0)
    return rv;

  start_timers(plan, reexecute_timer, "reexecuting");
  rv = usort_execute(newplan, n, source, target, work, counts, thumb);
  plan_destroy(newplan);
  stop_timers(plan, reexecute_timer, n);
  return rv;
}


/*** PERFORMING MULTIPLE SUBSORTS SEQUENTIALLY ***/

// A convenient structure for recording subarrays of counts and indices
typedef struct usort_frame {
  uint64_t l_subthumb;        // length of subthumb[] array
  const uint64_t* subcounts;  // count subarray
  uint64_t* subthumb;         // thumb index subarray
} usort_frame_t;

// Locate the appropriate subarrays (put NULL if not applicable)
static inline usort_frame_t
usort_get_frame(const usort_task_t* task,
                const uint64_t counts[],   // full count array
                uint64_t thumb[],          // full thumb array,
                int64_t span,              // #bits partitioned on
                int64_t index,             // which subarrays we want
                int64_t flip)              // are we reversing?
{
  usort_frame_t frame;

  int64_t n_subcounts = task->n_counted - span;
  frame.subcounts = (n_subcounts > 0) ? counts + ((index ^ flip) << n_subcounts) : NULL;

  int64_t n_subthumb = (thumb == NULL) ? -1 : task->n_thumb - span;
  frame.l_subthumb = (n_subthumb >= 0) ? UINT64_C(1) << n_subthumb : UINT64_C(0);
  frame.subthumb = (n_subthumb >= 0) ? thumb + (index << n_subthumb) : NULL;

  return frame;
}

PRIVATE int64_t
sequential_subsorts(usort_plan_t* plan,
                    int64_t span, const uint64_t lengths[],
                    void* source, void* target, void* work,
                    const uint64_t counts[], uint64_t thumb[])
{
  const usort_task_t* subtask = plan->subplans[0]->task;
  size_t s_item = subtask->s_item;
  size_t s_output = subtask->s_output;
  int64_t radix = INT64_C(1) << span;
  int64_t rv[radix];
  int64_t flip = (plan->task->flags & USORT_REVERSE) ? radix-1 : INT64_C(0);
  int64_t n_input = 0;
  int64_t n_output = 0;
  bool multiplan = (subtask->flags & USORT_OVERLAP) && plan->subplans[1]
    && (plan->subplans[1]->task->flags & USORT_DISJOINT);

  uint64_t basis = (thumb == NULL) ? 0 : thumb[0];
  for (int64_t i = 0; i < radix; i++) {
    usort_frame_t frame = usort_get_frame(plan->task, counts, thumb, span, i, flip);
    if (frame.subthumb)
      frame.subthumb[0] = basis + n_output;
    void* subsource = (char*)source + n_input * s_item;
    void* subtarget = (char*)target + n_output * s_output;
    int64_t length = lengths[i ^ flip];
    // Make sure there is ample space before starting the disjoint subsorts
    bool which = multiplan && !usort_overlap(length * s_item, subsource,
                                             length * s_item, subtarget);
    rv[i] = usort_execute(plan->subplans[which], length, subsource, subtarget, work,
                          frame.subcounts, frame.subthumb);
    if (rv[i] < 0)
      return rv[i];
    n_input += length;
    n_output += rv[i];
  }

  int n_thumb = plan->task->n_thumb;
  if (n_thumb > 0 && n_thumb < span)
    counts_to_thumb(span, (uint64_t*)rv, false, n_thumb, thumb);

  return n_output;
}

PRIVATE int64_t
sequential_splitsorts(usort_plan_t* plan, int64_t power,
                      const bool special[], const uint64_t lengths[],
                      void* source, void* target, void* work)
{
  const usort_task_t* task = plan->task;
  size_t s_item = task->s_item;
  int64_t parts = INT64_C(1) << power;
  int64_t flip = (task->flags & USORT_REVERSE) ? parts-1 : INT64_C(0);
  int64_t n_items = 0;

  for (int64_t i = 0; i < parts; i++) {
    void* subsource = (char*)source + n_items * s_item;
    void* subtarget = (char*)target + n_items * s_item;
    int64_t length = lengths[i ^ flip];
    bool which = special[i^ flip];
    usort_plan_t* subplan = plan->subplans[1+which];
    if (subplan != NULL) {
      int64_t rv = usort_execute(subplan, length, subsource, subtarget, work, NULL, NULL);
      if (rv < 0)
        return rv;
    }
    n_items += length;
  }
  return n_items;
}


/*** PERFORMING MULTIPLE SUBSORTS CONCURRENTLY ***/

static int64_t
replan_overflow(usort_plan_t* plan, usort_plan_t* subplan,
                uint64_t n_overflow, size_t s_scratch, usort_plan_t** newplan)
{
  if (plan->sorter->options & USORT_VERBOSE)
    printf("Replanning due to overflow! (%ld > %ld)\n", n_overflow, subplan->task->n_items);
  start_timers(plan, replan_timer, "replanning");
  usort_task_t* newtask = task_copy(subplan->task);
  newtask->flags |= USORT_FASTADVICE;
  newtask->n_items = n_overflow;
  newtask->x_items = n_overflow;
  newtask->n_threads = plan->task->n_threads;
  newtask->s_scratch = s_scratch;

  // Replan, falling back to single-threaded operation if necessary
  int64_t error = plan_create_standard(plan->sorter, newtask, newplan,
                                       subplan->depth, 0);
  if (error == USORT_UNSUPPORTED || error == USORT_UNIMPLEMENTED || error == USORT_CANNOTFIT) {
    newtask->n_threads = 1;
    error = plan_create_standard(plan->sorter, newtask, newplan,
                                 subplan->depth, 0);
  }
  stop_timers(plan, replan_timer, 1);
  return error;
}

// A helper function for dealing with culled subarrays
static void*
install_subarray(usort_plan_t* packplan, int64_t n, void* source, void* target,
                 int64_t offset, int64_t l_thumb, uint64_t thumb[])
{
  // No workspace, no counts, no thumb index.
  usort_execute(packplan, n, source, target, NULL, NULL, NULL);
  if (offset != 0 && thumb != NULL)
    for (int64_t i = 0; i < l_thumb; i++)
      thumb[i] += offset;
  return NULL;
}
LOOMIFY_SERIAL(static, install_subarray,
               usort_plan_t*, packplan, int64_t, n, void*, source, void*, target,
               int64_t, offset, int64_t, l_thumb, uint64_t*, thumb)

PRIVATE int64_t
concurrent_subsorts(usort_plan_t* plan, usort_plan_t* subplan,
                    int64_t span, const uint64_t lengths[],
                    bool by_thread, size_t s_work,
                    void* source, void* target, void* work,
                    const uint64_t counts[], uint64_t thumb[],
                    usort_plan_t* packplan, void* final)
{
  const usort_task_t* task = plan->task;
  const usort_task_t* subtask = subplan->task;
  bool cull = (subtask->flags & USORT_KILLUNIQUES);
  int64_t radix = INT64_C(1) << span;
  int64_t flip = (task->flags & USORT_REVERSE) ? radix-1 : INT64_C(0);
  int64_t rv[radix];
  size_t s_item = subtask->s_item;
  size_t s_output = subtask->s_output;
  size_t n_overflow = 0;

  // Sort the subarrays.  If scratch space is doled out by subproblem, the
  // usual fallback mechanism should suffice for overly large subproblems.
  uint64_t basis = (thumb == NULL) ? 0 : thumb[0];
  int64_t length, n_items = 0;
  for (int64_t i = 0; i < radix; i++, n_items += length) {
    length = lengths[i ^ flip];
    if (!by_thread || length <= subtask->n_items) {
      usort_frame_t frame = usort_get_frame(task, counts, thumb, span, i, flip);
      if (frame.subthumb)
        frame.subthumb[0] = basis + (cull ? 0 : n_items);
      void* subwork = by_thread ? (char*)work :
        (char*)work + i * subtask->s_scratch + n_items * subtask->s_extra;
      usort_enqueue(subplan, by_thread, length,
                    (char*)source + s_item * n_items,
                    (char*)target + s_output * n_items,
                    subwork, frame.subcounts, frame.subthumb, &rv[i]);
    }
    else
      n_overflow = MAX(n_overflow, length);
  }
  loom_wait();

  // Deal sequentially with any subsorts that are too large for the
  // per-thread scratch space.
  if (n_overflow > 0) {
    usort_plan_t* newplan;
    int64_t error = replan_overflow(plan, subplan, n_overflow, s_work, &newplan);
    if (error < 0)
      return error;
    start_timers(plan, reexecute_timer, "reexecuting");
    n_items = 0;
    size_t n_redone = 0;
    for (int64_t i = 0; i < radix; i++, n_items += length)
      if ((length = lengths[i ^ flip]) > subtask->n_items) {
        usort_frame_t frame = usort_get_frame(task, counts, thumb, span, i, flip);
        if (frame.subthumb)
          frame.subthumb[0] = basis + (cull ? 0 : n_items);
        rv[i] = usort_execute(newplan, length,
                              (char*)source + s_item * n_items,
                              (char*)target + s_output * n_items,
                              work, frame.subcounts, frame.subthumb);
        n_redone += length;
      }
    plan_destroy(newplan);
    stop_timers(plan, reexecute_timer, n_redone);
  }

  // Check all the return values.  Currently we just return the first
  // error, but if desired we could combine them in a fancier way.
  for (int64_t i = 0; i < radix; i++)
    if (rv[i] < 0)
      return rv[i];

  // If necessary, pack the results in parallel and update the thumb index.
  if (packplan != NULL) {
    n_items = 0;
    int64_t n_output = 0;
    size_t s_final = task->s_output;
    for (int64_t i = 0; i < radix; i++) {
      usort_frame_t frame = usort_get_frame(task, NULL, thumb, span, i, flip);
      char* subtarget = (char*)target + s_output * n_items;
      char* subfinal = (char*)final + s_final * n_output;
      loom_enqueue_serial(1,
                          LOOM_TASK(install_subarray,
                                    packplan, rv[i], subtarget, subfinal,
                                    (cull ? n_output : 0), frame.l_subthumb, frame.subthumb));
      n_items += lengths[i ^ flip];
      n_output += rv[i];
    }
    loom_wait();
    n_items = n_output;
  }

  // Build the thumb index if it was too small to be filled already
  int n_thumb = task->n_thumb;
  if (thumb != NULL && n_thumb > 0 && n_thumb < span)
    counts_to_thumb(span, (uint64_t*)rv, false, n_thumb, thumb);

  return n_items;
}

PRIVATE int64_t
concurrent_splitsorts(usort_plan_t* plan, int64_t power,
                      const bool special[], const uint64_t lengths[],
                      bool by_thread, size_t s_work,
                      void* source, void* target, void* work)
{
  const usort_task_t* task = plan->task;
  int64_t parts = INT64_C(1) << power;
  int64_t flip = (task->flags & USORT_REVERSE) ? parts-1 : INT64_C(0);
  int64_t rv[parts];
  size_t s_item = task->s_item;
  size_t n_overflow[2] = { 0, 0 };

  usort_plan_t* subplan;
  int64_t length, n_items = 0;
  for (int64_t i = 0; i < parts; i++, n_items += length) {
    length = lengths[i ^ flip];
    bool which = special[i ^ flip];
    subplan = plan->subplans[1+which];
    if (subplan == NULL) {
      rv[i] = 0;
      continue;
    }
    if (!by_thread || length <= subplan->task->n_items) {
      void* subwork = by_thread ? (char*)work :
        (char*)work + i * subplan->task->s_scratch + n_items * subplan->task->s_extra;
      usort_enqueue(subplan, by_thread, length,
                    (char*)source + s_item * n_items,
                    (char*)target + s_item * n_items,
                    subwork, NULL, NULL, &rv[i]);
    }
    else
      n_overflow[which] = MAX(n_overflow[which], length);
  }
  loom_wait();

  // Deal sequentially with any subsorts that are too large for the
  // per-thread scratch space.
  for (int which = 0; which < 2; which++)
    if (n_overflow[which] > 0) {
      subplan = plan->subplans[1+which];
      usort_plan_t* newplan;
      int64_t error = replan_overflow(plan, subplan, n_overflow[which], s_work, &newplan);
      if (error < 0)
        return error;
      int64_t threshold = subplan->task->n_items;
      n_items = 0;
      for (int64_t i = 0; i < parts; i++, n_items += length) {
        length = lengths[i ^ flip];
        if (special[i ^ flip] == which && length > threshold)
          rv[i] = usort_execute(newplan, length,
                                (char*)source + s_item * n_items,
                                (char*)target + s_item * n_items,
                                work, NULL, NULL);
      }
      plan_destroy(newplan);
    }

  for (int64_t i = 0; i < parts; i++)
    if (rv[i] < 0)
      return rv[i];
  return n_items;
}


uint64_t
usort_get_profile(int64_t ticks[],
                  int64_t work[],
                  const char* names[])
{
#if ENABLE_PROFILING
  uint64_t valid = actimer_get_data_total(1, ticks, work);
  for (int i = 0; i < 64; i++)
    if ((valid >> i) & 1)
      actimer_get_name(i, &names[i]);
  return valid;
#else
  return UINT64_C(0);
#endif
}
