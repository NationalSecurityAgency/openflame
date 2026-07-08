// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Serial/parallel tactic "precount" that counts items on their
// high bits and reduces to sorting with known counts.


#include <string.h>
#include "private.h"
#include "partition.h"

static const char*
precount_consider(const usort_task_t* task, int64_t args[])
{
  int run = mask_initial_run(task);
  if (args[0] > 0)
    args[0] = MIN(run, args[0]);
  else {
    // If we are going to count, we should count enough to reach a
    // fast case, where a copy of the array fits easily into the
    // scratch space (if a useful amount) and into half of cache.
    size_t s_work = scratch_size_max(task);
    size_t s_array = task->n_items * task->s_item;
    if (task->flags & USORT_DISJOINT)
      s_work = MAX(s_work, s_array);
    int try = run;
    if (s_work > 0) {
      size_t s_cache = (task->n_threads * usort_cache_per_core()) >> 1;
      s_work = MIN(s_work, s_cache);
      try = 1 + FLOOR_LOG2(1 + (task->n_threads * s_array / s_work));
      bool oop = (task->flags & USORT_AMPLETARGET) || (s_work >= s_array);
      int like = usort_preferred_power(task, !oop);
      try = like * (1 + (try - 1) / like);  // round up to a multiple of 'like'
    }
    // Provide a bit of control over the maximum number of bits counted
    int cache_limit = (task->flags & USORT_FASTCOUNT)
      ? FLOOR_LOG2(usort_fast_cache_bytes()) - 5
      : FLOOR_LOG2(usort_private_cache_bytes()) - 4;
    int lg_data = FLOOR_LOG2(task->x_items + 1);
    // Make sure that our upper bound is positive!
    int data_limit = MAX(lg_data - 3, (lg_data >> 1) + 1);
    try = MIN3(try, cache_limit, data_limit);
    int lg_threads = FLOOR_LOG2(task->n_threads);
    try = MAX(try, lg_threads);
    args[0] = MIN(run, try);
  }
  return NULL;
}

static const char*
precount_configure(const usort_task_t* task, const int64_t args[],
                   void** p_parms, usort_task_t* subtasks[])
{
  precount_parms_t* parms = malloc(sizeof(precount_parms_t));
  *p_parms = parms;
  if (parms) {
    int64_t span = args[0];
    parms->stack = true;
    parms->field = mask_top_field(task, span);
    parms->counter = NULL;
    parms->dimension = 0;
    if (task->n_threads > 1)
      parms->dimension = MAX((size_t)1 << span, usort_words_per_line());
    parms->counter = usort_codelet_count_bitfield(task, parms->field);
    memcpy(subtasks[0], task, task_size(task));
    subtasks[0]->n_counted = span;
  }
  return NULL;
}

static int64_t
precount_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
                 const uint64_t* ignore, uint64_t* thumb)
{
  const usort_task_t* task = plan->task;
  const precount_parms_t* parms = plan->parameters;
  int64_t span = parms->field.span;
  int64_t stack = parms->stack ? span : 0;

  // Get the small counts array
  uint64_t local[1 << stack];
  uint64_t* counts = stack ? local : (uint64_t*) usort_align(work, 8);
  if (!stack)
    work = counts + (1 << span);

  int64_t n_threads = task->n_threads;
  if (n_threads == 1)
    parms->counter(n, source, parms->field, counts, task->s_item);
  else {
    // The non-stack case is not currently implemented
    const int64_t wpl = usort_words_per_line();
    uint64_t common[n_threads * wpl];
    loom_enqueue_parallel(n_threads,
                          LOOM_TASK(Count_Parallel,
                                    plan, n, source, NULL, counts, common));
    loom_wait();
  }

  return usort_execute(plan->subplans[0], n, source, target, work, counts, thumb);
}

static void
precount_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  precount_parms_t* parms = plan->parameters;
  (*printer)(stream, "precount(%d, low=%d)",
             (int) parms->field.span, (int) parms->field.low);
}

UGLOBAL const usort_tactic_t usort_tactic_Precount =
  { "precount", 1, 1, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                       USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &precount_consider, &precount_configure, &precount_execute, &precount_print };
