// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: This file contains two serial/parallel tactics that
// partition the data on a bitfield and then sort the pieces separately.
// One tactic partitions out-of-place and is stable; the other
// partitions in-place and is not stable.


#include <assert.h>
#include <string.h>
#include "private.h"
#include "partition.h"


/*** COMMON PLANNING CODE ***/

// This function does not consider the USORT_STABLE option; that must
// be handled separately.
static const char*
partition_consider(const usort_task_t* task, int64_t args[], bool sessile)
{
  if (sessile && task->n_threads > 1 && task->n_items >= 1024) {
    if (task->n_counted == 0)
      return "no counts available";
    int want = usort_preferred_power(task, sessile);
    want = MAX(want, FLOOR_LOG2(task->n_threads));
    args[0] = MIN(want, task->n_counted);
    args[1] = MIN(task->n_threads, 1 << args[0]);
    return NULL;
  }
  // If there are too few items, just use one thread

  int toprun = mask_initial_run(task);
  int prefer = usort_preferred_power(task, sessile);
  int given = task->n_counted;
  if (!sessile && task->n_threads > 1)
    given = toprun;  // we don't need counts in this case
  int maxspan = MIN(prefer, given);
  if (maxspan <= 0)
    return "no counts available";
  // Divide the run in half rather than leaving a small run
  if (toprun <= maxspan)
    args[0] = toprun;
  else if (toprun < 2 * maxspan)
    args[0] = (toprun + 1) / 2;
  else
    args[0] = maxspan;
  if (sessile)
    args[1] = 1;

  return NULL;
}

// Copies n_threads, s_scratch, and s_extra from the task.  The caller
// may have to adjust these fields, along with the motion bits.  Returns
// true iff the subsorts must be handled as a unit.
static bool
partition_init_subtask(const usort_task_t* task, int64_t power, bool mobile,
                       usort_task_t* subtask)
{
  bool sorted = (power == mask_density(task));
  // Is there truly nothing left to be done?
  if (sorted && task->n_thumb == 0 && !(task->flags & USORT_COMPRESS) &&
      (mobile ? (task->flags & USORT_DISJOINT) :
       !(task->flags & (USORT_DISJOINT|USORT_OVERLAP))))
    return false;

  bool uniform = (task->flags & USORT_UNIFORM);
  memcpy(subtask, task, task_size(task));
  if (sorted || (uniform && (task->x_items >> power) <= 32)) {
    subtask->flags &= ~USORT_KILLUNIQUES;
    subtask->n_sorted = power;
    subtask->n_counted = MAX(task->n_counted, power);
    subtask->n_threads = 1;
    return true;
  }
  else {
    if (uniform) {
      subtask->x_items = 1 + (task->x_items-1 >> power);
      uint64_t six_sigma = subtask->x_items + usort_oversqrt(36 * task->x_items >> power);
      subtask->n_items = MIN(task->n_items, six_sigma);
    }
    // In the nonuniform case, leave the number of items unchanged
    subtask->n_counted = MAX(0, task->n_counted - power);
    subtask->n_thumb = MAX(0, task->n_thumb - power);
    usort_bitfield_t field = mask_top_field(task, power);
    subtask->mask[field.low >> 6] ^= _maskr(power) << (field.low & 63);
    return false;
  }
}

static void
second_subtask(bool parallel, const usort_task_t* task, usort_task_t* subtasks[])
{
  if (!parallel && (subtasks[0]->flags & USORT_OVERLAP)) {
    // In this case, the subsorts are serialized, and some may be
    // disjoint rather than overlapping.  The second subtask represents
    // the disjoint ample subsorts, which could be more efficient.
    memcpy(subtasks[1], subtasks[0], task_size(subtasks[0]));
    subtasks[1]->flags = (subtasks[0]->flags &~ USORT_OVERLAP)
      | (USORT_DISJOINT | USORT_AMPLETARGET);
  }
  else if (parallel && ((subtasks[0]->flags & USORT_KILLUNIQUES)
                        || subtasks[0]->s_output != task->s_output)) {
    // In this case, we need a final parallel repacking step, possibly
    // combined with corrections to the thumb index.  The second subtask
    // represents the repacking operation.
    memcpy(subtasks[1], subtasks[0], task_size(subtasks[0]));
    subtasks[1]->flags = (task->flags &~ USORT_KILLUNIQUES);
    task_set_motion(subtasks[1], true, false, false);
    subtasks[1]->n_items = task->n_items;  // avoid replanning
    subtasks[1]->s_scratch = 0;
    subtasks[1]->s_extra = 0;
    subtasks[1]->s_item = subtasks[0]->s_output;
    subtasks[1]->s_output = task->s_output;
    subtasks[1]->n_sorted = mask_density(subtasks[0]);
    subtasks[1]->n_counted = 0;
    subtasks[1]->n_thumb = 0;
  }
}


/*** COMMON EXECUTION CODE ***/

static const uint64_t*
get_lengths(int n_counted, const uint64_t* counts, int span, uint64_t* local)
{
  if (n_counted > span) {
    counts_consolidate(n_counted, counts, span, local);
    return local;
  }
  else if (n_counted == span)
    return counts;
  else
    return NULL;
}


/*** IN-PLACE PARTITIONING ***/

// Arguments are: [0] = span, [1] = n_threads

static const char*
sessile_consider(const usort_task_t* task, int64_t args[])
{
  if (task->flags & USORT_STABLE)
    return "incompatible with stable sorting";
  return partition_consider(task, args, true);
}

static const char*
sessile_configure(const usort_task_t* task, const int64_t args[],
                   void** p_parms, usort_task_t* subtasks[])
{
  sessile_parms_t* parms = calloc(1, sizeof(sessile_parms_t));
  *p_parms = parms;
  if (parms) {
    int64_t span = args[0];
    parms->field = mask_top_field(task, span);
    parms->counter = usort_codelet_count_bitfield(task, parms->field);
    parms->permuter = usort_codelet_radix_exchange(task, parms->field);
    part_common_t* common = &parms->common;
    common->n_threads = MIN(task->n_threads, args[1]);
    common->serialize = !(task->flags & USORT_UNIFORM);
    common->unitary = partition_init_subtask(task, span, false, subtasks[0]);
    sessile_prep_subtask(task, span, subtasks[0], common, false);
    if (subtasks[0]->n_items > 0 && !common->unitary)
      second_subtask(!common->serialize, task, subtasks);
  }
  return NULL;
}

static int64_t
sessile_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
                 const uint64_t* counts, uint64_t* thumb)
{
  const usort_task_t* task = plan->task;
  const sessile_parms_t* parms = plan->parameters;
  const part_common_t* common = &parms->common;
  int64_t span = parms->field.span;
  int64_t radix = INT64_C(1) << span;

  uint64_t localcounts[radix];
  const uint64_t* lengths = get_lengths(task->n_counted, counts, span, localcounts);
  if (lengths == NULL)
    return USORT_BADPLAN;

  if (common->n_threads == 1)
    parms->permuter(lengths, source, parms->field, codelet_info(task));
  else {
    // Use a cache-aligned shared data structure on the stack
    size_t wpl = usort_words_per_line();
    uint64_t shared[2 * radix * MAX(radix, wpl) + wpl - 1];
    loom_enqueue_parallel(common->n_threads,
                          LOOM_TASK(Sessile_Partition,
                                    plan, lengths, NULL, source, usort_align64(shared, wpl)));
    loom_wait();
  }

  usort_plan_t* subplan = plan->subplans[0];
  if (subplan == NULL)
    return n;
  else if (common->unitary)
    return usort_execute(subplan, n, source, target, work,
                         (span > task->n_counted ? lengths : counts), thumb);
  else if (common->serialize)
    return sequential_subsorts(plan, span, lengths, source, target, work, counts, thumb);
  else {
    void* subtarget =
      (common->subout == loc_SOURCE) ? source :
      (common->subout == loc_TARGET) ? target : work;
    void* subwork = (char*)work + (common->subout == loc_WORK ? n * task->s_item : 0);
    return concurrent_subsorts(plan, subplan, span, lengths,
                               common->by_thread, common->s_fixed + n * common->s_extra,
                               source, subtarget, subwork, counts, thumb,
                               plan->subplans[1], target);
  }
}

static void
sessile_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  const sessile_parms_t* parms = plan->parameters;
  (*printer)(stream, "inp-partition(%d,%d)", (int) parms->field.span,
             parms->common.n_threads);
}

UGLOBAL const usort_tactic_t usort_tactic_Sessile_Partition =
  { "sessile_partition", 2, 2, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                                USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &sessile_consider, &sessile_configure, &sessile_execute, &sessile_print };


/*** OUT-OF-PLACE PARTITIONING ***/

static const char*
mobile_consider(const usort_task_t* task, int64_t args[])
{
  bool enough = (scratch_size_max(task) >= task->s_item * task->n_items);
  bool ample = (task->flags & USORT_AMPLETARGET);
  if (!ample && !enough)
    return "insufficient space for out-of-place operation";
  return partition_consider(task, args, false);
}

static const char*
mobile_configure(const usort_task_t* task, const int64_t args[],
                 void** p_parms, usort_task_t* subtasks[])
{
  mobile_parms_t* parms = calloc(1, sizeof(mobile_parms_t));
  *p_parms = parms;
  if (parms) {
    int64_t span = args[0];
    parms->field = mask_top_field(task, span);
    parms->counter = usort_codelet_count_bitfield(task, parms->field);
    parms->dealer = usort_codelet_radix_pass(task, parms->field, false);
    part_common_t* common = &parms->common;
    common->n_threads = task->n_threads;
    common->serialize = !(task->flags & USORT_UNIFORM);
    common->unitary = partition_init_subtask(task, span, true, subtasks[0]);
    mobile_prep_subtask(task, span, subtasks[0], common);
    if (subtasks[0]->n_items > 0 && !common->unitary)
      second_subtask(!common->serialize, task, subtasks);
  }
  return NULL;
}

static int64_t
mobile_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
               const uint64_t* counts, uint64_t* thumb)
{
  const usort_task_t* task = plan->task;
  const mobile_parms_t* parms = plan->parameters;
  const part_common_t* common = &parms->common;
  int64_t span = parms->field.span;
  int64_t radix = INT64_C(1) << span;
  void* intermed = (common->subin == loc_TARGET ? task_realign(task, target) : work);
  uint64_t localcounts[radix];
  const uint64_t* lengths;

  assert(source != intermed);

  int n_threads = task->n_threads;
  if (n_threads == 1) {
    // In the single-threaded case, we need to produce the counts
    lengths = get_lengths(task->n_counted, counts, span, localcounts);
    if (lengths == NULL)
      return USORT_BADPLAN;
    bool reverse = (task->flags & USORT_REVERSE);
    void* buckets[radix];
    counts_to_pointers(span, lengths, task->s_item, reverse, intermed, buckets);
    parms->dealer(n, source, buckets, parms->field, task->s_item);
  }
  else {
    // In the parallel case, the counts will be produced for us
    size_t wpl = usort_words_per_line();
    int64_t radix = INT64_C(1) << span;
    uint64_t common[n_threads * MAX(radix, wpl) + wpl - 1];
    loom_enqueue_parallel(n_threads,
                          LOOM_TASK(Mobile_Partition,
                                    plan, n, source, intermed, NULL,
                                    localcounts, usort_align64(common, wpl)));
    lengths = localcounts;
    loom_wait();
  }

  usort_plan_t* subplan = plan->subplans[0];
  if (subplan == NULL)
    return n;

  size_t s_subitem = subplan->task->s_item;  // so far, s_subitem == task->s_item
  void* subwork = (common->subwork == loc_SOURCE) ? source :
    (common->subwork == loc_TARGET) ? target :
    (char*)work + (common->subin == loc_WORK ? n * s_subitem : 0);
  if (common->unitary)
    return usort_execute(subplan, n, intermed, target, subwork,
                         (span > task->n_counted ? lengths : counts), thumb);

  if (common->serialize)
    return sequential_subsorts(plan, span, lengths,
                               intermed, target, subwork, counts, thumb);
  else {
    void* subtarget =
      (common->subout == loc_SOURCE) ? source :
      (common->subout == loc_TARGET) ? target : work;
    return concurrent_subsorts(plan, subplan, span, lengths,
                               common->by_thread, common->s_fixed + n * common->s_extra,
                               intermed, subtarget, subwork, counts, thumb,
                               plan->subplans[1], target);
  }
}

static void
mobile_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  const mobile_parms_t* parms = plan->parameters;
  const part_common_t* common = &parms->common;
  const char places[] = { [loc_SOURCE] = 's', [loc_TARGET] = 't', [loc_WORK] = 'w' };
  (*printer)(stream, "oop-partition(%d", (int) parms->field.span);
  if (plan->subplans[0] != NULL)
    (*printer)(stream, ", s%c[%c]%c, %s",
               places[common->subin], places[common->subwork], places[common->subout],
               common->serialize ? "serial" : "parallel");
  (*printer)(stream, ")");
}

UGLOBAL const usort_tactic_t usort_tactic_Mobile_Partition =
  { "mobile_partition", 1, 2, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                               USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &mobile_consider, &mobile_configure, &mobile_execute, &mobile_print };
