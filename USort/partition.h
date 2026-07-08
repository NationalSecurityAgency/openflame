// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Parameter structures and loomified prototypes for counting
// and partition tactics, shared by serial and parallel code.


#ifndef USORT_PARTITION_H
#define USORT_PARTITION_H

typedef struct precount_parms {
  bool stack;        // allocate counts on the stack, or from workspace?
  usort_bitfield_t field;
  size_t dimension;  // number of counts per row, in parallel case
  count_bitfield_f* counter;
} precount_parms_t;

typedef struct part_common {
  int n_threads;       // number of threads to use
  location_t subin;    // where do subsorts get their input?
  location_t subout;   // where do subtasks put their output?
  location_t subwork;  // where do subsorts get their workspace?
  bool unitary;        // finish with a single subsort?
  bool serialize;      // must subproblems be done one at a time?
  // If doing parallel subsorts, the following fields are valid:
  bool by_thread;      // subdivide scratch by thread or by subsort?
  int16_t s_extra;     // full amount of work space, per item
  size_t s_fixed;      // full amount of work space, fixed
} part_common_t;

typedef struct sessile_parms {
  part_common_t common;
  usort_bitfield_t field;
  count_bitfield_f* counter;
  radix_exchange_f* permuter;
} sessile_parms_t;

typedef struct mobile_parms {
  part_common_t common;
  usort_bitfield_t field;
  count_bitfield_f* counter;
  radix_pass_f* dealer;
} mobile_parms_t;

typedef struct split_parms {
  part_common_t common;
  usort_splitfield_t split;
  int excess;
  bool sessile;   // partition in place?
  bool trivial;   // use every possible splitter?
  sample_splitfield_f* sampler;
  count_splitfield_f* counter;
  splitter_exchange_f* permuter;
  splitter_pass_f* dealer;
} split_parms_t;


// In the 'simple' case, subsorts will not cull or compress, but there
// can be an arbitrary final sorting pass.
PRIVATE void
sessile_prep_subtask(const usort_task_t* task, int64_t power,
                     usort_task_t* subtask, part_common_t* common,
                     bool simple);

PRIVATE void
mobile_prep_subtask(const usort_task_t* task, int64_t power,
                    usort_task_t* subtask, part_common_t* common);


// Count_Parallel: Count the source items on a bitfield or splitfield,
// according to whether 'splitters' is null or not.  The 'shared' pointer
// must point to a scratch array of at least n_threads * WPL words,
// where WPL = usort_words_per_line(), but need not be cache-aligned.
LOOMIFY_PARALLEL(PRIVATE, Count_Parallel,
                 const usort_plan_t*, plan,
                 int64_t, n,
                 void*, source,
                 const uint64_t*, splitters,
                 uint64_t*, counts,
                 void*, shared)

// Sessile_Partition: Partition the source items in-place on a field of
// 'span' bits, given counts ('lengths') on that field.  The 'shared'
// pointer must point to a scratch array of at least 2 * (1<<span) *
// MAX(1<<span, WPL) words, where WPL = usort_words_per_line(), and
// should be cache-aligned.  This function can be called with any
// positive number of threads.
LOOMIFY_PARALLEL(PRIVATE, Sessile_Partition,
                 const usort_plan_t*, plan,
                 const uint64_t*, lengths,
                 const uint64_t*, splitters,
                 void*, source,
                 void*, shared)

// Mobile_Partition: Partition the source items out-of-place on a
// bitfield, and write the counts[] for that bitfield.  The 'shared'
// pointer must point to a scratch array of at least n_threads *
// MAX(n_threads, WPL) words, where WPL = usort_words_per_line(),
// and should be cache-aligned.
LOOMIFY_PARALLEL(PRIVATE, Mobile_Partition,
                 const usort_plan_t*, plan,
                 int64_t, n,  // number of items in source[]
                 void*, source,
                 void*, target,
                 const uint64_t*, splitters,
                 uint64_t*, counts,
                 void*, shared)

#endif // USORT_PARTITION_H
