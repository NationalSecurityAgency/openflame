// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.

#ifndef LOOM_PARALLEL_H
#define LOOM_PARALLEL_H

#include "private.h"

typedef struct parallel_warp family_t;
typedef struct counted_task counted_task_t;

enum {
  loom_BARRIER = 1,
  loom_BEGIN_SERIAL,
  loom_BROADCAST,
  loom_ENDTASK,
  loom_EXECUTE,
  loom_JOIN,
  loom_SPLIT,
  loom_REDUCE_INTEGER,
  loom_SCAN_INTEGER,
  loom_REDUCE_FLOATING,
  loom_SCAN_FLOATING,
};

typedef struct scratch {
  int call;  // one of the constants above
  int op;    // loom_op_t or source thread_id
  uint64_t integer;
  double floating;
  void* pointer;
} scratch_t;

typedef struct padded_scratch {
  scratch_t _;
  void* _Atomic atom;
  char pad[L1D_LINESIZE - sizeof(scratch_t) - sizeof(warp_t* _Atomic)];
} padded_scratch_t;

struct parallel_warp {
  warp_t warp;
  barrier_t* barrier;
  counted_task_t* taskq;
  resultq_t* resultq;
  counter_t* children;
  counter_t* jobs;
  padded_scratch_t* scratch;
  padded_scratch_t* answer;
  sleep_t* split_dorm;
};

// Retrieve the context and check that the warp is parallel.
LOOM_HIDE context_t* parallel_context(void);

// Perform a reduction or scan (according to the 'scan' argument) of
// the data in family->scratch[]._.integer.
LOOM_HIDE uint64_t reduce_integer_scan_op(family_t* family, bool scan, int op);

// As an action for Collective(), check that all threads have provided
// the same 'call' value.
LOOM_HIDE void check_agreement(void* arg);

// As an action for Collective(), perform check_agreement and also
// compute the sum of family->scratch[]._.integer.
LOOM_HIDE void count_subtasks(void* arg);

// Load data into family->scratch[thread_id]._ and enter a barrier.
// The last thread to enter calls action(family) while the others wait.
// Return the thread-specific context for further use.
LOOM_HIDE context_t* Collective(void (*action)(void*), scratch_t data);

// Create a new parallel warp.
LOOM_HIDE warp_t* parallel_warp_raw(int n_threads, pattern_t pattern);

#endif
