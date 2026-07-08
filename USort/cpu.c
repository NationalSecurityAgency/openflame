// Copyright (c) 2025, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.
//
// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


// SUMMARY: Implements internal functions related to CPU characteristics.


#include "private.h"

typedef struct usort_cpu {
  size_t s_line;     // size of a cache line in bytes
  size_t s_fastest;  // size of the smallest cache in bytes
  size_t s_private;  // size of the largest cache private to a core
  size_t s_cache;    // size of largest cache, per core
  size_t s_big;      // max memory mapped by TLB with big pages
  int bestpower[2][2];  // preferred power for sorting, indexed by
                        // [big pages][inplace]
} usort_cpu_t;

static usort_cpu_t cpu;

static void
analyze_cpu(void)
{
  // Ideally we would retrieve information about the current CPU,
  // but here we just record some typical values.
  cpu.s_line = 64;
  cpu.s_fastest = (size_t)1 << 15;
  cpu.s_private = (size_t)1 << 18;
  cpu.s_cache = (size_t)(CACHE_KB) << 10;
  cpu.s_big   = (size_t)64 << 20;
  cpu.bestpower[0][0] = 6;
  cpu.bestpower[0][1] = 6;
  cpu.bestpower[1][0] = 8;
  cpu.bestpower[1][1] = 8;
}

PRIVATE void
usort_cpu_init(void)
{
#ifdef HAVE_PTHREAD
  static pthread_once_t cpu_once = PTHREAD_ONCE_INIT;
  pthread_once(&cpu_once, &analyze_cpu);
#else
  static int cpu_once = 0;
  if (!cpu_once) {
    cpu_once = 1;
    analyze_cpu();
  }
#endif
}

PRIVATE int
usort_preferred_power(const usort_task_t* task, bool inplace)
{
  bool big = (task->flags & USORT_BIGPAGES) &&
    (task->n_items * task->s_item <= cpu.s_big);
  return cpu.bestpower[big][inplace];
}

PRIVATE size_t
usort_words_per_line(void)
{
  return cpu.s_line >> 3;
}

size_t
usort_cache_per_core(void)
{
  return cpu.s_cache;
}

PRIVATE size_t
usort_fast_cache_bytes(void)
{
  return cpu.s_fastest;
}

PRIVATE size_t
usort_private_cache_bytes(void)
{
  return cpu.s_private;
}
