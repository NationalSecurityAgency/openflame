// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: This file contains planning code for partition tactics.


#include <assert.h>
#include <string.h>
#include "private.h"
#include "partition.h"


static void
deduct_scratch(int64_t n_items, size_t s_item, usort_task_t* subtask)
{
  size_t s_deduct = MIN(s_item, subtask->s_extra);
  subtask->s_extra -= s_deduct;
  size_t s_fixed = n_items * (s_item - s_deduct);
  assert(subtask->s_scratch >= s_fixed);
  subtask->s_scratch -= s_fixed;
}

// Alter the subtask by partitioning the scratch space, whose original
// size is scratch_size(subtask, n_total).  Either divide the space into
// n_threads cache-aligned chunks and return true, or divide it into
// chunks of size proportional to the 2^power parts of the partition and
// return false.
static bool
divide_scratch(int64_t n_total, int64_t power, int64_t n_threads,
               usort_task_t* subtask)
{
  int64_t excess = scratch_size(subtask, n_total) - n_total * subtask->s_item;

  // Make a tentative decision based on which way yields larger chunks.
  // If we divide by thread, we cannot use the per-item space at all,
  // because we have no useful upper bound on the ratio of fragment size
  // to original size.
  bool by_thread = (subtask->s_scratch / n_threads) >
    (scratch_size(subtask, n_total) >> power);

  // Compute the chunk size after alignment
  size_t s_align = subtask->s_item & -subtask->s_item;
  size_t s_chunk;
  if (by_thread) {
    size_t s_line = sizeof(uint64_t) * usort_words_per_line();
    s_align = MAX(s_line, s_align);
    s_chunk = subtask->s_scratch / n_threads;
    subtask->s_extra = 0;
  }
  else
    s_chunk = subtask->s_scratch >> power;
  size_t s_try = s_align * (s_chunk / s_align);

  // If a fixed subdivision of space might get us into trouble, meaning
  // that we might go from having ample space to insufficient space,
  // then use a flexible subdivision instead.
  int64_t n = subtask->n_items;
  if (task_need_ample(subtask) && !by_thread)
    n = n_total;
  if (excess >= 0 && (s_try + n * subtask->s_extra < n * subtask->s_item)) {
    by_thread = false;
    subtask->s_scratch = 0;  // could divide up the excess here
    subtask->s_extra = subtask->s_item;
  }
  else
    subtask->s_scratch = s_try;

  return by_thread;
}

static void
compute_scratch(const usort_task_t* task, int64_t power,
                location_t stopover, location_t area,
                usort_task_t* subtask, part_common_t* common)
{
  // Initially subtask has the same scratch parameters as task
  if (area == loc_SOURCE || area == loc_TARGET) {
    subtask->s_scratch = 0;
    subtask->s_extra = task->s_item;
  } else if (stopover == loc_WORK)
    deduct_scratch(task->n_items, subtask->s_item, subtask);
  if (!common->serialize) {
    common->s_fixed = subtask->s_scratch;
    common->s_extra = subtask->s_extra;
    common->by_thread = divide_scratch(task->n_items, power, task->n_threads, subtask);
  }
}

PRIVATE void
sessile_prep_subtask(const usort_task_t* task, int64_t power,
                     usort_task_t* subtask, part_common_t* common,
                     bool simple)
{
  common->subin = loc_SOURCE;
  common->subout = loc_TARGET;
  common->subwork = loc_WORK;
  // If unitary: motion, scratch space, and n_threads are unchanged.
  if (subtask->n_items > 0 && !common->unitary) {
    // Subtasks may have overlapping motion if the output subarrays are
    // smaller than the corresponding input subarrays.
    bool cull = (task->flags & USORT_KILLUNIQUES);
    bool compress = (task->flags & USORT_COMPRESS);
    bool danger = compress && (simple || task_need_ample(subtask));
    bool repack = (common->n_threads > 1) && (cull || danger);

    // If we are in danger of requesting too many small parallel sorts,
    // then parallelize the subsorts and just suffer the final "nosort".
    size_t s_scratch = scratch_size_max(task);
    size_t s_array = task->n_items * task->s_item;
    bool pinched = (common->n_threads > 1) && simple &&
      (task->flags & USORT_OVERLAP) && (s_scratch < s_array) &&
      !(s_array >> 18+power);

    // Where shall subtasks put their output?  If a final repacking step
    // is required, try to avoid using the target array; otherwise the
    // repacking subtasks will be serialized.
    bool disjoint = (task->flags & USORT_DISJOINT);
    location_t where = (repack && disjoint) || pinched ? loc_SOURCE :
      (repack && s_scratch >= s_array) ? loc_WORK : loc_TARGET;

    // Set the motion flags and parameters
    bool shrinking = (cull || compress) && !simple;
    bool shifting = (task->flags & USORT_OVERLAP) && (where == loc_TARGET);
    task_set_motion(subtask,
                    (where == loc_WORK) || (disjoint && where == loc_TARGET),
                    danger,
                    shrinking || shifting);
    common->subout = where;
    common->serialize |= (common->n_threads == 1) || (subtask->flags & USORT_OVERLAP);
    subtask->n_threads = common->serialize ? common->n_threads : 1;
    if (!common->serialize && danger) {
      subtask->flags &= ~USORT_COMPRESS;
      subtask->s_output = subtask->s_item;
    }
    compute_scratch(task, power, where, loc_WORK, subtask, common);
  }  
}

PRIVATE void
mobile_prep_subtask(const usort_task_t* task, int64_t power,
                    usort_task_t* subtask, part_common_t* common)
{
  bool disjoint = (task->flags & USORT_DISJOINT);
  bool ample = (task->flags & USORT_AMPLETARGET);
  size_t s_stopover = subtask->s_item * task->n_items;
  bool enough = (scratch_size_max(task) >= s_stopover);
  bool compress = (task->flags & USORT_COMPRESS);

  if (subtask->n_items == 0) {
    common->subin = common->subout = loc_TARGET;
    common->subwork = loc_WORK;
  }
  else if (common->unitary) {
    bool eager = ample && !(compress && enough);
    // Subtask may represent a nearsort, memmove, or compress operation
    //   source -> target --[source]-> target  (eager)
    //   source -> work --[source]-> target    (disjoint and !eager)
    //   source -> work --[subwork]-> target   (!disjoint)
    common->subin = eager ? loc_TARGET : loc_WORK;
    common->subout = loc_TARGET;
    common->subwork = disjoint ? loc_SOURCE : loc_WORK;
    task_set_motion(subtask, common->subin != common->subout, ample, false);
    if (disjoint) {
      subtask->s_scratch = 0;
      subtask->s_extra = task->s_item;
    } else
      deduct_scratch(task->n_items, task->s_item, subtask);
    // Number of threads is unchanged.
  }
  else {
    // If target is disjoint and ample, then the patterns are:
    //   source -> target --[work/source]->  target (no shrinking)
    //   source -> work --[subwork/source]-> target (shrinking, no repacking, if enough)
    //   source -> target -----[work]---->   source -> target (repacking)
    // If disjoint but not ample:
    //   source -> work --[subwork/source]-> target (no repacking)
    //   source -> work --[subwork/target]-> source -> target (repacking)
    // If not disjoint:
    //   source -> work -----[subwork]---->  target (no repacking)
    //   source -> work --[subwork/source]-> work -> target (repacking)
    // (In this last case, source dominates target for subwork.)
    // Notice that we can always arrange for repacking if we need it,
    // although it may force subsource == subtarget.

    // Are we doing parallel repacking? If so, arrange for subtarget != target.
    bool cull = (task->flags & USORT_KILLUNIQUES);
    bool danger = compress && (task_need_ample(subtask) || (ample && !enough));
    bool repack = (task->n_threads > 1) && (cull || danger);
    // Do we have shrinkage of subarrays to sizes that are known in advance?
    // If so, for parallelism we want subsource disjoint from subtarget.
    bool helps = (task->n_threads > 1) && compress && !cull;
    location_t subin = (!ample || (enough && helps)) ? loc_WORK : loc_TARGET;
    location_t subout = repack ? (disjoint ? loc_SOURCE : loc_WORK) : loc_TARGET;

    // If compressing, subsorts should compress iff they are hitting the target.
    // (If they are compressing, they won't have AMPLETARGET, sadly.)
    if (compress && repack) {
      subtask->flags &= ~USORT_COMPRESS;
      subtask->s_output = subtask->s_item;
    }

    // Decide what scratch space to use for subsorts
    bool bigwork = (task->s_item * task->n_items) <=
      scratch_size_max(task) - (subin == loc_WORK ? s_stopover : 0);
    location_t subwork =
      (bigwork || (!disjoint && subout == loc_TARGET) || (ample && subout == loc_SOURCE))
      ? loc_WORK : (subout == loc_SOURCE ? loc_TARGET : loc_SOURCE);

    // Set the motion flags and parameters.  If subin == subout, then
    // subsource == subtarget for the first subsort, and we just have
    // to worry about the rest.
    task_set_motion(subtask, subin != subout,
                    (task->n_threads == 1) && (!disjoint || subout == loc_SOURCE || ample),
                    (cull || compress) && !repack);
    common->subin = subin;
    common->subout = subout;
    common->subwork = subwork;
    common->serialize |= (task->n_threads == 1) || (subtask->flags & USORT_OVERLAP);
    subtask->n_threads = common->serialize ? task->n_threads : 1;
    compute_scratch(task, power, subin, subwork, subtask, common);
  }
}
