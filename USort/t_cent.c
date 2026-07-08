// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Serial and parallel tactic "centrifuge" that permutes key
// bits into the leading word(s) of each items.


#include "private.h"
PRIVATE const void* usort_noparameters;

typedef struct centrifuge_parms {
  int phantom_data;
  // unshuffle codelet
  // shuffle codelet
} centrifuge_parms_t;

static const char*
centrifuge_consider(const usort_task_t* task, int64_t args[])
{
  // Check whether the bits are already packed well enough
  return "centrifuge is not implemented";
}

static const char*
centrifuge_configure(const usort_task_t* task, const int64_t args[],
                     void** p_parms, usort_task_t* subtasks[])
{
  *p_parms = &usort_noparameters;
  return NULL;
}

static void
centrifuge_print(printer_f printer, void* stream, usort_plan_t* plan)
{
  (*printer)(stream, "centrifuge()");
}

UGLOBAL const usort_tactic_t usort_tactic_Centrifuge =
  { "centrifuge", 0, 1, (USORT_KILLUNIQUES | USORT_DISJOINT | USORT_DISTRIBUTE |
                         USORT_OVERLAP | USORT_REVERSE | USORT_STABLE),
    &centrifuge_consider, &centrifuge_configure, NULL, &centrifuge_print };
