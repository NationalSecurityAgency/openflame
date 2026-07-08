// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Tactic "almost", given a uniform sorting task, sorts on the
// high bits of the mask and then solves a nearly sorted subproblem
// (or multiple subproblems in the parallel case).

#include <string.h>
#include "private.h"

typedef struct almost_parms {
  int n_high;        // number of high bits to sort on
  int power;         // how many counts do we need for second phase?
  location_t where;  // where does intermediate data go?
  bool use_target;   // does early sorting use target for scratch?
} almost_parms_t;

// Arguments: args[0] = n_high >= MAX(task->n_counted,task->n_thumb)

static const char*
almost_consider(const usort_task_t* task, int64_t args[])
{
  if (!(task->flags & USORT_UNIFORM))
    return "sorting must be uniform";
  // Refuse the task if the subsorts cannot be concurrent.  The problem
  // arises if there are multiple threads, the subsorts involve compression,
  // and we are forced to do everything in place.
  bool oop = (task->flags & USORT_AMPLETARGET) ||
    (scratch_size_max(task) >= task->n_items * task->s_item);
  if (task->n_threads > 1 && (task->flags & USORT_COMPRESS) && !oop)
    return "subsorts would be serialized";

  // If not killing, aim for 1 to 2 items per pocket.
  // If killing, aim for 1/16 to 1/8 items per pocket.
  int n_high = (task->flags & USORT_KILLUNIQUES ? 67 : 63) - _leadz(task->x_items);
  n_high = MAX3(n_high, task->n_counted, task->n_thumb);
  if (n_high >= mask_density(task) && !(task->flags & USORT_COMPRESS))
    return "final sort would be null";
  args[0] = n_high;

  return NULL;
}

static const char*
almost_configure(const usort_task_t* task, const int64_t args[],
                 void** p_parms, usort_task_t* subtasks[])
{
  almost_parms_t* parms = malloc(sizeof(almost_parms_t));
  *p_parms = parms;
  if (parms) {
    parms->n_high = args[0];
    int n_threads = task->n_threads;
    // If n_threads is not a power of 2, find the smallest power 2^k
    // such that waste := n_threads - (2^k % n_threads) < (2^k)/4
    int power = FLOOR_LOG2(2*n_threads - 1);
    if (1<<power > n_threads && 5<<power <= 8*n_threads)
      power += 1 + (2<<power > 3*n_threads) + (5<<power < 6*n_threads);
    int run = mask_initial_run(task);
    power = MIN3(power, run, parms->n_high);
    parms->power = power;

    // Decide on the data motion.  Sort into the target unless it's not
    // ample or the final sort involves parallel compression, because
    // nearsort is happy to work in place.
    bool disjoint = (task->flags & USORT_DISJOINT);
    bool ample = (task->flags & USORT_AMPLETARGET);
    bool enough = scratch_size_max(task) >= task->n_items * task->s_item;
    bool squeeze = (task->n_threads > 1) && (task->flags & USORT_COMPRESS);
    bool stuck = disjoint && !ample;
    location_t middle = (!squeeze && !stuck) ? loc_TARGET : (enough ? loc_WORK : loc_SOURCE);

    parms->where = middle;
    parms->use_target = disjoint && (middle != loc_TARGET);
    bool realign = (middle == loc_TARGET) && task_must_realign(task);

    // Build the subtasks
    memcpy(subtasks[0], task, task_size(task));
    memcpy(subtasks[1], task, task_size(task));
    subtasks[0]->flags &= ~(USORT_COMPRESS | USORT_DISTRIBUTE);
    subtasks[0]->s_output = task->s_item;
    subtasks[0]->n_thumb = MAX(task->n_thumb, power);
    mask_truncate(parms->n_high, task->n_words, subtasks[0]->mask);
    subtasks[1]->flags &= ~USORT_KILLUNIQUES;
    // Sadly, the following code duplicates part of partition_init_subtask()
    subtasks[1]->x_items = task->x_items >> power;
    uint64_t six_sigma = subtasks[1]->x_items + usort_oversqrt(36 * task->x_items >> power);
    subtasks[1]->n_items = MIN(task->n_items, six_sigma);
    subtasks[1]->n_threads = 1;
    subtasks[1]->n_sorted = parms->n_high - power;
    subtasks[1]->n_counted = MAX(0, task->n_counted - power);
    subtasks[1]->n_thumb = 0;
    if (power > 0) {
      usort_bitfield_t field = mask_top_field(task, power);
      subtasks[1]->mask[field.low >> 6] ^= _maskr(power) << (field.low & 63);
    }

    // Record the data motion and the scratch space
    task_set_motion(subtasks[0], (middle == loc_WORK) || (middle == loc_TARGET && disjoint),
                    true, (middle == loc_TARGET) && (task->flags & USORT_OVERLAP));
    task_set_motion(subtasks[1], (middle == loc_WORK) || (middle == loc_SOURCE && disjoint),
                    (middle == loc_WORK) && ample && power == 0,
                    ((middle == loc_SOURCE) && (task->flags & USORT_OVERLAP)) || realign);
    // Sadly, the following code duplicates part of presort_configure()
    if (parms->use_target) {
      subtasks[0]->s_scratch = 0;
      subtasks[0]->s_extra = ample ? task->s_item : task->s_output;
    }
    else if (parms->where == loc_WORK) {
      size_t s_deduct = MIN(task->s_item, task->s_extra);
      subtasks[0]->s_extra -= s_deduct;
      subtasks[0]->s_scratch -= task->n_items * (task->s_item - s_deduct);
    }
    // For simplicity, forget about scratch for the second sort
    subtasks[1]->s_scratch = 0;
    subtasks[1]->s_extra = 0;
  }
  return NULL;
}

static int64_t
almost_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
               const uint64_t* counts, uint64_t* thumb)
{
  const usort_task_t* task = plan->task;
  almost_parms_t* parms = plan->parameters;

  // Thumb index needed for second phase
  int64_t power = parms->power;
  uint64_t local[1 << power];
  uint64_t* subthumb = (task->n_thumb < power) ? local : thumb;
  local[0] = 0;

  // First phase
  void* intermed = (parms->where == loc_SOURCE) ? source :
    (parms->where == loc_TARGET ? task_realign(task, target) : work);
  void* subwork = (char*)work + (parms->where == loc_WORK ? n * task->s_item : 0);
  void* scratch = parms->use_target ? target : subwork;
  n = usort_execute(plan->subplans[0], n, source, intermed, scratch, counts, subthumb);
  if (n < 0)
    return n;

  // Deal with the thumb index if necessary
  if (task->n_thumb > 0 && task->n_thumb < power)
    thumb_decimate(power, local, task->n_thumb, thumb);

  // Second phase: first obtain counts if necessary
  if (power > 0) {
    counts_from_thumb(plan->subplans[0]->task->n_thumb, subthumb, n,
                      (task->flags & USORT_REVERSE) != 0, power, local);
    return concurrent_subsorts(plan, plan->subplans[1], power, local, false, 0,
                               intermed, target, NULL, counts, NULL, NULL, NULL);
                               
  }
  else
    return usort_execute(plan->subplans[1], n, intermed, target, NULL, counts, NULL);
}

static void
almost_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  almost_parms_t* parms = plan->parameters;
  const char* places[] =
    { [loc_SOURCE] = "source", [loc_TARGET] = "target", [loc_WORK] = "work" };
  (*printer)(stream, "almost(%d bits, into %s, 2^%d pieces)",
             parms->n_high, places[parms->where], parms->power);
}

UGLOBAL const usort_tactic_t usort_tactic_Almost =
  { "almost", 1, 2, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                     USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &almost_consider, &almost_configure, &almost_execute, &almost_print };
