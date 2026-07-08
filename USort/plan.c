// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Functions for creating, printing, and destroying sorting plans.
// Plan creation currently uses heuristics rather than optimization.


#include <stdarg.h>
#include "private.h"
#define USORT_FINAL_BITS (1)

UGLOBAL const void* usort_noparameters = (void*) &usort_noparameters;


/*** PLANNER FUNCTIONS ***/

// Create a submask consisting of at most the top lg(n) bits of the mask
static void
usort_create_submask(usort_task_t* task, int n_words, uint64_t submask[])
{
  for (int i = 0; i < n_words; i++)
    submask[i] = task->mask[i];
  if (task->flags & USORT_UNIFORM) {
    // Figure out which bits we want to sort on before repacking
    int n_bits = mask_density(task);
    int span = MAX(1, (64 - USORT_FINAL_BITS) - _leadz(task->x_items));
    if (span < n_bits) {
      n_bits = span;
      mask_truncate(n_bits, n_words, submask);
    }
  }    
}


/*** CREATION ***/

// Heuristic for deciding whether to centrifuge
static bool
want_centrifuge(usort_task_t* task, int n_words, uint64_t submask[])
{
  if (task->flags & USORT_UNIFORM) {
    // In the uniform case, centrifuge unless the submask consists of a
    // single run in word 0 or word 1.
    return !(submask[0] ? (word_runs(submask[0]) == 1)
             : (submask[1] && word_runs(submask[1]) == 1));
  }
  else {
    // In the nonuniform case, centrifuge if it saves at least 2 runs,
    // counting a zero word as one run if there is a later nonzero word.
    int n_runs = mask_runs(n_words, task->mask)
               + mask_gaps(n_words, task->mask);
    int n_bits = mask_density(task);
    return (n_runs >= (n_bits+63 >> 6) + 2);
  }
}

// Try a tactic; return true on success, false on failure
static bool
try_tactic(usort_task_t* task,
           const usort_tactic_t* tactic,
           const usort_tactic_t** p_tactic,
           int64_t args[],
           int verbosity)
{
  for (int i = 0; i < tactic->n_args; i++)
    args[i] = 0;
  if (verbosity)
    printf("trying %s...", tactic->name);
  const char* error;
  if (task->flags & USORT_CRUCIALFLAGS & ~tactic->understand)
    error = "doesn't support a crucial option";
  else
    error = tactic->consider(task, args);
  if (verbosity)
    printf("%s\n", (error ? error : "ok"));
  if (error == NULL)
    *p_tactic = tactic;
  return (error == NULL);
}

static int64_t
usort_plan_choose_tactic(usort_task_t* task,
                         const usort_tactic_t** p_tactic,
                         int64_t args[],
                         int verbosity)
{
#define TRY(T,FORCE) \
  do { if (try_tactic(task, &(T), p_tactic, args, verbosity)) return 0; \
    else if (FORCE) return USORT_UNIMPLEMENTED; } while (0)

  // If there is no sorting to perform, then there is no choice
  if (task->n_sorted == mask_density(task))
    TRY(usort_tactic_nosort, 1);

  // If the array is small enough or sorted enough, just finish it
  TRY(usort_tactic_nearsort, 0);

  // Compute the relevant portion of the mask
  int n_words = task->n_words;
  uint64_t submask[n_words];
  usort_create_submask(task, n_words, submask);

  // Decide if it makes sense to centrifuge
  if (want_centrifuge(task, n_words, submask))
    TRY(usort_tactic_Centrifuge, 0);

  // Currently we have no efficient stable in-place methods
  size_t s_total = task->s_item * task->n_items;
  bool stable = (task->flags & USORT_STABLE);
  bool ample = (task->flags & USORT_AMPLETARGET);
  bool oop_ok = ample || (scratch_size_max(task) >= s_total);
  if (stable && !oop_ok)
    return USORT_CANNOTFIT;

  bool uniform = (task->flags & USORT_UNIFORM);
  bool killing = uniform && (task->flags & USORT_KILLUNIQUES);
  size_t s_ideal = usort_cache_per_core() / 2;

  // Try our efficient tactics first
  if (task->n_threads == 1 && oop_ok && s_total <= s_ideal) {
    if (killing)
      TRY(usort_tactic_killsort, 0);
    else {
      if (uniform) {
        TRY(usort_tactic_uniform, 0);
        TRY(usort_tactic_Almost, 0);
      }
      TRY(usort_tactic_nonuniform, 0);
    }
  }

  // Either partition or presort, depending on circumstances.
  // Always partition if one partitioning step will finish the job.
  if (uniform || (mask_runs(task->n_words, task->mask) == 1 &&
                  mask_density(task) <= usort_preferred_power(task, !ample))) {
    if (task->n_threads == 1 && task->n_counted == 0)
      TRY(usort_tactic_Precount, 1);
    if (oop_ok)
      TRY(usort_tactic_Mobile_Partition, 0);
    if ((task->n_threads >> task->n_counted) > 1 &&
        task->n_counted < mask_initial_run(task))
      TRY(usort_tactic_Precount, 1);
    TRY(usort_tactic_Sessile_Partition, 1);
  }
  else {
    if (oop_ok && mask_first_word(task) < mask_last_word(task))
      TRY(usort_tactic_Presort, 1);
    if (task->n_threads == 1)
      TRY(usort_tactic_nonuniform, 0);
    if (oop_ok)
      TRY(usort_tactic_Mobile_Split, 0);
    TRY(usort_tactic_Sessile_Split, 1);
  }

#undef TRY
  return USORT_UNIMPLEMENTED;
}

// In case of success, the task will be absorbed into the plan;
// it will not be duplicated.
PRIVATE int64_t
plan_create_standard(usort_sorter_t* sorter,
                     usort_task_t* task,
                     usort_plan_t** p_plan,
                     int depth,
                     int verbosity)
{
  usort_plan_t x = { sorter, depth };
  int64_t arguments[TACTIC_ARGS];
  int64_t error;
  *p_plan = NULL;

  if (depth > 100)
    return USORT_RECURSION;

  // Avoid multithreading small tasks.  We don't really know how
  // small is too small, so just make a reasonable guess.
  if (!(sorter->options & USORT_MINDLESS) && !(task->x_items >> 12))
    task->n_threads = 1;

  if (verbosity > 0) {
    printf("trying to create plan for this task at depth %d:\n", depth);
    task_print(&fprintf_adapter, (void*)stdout, task, 1, 2);
  }
  error = usort_plan_choose_tactic(task, &x.tactic, arguments, verbosity);
  if (verbosity > 0) {
    if (error < 0)
      printf("result = %" PRId64 "\n\n", error);
    else {
      int n = x.tactic->n_args;
      printf("tactic = %s(", x.tactic->name);
      for (int i = 0; i < n; i++)
        printf("%" PRId64 "%s", arguments[i], (i+1 < n ? "," : ""));
      printf(")\n\n");
    }
  }
  if (error < 0)
    return error;

  // This code assumes that a task is never reduced to a subtask with a
  // larger mask (in terms of n_words).  Some space is wasted if the
  // mask is smaller.
  int n = x.tactic->n_sub;
  size_t s_task = task_size(task);
  usort_task_t* subtasks[PLAN_SUBPLANS] = { NULL, NULL, NULL, NULL };
  for (int i = 0; i < n; i++)
    if ((subtasks[i] = calloc(1, s_task)) == NULL)
      goto failed;

  // Configure the tactic and deal with various failure situations.
  const char* message;
  message = x.tactic->configure(task, arguments, &x.parameters, subtasks);
  if (message == NULL && x.parameters == NULL) {
    message = "memory allocation failed";
    error = USORT_OUTOFMEMORY;
  }
  if (message) {
    if (verbosity > 0)
      printf("tactic failure: %s\n", message);
    if (error >= 0)
      error = USORT_BADTACTIC;
    goto failed;
  }

  // The configure method can zero out a subtask to indicate that the
  // subtask is a no-op.  Subtasks are initialized to all-zero above.
  for (int i = 0; i < n; i++)
    if (subtasks[i]->n_items > 0) {
      if (verbosity > 1)
        printf("considering subplan #%d\n", i);
      subtasks[i]->n_words = mask_words(subtasks[i]);
      task_normalize_flags(subtasks[i]);
      error = plan_create_standard(sorter, subtasks[i], &x.subplans[i],
                                   depth+1, verbosity);
      if (verbosity > 1)
        printf("done with subplan #%d\n", i);
      if (error < 0)
        goto failed;
    }
    else {
      free(subtasks[i]);
      subtasks[i] = NULL;
    }

  x.task = task;
  usort_plan_t* plan = malloc(sizeof(usort_plan_t));
  if (plan == NULL)
    goto failed;
  *plan = x;
  *p_plan = plan;
  return 0;

  // In case of failure, tear everything down (except the inputs)
 failed:
  if (x.parameters != &usort_noparameters)
    free(x.parameters);
  for (int i = 0; i < n; i++)
    if (x.subplans[i])
      plan_destroy(x.subplans[i]);
    else if (subtasks[i])
      free(subtasks[i]);
  return (error < 0) ? error : USORT_OUTOFMEMORY;
}

  
PRIVATE int64_t
plan_optimize(usort_sorter_t* sorter,
              usort_task_t* task,
              usort_plan_t** p_plan)
{
  // Ideally, this function would be used only when
  // (task->flags & USORT_FASTADVICE), and otherwise we would
  // do a more careful optimization.

  bool hard = (task->n_threads > 1) || (task->flags & USORT_STABLE)
    || (mask_runs(task->n_words, task->mask) > 1);
  size_t s_array = task->n_items * task->s_item;
  size_t s_ideal = task->n_threads * (usort_cache_per_core() / 2);
  size_t s_need = (hard && s_array > s_ideal) ? s_array : s_ideal;
  task->s_scratch = MIN(task->s_scratch, s_need);

  return plan_create_standard(sorter, task, p_plan, 0, 0);
}


/*** PROFILING ***/

#if ENABLE_PROFILING

static int
memprintf_adapter(void* stream, const char* format, ...)
{
  va_list args;
  va_start(args, format);
  size_t n = vsnprintf(NULL, 0, format, args);
  va_end(args);

  char** handle = stream;
  int length = *handle ? strlen(*handle) : 0;
  *handle = realloc(*handle, length + n + 1);

  va_start(args, format);
  vsnprintf(*handle + length, n + 1, format, args);
  va_end(args);
  return n;
}

PRIVATE int
plan_prepare_timers(usort_plan_t* plan, int label)
{
  if (plan != NULL && plan->name == NULL) {
    char* string = NULL;
    plan->tactic->print(&memprintf_adapter, (void*)&string, plan);
    plan->name = string;
    plan->number = label++;

    int n = plan->tactic->n_sub;
    for (int i = 0; i < n; i++)
      if (plan->subplans[i] != NULL)
        label = plan_prepare_timers(plan->subplans[i], label);
  }
  return label;
}

#endif


/*** PRINTING ***/

PRIVATE void
plan_print(printer_f* printer,
           void* stream,
           usort_plan_t* plan,
           int verbosity,
           int indent)
{
  if (verbosity > 0) {
    (*printer)(stream, "%*stask: ", indent, "");
    task_print(printer, stream, plan->task, verbosity-1, indent+6);
  }
  const usort_tactic_t* tactic = plan->tactic;
  (*printer)(stream, "%*stactic ", indent , "");
  tactic->print(printer, stream, plan);
  (*printer)(stream, "\n");
  for (int i = 0; i < tactic->n_sub; i++) {
    usort_plan_t* subplan = plan->subplans[i];
    if (subplan != NULL) {
      if (verbosity > 0)
        (*printer)(stream, "%*s%d:\n", indent, "", i);
      plan_print(printer, stream, subplan, verbosity, indent+2);
    }
  }
}

void
usort_print_plan(FILE* stream,
                 usort_plan_t* plan,
                 int verbosity)
{
  plan_print(&fprintf_adapter, (void*)stream, plan, verbosity, 0);
}


/*** DESTRUCTION ***/

PRIVATE void
plan_destroy(usort_plan_t* plan)
{
  if (plan == NULL)
    return;
  int n = plan->tactic->n_sub;
  for (int i = 0; i < n; i++)
    plan_destroy(plan->subplans[i]);
  free((void*) plan->task);
  if (plan->parameters != &usort_noparameters)
    free(plan->parameters);
#if ENABLE_PROFILING
  free((void*) plan->name);
#endif
  free(plan);
}
