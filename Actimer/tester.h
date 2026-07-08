// Copyright (c) 2024, Institute for Defense Analyses.
// 730 Glebe Rd; Alexandria, VA 22305-3086; 703-845-2500.

// This material may be reproduced by or for the US Government
// pursuant to all applicable FAR and DFARS clauses.


#if !defined(ACTIMER_PTHREADS) || ACTIMER_PTHREADS
#  define USE_PTHREAD 1
#else
#  define USE_PTHREAD 0
#endif

#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern int current_state;
void tell_minion(int phase);
void tell_driver(int phase);
void wait_for_driver(int phase);
void wait_for_minion(int phase);
void execute(int phase);
void* iterate(void* arg);

int64_t tester_clock(void);

enum {
  sum_phase = 1, thread_phase, reset_phase, final_phase
};

static void laze(void)
{
  int64_t time = tester_clock();
  while (tester_clock() == time)
    ;
}

static void check(bool fact, const char* message)
{
  if (!fact) {
    fprintf(stderr, "phase %d failed: %s\n", current_state >> 1, message);
    exit(EXIT_FAILURE);
  }
}

void init_shared(void);
