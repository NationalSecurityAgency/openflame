// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: This file contains two serial leaf tactics, one of which
// is just a wrapper around old usort code.


#include <string.h>
#include "private.h"


/*** KILLSORT ***/

// Arguments: [0] = number of bits to hash on

typedef struct killsort_parms {
  usort_bitfield_t field;
  cull_uniques_f* culler;
} killsort_parms_t;

static const char*
killsort_consider(const usort_task_t* task, int64_t args[])
{
  if (task->n_threads > 1)
    return "too many threads";
  if (!(task->flags & USORT_KILLUNIQUES) || !(task->flags & USORT_UNIFORM))
    return "options do not include killuniques and uniform";

  // Decide how many bits we want to hash on.
  int span = 67 - _leadz(task->x_items);
  int run = mask_initial_run(task);
  span = MIN(span, run);
  if (span < 10 || (task->x_items >> span-1) > 0)
    return "not enough contiguous bits to hash on";
  if (!(8 * usort_private_cache_bytes() >> span))
    return "hash table would be too large";

  // The scratch space needed is s_hash + 2 * (actual number of items).
  size_t s_align = (task->s_item | 8) & -(task->s_item | 8);
  size_t s_hash = ((size_t)1 << span-3) + (8 - s_align);
  size_t s_dupes = 2 * task->n_items;
  if (s_hash > task->s_scratch || s_hash + s_dupes > scratch_size_max(task))
    return "insufficient scratch space";

  args[0] = span;
  return NULL;
}

// Rather than estimating the mean number of items, we estimate the
// variance, which is larger by about a factor of 2.  This should
// prevent problems with subsorts.
static int64_t
estimate_variance(uint64_t x, int64_t scale)
{
  int64_t v;
  // Compute 2y^2 - (1/2)y^3 - (1/2)y^4 where y = x * 0.5^scale,
  // and multiply by 2^scale.  We use fixed point arithmetic in which
  // a real value z is represented by z * 2^scale.
  v = (INT64_C(1) << scale-1) + (x >> 1);          // 1/2 + y/2
  v = (INT64_C(1) << scale+1) - (x * v >> scale);  // 2 - (1/2)y - (1/2)y^2
  v = (x * v >> scale) + 1;                        // 2y - (1/2)y^2 - (1/2)y^3
  v = (x * v >> scale) + 1;                        // 2y^2 - (1/2)y^3 - (1/2)y^4
  return v;
}

static const char*
killsort_configure(const usort_task_t* task, const int64_t args[],
                   void** p_parms, usort_task_t* subtasks[])
{
  killsort_parms_t* parms = malloc(sizeof(killsort_parms_t));
  *p_parms = parms;
  if (parms) {
    parms->field = mask_top_field(task, args[0]);
    parms->culler = usort_codelet_cull_uniques(task, parms->field);

    usort_task_t* subtask = subtasks[0];
    memcpy(subtask, task, task_size(task));
    subtask->flags &= ~USORT_KILLUNIQUES;
    subtask->x_items = estimate_variance(task->x_items, args[0]);
    subtask->n_counted = 0;  // culling invalidates counts!
  }
  return NULL;
}

static int64_t
killsort_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
                 const uint64_t* ignore, uint64_t* thumb)
{
  const killsort_parms_t* parms = plan->parameters;
  uint64_t* ht = (uint64_t*) usort_align(work, sizeof(uint64_t));
  int64_t n_hash = INT64_C(1) << (parms->field.span - 6);
  memset(ht, 0, n_hash * sizeof(uint64_t));
  uint32_t* dupes = (uint32_t*) (ht + n_hash);
  n = (*parms->culler)(n, parms->field, source, ht, dupes, source, plan->task->s_item);
  return usort_execute(plan->subplans[0], n, source, target, work, NULL, thumb);
}

static void
killsort_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  const killsort_parms_t* parms = plan->parameters;
  (*printer)(stream, "killsort(%d)", parms->field.span);
}

// Killsorting is stable!
UGLOBAL const usort_tactic_t usort_tactic_killsort =
  { "killsort", 1, 1, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                       USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &killsort_consider, &killsort_configure, &killsort_execute, &killsort_print };


/*** NEARSORT ***/

typedef struct nearsort_parms {
  location_t where;      // where are we putting the output?
  near_sort_f* tweaker;
} nearsort_parms_t;

static const char*
nearsort_consider(const usort_task_t* task, int64_t args[])
{
  // If the number of items is small enough, just execute serially
  if (((task->x_items >> task->n_sorted) > 32 && !(task->flags & USORT_NEARLYSORTED))
      || (task->n_threads > 1 && task->n_items > 1024))
    return "too many items for efficiency";
  return NULL;
}

static const char*
nearsort_configure(const usort_task_t* task, const int64_t args[],
                   void** p_parms, usort_task_t* subtasks[])
{
  nearsort_parms_t* parms = malloc(sizeof(nearsort_parms_t));
  *p_parms = parms;
  if (parms) {
    parms->tweaker = usort_codelet_near_sort(task, task->mask);
    bool disjoint = (task->flags & USORT_DISJOINT);
    bool ample = (task->flags & USORT_AMPLETARGET);
    bool realign = task_must_realign(task);
    // If we would have to realign the target pointer, stay within the source
    bool stay = (disjoint && !ample) || realign;
    parms->where = stay ? loc_SOURCE : loc_TARGET;
    if ((task->flags & USORT_COMPRESS) || task->n_thumb > 0) {
      usort_task_t* subtask = subtasks[0];
      memcpy(subtask, task, task_size(task));
      subtask->flags &= ~USORT_NEARLYSORTED;
      task_set_motion(subtask, disjoint && stay, ample && stay,
                      (task->flags & USORT_OVERLAP) && stay);
      subtask->n_sorted = mask_density(task);
      subtask->s_scratch = 0;
      subtask->s_extra = 0;
    }
  }
  return NULL;
}

static int64_t
nearsort_execute(usort_plan_t* plan,
                 int64_t n, void* source, void* target, void* work,
                 const uint64_t* counts, uint64_t* thumb)
{
  const usort_task_t* task = plan->task;
  const nearsort_parms_t* parms = plan->parameters;
  void* intermed = (parms->where == loc_SOURCE) ? source : target;
  parms->tweaker(n, source, intermed, task->mask, codelet_info(task));
  if (plan->subplans[0])
    n = usort_execute(plan->subplans[0], n, intermed, target, NULL, counts, thumb);
  return n;
}

static void
nearsort_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  const nearsort_parms_t* parms = plan->parameters;
  (*printer)(stream, "nearsort(%s)", (parms->where == loc_SOURCE ? "source" : "target"));
}

UGLOBAL const usort_tactic_t usort_tactic_nearsort =
  { "nearsort", 0, 1, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                       USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &nearsort_consider, &nearsort_configure, &nearsort_execute, &nearsort_print };
