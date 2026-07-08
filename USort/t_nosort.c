// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Tactic "nosort" is a serial tactic that handles final
// indexing, data motion, and/or compression.  (Someday it could
// also eliminate all remaining unique keys if desired.)


#include <string.h>
#include "private.h"

typedef struct nosort_parms {
  build_index_f* indexer;
  usort_bitfield_t field;
  trim_bytes_f* squeezer;
} nosort_parms_t;

static const char*
nosort_consider(const usort_task_t* task, int64_t args[])
{
  if (task->n_sorted != mask_density(task))
    return "this tactic cannot sort";
  if (!(task->flags & (USORT_OVERLAP | USORT_DISJOINT)) &&
      task->n_thumb == 0 && task->s_output == task->s_item)
    return "nothing to do";
  return NULL;
}

static const char*
nosort_configure(const usort_task_t* task, const int64_t args[],
                 void** p_parms, usort_task_t* subtasks[])
{
  nosort_parms_t* parms = calloc(1, sizeof(nosort_parms_t));
  *p_parms = parms;
  if (parms) {
    int span = task->n_thumb;
    if (span > task->n_counted) {
      parms->field = mask_top_field(task, span);
      parms->indexer = usort_codelet_build_index(task, parms->field);
    }
    if (task->s_output < task->s_item)
      parms->squeezer = usort_codelet_trim_bytes(task, task->s_item - task->s_output, false);
  }
  return NULL;
}

static int64_t
nosort_execute(usort_plan_t* plan, int64_t n, void* source, void* target, void* work,
               const uint64_t* counts, uint64_t* thumb)
{
  const nosort_parms_t* parms = plan->parameters;
  const usort_task_t* task = plan->task;

  // STEP 0: kill all uniques (not implemented)
  // STEP 1: indexing
  int n_thumb = task->n_thumb;
  if (n_thumb > 0 && thumb != NULL) {
    if (task->n_counted >= n_thumb)
      counts_to_thumb(task->n_counted, counts, (task->flags & USORT_REVERSE) != 0,
                      n_thumb, thumb);
    else
      parms->indexer(n, source, parms->field, 0, _maskr(n_thumb), thumb,
                     codelet_info(task));
  }

  // STEP 2: Move and/or compress
  size_t s_loss = task->s_item - task->s_output;
  if (s_loss > 0) {
    parms->squeezer(n, s_loss, source, target, task->s_output);
  }
  else if (task->flags & USORT_DISJOINT)
    memcpy(target, source, n * task->s_item);
  else if ((task->flags & USORT_OVERLAP) && target != source)
    memmove(target, source, n * task->s_item);

  return n;
}

static void
nosort_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  const nosort_parms_t* parms = plan->parameters;
  (*printer)(stream, "nosort(%d)", parms->field.span);
}

UGLOBAL const usort_tactic_t usort_tactic_nosort =
  { "nosort", 0, 0, (USORT_KILLUNIQUES | USORT_AMPLETARGET | USORT_COMPRESS |
                     USORT_DISJOINT | USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &nosort_consider, &nosort_configure, &nosort_execute, &nosort_print };
