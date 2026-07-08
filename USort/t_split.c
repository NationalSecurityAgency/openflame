// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: This file contains two serial/parallel tactics that
// partition the data using splitters and then sort the pieces
// separately.  One tactic partitions out-of-place and is stable; the
// other partitions in-place and is not stable.  Subplans are:
//
// [0] = plan for sorting the splitters
// [1] = plan for sorting a general fragment 
// [2] = plan for sorting a fragment with constant splitfield
// [3] = final operations (nearsort, indexing, compressing)
//
// For simplicity, these tactics do not handle culling, and they
// do not allow subsorts to perform compression or build partial
// thumb indices.


#include <assert.h>
#include <string.h>
#include "private.h"
#include "partition.h"


/*** COMMON PLANNING CODE ***/

static const char*
split_consider(const usort_task_t* task, int64_t args[], bool sessile)
{
  if (task->flags & USORT_KILLUNIQUES)
    return "cannot handle culling";
  int density = _popcnt(task->mask[mask_first_word(task)]);
  int power = MIN(density, 6);
  // Don't overdo things if the number of items is small
  int logn = FLOOR_LOG2(task->x_items) + 1;
  power = MIN(power, 1 + (logn >> 1));
  args[0] = power;
  return NULL;
}

// Produce a reasonable estimate for the maximum number of items in a
// fragment that we should be able to handle without replanning.
static uint64_t
estimate_bound(uint64_t x_items, uint64_t n_items, int power, int excess)
{
  x_items += (x_items == 0);
  assert(x_items <= n_items);
  assert(power >= 1 && power <= 8);
  assert(excess >= 0 && excess <= 7);

  // Assume that in a typical bad case, the number of items is
  // sqrt(x_items * n_items); estimate this value somewhat accurately
  uint64_t n;
  if (x_items == n_items)
    n = n_items;
  else if (!(n_items >> 32)) {
    uint64_t product = x_items * n_items;
    n = usort_oversqrt(product);
    n = (n + (product-1)/n + 2) >> 1;
  }
  else {
    uint64_t x = usort_oversqrt(x_items);
    x = (x + (x_items-1)/x + 2) >> 1;
    n = usort_oversqrt(n_items);
    n = (n + (n_items-1)/n + 2) >> 1;
    n *= x;
  }

  // Ensure that Pr[at least one fragment exceeds bound] <= 2^-10.
  // Use fixed-point arithmetic and avoid numerical overflow.
  static const uint16_t factor[8][8] = {
    { 512,  505,  479, 438, 394, 358, 329, 308},
    { 960,  833,  688, 563, 470, 404, 359, 328},
    {1483, 1126,  846, 651, 520, 435, 378, 340},
    {1951, 1359,  965, 714, 556, 456, 391, 348},
    {2334, 1543, 1057, 764, 584, 473, 401, 355},
    {2645, 1692, 1133, 805, 608, 486, 410, 360},
    {2904, 1818, 1199, 840, 628, 499, 418, 365},
    {3129, 1931, 1258, 873, 647, 510, 425, 370}
  };
  if (n >> 52)
    return (n >> power+8) * factor[power-1][excess];
  else
    return (n * factor[power-1][excess]) >> power+8;
}

static const char*
split_configure(bool sessile, const usort_task_t* task, const int64_t args[],
                void** p_parms, usort_task_t* subtasks[])
{
  split_parms_t* parms = malloc(sizeof(split_parms_t));
  *p_parms = parms;
  if (parms) {
    int64_t power = args[0];
    parms->sessile = sessile;
    parms->split = mask_top_split(task, power);
    if (power > _popcnt(parms->split.mask))
      return "not enough mask bits for this amount of splitting";
    parms->counter = usort_codelet_count_splitfield(task, parms->split);
    if (sessile)
      parms->permuter = usort_codelet_splitter_exchange(task, parms->split);
    else
      parms->dealer = usort_codelet_splitter_pass(task, parms->split, false);
    part_common_t* common = &parms->common;
    common->n_threads = task->n_threads;
    common->serialize = false;

    // Decide on the sample size 2^(power+excess) and prepare to sort the sample
    parms->trivial = (power == _popcnt(parms->split.mask));
    if (parms->trivial)
      parms->excess = 0;
    else {
      parms->sampler = usort_codelet_sample_splitfield(task, parms->split);
      int logn = FLOOR_LOG2(task->x_items) + 1;
      int excess = MIN(6, (logn - power) / 2);
      parms->excess = excess;
      if (power + excess > 5) {
        usort_task_t* subtask = subtasks[0];
        subtask->flags = 0;  // nonuniform, unstable, forward, ...
        subtask->n_items = (INT64_C(1) << power + excess) - 1;
        subtask->x_items = subtask->n_items;
        subtask->s_item = 8;
        subtask->s_output = 8;
        subtask->n_threads = 1;  // keep things simple for now
        subtask->n_words = 1;
        subtask->mask[0] = parms->split.mask;
      }
    }

    // Build the main subtasks, if any
    bool sorted = parms->trivial && (mask_first_word(task) == mask_last_word(task));
    common->unitary = ((task->x_items >> power) < 32) &&
      (task->n_threads == 1 || task->n_items <= 1024);
    if (!sorted && !common->unitary) {
      usort_task_t* subtask = subtasks[1];
      memcpy(subtask, task, task_size(task));
      subtask->flags &= ~USORT_COMPRESS;
      subtask->x_items = 1 + (task->x_items-1 >> power);
      subtask->n_items = estimate_bound(task->x_items, task->n_items, power, parms->excess);
      subtask->s_output = task->s_item;
      subtask->n_sorted = 0;
      subtask->n_counted = 0;
      subtask->n_thumb = 0;
      // Mask is unchanged
      if (sessile)
        sessile_prep_subtask(task, power, subtask, common, true);
      else
        mobile_prep_subtask(task, power, subtask, common);

      // The second subtask deals with fragments in which the splitfield
      // is constant, so it can be removed from the mask.  This may leave
      // nothing to be done, in which case the second subtask can be null.
      bool more = (mask_last_word(task) != parms->split.word);
      if (more || (subtask->flags & (USORT_DISJOINT|USORT_OVERLAP))) {
        memcpy(subtasks[2], subtask, task_size(subtask));
        subtasks[2]->x_items = task->x_items;
        subtasks[2]->n_items = task->n_items;
        subtasks[2]->mask[parms->split.word] = 0;
      }
      // If we will never use the first subtask, wipe it out
      if (parms->trivial)
        memset(subtask, 0, task_size(subtask));
    }
    else if (sessile) {
      common->subin = loc_SOURCE;
      common->subout = loc_SOURCE;
      common->subwork = loc_WORK;
    }
    else {
      bool ample = (task->flags & USORT_AMPLETARGET);
      common->subin = ample ? loc_TARGET : loc_WORK;
      common->subout = common->subin;
      common->subwork = loc_WORK;
    }

    // If we need a finishing step, do it as a single subproblem
    bool wrongplace = (task->flags & (USORT_DISJOINT|USORT_OVERLAP))
      ? (common->subout != loc_TARGET) : (common->subout == loc_WORK);
    if (task->n_thumb > 0 || (task->flags & USORT_COMPRESS)
        || wrongplace || (!sorted && common->unitary)) {
      usort_task_t* subtask = subtasks[3];
      memcpy(subtask, task, task_size(task));
      if (sorted || !common->unitary)
        subtask->n_sorted = mask_density(subtask);
      else
        subtask->flags |= USORT_NEARLYSORTED;
      bool disjoint = (task->flags & USORT_DISJOINT);
      bool ample = (task->flags & USORT_AMPLETARGET);
      bool overlap = (task->flags & USORT_OVERLAP) && (common->subout == loc_SOURCE);
      task_set_motion(subtask, wrongplace && !overlap, !disjoint || ample, overlap);
      subtask->s_scratch = 0;
      subtask->s_extra = 0;
    }
  }
  return NULL;
}


/*** COMMON EXECUTION CODE ***/

// Draw a sample of keys, sort it, and extract splitters.  Make sure all
// the splitters are distinct, and identify (by setting isolated[i])
// those pockets i such that all items sorted into the ith fragment will
// have a known value in the given splitfield.
static int64_t
get_splitters(usort_plan_t* plan, const split_parms_t* parms,
              int64_t n, void* source, uint64_t* restrict splitters,
              bool* restrict isolated)
{
  const int power = parms->split.power;
  const uint64_t mask = parms->split.mask;
  const uint64_t radix = UINT64_C(1) << power;
  int64_t i, j;

  // STEP 0: If the splitters are predetermined, just write them down
  if (parms->trivial) {
    uint64_t value = 0;
    for (i = 1; i < radix; i++) {
      value = (value | ~mask) + 1;
      splitters[i] = value & mask;
    }
    for (i = 0; i < radix; i++)
      isolated[i] = true;
    return 0;
  }

  // STEP 1: Obtain a random sample of keys
  const size_t s_item = plan->task->s_item;
  int excess = parms->excess;
  while (n >> (power + excess) == 0 && excess > 0)
    excess--;
  int64_t n_sample = (UINT64_C(1) << power+excess) - 1;
  uint64_t sample[n_sample + 1];

  if (n >= radix) {
    // Oversample by one, then eliminate one element at random
    brand_t* prng = usort_get_prng(plan->sorter);
    parms->sampler(n, source, parms->split, excess, prng, sample, s_item);
    sample[brand(prng) & n_sample] = sample[n_sample];
  }
  else {
    // This case should be rare, so it can be inefficient
    for (j = 0; j < radix - n - 1; j++)
      sample[j] = 0;
    char* s = (char*)source + 8 * parms->split.word;
    for (i = 0; i < n; i++, s += s_item) {
      uint64_t x = 0;
      memcpy(&x, s, MIN(8, s_item));
      sample[j++] = x & mask;
    }
  }

  // STEP 2: Sort the sample
  usort_plan_t* subplan = plan->subplans[0];
  if (n_sample < 32 || subplan == NULL)
    // Just do an insertion sort
    for (i = 1; i < n_sample; i++) {
      uint64_t x = sample[i];
      for (j = i; j > 0 && x < sample[j-1]; j--)
        sample[j] = sample[j-1];
      sample[j] = x;
    }
  else {
    int64_t rv = usort_execute(subplan, n_sample, sample, sample, NULL, NULL, NULL);
    if (rv < 0)
      return rv;
  }

  // STEP 3: Extract the splitters from the sorted sample
  for (i = 1; i < radix; i++)
    splitters[i] = sample[(i << excess) - 1];

  // STEP 4: Make sure all the splitters are distinct
  // Forward pass: ensure splitters[i] > splitters[i-1] or splitters[i] == mask
  uint64_t value = 0;
  for (int64_t i = 1; i < radix; i++) {
    if (value != mask) {
      value = ((value | ~mask) + 1) & mask;
      value = MAX(value, splitters[i]);
    }
    splitters[i] = value;
  }
  // Backward pass: ensure splitters[i] < splitters[i+1]
  value = 0;
  for (int64_t i = radix-1; i > 0; i--) {
    value = (value - 1) & mask;
    isolated[i] = (value <= splitters[i]);
    value = MIN(value, splitters[i]);
    splitters[i] = value;
  }
  value = (value - 1) & mask;
  isolated[0] = (value == 0);

  return 0;
}

static int64_t
split_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
              const uint64_t* counts, uint64_t* thumb)
{
  const usort_task_t* task = plan->task;
  const split_parms_t* parms = plan->parameters;
  const part_common_t* common = &parms->common;
  const bool sessile = parms->sessile;
  const int64_t power = parms->split.power;
  const int64_t parts = INT64_C(1) << power;
  uint64_t splitters[parts];
  uint64_t lengths[parts];
  bool isolated[parts];
  void* intermed = sessile ? source :
    (common->subin == loc_TARGET ? task_realign(task, target) : work);

  // STEP 0: Take a sample and form the splitters
  int64_t rv = get_splitters(plan, parms, n, source, splitters, isolated);
  if (rv < 0)
    return rv;

  // STEP 1: Partition the items
  int n_threads = common->n_threads;
  if (n_threads == 1) {
    parms->counter(n, source, parms->split, splitters, lengths, task->s_item);
    if (sessile)
      parms->permuter(lengths, source, parms->split, splitters, codelet_info(task));
    else {
      bool reverse = (task->flags & USORT_REVERSE);
      void* buckets[parts];
      counts_to_pointers(power, lengths, task->s_item, reverse, intermed, buckets);
      parms->dealer(n, source, buckets, parms->split, splitters, task->s_item);
    }
  }
  else {
    int64_t wpl = usort_words_per_line();
    int64_t n_rows = sessile ? MAX(n_threads, parts) : n_threads;
    int64_t n_columns = MAX(parts, wpl);
    uint64_t biglocal[(1 + sessile) * n_rows * n_columns + wpl - 1];
    uint64_t* shared = usort_align64(biglocal, wpl);
    if (sessile) {
      loom_enqueue_parallel(n_threads,
                            LOOM_TASK(Count_Parallel,
                                      plan, n, source, splitters, lengths, shared));
      loom_wait();
      loom_enqueue_parallel(n_threads,
                            LOOM_TASK(Sessile_Partition,
                                      plan, lengths, splitters, source, shared));
    }
    else
      loom_enqueue_parallel(n_threads,
                            LOOM_TASK(Mobile_Partition,
                                      plan, n, source, intermed, splitters, lengths, shared));
    loom_wait();
  }

  // STEP 2: Sort the subarrays
  void* subtarget = ((common->subout == loc_SOURCE) ? source :
                     (common->subout == loc_TARGET) ? target : work);
  if (plan->subplans[1] || plan->subplans[2]) {
    void* subwork = ((common->subwork == loc_SOURCE) ? source :
                     (common->subwork == loc_TARGET) ? target :
                     (char*)work + (common->subin == loc_WORK ? n * task->s_item : 0));
    // No counts, no thumb index, no repacking step
    if (common->serialize)
      rv = sequential_splitsorts(plan, power, isolated, lengths,
                                 intermed, subtarget, subwork);
    else
      rv = concurrent_splitsorts(plan, power, isolated, lengths,
                                 common->by_thread, common->s_fixed + n * common->s_extra,
                                 intermed, subtarget, subwork);
    if (rv < 0)
      return rv;
  }

  // STEP 3: Finish up
  if (plan->subplans[3])
    return usort_execute(plan->subplans[3], n, subtarget, target, NULL, counts, thumb);
  return n;
}

static void
split_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  const split_parms_t* parms= plan->parameters;
  const part_common_t* common = &parms->common;
  const char places[] = { [loc_SOURCE] = 's', [loc_TARGET] = 't', [loc_WORK] = 'w' };
  (*printer)(stream, "split(%d[+%d]", parms->split.power, parms->excess);
  if (plan->subplans[0] != NULL)
    (*printer)(stream, ", s%c[%c]%c, %s",
               places[common->subin], places[common->subwork], places[common->subout],
               common->serialize ? "serial" : "parallel");
  (*printer)(stream,")");
}


/*** TACTICS ***/

static const char*
splitinp_consider(const usort_task_t* task, int64_t args[])
{
  if (task->flags & USORT_STABLE)
    return "incompatible with stable sorting";
  return split_consider(task, args, true);
}

static const char*
splitinp_configure(const usort_task_t* task, const int64_t args[],
                   void** p_parms, usort_task_t* subtasks[])
{
  return split_configure(true, task, args, p_parms, subtasks);
}

UGLOBAL const usort_tactic_t usort_tactic_Sessile_Split =
  { "sessile_split", 1, 4, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                            USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &splitinp_consider, &splitinp_configure, &split_execute, &split_print };

static const char*
splitoop_consider(const usort_task_t* task, int64_t args[])
{
  bool enough = (scratch_size_max(task) >= task->s_item * task->n_items);
  bool ample = (task->flags & USORT_AMPLETARGET);
  if (!ample && !enough)
    return "insufficient space for out-of-place operation";
  return split_consider(task, args, false);
}

static const char*
splitoop_configure(const usort_task_t* task, const int64_t args[],
                   void** p_parms, usort_task_t* subtasks[])
{
  return split_configure(false, task, args, p_parms, subtasks);
}

UGLOBAL const usort_tactic_t usort_tactic_Mobile_Split =
  { "mobile_split", 1, 4, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                            USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &splitoop_consider, &splitoop_configure, &split_execute, &split_print };
