// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Tactic "presort" that first splits the mask in half,
// sorts on the low bits, and then sorts stably on the high bits.


#include <string.h>
#include "private.h"

typedef struct presort_parms {
  int64_t n_high;    // number of high bits
  int64_t n_low;     // number of low bits
  location_t where;  // where does intermediate data go?
  bool use_target;   // does early sorting use target for scratch?
  bool use_source;   // does late sorting use source for scratch?
} presort_parms_t;

// Arguments: args[0] is the index of the top bit in the submask used
// for the first sort; args[1] is nonzero iff the first sort
// is out-of-place.
static const char*
presort_consider(const usort_task_t* task, int64_t args[])
{
  if (task->flags & USORT_KILLUNIQUES)
    return "would give up on KILLUNIQUES";
  // Find the top bit of the last run in the mask
  int last = mask_last_word(task);
  uint64_t m = task->mask[last];
  if (last > mask_first_word(task))
    args[0] = (last << 6) + 63 - _leadz(m);
  else if (word_runs(m) > 1)
    args[0] = (last << 6) + _trailz(~(m | m-1)) - 1;
  else {
    // The mask is contiguous; break off a small piece
    int64_t span = _popcnt(m);
    if (span == 1)
      return "cannot subdivide a one-bit mask";
    if (span == task->n_thumb)
      return "cannot produce thumb index";
    if (span == task->n_counted)
      return "cannot throw away counts";
    int64_t prefer = usort_preferred_power(task, false);
    prefer = MIN3(prefer, span - task->n_thumb, span - task->n_counted);
    span = MIN(span >> 1, prefer);
    args[0] = (last << 6) + _trailz(m) + span - 1;
  }
  // If we can sort out of place, should we?  In the OVERLAP case,
  // definitely.  In the DISJOINT case, probably.  Otherwise yes,
  // because it gives us more ways to make progress.
  args[1] = (task->flags & USORT_AMPLETARGET) ||
    (scratch_size_max(task) >= task->n_items * task->s_item);
  return NULL;
}

static const char*
presort_configure(const usort_task_t* task, const int64_t args[],
                  void** p_parms, usort_task_t* subtasks[])
{
  presort_parms_t* parms = malloc(sizeof(presort_parms_t));
  *p_parms = parms;
  if (parms) {
    // Decide on the data motion.  Given a choice between sorting into
    // the final target or into the scratch, we choose the scratch.
    bool mobile = (task->flags & USORT_DISJOINT);
    bool ample = (task->flags & USORT_AMPLETARGET);
    bool early_mobile = args[1];
    bool enough = (scratch_size_max(task) >= task->n_items * task->s_item);
    location_t middle = early_mobile ? (enough ? loc_WORK : loc_TARGET) : loc_SOURCE;

    parms->where = middle;
    bool realign = (middle == loc_TARGET) && task_must_realign(task);
    bool late_mobile = (middle == loc_WORK) || (middle == loc_SOURCE && mobile);

    // The patterns are:
    // 1. source --[target?]-> work --[source?]-> target    (enough)
    // 2. source --[work]--> target --[source]-> target  (ample && !enough)
    // 3. source --[target?]-> source --[work]-> target  (!ample && !enough)
    //
    // In cases 1 and 3, if source and target are not disjoint, we
    // must use the designated work space for both phases.  In case 2,
    // we must use it for the first phase.  Otherwise we have some
    // choices to make.  In case 1, we can use either subwork/subwork or
    // target/source for scratch.  In case 2, we can use either work or
    // source in the second phase.
    //
    // How shall we decide?  Pick the space that is larger when we have
    // the maximum number of items.  Guaranteed space is better in general,
    // but not when it might be less than the array size.

    size_t s_source = task->n_items * task->s_item;
    size_t s_target = task->n_items * task->s_output;
    size_t s_subwork = scratch_size_max(task) - (enough ? s_source : 0);
    parms->use_target = mobile && (parms->where != loc_TARGET) && (s_target > s_subwork);
    parms->use_source = mobile && (parms->where != loc_SOURCE) && (s_source > s_subwork);

    // Start building the subtasks
    memcpy(subtasks[0], task, task_size(task));
    memcpy(subtasks[1], task, task_size(task));
    subtasks[0]->n_counted = 0;
    subtasks[0]->n_thumb = 0;
    subtasks[0]->flags &= ~(USORT_COMPRESS | USORT_DISTRIBUTE | USORT_KILLUNIQUES);
    subtasks[0]->s_output = task->s_item;
    subtasks[1]->flags |= USORT_STABLE;

    // Record the data motion
    task_set_motion(subtasks[0], early_mobile, true, false);
    task_set_motion(subtasks[1], late_mobile, ample || !mobile,
                    (!early_mobile && (task->flags & USORT_OVERLAP)) || realign);
    for (int i = 0; i <= 1; i++)
      if (i ? parms->use_source : parms->use_target) {
        subtasks[i]->s_scratch = 0;
        subtasks[i]->s_extra = (i == 0 && !ample) ? task->s_output : task->s_item;
      }
      else if (parms->where == loc_WORK) {
        size_t s_deduct = MIN(task->s_item, task->s_extra);
        subtasks[i]->s_extra -= s_deduct;
        subtasks[i]->s_scratch -= task->n_items * (task->s_item - s_deduct);
      }

    // Split the mask into two parts according to the location
    int64_t split = args[0];
    int64_t n_words = task->n_words;
    int64_t i_word = split >> 6;
    for (int64_t i = 0; i < n_words; i++) {
      uint64_t high = (i < i_word) ? ~UINT64_C(0) :
        (i > i_word) ? UINT64_C(0) : _maskl(63 - (split & 63));
      subtasks[0]->mask[i] = task->mask[i] &~ high;
      subtasks[1]->mask[i] = task->mask[i] & high;
    }
    parms->n_low = mask_density(subtasks[0]);
    parms->n_high = mask_density(subtasks[1]);

    // If we have too many counts (this shouldn't happen, because it
    // would mean we counted across a gap), throw them away because
    // presort_execute() doesn't consolidate counts.
    if (subtasks[1]->n_counted > parms->n_high)
      subtasks[1]->n_counted = 0;
  }
  return NULL;
}

static int64_t
presort_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
                const uint64_t* counts, uint64_t* thumb)
{
  presort_parms_t* parms = plan->parameters;
  void* subwork = (char*)work + (parms->where == loc_WORK ? n * plan->task->s_item : 0);

  // First phase
  void* intermed = parms->where == loc_SOURCE ? source :
    (parms->where == loc_TARGET ? task_realign(plan->task, target) : work);
  void* scratch = parms->use_target ? target : subwork;
  n = usort_execute(plan->subplans[0], n, source, intermed, scratch, NULL, NULL);
  if (n < 0)
    return n;

  // Second phase
  scratch = parms->use_source ? source : subwork;
  n = usort_execute(plan->subplans[1], n, intermed, target, scratch, counts, thumb);
  return n;
}

static void
presort_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  presort_parms_t* parms = plan->parameters;
  (*printer)(stream, "presort(low %d using %s, then %d using %s)",
             (int) parms->n_low, (parms->use_target ? "target" : "work"),
             (int) parms->n_high, (parms->use_source ? "source" : "work"));
}

UGLOBAL const usort_tactic_t usort_tactic_Presort =
  { "presort", 2, 2, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                      USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &presort_consider, &presort_configure, &presort_execute, &presort_print };
