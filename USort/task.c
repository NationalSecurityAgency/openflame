// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Implements internal functions for manipulating sorting tasks.


#include <stdarg.h>
#include <string.h>
#include "private.h"

PRIVATE size_t
task_size(const usort_task_t* task)
{
  return sizeof(usort_task_t) + task->n_words * sizeof(uint64_t);
}

PRIVATE usort_task_t*
task_copy(const usort_task_t* task)
{
  size_t s_task = task_size(task);
  return memcpy(malloc(s_task), task, s_task);
}

PRIVATE void
task_normalize_flags(usort_task_t* task)
{
  task->flags &= ~USORT_COMPRESS;
  if (task->s_output < task->s_item)
    task->flags |= USORT_COMPRESS;
  if (!(task->flags & USORT_DISJOINT))
    task->flags &= ~USORT_AMPLETARGET;
  else if (!(task->flags & USORT_COMPRESS))
    task->flags |= USORT_AMPLETARGET;
  task->m_align = proper_alignment(task->s_item, !(task->flags & USORT_FULLYALIGNED)) - 1;
}

PRIVATE bool
task_need_ample(const usort_task_t* task)
{
  return (task->flags & USORT_STABLE);
}

PRIVATE bool
task_must_realign(const usort_task_t* task)
{
  bool lax = !(task->flags & USORT_FULLYALIGNED);
  return (task->flags & (USORT_DISJOINT | USORT_OVERLAP)) &&
    (proper_alignment(task->s_item, lax) > proper_alignment(task->s_output, lax));
}

PRIVATE void
task_set_motion(usort_task_t* task, bool disjoint, bool ample, bool overlap)
{
  task->flags &= ~(USORT_DISJOINT | USORT_OVERLAP | USORT_AMPLETARGET);
  if (disjoint)
    task->flags |= USORT_DISJOINT;
  if (disjoint && (!(task->flags & USORT_COMPRESS) || ample))
    task->flags |= USORT_AMPLETARGET;
  if (!disjoint && overlap)
    task->flags |= USORT_OVERLAP;
}

PRIVATE void
task_print(printer_f* printer,
           void* stream,
           const usort_task_t* task,
           int verbosity,
           int indent)
{
  (*printer)(stream, "%" PRId64, task->x_items);
  if (task->n_items != task->x_items)
    (*printer)(stream, " (up to %" PRId64 ")", task->n_items);
  (*printer)(stream, " %u-byte items", task->s_item);
  if (task->s_output != task->s_item)
    (*printer)(stream, " (=> %u)", task->s_output);
  (*printer)(stream, " on %d threads using %zu", task->n_threads, task->s_scratch);
  if (task->s_extra > 0)
    (*printer)(stream, " + %u/item", task->s_extra);
  (*printer)(stream, " scratch\n");

  (*printer)(stream, "%*sunder mask", indent, " ");
  for (int64_t i = 0; 8*i < task->s_item; i++)
    (*printer)(stream, (task->mask[i] ? " %016" PRIx64 : " %" PRIx64), task->mask[i]);
  (*printer)(stream, "\n");

  if (verbosity > 0)
    (*printer)(stream, "%*shaving sorted on %d bits, counted %d bits, indexing on %d bits\n",
               indent, " ", task->n_sorted, task->n_counted, task->n_thumb);

  (*printer)(stream, "%*sflags:", indent, " ");
  for (int64_t i = 0; (UINT64_C(1)<<i) <= USORT_TASKFLAGS; i++) {
    uint64_t flag = UINT64_C(1)<<i;
    if (task->flags & flag) {
      const char* name = NULL;
      if      (flag == USORT_UNIFORM) name = "uniform";
      else if (flag == USORT_BIGPAGES) name = "bigpages";
      else if (flag == USORT_KILLUNIQUES) name = "killuniques";
      else if (flag == USORT_AMPLETARGET) name = "ample";
      else if (flag == USORT_COMPRESS) name = "compress";
      else if (flag == USORT_DISJOINT) name = "disjoint";
      else if (flag == USORT_DISTRIBUTE) name = "distribute";
      else if (flag == USORT_FULLYALIGNED) name = "aligned";
      else if (flag == USORT_OVERLAP) name = "overlap";
      else if (flag == USORT_REVERSE) name = "reverse";
      else if (flag == USORT_STABLE)  name = "stable";
      else if (flag == USORT_GENERIC) name = "generic";
      else if (flag == USORT_NEARLYSORTED) name = "near";
      if (name != NULL)
        (*printer)(stream, " %s", name);
    }
  }
  (*printer)(stream, "\n");
}

PRIVATE int
fprintf_adapter(void* stream, const char* format, ...)
{
  int n;
  va_list args;
  va_start(args, format);
  n = vfprintf((FILE*)stream, format, args);
  va_end(args);
  return n;
}
