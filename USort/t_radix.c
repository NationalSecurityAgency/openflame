// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: This file contains the tactic "nonuniform" that performs
// stable out-of-place radix sorting of nonuniform data in the usual
// way, counting each digit while sorting the previous one.


#include <string.h>
#include "private.h"

typedef struct nonuniform_parms {
  int64_t maxspan;            // upper bound on span of bitfields
  count_bitfield_f* counter;
  radix_pass_and_count_f* worker;
  radix_pass_f* finisher;
  int n_passes;               // total number of passes
  location_t where;           // where does the last pass write its data?
  usort_bitfield_t fields[];  // the sequence of bitfields to sort on
} nonuniform_parms_t;

static const char*
nonuniform_consider(const usort_task_t* task, int64_t args[])
{
  if (task->n_threads > 1)
    return "too many threads";
  if (mask_first_word(task) != mask_last_word(task))
    return "mask is not contained in one word";
  bool enough = (scratch_size_max(task) >= task->s_item * task->n_items);
  if (!enough && !(task->flags & USORT_AMPLETARGET))
    return "not enough space for out-of-place operation";
  args[0] = usort_preferred_power(task, false);
  return NULL;
}

static const char*
nonuniform_configure(const usort_task_t* task, const int64_t args[],
                     void** p_parms, usort_task_t* subtasks[])
{
  // Identify the most significant bitfield
  usort_bitfield_t final;
  int64_t power, word, lower, upper, run;
  power = args[0];
  word = mask_first_word(task);
  upper = _leadz(task->mask[word]);
  lower = _leadz(task->mask[word] ^ (~UINT64_C(0) >> upper));
  run = lower - upper;
  final.low = (word << 6) + (64 - lower);
  final.span = MIN(run, power);

  // Count the passes (or at least get an upper bound)
  uint64_t mask = task->mask[word];
  int64_t passes = 0;
  int64_t phases = 0;
  while (mask != 0) {
    lower = _trailz(mask);
    upper = _trailz(mask ^ (~UINT64_C(0) << lower));
    phases = (upper - lower + power - 1) / power;
    passes += phases;
    mask &= ~_maskr(upper);
  }

  nonuniform_parms_t* parms = malloc(sizeof(nonuniform_parms_t) +
                                     passes * sizeof(usort_bitfield_t));
  *p_parms = parms;
  if (parms) {
    parms->maxspan = power;

    // Work out the sequence of passes.  Adjust the very last pass if
    // needed for indexing.  We may assume task->n_thumb <= run.
    mask = task->mask[word];
    bool have_counts = (task->n_thumb <= task->n_counted) || (task->n_thumb <= run / phases);
    bool adjust = !have_counts && (task->n_thumb <= power);
    if (adjust) {
      final.low += run - task->n_thumb;
      final.span = task->n_thumb;
      mask ^= _maskr(task->n_thumb) << (final.low & 63);
      have_counts = true;
    }

    passes = 0;
    while (mask != 0) {
      lower = _trailz(mask);
      upper = _trailz(mask ^ (~UINT64_C(0) << lower));
      phases = (upper - lower + power - 1) / power;
      int64_t span = (upper - lower + phases - 1) / phases;
      int64_t full = ((upper - lower + phases - 1) % phases) + 1;
      for (int64_t i = 0; i < phases; i++) {
        parms->fields[passes+i].low = (word << 6) + lower;
        parms->fields[passes+i].span = span;
        lower += span;
        span -= (i+1 == full);
      }
      passes += phases;
      mask &= ~_maskr(upper);
    }

    if (adjust)
      parms->fields[passes++] = final;
    parms->n_passes = passes;
    parms->where = (passes & 1)
      ? (task->flags & USORT_AMPLETARGET ? loc_TARGET : loc_WORK)
      : (task->flags & USORT_DISJOINT ? loc_SOURCE : loc_TARGET);

    parms->counter = usort_codelet_count_bitfield(task, parms->fields[0]);
    // Assume that codelets appropriate for the final bitfield are
    // also appropriate for other bitfields in the same word.  This is
    // true for the current set of codelets, but could fail if we introduce
    // specialized radix pass codelets for (s_item & 3) != 0.
    parms->worker = usort_codelet_radix_pass_and_count(task, final, false);
    parms->finisher = usort_codelet_radix_pass(task, final, false);
    if (parms->counter == NULL || parms->worker == NULL || parms->finisher == NULL)
      return "missing codelet";

    // Decide whether to produce a trivial subtask or no subtask.
    bool wrongplace = (parms->where != loc_TARGET);
    if (task->n_thumb > 0 || (task->flags & USORT_COMPRESS) || wrongplace) {
      usort_task_t* subtask = subtasks[0];
      memcpy(subtask, task, task_size(task));
      subtask->n_sorted = mask_density(task);
      subtask->n_counted = MAX(parms->fields[passes-1].span, task->n_counted);
      bool realign = (parms->where == loc_TARGET) && task_must_realign(task);
      task_set_motion(subtask, wrongplace, (task->flags & USORT_AMPLETARGET) != 0, realign);
      subtask->s_scratch = 0;
      subtask->s_extra = 0;
    }
  }

  return NULL;
}

static int64_t
nonuniform_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
                   const uint64_t* counts, uint64_t* thumb)
{
  const usort_task_t* task = plan->task;
  const nonuniform_parms_t* parms = plan->parameters;
  const usort_bitfield_t* fields = &parms->fields[0];
  size_t s_item = task->s_item;

  // STEP 0: Decide what scratch space to use.
  if (task->flags & USORT_AMPLETARGET)
    work = task_realign(task, target);

  // STEP 1: Get initial counts on low bits.  This field was probably
  // not precounted, so don't bother trying to consolidate counts[].
  uint64_t localcounts[INT64_C(1) << parms->maxspan];
  parms->counter(n, source, fields[0], localcounts, s_item);

  // STEP 2: Do all but the last pass.  Each pass makes counts for the next.
  void* pointers[INT64_C(1) << parms->maxspan];
  bool reverse = (task->flags & USORT_REVERSE);
  int pass;
  for (pass = 0; pass < parms->n_passes-1; pass++) {
    counts_to_pointers(fields[pass].span, localcounts, s_item, reverse, work, pointers);
    parms->worker(n, source, pointers, fields[pass], fields[pass+1],
                  localcounts, s_item);
    void* temp;
    SWAP(source, work, temp);
  }

  // STEP 3: Do a final radix pass, and copy to the target if necessary.
  if (parms->where == loc_TARGET)
    work = task_realign(task, target);
  int span = fields[pass].span;
  counts_to_pointers(span, localcounts, s_item, reverse, work, pointers);
  parms->finisher(n, source, pointers, fields[pass], s_item);

  // STEP 4: Completion.
  if (plan->subplans[0]) {
    const uint64_t* newcounts = (span > task->n_counted) ? localcounts : counts;
    n = usort_execute(plan->subplans[0], n, work, target, NULL, newcounts, thumb);
  }
  return n;
}

static void
nonuniform_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  const nonuniform_parms_t* parms = plan->parameters;
  (*printer)(stream, "nonuniform(%d passes)", parms->n_passes);
}

UGLOBAL const usort_tactic_t usort_tactic_nonuniform =
  { "nonuniform", 1, 1, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                         USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &nonuniform_consider, &nonuniform_configure, &nonuniform_execute,
    &nonuniform_print };
